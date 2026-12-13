
#include <array>
#include <cstdint>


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
using SafeFileOpsFaultInjector = bool (*)(SafeFileOpsFaultPoint, void*);
#endif

    // Copies through locked Windows handles into a same-directory temporary file.
    // The source identity and SHA-256 are checked before an atomic no-overwrite rename.

    // Deletes only the file handle whose size, timestamp and SHA-256 match the supplied fingerprint.

    // For a move: locks both paths, verifies the destination and original source identity/content,
    // then marks the original source for deletion by handle.
    [[nodiscard]] static FileOperationResult removeSourceAfterVerifiedCopy(
        const std::filesystem::path& source,
        const std::filesystem::path& destination,
        const FileOperationResult& verifiedCopy,
        std::filesystem::file_time_type expectedDestinationWriteTime
    );

    // Atomically creates a new file; existing destinations are never overwritten.

#ifdef IEP_ENABLE_TEST_HOOKS
    // Test-only, thread-local deterministic failure injection. Not exposed in production builds.
    static void setFaultInjectorForTests(SafeFileOpsFaultInjector injector,
                                         void* context) noexcept;
#endif

