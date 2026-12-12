#pragma once

#include <filesystem>
#include <string>

namespace iep::core {

class ImageMetadataReader final {
public:
    [[nodiscard]] static std::string readJson(const std::filesystem::path& path);
};

} // namespace iep::core
