#pragma once

#include <filesystem>
#include <QImage>
#include <string>

namespace iep::core {

class ImageMetadataReader final {
public:
    // Intended for the separate WIC worker; not a sandbox.
    [[nodiscard]] static QImage decodeWicPreview(const std::filesystem::path& path);
    [[nodiscard]] static std::string readJson(const std::filesystem::path& path);
};

} // namespace iep::core
