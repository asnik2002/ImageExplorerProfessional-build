#pragma once
#include <filesystem>
#include <atomic>
#include <string>
#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>

namespace iep::core {
struct CodecCapability {
    QString format;
    bool readable{false};
    bool writable{false};
    QString sampleResult;
};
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
    // Maximum estimated RGBA memory for a decoder that cannot downscale before read().
    static constexpr qint64 MaxUnscaledDecodeBytes = 128ll * 1024ll * 1024ll;
    static constexpr int MaxDimension = 100'000;
    [[nodiscard]] static ImageInfo probe(const std::filesystem::path& path, int page = 0);
    static int tiffPageCount(const std::filesystem::path& path);
    [[nodiscard]] static PreviewResult decodePreview(
        const std::filesystem::path& path,
        const QSize& maximumSize = QSize(2048, 2048), int page = 0
    );
    // Windows production preview: launch a bounded worker in a parent-owned Job Object.
    [[nodiscard]] static PreviewResult decodeIsolatedPreview(
        const std::filesystem::path& path, const QSize& maximumSize, int page,
        const std::atomic_bool* cancel = nullptr, bool useWic = false);
    [[nodiscard]] static QString toQString(const std::filesystem::path& path);
    [[nodiscard]] static QStringList supportedFormats();
    [[nodiscard]] static QList<CodecCapability> codecCapabilities(bool testSample);
    // Key changes when the canonical path, file size or last-write timestamp changes.
    [[nodiscard]] static std::string cacheKey(const std::filesystem::path& path);
};
} // namespace iep::core
