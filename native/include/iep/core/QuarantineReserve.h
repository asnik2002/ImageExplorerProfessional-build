#pragma once
#include <filesystem>
#include <string>
namespace iep::core {
struct QuarantineReserveResult {
    bool ok{false};
    std::filesystem::path entry;
    std::string error;
};
class QuarantineReserve final {
public:
    // Backup-only; never moves or deletes the original or modifies catalogue records.
    [[nodiscard]] static QuarantineReserveResult stage(const std::filesystem::path& source,
                                                      const std::filesystem::path& root);
    // Restores to a user-chosen new path; never overwrites or consumes the backup.
    [[nodiscard]] static QuarantineReserveResult recover(const std::filesystem::path& entry,
                                                        const std::filesystem::path& original);
    [[nodiscard]] static QuarantineReserveResult restore(const std::filesystem::path& entry,
                                                        const std::filesystem::path& destination);
};
}
