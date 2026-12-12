#include "iep/core/SafeFileOps.h"
#include <QCryptographicHash>
#include <QFile>
#include <QSaveFile>
#include <QUuid>
#include <system_error>
#ifdef _WIN32
#include <windows.h>
#endif

namespace iep::core {
namespace {
QString toQString(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.native());
#else
    const auto utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()),
                             static_cast<qsizetype>(utf8.size()));
#endif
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
std::string utf8(const QString& value) { return value.toUtf8().toStdString(); }
std::filesystem::path temporaryPath(const std::filesystem::path& destination, const wchar_t* suffix) {
    return destination.parent_path() /
        (destination.filename().wstring() + suffix +
         QUuid::createUuid().toString(QUuid::WithoutBraces).toStdWString());
}
bool isReparsePoint(const std::filesystem::path& path) {
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    std::error_code error;
    return std::filesystem::is_symlink(std::filesystem::symlink_status(path, error)) || error;
#endif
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
#ifdef _WIN32
    // MoveFileW is atomic on the same volume and fails rather than replacing an existing target.
    if (MoveFileW(source.c_str(), destination.c_str())) {
        error.clear();
        return true;
    }
    error = std::error_code(static_cast<int>(GetLastError()), std::system_category());
    return false;
#else
    // A hard-link creation is atomic and fails when the destination already exists.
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
#endif
}
} // namespace

