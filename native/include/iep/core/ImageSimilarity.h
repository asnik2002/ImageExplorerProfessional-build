#pragma once

#include <atomic>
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

class ImageSimilarity final {
public:
    [[nodiscard]] static ImageHashResult compute(const std::filesystem::path& path, bool includePerceptual = true,
                                                 const std::atomic_bool* cancel = nullptr);
    [[nodiscard]] static int similarityPercent(const std::string& pHashA,
                                                const std::string& dHashA,
                                                const std::string& pHashB,
                                                const std::string& dHashB);
};

} // namespace iep::core
