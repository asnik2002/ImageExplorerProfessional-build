#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace iep::core {
struct ScanSummary {
    std::uint64_t directoriesVisited{0};
    std::uint64_t candidateImages{0};
    std::uint64_t indexedImages{0};
    std::uint64_t errors{0};
    bool cancelled{false};
    std::string fatalError;
};

class FileScanner final {
public:
    using CandidateHandler = std::function<bool(const std::filesystem::path&)>;
    [[nodiscard]] ScanSummary scan(
        const std::filesystem::path& root,
        const CandidateHandler& handler,
        const std::atomic_bool* cancel = nullptr
    ) const;
    [[nodiscard]] static bool isSupportedImage(const std::filesystem::path& path);
private:
    [[nodiscard]] static bool isSymlink(const std::filesystem::directory_entry& entry);
};
} // namespace iep::core