FileOperationResult SafeFileOps::copyVerified(
    const std::filesystem::path& source,
    const std::filesystem::path& destination
) {
    std::error_code error;
    const auto sourceStatus = std::filesystem::symlink_status(source, error);
    if (error || std::filesystem::is_symlink(sourceStatus) ||
        isReparsePoint(source) || containsReparsePoint(source.parent_path()) ||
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
        return {false, "Destination parent directory does not exist or contains a reparse point."};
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
    if (error) {
        cleanupTemporary();
        return {false, "Cannot re-read source size after copying."};
    }
    const auto sourceMtimeAfterCopy = std::filesystem::last_write_time(source, error);
    if (error || sourceSizeAfterCopy != sourceSizeBefore ||
        sourceMtimeAfterCopy != sourceMtimeBefore) {
        cleanupTemporary();
        return {false, "Source changed during copy; destination was not committed."};
    }

    const auto temporarySize = std::filesystem::file_size(temporary, error);
    if (error || sourceSizeBefore != temporarySize) {
        cleanupTemporary();
        return {false, "Copied file size verification failed."};
    }

    bool sourceHashOk = false;
    bool temporaryHashOk = false;
    const QByteArray sourceHash = fileHash(toQString(source), &sourceHashOk);
    const QByteArray temporaryHash = fileHash(toQString(temporary), &temporaryHashOk);
    if (!sourceHashOk || !temporaryHashOk || sourceHash != temporaryHash) {
        cleanupTemporary();
        return {false, "SHA-256 verification failed; original file was not modified."};
    }

    const auto sourceSizeBeforeCommit = std::filesystem::file_size(source, error);
    if (error) {
        cleanupTemporary();
        return {false, "Cannot re-read source size before final commit."};
    }
    const auto sourceMtimeBeforeCommit = std::filesystem::last_write_time(source, error);
    if (error) {
        cleanupTemporary();
        return {false, "Cannot re-read source modification time before final commit."};
    }
    const auto sourceStatusBeforeCommit = std::filesystem::symlink_status(source, error);
    if (error || std::filesystem::is_symlink(sourceStatusBeforeCommit) ||
        isReparsePoint(source) || containsReparsePoint(source.parent_path()) ||
        !std::filesystem::is_regular_file(sourceStatusBeforeCommit) ||
        sourceSizeBeforeCommit != sourceSizeBefore ||
        sourceMtimeBeforeCommit != sourceMtimeBefore) {
        cleanupTemporary();
        return {false, "Source identity or metadata changed before final commit."};
    }
    const auto sourceCanonicalBeforeCommit = std::filesystem::weakly_canonical(source, error);
    if (error || sourceCanonicalBeforeCommit != sourceCanonical || !validParent(destination)) {
        cleanupTemporary();
        return {false, "Source path or destination directory changed before final commit."};
    }
    const auto destinationParentBeforeCommit = std::filesystem::weakly_canonical(destination.parent_path(), error);
    if (error || destinationParentBeforeCommit != destinationParentCanonical) {
        cleanupTemporary();
        return {false, "Destination parent directory identity changed before final commit."};
    }

    // Re-hash the source immediately before committing. Size/mtime checks alone
    // cannot detect a same-size replacement whose timestamp was preserved.
    bool sourceHashBeforeCommitOk = false;
    const QByteArray sourceHashBeforeCommit = fileHash(toQString(source), &sourceHashBeforeCommitOk);
    if (!sourceHashBeforeCommitOk || sourceHashBeforeCommit != sourceHash) {
        cleanupTemporary();
        return {false, "Source content changed after verification; destination was not committed."};
    }

    const auto temporaryStatus = std::filesystem::symlink_status(temporary, error);
    if (error || std::filesystem::is_symlink(temporaryStatus) ||
        isReparsePoint(temporary) || !std::filesystem::is_regular_file(temporaryStatus)) {
        cleanupTemporary();
        return {false, "Temporary copy is no longer a regular file; destination was not committed."};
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

FileOperationResult SafeFileOps::removeVerified(
    const std::filesystem::path& source,
    const QByteArray& expectedSha256,
    std::uintmax_t expectedSize,
    std::filesystem::file_time_type expectedLastWriteTime
) {
    if (expectedSha256.size() != 32) return {false, "A valid SHA-256 fingerprint is required before removing a source file."};
    if (!validParent(source)) return {false, "Source parent directory is unavailable or contains a reparse point."};

    std::error_code error;
    const auto sourceStatus = std::filesystem::symlink_status(source, error);
    if (error || std::filesystem::is_symlink(sourceStatus) ||
        isReparsePoint(source) || !std::filesystem::is_regular_file(sourceStatus))
        return {false, "Source must still be a regular, non-symbolic-link file."};

    const auto canonicalBefore = std::filesystem::weakly_canonical(source, error);
    if (error) return {false, "Cannot canonicalize source before verified removal."};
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

    const auto finalStatus = std::filesystem::symlink_status(source, error);
    if (error || std::filesystem::is_symlink(finalStatus) ||
        isReparsePoint(source) || !std::filesystem::is_regular_file(finalStatus) || !validParent(source))
        return {false, "Source path changed before verified removal; original was not removed."};
    const auto canonicalAfter = std::filesystem::weakly_canonical(source, error);
    if (error || canonicalAfter != canonicalBefore)
        return {false, "Source path identity changed before verified removal; original was not removed."};
    const auto sizeAfter = std::filesystem::file_size(source, error);
    if (error || sizeAfter != expectedSize)
        return {false, "Source size changed immediately before removal; original was not removed."};
    const auto timeAfter = std::filesystem::last_write_time(source, error);
    if (error || timeAfter != expectedLastWriteTime)
        return {false, "Source timestamp changed immediately before removal; original was not removed."};
    const bool removed = std::filesystem::remove(source, error);
    if (error) return {false, "Verified source removal failed: " + error.message()};
    if (!removed) return {false, "Source file was already absent; verified destination remains intact."};
    return {true, "Verified source file removed.", expectedSha256, expectedSize, expectedLastWriteTime};
}

FileOperationResult SafeFileOps::writeNewAtomically(
    const std::filesystem::path& destination,
    const QByteArray& contents
) {
    std::error_code error;
    if (!validDestinationLeaf(destination)) {
        return {false, "Destination must include a valid file name."};
    }
    if (destinationOccupied(destination, error) || error) {
        return {false, "Destination already exists or cannot be checked; no overwrite was performed."};
    }
    if (!validParent(destination)) {
        return {false, "Destination parent directory does not exist or contains a reparse point."};
    }
    const auto destinationParentCanonical = std::filesystem::weakly_canonical(destination.parent_path(), error);
    if (error) return {false, "Cannot canonicalize destination parent directory."};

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

    const auto cleanupTemporary = [&temporary]() {
        std::error_code cleanupError;
        std::filesystem::remove(temporary, cleanupError);
    };
    const QByteArray expectedHash = QCryptographicHash::hash(contents, QCryptographicHash::Sha256);
    bool temporaryHashOk = false;
    const QByteArray actualHash = fileHash(toQString(temporary), &temporaryHashOk);
    if (!temporaryHashOk || actualHash != expectedHash) {
        cleanupTemporary();
        return {false, "Temporary file SHA-256 verification failed; destination was not committed."};
    }

    const auto destinationParentBeforeCommit = std::filesystem::weakly_canonical(destination.parent_path(), error);
    if (error || destinationParentBeforeCommit != destinationParentCanonical || !validParent(destination)) {
        cleanupTemporary();
        return {false, "Destination parent directory changed before final commit."};
    }
    const auto temporaryStatus = std::filesystem::symlink_status(temporary, error);
    if (error || std::filesystem::is_symlink(temporaryStatus) ||
        isReparsePoint(temporary) || !std::filesystem::is_regular_file(temporaryStatus)) {
        cleanupTemporary();
        return {false, "Temporary write is no longer a regular file; destination was not committed."};
    }

    if (!renameNoReplace(temporary, destination, error)) {
        const auto commitError = error;
        std::error_code cleanupError;
        std::filesystem::remove(temporary, cleanupError);
        return {false, "Atomic no-overwrite final commit failed: " + commitError.message()};
    }
    return {true, "New file written atomically."};
}
} // namespace iep::core
