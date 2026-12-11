#include "iep/core/ImageDecoder.h"
#include <QImageReader>

namespace iep::core {
QString ImageDecoder::toQString(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.native());
#else
    const auto utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()),
                             static_cast<qsizetype>(utf8.size()));
#endif
}

ImageInfo ImageDecoder::probe(const std::filesystem::path& path) {
    ImageInfo info;
    QImageReader reader(toQString(path));
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        info.error = reader.errorString();
        return info;
    }
    const QSize size = reader.size();
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0) {
        info.error = QStringLiteral("The decoder could not determine image dimensions.");
        return info;
    }
    if (size.width() > MaxDimension || size.height() > MaxDimension ||
        static_cast<qint64>(size.width()) * static_cast<qint64>(size.height()) > MaxPixels) {
        info.error = QStringLiteral("Image dimensions exceed the configured safe decode limit.");
        return info;
    }
    info.ok = true;
    info.width = size.width();
    info.height = size.height();
    info.format = QString::fromLatin1(reader.format()).toLower();
    return info;
}

PreviewResult ImageDecoder::decodePreview(const std::filesystem::path& path, const QSize& maximumSize) {
    PreviewResult result;
    QImageReader reader(toQString(path));
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        result.error = reader.errorString();
        return result;
    }
    const QSize original = reader.size();
    if (!original.isValid() || original.width() <= 0 || original.height() <= 0) {
        result.error = QStringLiteral("Invalid or unavailable image dimensions.");
        return result;
    }
    if (original.width() > MaxDimension || original.height() > MaxDimension ||
        static_cast<qint64>(original.width()) * static_cast<qint64>(original.height()) > MaxPixels) {
        result.error = QStringLiteral("Image dimensions exceed the configured safe decode limit.");
        return result;
    }
    QSize target = original;
    target.scale(maximumSize, Qt::KeepAspectRatio);
    if (target.isValid() && target != original) reader.setScaledSize(target);
    result.image = reader.read();
    if (result.image.isNull()) result.error = reader.errorString();
    return result;
}
} // namespace iep::core
