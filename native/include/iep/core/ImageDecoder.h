#pragma once
#include <filesystem>
#include <QImage>
#include <QSize>
#include <QString>

namespace iep::core {
struct ImageInfo {
    bool ok{false};
    int width{0};
    int height{0};
    QString format;
    QString error;
};
struct PreviewResult {
    QImage image;
    QString error;
    [[nodiscard]] bool ok() const noexcept { return !image.isNull(); }
};
class ImageDecoder final {
public:
    static constexpr qint64 MaxPixels = 250'000'000;
    static constexpr int MaxDimension = 100'000;
    [[nodiscard]] static ImageInfo probe(const std::filesystem::path& path);
    [[nodiscard]] static PreviewResult decodePreview(
        const std::filesystem::path& path,
        const QSize& maximumSize = QSize(2048, 2048)
    );
    [[nodiscard]] static QString toQString(const std::filesystem::path& path);
};
} // namespace iep::core
