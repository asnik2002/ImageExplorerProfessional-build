#include "iep/core/SafeFileOps.h"

#include <QCryptographicHash>
#include <QUuid>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <limits>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <QFile>
#include <QSaveFile>
#endif

namespace iep::core {
namespace {

#ifdef IEP_ENABLE_TEST_HOOKS
thread_local SafeFileOpsFaultInjector g_faultInjector = nullptr;
thread_local void* g_faultContext = nullptr;

bool shouldInject(SafeFileOpsFaultPoint point) {
    return g_faultInjector != nullptr && g_faultInjector(point, g_faultContext);
}
#endif

#ifndef _WIN32
std::string utf8(const QString& value) {
    return value.toUtf8().toStdString();
}
#endif

#ifdef _WIN32

std::string windowsError(const char* operation, DWORD code = GetLastError()) {
    return std::string(operation) + " (Windows error " + std::to_string(code) + "): " +
           std::system_category().message(static_cast<int>(code));
}

class UniqueHandle final {
public:
    explicit UniqueHandle(HANDLE handle = INVALID_HANDLE_VALUE) noexcept : handle_(handle) {}
    ~UniqueHandle() { reset(); }

    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;

    UniqueHandle(UniqueHandle&& other) noexcept
        : handle_(std::exchange(other.handle_, INVALID_HANDLE_VALUE)) {}

    UniqueHandle& operator=(UniqueHandle&& other) noexcept {
        if (this != &other) {
            reset();
            handle_ = std::exchange(other.handle_, INVALID_HANDLE_VALUE);
        }
        return *this;
    }

    [[nodiscard]] HANDLE get() const noexcept { return handle_; }
    [[nodiscard]] bool valid() const noexcept {
        return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE;
    }

    void reset(HANDLE handle = INVALID_HANDLE_VALUE) noexcept {
        if (valid()) CloseHandle(handle_);
        handle_ = handle;
    }

private:
    HANDLE handle_{INVALID_HANDLE_VALUE};
};

struct DirectoryChain final {
    std::vector<UniqueHandle> handles;

