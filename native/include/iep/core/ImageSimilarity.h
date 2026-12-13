#pragma once

#include "iep/core/AssetRecord.h"
#include <atomic>
#include <vector>
#include <cstddef>
#include <filesystem>
#include <string>

namespace iep::core {

struct ImageHashResult {
    bool sha256Ok{false};
    bool perceptualOk{false};
    std::string sha256;
    std::string phash;
    std::string dhash;
    std::string error;
};

struct CachedVisualGroups {
    std::vector<std::vector<std::size_t>> members;
    int skipped{0};
};
class ImageSimilarity final {
public:
    // Connected components of the cached threshold graph, bounded to 1000 assets.
    [[nodiscard]] static CachedVisualGroups cachedVisualGroups(const std::vector<AssetRecord>& assets, int threshold);
    [[nodiscard]] static ImageHashResult compute(const std::filesystem::path& path, bool includePerceptual = true,
                                                 const std::atomic_bool* cancel = nullptr);
    [[nodiscard]] static int similarityPercent(const std::string& pHashA,
                                                const std::string& dHashA,
                                                const std::string& pHashB,
                                                const std::string& dHashB);
};

} // namespace iep::core
