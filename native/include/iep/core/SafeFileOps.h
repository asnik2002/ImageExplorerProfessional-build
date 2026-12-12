#pragma once
#include <filesystem>
#include <string>
#include <cstdint>
#include <QByteArray>

namespace iep::core {
struct FileOperationResult {
    bool ok{false};
    std::string message;
    QByteArray sha256;
    std::uintmax_t sizeBytes{0};
    std::filesystem::file_time_type lastWriteTime{};
};
class SafeFileOps final {
public:
    // Copy to a same-directory temporary file, verify size and SHA-256, then rename.
    // Existing destinations are never overwritten.
    [[nodiscard]] static FileOperationResult copyVerified(
        const std::filesystem::path& source,
        const std::filesystem::path& destination
    );
    // Remove a source only when its size, timestamp and SHA-256 still match
    // the fingerprint captured by copyVerified().
    [[nodiscard]] static FileOperationResult removeVerified(
        const std::filesystem::path& source,
        const QByteArray& expectedSha256,
        std::uintmax_t expectedSize,
        std::filesystem::file_time_type expectedLastWriteTime
    );
    // Atomic creation of a new file. Existing files are rejected.
    [[nodiscard]] static FileOperationResult writeNewAtomically(
        const std::filesystem::path& destination,
        const QByteArray& contents
    );
};
} // namespace iep::core