    [[nodiscard]] HANDLE leaf() const noexcept {
        return handles.empty() ? INVALID_HANDLE_VALUE : handles.back().get();
    }
};

struct NativeFileIdentity final {
    std::uint64_t volumeSerial{0};
    std::array<std::uint8_t, 16> fileId{};
    bool valid{false};
};

struct HandleMetadata final {
    std::uintmax_t sizeBytes{0};
    FILE_BASIC_INFO basic{};
    NativeFileIdentity identity{};
};

bool isSafeLeaf(const std::filesystem::path& path) {
    const std::wstring leaf = path.filename().native();
    if (leaf.empty() || leaf == L"." || leaf == L".." ||
        leaf.find_first_of(L"\\/:") != std::wstring::npos ||
        leaf.back() == L'.' || leaf.back() == L' ') {
        return false;
    }

    const auto dot = leaf.find(L'.');
    std::wstring stem = leaf.substr(0, dot);
    std::transform(stem.begin(), stem.end(), stem.begin(),
        [](wchar_t value) { return static_cast<wchar_t>(std::towupper(value)); });

    if (stem == L"CON" || stem == L"PRN" || stem == L"AUX" || stem == L"NUL") return false;
    if (stem.size() == 4 &&
        (stem.compare(0, 3, L"COM") == 0 || stem.compare(0, 3, L"LPT") == 0) &&
        stem[3] >= L'1' && stem[3] <= L'9') {
        return false;
    }
    return true;
}

bool openDirectoryChain(const std::filesystem::path& directory,
                        bool requireAddFile,
                        DirectoryChain& chain,
                        std::string& errorMessage) {
    if (!directory.is_absolute()) {
        errorMessage = "Directory path must be absolute.";
        return false;
    }
    for (const auto& component : directory) {
        if (component == std::filesystem::path("..")) {
            errorMessage = "Parent traversal is not permitted in file-operation paths.";
            return false;
        }
    }

    const std::filesystem::path normalized = directory.lexically_normal();
    std::filesystem::path current = normalized.root_path();
    if (current.empty()) {
        errorMessage = "Directory path has no absolute root.";
        return false;
    }

    std::vector<std::filesystem::path> components;
    for (const auto& component : normalized.relative_path()) {
        if (component.empty() || component == std::filesystem::path(".")) continue;
        if (component == std::filesystem::path("..")) {
            errorMessage = "Parent traversal is not permitted in file-operation paths.";
            return false;
        }
        components.push_back(component);
    }

    const std::size_t directoryCount = components.size() + 1u;
    chain.handles.reserve(directoryCount);
    for (std::size_t index = 0; index < directoryCount; ++index) {
        DWORD access = FILE_READ_ATTRIBUTES | FILE_LIST_DIRECTORY;
        if (requireAddFile && index + 1u == directoryCount) access |= FILE_ADD_FILE;

        const HANDLE raw = CreateFileW(
            current.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr);
        if (raw == INVALID_HANDLE_VALUE) {
            errorMessage = windowsError("Cannot lock a parent directory");
            return false;
        }

        UniqueHandle handle(raw);
        FILE_ATTRIBUTE_TAG_INFO tagInfo{};
        if (!GetFileInformationByHandleEx(handle.get(), FileAttributeTagInfo,
                                           &tagInfo, sizeof(tagInfo))) {
            errorMessage = windowsError("Cannot inspect a parent directory handle");
            return false;
        }
        if ((tagInfo.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
            (tagInfo.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            errorMessage = "A parent path component is not a normal directory (reparse points are rejected).";
            return false;
        }

        chain.handles.emplace_back(std::move(handle));
        if (index < components.size()) current /= components[index];
    }
    return true;
}

bool readIdentity(HANDLE handle, NativeFileIdentity& identity) {
    FILE_ID_INFO fileIdInfo{};
    if (GetFileInformationByHandleEx(handle, FileIdInfo, &fileIdInfo, sizeof(fileIdInfo))) {
        identity.volumeSerial = fileIdInfo.VolumeSerialNumber;
        std::memcpy(identity.fileId.data(), fileIdInfo.FileId.Identifier,
                    identity.fileId.size());
        identity.valid = true;
        return true;
    }

    BY_HANDLE_FILE_INFORMATION legacyInfo{};
    if (!GetFileInformationByHandle(handle, &legacyInfo)) return false;
    identity.volumeSerial = legacyInfo.dwVolumeSerialNumber;
    const std::uint64_t index =
        (static_cast<std::uint64_t>(legacyInfo.nFileIndexHigh) << 32u) |
        static_cast<std::uint64_t>(legacyInfo.nFileIndexLow);
    std::memcpy(identity.fileId.data(), &index, sizeof(index));
    identity.valid = true;
    return true;
}

bool sameIdentity(const NativeFileIdentity& left, const NativeFileIdentity& right) {
    return left.valid && right.valid && left.volumeSerial == right.volumeSerial &&
           left.fileId == right.fileId;
}

NativeFileIdentity identityFromResult(const FileOperationResult& result) {
    NativeFileIdentity identity;
    identity.volumeSerial = result.volumeSerial;
    identity.fileId = result.fileId;
    identity.valid = result.hasStableFileIdentity;
    return identity;
}

bool readHandleMetadata(HANDLE handle, HandleMetadata& metadata,
                        std::string& errorMessage) {
    FILE_ATTRIBUTE_TAG_INFO tagInfo{};
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo,
                                      &tagInfo, sizeof(tagInfo))) {
        errorMessage = windowsError("Cannot inspect file attributes");
        return false;
    }
    if ((tagInfo.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        (tagInfo.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        errorMessage = "File handle is a directory or reparse point; operation rejected.";
        return false;
    }

    FILE_STANDARD_INFO standardInfo{};
    if (!GetFileInformationByHandleEx(handle, FileStandardInfo,
                                       &standardInfo, sizeof(standardInfo))) {
        errorMessage = windowsError("Cannot inspect file size");
        return false;
    }
    if (standardInfo.EndOfFile.QuadPart < 0) {
        errorMessage = "File reports an invalid negative size.";
        return false;
    }

    if (!GetFileInformationByHandleEx(handle, FileBasicInfo,
                                      &metadata.basic, sizeof(metadata.basic))) {
        errorMessage = windowsError("Cannot inspect file timestamps");
        return false;
    }
    if (!readIdentity(handle, metadata.identity)) {
        errorMessage = windowsError("Cannot obtain a stable file identity");
        return false;
    }

    metadata.sizeBytes = static_cast<std::uintmax_t>(standardInfo.EndOfFile.QuadPart);
    return true;
}

bool openRegularFile(const std::filesystem::path& path, bool deleteAccess,
                     UniqueHandle& handle, HandleMetadata& metadata,
                     std::string& errorMessage) {
    DWORD access = GENERIC_READ | FILE_READ_ATTRIBUTES;
    if (deleteAccess) access |= DELETE;

    const HANDLE raw = CreateFileW(
        path.c_str(), access, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (raw == INVALID_HANDLE_VALUE) {
        errorMessage = windowsError("Cannot open and lock file");
        return false;
    }

    handle.reset(raw);
    if (!readHandleMetadata(handle.get(), metadata, errorMessage)) return false;
    return true;
}

bool seekToStart(HANDLE handle, std::string& errorMessage) {
    LARGE_INTEGER start{};
    if (!SetFilePointerEx(handle, start, nullptr, FILE_BEGIN)) {
        errorMessage = windowsError("Cannot rewind file handle");
        return false;
    }
    return true;
}

bool hashHandle(HANDLE handle, QByteArray& digest, std::uintmax_t* bytesRead,
                std::string& errorMessage) {
    if (!seekToStart(handle, errorMessage)) return false;

    QCryptographicHash hash(QCryptographicHash::Sha256);
    // Keep the I/O buffer well below the default Windows thread-stack reserve.
    std::array<char, 64u * 1024u> buffer{};
    std::uintmax_t total = 0;

    for (;;) {
        DWORD count = 0;
        if (!ReadFile(handle, buffer.data(), static_cast<DWORD>(buffer.size()),
                      &count, nullptr)) {
            errorMessage = windowsError("Cannot read file handle for SHA-256");
            return false;
        }
        if (count == 0) break;
        hash.addData(buffer.data(), static_cast<qsizetype>(count));
        total += static_cast<std::uintmax_t>(count);
    }

    digest = hash.result();
    if (bytesRead != nullptr) *bytesRead = total;
    return true;
}

bool copyStreamAndHash(HANDLE source, HANDLE destination, QByteArray& digest,
                       std::uintmax_t& bytesCopied, std::string& errorMessage) {
    if (!seekToStart(source, errorMessage)) return false;

    QCryptographicHash hash(QCryptographicHash::Sha256);
    // Keep the I/O buffer well below the default Windows thread-stack reserve.
    std::array<char, 64u * 1024u> buffer{};
    bytesCopied = 0;

    for (;;) {
        DWORD count = 0;
        if (!ReadFile(source, buffer.data(), static_cast<DWORD>(buffer.size()),
                      &count, nullptr)) {
            errorMessage = windowsError("Cannot read source file during copy");
            return false;
        }
        if (count == 0) break;

        hash.addData(buffer.data(), static_cast<qsizetype>(count));
        DWORD offset = 0;
        while (offset < count) {
            DWORD written = 0;
            if (!WriteFile(destination, buffer.data() + offset, count - offset,
                           &written, nullptr) || written == 0) {
                errorMessage = windowsError("Cannot write temporary copy");
                return false;
            }
            offset += written;
        }
        bytesCopied += static_cast<std::uintmax_t>(count);

#ifdef IEP_ENABLE_TEST_HOOKS
        if (shouldInject(SafeFileOpsFaultPoint::CopyDuringWrite)) {
            errorMessage = "Injected write failure; temporary copy will be discarded.";
            return false;
        }
#endif
    }

    digest = hash.result();
    return true;
}

bool writeContents(HANDLE destination, const QByteArray& contents,
                   std::string& errorMessage) {
    qsizetype offset = 0;
    while (offset < contents.size()) {
        const qsizetype remaining = contents.size() - offset;
        const DWORD chunk = static_cast<DWORD>(
            std::min<qsizetype>(remaining, static_cast<qsizetype>(std::numeric_limits<DWORD>::max())));
        DWORD written = 0;
        if (!WriteFile(destination, contents.constData() + offset, chunk, &written, nullptr) ||
            written == 0) {
            errorMessage = windowsError("Cannot write temporary file");
            return false;
        }
        offset += static_cast<qsizetype>(written);
    }
    return true;
}

class TemporaryFile;

bool markForDeletion(HANDLE handle, std::string& errorMessage) {
    FILE_DISPOSITION_INFO disposition{};
    disposition.DeleteFile = TRUE;
    if (!SetFileInformationByHandle(handle, FileDispositionInfo,
                                    &disposition, sizeof(disposition))) {
        errorMessage = windowsError("Cannot mark temporary/source file for deletion");
        return false;
    }
    return true;
}

class TemporaryFile final {
public:
    UniqueHandle handle;
    bool committed{false};

    ~TemporaryFile() {
        if (handle.valid() && !committed) {
            FILE_DISPOSITION_INFO disposition{};
            disposition.DeleteFile = TRUE;
            (void)SetFileInformationByHandle(handle.get(), FileDispositionInfo,
                                              &disposition, sizeof(disposition));
        }
    }
};

bool createTemporaryFile(const std::filesystem::path& parent,
                         const wchar_t* prefix,
                         TemporaryFile& temporary,
                         std::filesystem::path& temporaryPath,
                         std::string& errorMessage) {
    for (int attempt = 0; attempt < 8; ++attempt) {
        const std::wstring name = std::wstring(prefix) +
            QUuid::createUuid().toString(QUuid::WithoutBraces).toStdWString();
        temporaryPath = parent / name;
        const HANDLE raw = CreateFileW(
            temporaryPath.c_str(),
            GENERIC_READ | GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN |
                FILE_FLAG_OPEN_REPARSE_POINT,
            nullptr);
        if (raw != INVALID_HANDLE_VALUE) {
            temporary.handle.reset(raw);
            return true;
        }

        const DWORD code = GetLastError();
        if (code != ERROR_FILE_EXISTS && code != ERROR_ALREADY_EXISTS) {
            errorMessage = windowsError("Cannot create a unique temporary file", code);
            return false;
        }
    }
    errorMessage = "Cannot allocate a unique temporary file after eight attempts.";
    return false;
}

bool renameHandleNoReplace(HANDLE fileHandle,
                           const std::filesystem::path& destination,
                           std::string& errorMessage) {
    // The temporary file is created in the destination directory. For this
    // same-directory rename, use the documented Win32 form: RootDirectory=NULL
    // and a fully qualified target path. The parent directory handles remain
    // held without FILE_SHARE_DELETE, so the path cannot be swapped mid-operation.
    if (!destination.is_absolute()) {
        errorMessage = "Destination rename path must be absolute.";
        return false;
    }
    const std::wstring fullName = destination.native();
    const std::size_t nameBytes = fullName.size() * sizeof(wchar_t);
    const std::size_t headerBytes = sizeof(FILE_RENAME_INFO);
    const std::size_t terminatorBytes = sizeof(wchar_t);
    if (nameBytes == 0 ||
        nameBytes > static_cast<std::size_t>(std::numeric_limits<DWORD>::max()) ||
        headerBytes > std::numeric_limits<std::size_t>::max() - nameBytes ||
        headerBytes + nameBytes >
            std::numeric_limits<std::size_t>::max() - terminatorBytes ||
        headerBytes + nameBytes + terminatorBytes >
            static_cast<std::size_t>(std::numeric_limits<DWORD>::max())) {
        errorMessage = "Destination rename metadata is invalid or too large.";
        return false;
    }

    std::vector<std::byte> storage(headerBytes + nameBytes + terminatorBytes);
    auto* renameInfo = reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    renameInfo->ReplaceIfExists = FALSE;
    renameInfo->RootDirectory = nullptr;
    renameInfo->FileNameLength = static_cast<DWORD>(nameBytes);
    std::memcpy(renameInfo->FileName, fullName.data(), nameBytes);
    renameInfo->FileName[fullName.size()] = L'\0';

    if (!SetFileInformationByHandle(fileHandle, FileRenameInfo,
                                    renameInfo, static_cast<DWORD>(storage.size()))) {
        errorMessage = windowsError("Atomic no-overwrite rename failed");
        return false;
    }
    return true;
}

bool getPathWriteTime(const std::filesystem::path& path,
                      std::filesystem::file_time_type& value,
                      std::string& errorMessage) {
    std::error_code error;
    value = std::filesystem::last_write_time(path, error);
    if (error) {
        errorMessage = "Cannot read file modification time: " + error.message();
        return false;
    }
    return true;
}

bool sameBasicWriteTime(const FILE_BASIC_INFO& left, const FILE_BASIC_INFO& right) {
    return left.LastWriteTime.QuadPart == right.LastWriteTime.QuadPart;
}

FileOperationResult copyVerifiedWindows(const std::filesystem::path& source,
                                        const std::filesystem::path& destination) {
    if (!isSafeLeaf(destination)) {
        return {false, "Destination must include a safe file name."};
    }

    DirectoryChain sourceParent;
    DirectoryChain destinationParent;
    std::string errorMessage;
    if (!openDirectoryChain(source.parent_path(), false, sourceParent, errorMessage)) {
        return {false, "Source parent rejected: " + errorMessage};
    }
    if (!openDirectoryChain(destination.parent_path(), true, destinationParent, errorMessage)) {
        return {false, "Destination parent rejected: " + errorMessage};
    }

    UniqueHandle sourceHandle;
    HandleMetadata sourceBefore;
    if (!openRegularFile(source, false, sourceHandle, sourceBefore, errorMessage)) {
        return {false, "Source rejected: " + errorMessage};
    }

    std::filesystem::file_time_type sourceWriteTime{};
    if (!getPathWriteTime(source, sourceWriteTime, errorMessage)) {
        return {false, errorMessage};
    }

#ifdef IEP_ENABLE_TEST_HOOKS
    if (shouldInject(SafeFileOpsFaultPoint::CopyAfterSourceLocked)) {
        return {false, "Injected failure after locking the source file."};
    }
#endif

    TemporaryFile temporary;
    std::filesystem::path temporaryPath;
    if (!createTemporaryFile(destination.parent_path(), L".iep-tmp-",
                             temporary, temporaryPath, errorMessage)) {
        return {false, errorMessage};
    }

#ifdef IEP_ENABLE_TEST_HOOKS
    if (shouldInject(SafeFileOpsFaultPoint::CopyAfterTemporaryCreated)) {
        return {false, "Injected failure after temporary-file creation."};
    }
#endif

    QByteArray sourceHash;
    std::uintmax_t bytesCopied = 0;
    if (!copyStreamAndHash(sourceHandle.get(), temporary.handle.get(),
                           sourceHash, bytesCopied, errorMessage)) {
        return {false, errorMessage};
    }
    if (bytesCopied != sourceBefore.sizeBytes) {
        return {false, "Source size changed or the copy was incomplete; destination was not committed."};
    }
    if (!FlushFileBuffers(temporary.handle.get())) {
        return {false, windowsError("Cannot flush temporary copy to the filesystem")};
    }

    // Preserve the source last-write timestamp before the final verification.
    FILE_BASIC_INFO timestampInfo{};
    timestampInfo.LastWriteTime = sourceBefore.basic.LastWriteTime;
    if (!SetFileInformationByHandle(temporary.handle.get(), FileBasicInfo,
                                    &timestampInfo, sizeof(timestampInfo))) {
        return {false, windowsError("Cannot preserve source modification time on the verified copy")};
    }
    if (!FlushFileBuffers(temporary.handle.get())) {
        return {false, windowsError("Cannot flush verified copy metadata")};
    }

    HandleMetadata sourceAfter;
    if (!readHandleMetadata(sourceHandle.get(), sourceAfter, errorMessage) ||
        !sameIdentity(sourceBefore.identity, sourceAfter.identity) ||
        sourceBefore.sizeBytes != sourceAfter.sizeBytes ||
        !sameBasicWriteTime(sourceBefore.basic, sourceAfter.basic)) {
        return {false, "Source identity or metadata changed while copying; destination was not committed."};
    }

    QByteArray sourceHashAfter;
    std::uintmax_t sourceBytesAfter = 0;
    if (!hashHandle(sourceHandle.get(), sourceHashAfter, &sourceBytesAfter, errorMessage) ||
        sourceBytesAfter != sourceBefore.sizeBytes || sourceHashAfter != sourceHash) {
        return {false, "Source content changed during copy verification; destination was not committed."};
    }

    QByteArray temporaryHash;
    std::uintmax_t temporaryBytes = 0;
    HandleMetadata temporaryMetadata;
    if (!readHandleMetadata(temporary.handle.get(), temporaryMetadata, errorMessage) ||
        !hashHandle(temporary.handle.get(), temporaryHash, &temporaryBytes, errorMessage) ||
        temporaryBytes != sourceBefore.sizeBytes || temporaryHash != sourceHash) {
        return {false, "Temporary copy failed its handle-based size/SHA-256 verification."};
    }

    std::filesystem::file_time_type sourceWriteTimeAfter{};
    if (!getPathWriteTime(source, sourceWriteTimeAfter, errorMessage) ||
        sourceWriteTimeAfter != sourceWriteTime) {
        return {false, "Source modification time changed before final commit."};
    }

#ifdef IEP_ENABLE_TEST_HOOKS
    if (shouldInject(SafeFileOpsFaultPoint::CopyBeforeCommit)) {
        return {false, "Injected failure immediately before the atomic destination commit."};
    }
#endif

    if (!renameHandleNoReplace(temporary.handle.get(), destination,
                               errorMessage)) {
        return {false, errorMessage};
    }
    temporary.committed = true;

    FileOperationResult result{
        true,
        "File copied and verified through locked Windows handles. The source file was left unchanged.",
        sourceHash,
        sourceBefore.sizeBytes,
        sourceWriteTime
    };
    result.volumeSerial = sourceBefore.identity.volumeSerial;
    result.fileId = sourceBefore.identity.fileId;
    result.hasStableFileIdentity = sourceBefore.identity.valid;
    return result;
}

FileOperationResult removeVerifiedWindows(const std::filesystem::path& source,
                                          const QByteArray& expectedSha256,
                                          std::uintmax_t expectedSize,
                                          std::filesystem::file_time_type expectedLastWriteTime) {
    if (expectedSha256.size() != 32) {
        return {false, "A valid SHA-256 fingerprint is required before removing a source file."};
    }

    DirectoryChain sourceParent;
    std::string errorMessage;
    if (!openDirectoryChain(source.parent_path(), false, sourceParent, errorMessage)) {
        return {false, "Source parent rejected: " + errorMessage};
    }

    UniqueHandle sourceHandle;
    HandleMetadata before;
    if (!openRegularFile(source, true, sourceHandle, before, errorMessage)) {
        return {false, "Source rejected: " + errorMessage};
    }
    if (before.sizeBytes != expectedSize) {
        return {false, "Source size changed after the verified copy; original was not removed."};
    }

    std::filesystem::file_time_type actualWriteTime{};
    if (!getPathWriteTime(source, actualWriteTime, errorMessage) ||
        actualWriteTime != expectedLastWriteTime) {
        return {false, "Source modification time changed after the verified copy; original was not removed."};
    }

    QByteArray actualHash;
    std::uintmax_t actualBytes = 0;
    if (!hashHandle(sourceHandle.get(), actualHash, &actualBytes, errorMessage) ||
        actualBytes != expectedSize || actualHash != expectedSha256) {
        return {false, "Source SHA-256 changed after the verified copy; original was not removed."};
    }

    HandleMetadata after;
    if (!readHandleMetadata(sourceHandle.get(), after, errorMessage) ||
        !sameIdentity(before.identity, after.identity) ||
        before.sizeBytes != after.sizeBytes ||
        !sameBasicWriteTime(before.basic, after.basic)) {
        return {false, "Source identity or metadata changed during verified removal; original was not removed."};
    }

    std::filesystem::file_time_type finalWriteTime{};
    if (!getPathWriteTime(source, finalWriteTime, errorMessage) ||
        finalWriteTime != expectedLastWriteTime) {
        return {false, "Source timestamp changed immediately before removal; original was not removed."};
    }

#ifdef IEP_ENABLE_TEST_HOOKS
    if (shouldInject(SafeFileOpsFaultPoint::RemoveBeforeDelete)) {
        return {false, "Injected failure before source deletion; original was preserved."};
    }
#endif

    if (!markForDeletion(sourceHandle.get(), errorMessage)) {
        return {false, errorMessage};
    }

    FileOperationResult result{
        true, "Verified source file marked for deletion by its locked file handle.",
        expectedSha256, expectedSize, expectedLastWriteTime
    };
    result.volumeSerial = before.identity.volumeSerial;
    result.fileId = before.identity.fileId;
    result.hasStableFileIdentity = before.identity.valid;
    return result;
}

FileOperationResult removeSourceAfterVerifiedCopyWindows(
    const std::filesystem::path& source,
    const std::filesystem::path& destination,
    const FileOperationResult& verifiedCopy,
    std::filesystem::file_time_type expectedDestinationWriteTime) {
    if (!verifiedCopy.ok || verifiedCopy.sha256.size() != 32 ||
        !verifiedCopy.hasStableFileIdentity) {
        return {false, "A successful copy with a stable source file identity is required before moving."};
    }
    if (!isSafeLeaf(destination)) {
        return {false, "Destination must include a safe file name."};
    }

    DirectoryChain sourceParent;
    DirectoryChain destinationParent;
    std::string errorMessage;
    if (!openDirectoryChain(source.parent_path(), false, sourceParent, errorMessage)) {
        return {false, "Source parent rejected: " + errorMessage};
    }
    if (!openDirectoryChain(destination.parent_path(), false, destinationParent, errorMessage)) {
        return {false, "Destination parent rejected: " + errorMessage};
    }

    UniqueHandle sourceHandle;
    UniqueHandle destinationHandle;
    HandleMetadata sourceBefore;
    HandleMetadata destinationBefore;
    if (!openRegularFile(source, true, sourceHandle, sourceBefore, errorMessage)) {
        return {false, "Source rejected before move commit: " + errorMessage};
    }
    if (!openRegularFile(destination, false, destinationHandle,
                         destinationBefore, errorMessage)) {
        return {false, "Verified destination cannot be locked: " + errorMessage};
    }

    const NativeFileIdentity expectedSourceIdentity = identityFromResult(verifiedCopy);
    if (!sameIdentity(sourceBefore.identity, expectedSourceIdentity)) {
        return {false, "Source file identity differs from the file that was copied; source was preserved."};
    }
    if (sameIdentity(sourceBefore.identity, destinationBefore.identity)) {
        return {false, "Source and destination resolve to the same underlying file; source was preserved."};
    }
    if (sourceBefore.sizeBytes != verifiedCopy.sizeBytes ||
        destinationBefore.sizeBytes != verifiedCopy.sizeBytes) {
        return {false, "Source or destination size differs from the verified copy; source was preserved."};
    }

    std::filesystem::file_time_type sourceWriteTime{};
    std::filesystem::file_time_type destinationWriteTime{};
    if (!getPathWriteTime(source, sourceWriteTime, errorMessage) ||
        sourceWriteTime != verifiedCopy.lastWriteTime) {
        return {false, "Source modification time changed after copying; source was preserved."};
    }
    if (!getPathWriteTime(destination, destinationWriteTime, errorMessage) ||
        destinationWriteTime != expectedDestinationWriteTime) {
        return {false, "Destination modification time changed after verification; source was preserved."};
    }

    QByteArray destinationHash;
    std::uintmax_t destinationBytes = 0;
    if (!hashHandle(destinationHandle.get(), destinationHash, &destinationBytes, errorMessage) ||
        destinationBytes != verifiedCopy.sizeBytes || destinationHash != verifiedCopy.sha256) {
        return {false, "Destination content no longer matches the verified SHA-256; source was preserved."};
    }

    QByteArray sourceHash;
    std::uintmax_t sourceBytes = 0;
    if (!hashHandle(sourceHandle.get(), sourceHash, &sourceBytes, errorMessage) ||
        sourceBytes != verifiedCopy.sizeBytes || sourceHash != verifiedCopy.sha256) {
        return {false, "Source content no longer matches the verified SHA-256; source was preserved."};
    }

    HandleMetadata sourceAfter;
    HandleMetadata destinationAfter;
    if (!readHandleMetadata(sourceHandle.get(), sourceAfter, errorMessage) ||
        !readHandleMetadata(destinationHandle.get(), destinationAfter, errorMessage) ||
        !sameIdentity(sourceBefore.identity, sourceAfter.identity) ||
        !sameIdentity(destinationBefore.identity, destinationAfter.identity) ||
        sourceBefore.sizeBytes != sourceAfter.sizeBytes ||
        destinationBefore.sizeBytes != destinationAfter.sizeBytes ||
        !sameBasicWriteTime(sourceBefore.basic, sourceAfter.basic) ||
        !sameBasicWriteTime(destinationBefore.basic, destinationAfter.basic)) {
        return {false, "Source or destination identity changed during final move verification; source was preserved."};
    }

    std::filesystem::file_time_type sourceWriteTimeAfter{};
    std::filesystem::file_time_type destinationWriteTimeAfter{};
    if (!getPathWriteTime(source, sourceWriteTimeAfter, errorMessage) ||
        sourceWriteTimeAfter != verifiedCopy.lastWriteTime ||
        !getPathWriteTime(destination, destinationWriteTimeAfter, errorMessage) ||
        destinationWriteTimeAfter != expectedDestinationWriteTime) {
        return {false, "Source or destination timestamp changed before source deletion; source was preserved."};
    }

#ifdef IEP_ENABLE_TEST_HOOKS
    if (shouldInject(SafeFileOpsFaultPoint::MoveBeforeSourceDelete)) {
        return {false, "Injected failure before source deletion; verified source was preserved."};
    }
#endif

    if (!markForDeletion(sourceHandle.get(), errorMessage)) {
        return {false, errorMessage};
    }

    FileOperationResult result{
        true, "Move committed: destination and source were re-verified by locked handles; source deletion was requested.",
        verifiedCopy.sha256, verifiedCopy.sizeBytes, verifiedCopy.lastWriteTime
    };
    result.volumeSerial = verifiedCopy.volumeSerial;
    result.fileId = verifiedCopy.fileId;
    result.hasStableFileIdentity = verifiedCopy.hasStableFileIdentity;
    return result;
}

FileOperationResult writeNewAtomicallyWindows(const std::filesystem::path& destination,
                                              const QByteArray& contents) {
    if (!isSafeLeaf(destination)) {
        return {false, "Destination must include a safe file name."};
    }

    DirectoryChain destinationParent;
    std::string errorMessage;
    if (!openDirectoryChain(destination.parent_path(), true,
                            destinationParent, errorMessage)) {
        return {false, "Destination parent rejected: " + errorMessage};
    }

    TemporaryFile temporary;
    std::filesystem::path temporaryPath;
    if (!createTemporaryFile(destination.parent_path(), L".iep-write-",
                             temporary, temporaryPath, errorMessage)) {
        return {false, errorMessage};
    }

    if (!writeContents(temporary.handle.get(), contents, errorMessage)) {
        return {false, errorMessage};
    }
    if (!FlushFileBuffers(temporary.handle.get())) {
        return {false, windowsError("Cannot flush temporary file")};
    }

    QByteArray actualHash;
    std::uintmax_t actualBytes = 0;
    if (!hashHandle(temporary.handle.get(), actualHash, &actualBytes, errorMessage)) {
        return {false, errorMessage};
    }
    const QByteArray expectedHash =
        QCryptographicHash::hash(contents, QCryptographicHash::Sha256);
    if (actualBytes != static_cast<std::uintmax_t>(contents.size()) ||
        actualHash != expectedHash) {
        return {false, "Temporary file failed its handle-based size/SHA-256 verification."};
    }

#ifdef IEP_ENABLE_TEST_HOOKS
    if (shouldInject(SafeFileOpsFaultPoint::WriteBeforeCommit)) {
        return {false, "Injected failure before atomic file creation; temporary file will be discarded."};
    }
#endif

    if (!renameHandleNoReplace(temporary.handle.get(), destination,
                               errorMessage)) {
        return {false, errorMessage};
    }
    temporary.committed = true;
    return {true, "New file written, flushed, verified and atomically committed without overwrite."};
}

#else

QString toQString(const std::filesystem::path& path) {
    const auto utf8Path = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8Path.data()),
                             static_cast<qsizetype>(utf8Path.size()));
}

QByteArray fileHash(const QString& path, bool* ok) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *ok = false;
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(1024 * 1024);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError) {
            *ok = false;
            return {};
        }
        hash.addData(chunk);
    }
    *ok = true;
    return hash.result();
}

