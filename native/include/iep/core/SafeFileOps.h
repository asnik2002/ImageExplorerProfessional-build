#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

#include <QByteArray>

namespace iep::core {

struct FileOperationResult {
    bool ok{false};
    std::string message;
    QByteArray sha256;
    std::uintmax_t sizeBytes{0};
    std::filesystem::file_time_type lastWriteTime{};
    std::uint64_t volumeSerial{0};
    std::array<std::uint8_t, 16> fileId{};
    bool hasStableFileIdentity{false};
};

#ifdef IEP_ENABLE_TEST_HOOKS
enum class SafeFileOpsFaultPoint {
    CopyAfterSourceLocked,
    CopyAfterTemporaryCreated,
    CopyDuringWrite,
    CopyBeforeCommit,
    RemoveBeforeDelete,
    MoveBeforeSourceDelete,
    WriteBeforeCommit
};
using SafeFileOpsFaultInjector = bool (*)(SafeFileOpsFaultPoint, void*);
#endif

class SafeFileOps final {
public:
    // Copies through locked Windows handles into a same-directory temporary file.
    // The source identity and SHA-256 are checked before an atomic no-overwrite rename.
    [[nodiscard]] static FileOperationResult copyVerified(
        const std::filesystem::path& source,
        const std::filesystem::path& destination
    );

    // Deletes only the file handle whose size, timestamp and SHA-256 match the supplied fingerprint.
    [[nodiscard]] static FileOperationResult removeVerified(
        const std::filesystem::path& source,
        const QByteArray& expectedSha256,
        std::uintmax_t expectedSize,
        std::filesystem::file_time_type expectedLastWriteTime
    );

    // For a move: locks both paths, verifies the destination and original source identity/content,
    // then marks the original source for deletion by handle.
    [[nodiscard]] static FileOperationResult removeSourceAfterVerifiedCopy(
        const std::filesystem::path& source,
        const std::filesystem::path& destination,
        const FileOperationResult& verifiedCopy,
        std::filesystem::file_time_type expectedDestinationWriteTime
    );

    // Atomically creates a new file; existing destinations are never overwritten.
    [[nodiscard]] static FileOperationResult writeNewAtomically(
        const std::filesystem::path& destination,
        const QByteArray& contents
    );

#ifdef IEP_ENABLE_TEST_HOOKS
    // Test-only, thread-local deterministic failure injection. Not exposed in production builds.
    static void setFaultInjectorForTests(SafeFileOpsFaultInjector injector,
                                         void* context) noexcept;
#endif
};

} // namespace iep::core
