#pragma once
#include <filesystem>
#include <string>
#include <QByteArray>

namespace iep::core {
struct FileOperationResult {
    bool ok{false};
    std::string message;
};
class SafeFileOps final {
public:
    // Copy to a same-directory temporary file, verify size and SHA-256, then rename.
    // Existing destinations are never overwritten.
    [[nodiscard]] static FileOperationResult copyVerified(
        const std::filesystem::path& source,
        const std::filesystem::path& destination
    );
    // Atomic creation of a new file. Existing files are rejected.
    [[nodiscard]] static FileOperationResult writeNewAtomically(
        const std::filesystem::path& destination,
        const QByteArray& contents
    );
};
} // namespace iep::core