std::filesystem::path temporaryPath(const std::filesystem::path& destination,
                                    const wchar_t* suffix) {
    const std::string name = destination.filename().string() +
        QString::fromWCharArray(suffix).toStdString() +
        QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    return destination.parent_path() / std::filesystem::path(name);
}

bool isReparsePoint(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_symlink(std::filesystem::symlink_status(path, error)) || error;
}

bool containsReparsePoint(const std::filesystem::path& path) {
    std::filesystem::path current = path.root_path();
    for (const auto& component : path.relative_path()) {
        current /= component;
        if (isReparsePoint(current)) return true;
    }
    return false;
}

bool validParent(const std::filesystem::path& destination) {
    std::error_code error;
    const auto parent = destination.parent_path();
    return !parent.empty() && std::filesystem::exists(parent, error) && !error &&
           std::filesystem::is_directory(parent, error) && !error &&
           !containsReparsePoint(parent);
}

bool validDestinationLeaf(const std::filesystem::path& destination) {
    const auto leaf = destination.filename();
    return !leaf.empty() && leaf != std::filesystem::path(".") &&
           leaf != std::filesystem::path("..");
}

bool destinationOccupied(const std::filesystem::path& destination, std::error_code& error) {
    const auto status = std::filesystem::symlink_status(destination, error);
    if (error == std::errc::no_such_file_or_directory) {
        error.clear();
        return false;
    }
    if (error) return true;
    return status.type() != std::filesystem::file_type::not_found;
}

bool renameNoReplace(const std::filesystem::path& source,
                     const std::filesystem::path& destination,
                     std::error_code& error) {
    std::filesystem::create_hard_link(source, destination, error);
    if (error) return false;
    std::error_code removeError;
    std::filesystem::remove(source, removeError);
    if (removeError) {
        std::error_code rollbackError;
        std::filesystem::remove(destination, rollbackError);
        error = removeError;
        return false;
    }
    error.clear();
    return true;
}

FileOperationResult copyVerifiedPortable(const std::filesystem::path& source,
                                         const std::filesystem::path& destination) {
    std::error_code error;
    const auto sourceStatus = std::filesystem::symlink_status(source, error);
    if (error || std::filesystem::is_symlink(sourceStatus) ||
        containsReparsePoint(source.parent_path()) ||
        !std::filesystem::is_regular_file(sourceStatus)) {
        return {false, "Source must be a regular, non-symbolic-link file."};
    }
    if (!validDestinationLeaf(destination)) {
        return {false, "Destination must include a valid file name."};
    }
    if (destinationOccupied(destination, error) || error) {
        return {false, "Destination already exists or cannot be checked; no overwrite was performed."};
    }
    if (!validParent(destination)) {
        return {false, "Destination parent directory does not exist or contains a symbolic link."};
    }

    const auto sourceCanonical = std::filesystem::weakly_canonical(source, error);
    if (error) return {false, "Cannot canonicalize source path."};
    const auto destinationParentCanonical = std::filesystem::weakly_canonical(destination.parent_path(), error);
    if (error) return {false, "Cannot canonicalize destination parent directory."};
    const auto destinationCanonical = destinationParentCanonical / destination.filename();
    if (sourceCanonical == destinationCanonical) {
        return {false, "Source and destination must be different files."};
    }

    const auto sourceSizeBefore = std::filesystem::file_size(source, error);
    if (error) return {false, "Cannot read source file size before copying."};
    const auto sourceMtimeBefore = std::filesystem::last_write_time(source, error);
    if (error) return {false, "Cannot read source modification time before copying."};

    const auto temporary = temporaryPath(destination, L".iep-tmp-");
    std::filesystem::copy_file(source, temporary, std::filesystem::copy_options::none, error);
    if (error) return {false, "Copy to temporary file failed: " + error.message()};

    const auto cleanupTemporary = [&temporary]() {
        std::error_code cleanupError;
        std::filesystem::remove(temporary, cleanupError);
    };

    const auto sourceSizeAfterCopy = std::filesystem::file_size(source, error);
    if (error || sourceSizeAfterCopy != sourceSizeBefore ||
        std::filesystem::last_write_time(source, error) != sourceMtimeBefore || error) {
        cleanupTemporary();
        return {false, "Source changed during copy; destination was not committed."};
    }

    bool sourceHashOk = false;
    bool temporaryHashOk = false;
    const QByteArray sourceHash = fileHash(toQString(source), &sourceHashOk);
    const QByteArray temporaryHash = fileHash(toQString(temporary), &temporaryHashOk);
    if (!sourceHashOk || !temporaryHashOk || sourceHash != temporaryHash) {
        cleanupTemporary();
        return {false, "SHA-256 verification failed; original file was not modified."};
    }

    (void)std::filesystem::weakly_canonical(destination.parent_path(), error);
    if (error) {
        cleanupTemporary();
        return {false, "Cannot verify destination parent directory: " + error.message()};
    }
    if (!renameNoReplace(temporary, destination, error)) {
        const auto commitError = error;
        std::error_code cleanupError;
        std::filesystem::remove(temporary, cleanupError);
        return {false, "Atomic no-overwrite final commit failed: " + commitError.message()};
    }
    return {true, "File copied and verified. The source file was left unchanged.",
            sourceHash, sourceSizeBefore, sourceMtimeBefore};
}

FileOperationResult removeVerifiedPortable(const std::filesystem::path& source,
                                            const QByteArray& expectedSha256,
                                            std::uintmax_t expectedSize,
                                            std::filesystem::file_time_type expectedLastWriteTime) {
    if (expectedSha256.size() != 32) return {false, "A valid SHA-256 fingerprint is required before removing a source file."};
    if (!validParent(source)) return {false, "Source parent directory is unavailable or contains a symbolic link."};

    std::error_code error;
    const auto sourceStatus = std::filesystem::symlink_status(source, error);
    if (error || std::filesystem::is_symlink(sourceStatus) ||
        !std::filesystem::is_regular_file(sourceStatus))
        return {false, "Source must still be a regular, non-symbolic-link file."};

    const auto sizeBefore = std::filesystem::file_size(source, error);
    if (error || sizeBefore != expectedSize)
        return {false, "Source size changed after the verified copy; original was not removed."};
    const auto timeBefore = std::filesystem::last_write_time(source, error);
    if (error || timeBefore != expectedLastWriteTime)
        return {false, "Source modification time changed after the verified copy; original was not removed."};

    bool hashOk = false;
    const QByteArray actualHash = fileHash(toQString(source), &hashOk);
    if (!hashOk || actualHash != expectedSha256)
        return {false, "Source SHA-256 changed after the verified copy; original was not removed."};

    const auto sizeAfter = std::filesystem::file_size(source, error);
    const auto timeAfter = std::filesystem::last_write_time(source, error);
    if (error || sizeAfter != expectedSize || timeAfter != expectedLastWriteTime)
        return {false, "Source metadata changed immediately before removal; original was not removed."};

    const bool removed = std::filesystem::remove(source, error);
    if (error) return {false, "Verified source removal failed: " + error.message()};
    if (!removed) return {false, "Source file was already absent; verified destination remains intact."};
    return {true, "Verified source file removed.", expectedSha256, expectedSize, expectedLastWriteTime};
}

FileOperationResult writeNewAtomicallyPortable(const std::filesystem::path& destination,
                                               const QByteArray& contents) {
    std::error_code error;
    if (!validDestinationLeaf(destination)) {
        return {false, "Destination must include a valid file name."};
    }
    if (destinationOccupied(destination, error) || error) {
        return {false, "Destination already exists or cannot be checked; no overwrite was performed."};
    }
    if (!validParent(destination)) {
        return {false, "Destination parent directory does not exist or contains a symbolic link."};
    }

    const auto temporary = temporaryPath(destination, L".iep-write-");
    QSaveFile file(toQString(temporary));
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) return {false, utf8(file.errorString())};
    if (file.write(contents) != contents.size()) {
        const std::string message = utf8(file.errorString());
        file.cancelWriting();
        return {false, message};
    }
    if (!file.commit()) return {false, utf8(file.errorString())};

    const QByteArray expectedHash = QCryptographicHash::hash(contents, QCryptographicHash::Sha256);
    bool temporaryHashOk = false;
    const QByteArray actualHash = fileHash(toQString(temporary), &temporaryHashOk);
    if (!temporaryHashOk || actualHash != expectedHash) {
        std::filesystem::remove(temporary, error);
        return {false, "Temporary file SHA-256 verification failed; destination was not committed."};
    }

    if (!renameNoReplace(temporary, destination, error)) {
        const auto commitError = error;
        std::filesystem::remove(temporary, error);
        return {false, "Atomic no-overwrite final commit failed: " + commitError.message()};
    }
    return {true, "New file written atomically."};
}

#endif

} // namespace

#ifdef IEP_ENABLE_TEST_HOOKS
void SafeFileOps::setFaultInjectorForTests(SafeFileOpsFaultInjector injector,
                                           void* context) noexcept {
    g_faultInjector = injector;
    g_faultContext = context;
}
#endif

FileOperationResult SafeFileOps::copyVerified(
    const std::filesystem::path& source,
    const std::filesystem::path& destination) {
#ifdef _WIN32
    return copyVerifiedWindows(source, destination);
#else
    return copyVerifiedPortable(source, destination);
#endif
}

FileOperationResult SafeFileOps::removeVerified(
    const std::filesystem::path& source,
    const QByteArray& expectedSha256,
    std::uintmax_t expectedSize,
    std::filesystem::file_time_type expectedLastWriteTime) {
#ifdef _WIN32
    return removeVerifiedWindows(source, expectedSha256, expectedSize, expectedLastWriteTime);
#else
    return removeVerifiedPortable(source, expectedSha256, expectedSize, expectedLastWriteTime);
#endif
}

FileOperationResult SafeFileOps::removeSourceAfterVerifiedCopy(
    const std::filesystem::path& source,
    const std::filesystem::path& destination,
    const FileOperationResult& verifiedCopy,
    std::filesystem::file_time_type expectedDestinationWriteTime) {
#ifdef _WIN32
    return removeSourceAfterVerifiedCopyWindows(
        source, destination, verifiedCopy, expectedDestinationWriteTime);
#else
    if (!verifiedCopy.ok || verifiedCopy.sha256.size() != 32) {
        return {false, "A successful verified copy is required before moving."};
    }
    std::error_code error;
    const auto destinationSize = std::filesystem::file_size(destination, error);
    if (error || destinationSize != verifiedCopy.sizeBytes) {
        return {false, "Destination size no longer matches the verified copy; source was preserved."};
    }
    const auto destinationTime = std::filesystem::last_write_time(destination, error);
    if (error || destinationTime != expectedDestinationWriteTime) {
        return {false, "Destination timestamp no longer matches the verified copy; source was preserved."};
    }
    bool hashOk = false;
    const QByteArray destinationHash = fileHash(toQString(destination), &hashOk);
    if (!hashOk || destinationHash != verifiedCopy.sha256) {
        return {false, "Destination content no longer matches the verified copy; source was preserved."};
    }
    return removeVerified(source, verifiedCopy.sha256,
                          verifiedCopy.sizeBytes, verifiedCopy.lastWriteTime);
#endif
}

FileOperationResult SafeFileOps::writeNewAtomically(
    const std::filesystem::path& destination,
    const QByteArray& contents) {
#ifdef _WIN32
    return writeNewAtomicallyWindows(destination, contents);
#else
    return writeNewAtomicallyPortable(destination, contents);
#endif
}

} // namespace iep::core
