#include "iep/core/ImageDecoder.h"
#include <QBuffer>
#include <QImageReader>
#include <QImageWriter>
#include <QImageIOHandler>

#include <algorithm>
#include <cstdint>
#include <system_error>
#include <mutex>

namespace iep::core {
namespace {
void enforceDecoderAllocationLimit() {
    static std::once_flag configured;
    std::call_once(configured, []() {
        QImageReader::setAllocationLimit(static_cast<int>(
            ImageDecoder::MaxUnscaledDecodeBytes / (1024ll * 1024ll)));
    });
}
} // namespace

QString ImageDecoder::toQString(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.native());
#else
    const auto utf8 = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(utf8.data()),
                             static_cast<qsizetype>(utf8.size()));
#endif
}

QStringList ImageDecoder::supportedFormats() {
    QStringList formats;
    for (const QByteArray& format : QImageReader::supportedImageFormats()) {
        formats.push_back(QString::fromLatin1(format).toLower());
    }
    formats.removeDuplicates();
    std::sort(formats.begin(), formats.end(),
              [](const QString& left, const QString& right) {
                  return left.compare(right, Qt::CaseInsensitive) < 0;
              });
    return formats;
}

QList<CodecCapability> ImageDecoder::codecCapabilities(bool testSample) {
    const QStringList readers = supportedFormats();
    QStringList writers;
    for (const auto& format : QImageWriter::supportedImageFormats())
        writers.append(QString::fromLatin1(format).toLower());
    QStringList formats = readers + writers;
    formats.removeDuplicates();
    formats.sort();

    QImage sample(16, 16, QImage::Format_RGB32);
    sample.fill(Qt::darkBlue);
    QList<CodecCapability> capabilities;
    for (const auto& format : formats) {
        CodecCapability row{format, readers.contains(format), writers.contains(format), {}};
        if (testSample && row.writable && row.readable) {
            QByteArray encoded;
            QBuffer output(&encoded);
            output.open(QIODevice::WriteOnly);
            QImageWriter writer(&output, format.toLatin1());
            if (!writer.write(sample)) {
                row.sampleResult = writer.errorString();
            } else {
                output.close();
                QBuffer input(&encoded);
                input.open(QIODevice::ReadOnly);
                QImageReader reader(&input, format.toLatin1());
                const QImage decoded = reader.read();
                row.sampleResult = decoded.isNull() ? reader.errorString()
                    : decoded.size() == sample.size() ? QStringLiteral("PASS")
                    : QStringLiteral("Size mismatch");
            }
        }
        capabilities.append(row);
    }
    return capabilities;
}

std::string ImageDecoder::cacheKey(const std::filesystem::path& path) {
    std::error_code error;
    auto normalized = std::filesystem::weakly_canonical(path, error);
    if (error) {
        error.clear();
        normalized = path.lexically_normal();
    }

    const auto size = std::filesystem::file_size(normalized, error);
    if (error) return {};
    const auto modified = std::filesystem::last_write_time(normalized, error);
    if (error) return {};

    const QByteArray encodedPath = toQString(normalized).toUtf8();
    std::string key = std::to_string(encodedPath.size());
    key.push_back(':');
    key.append(encodedPath.constData(), static_cast<std::size_t>(encodedPath.size()));
    key.push_back(':');
    key += std::to_string(size);
    key.push_back(':');
    key += std::to_string(modified.time_since_epoch().count());
    return key;
}

int ImageDecoder::tiffPageCount(const std::filesystem::path& path) {
    enforceDecoderAllocationLimit();
    QImageReader reader(toQString(path));
    reader.setDecideFormatFromContent(true);
    if (!reader.canRead() || reader.format().toLower() != "tiff") return 0;
    return reader.imageCount();
}

ImageInfo ImageDecoder::probe(const std::filesystem::path& path, int page) {
    enforceDecoderAllocationLimit();
    ImageInfo info;
    QImageReader reader(toQString(path));
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        info.error = reader.errorString();
        return info;
    }
    if (page < 0 || (page > 0 && !reader.jumpToImage(page))) {
        info.error = QStringLiteral("Страница недоступна.");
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

PreviewResult ImageDecoder::decodePreview(const std::filesystem::path& path, const QSize& maximumSize, int page) {
    PreviewResult result;

    // QImageReader's global allocation guard is a second line of defence.
    // Configure it exactly once because previews may be decoded concurrently.
    enforceDecoderAllocationLimit();

    if (!maximumSize.isValid() || maximumSize.width() <= 0 || maximumSize.height() <= 0) {
        result.error = QStringLiteral("Preview dimensions must be positive.");
        return result;
    }

    QImageReader reader(toQString(path));
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    if (!reader.canRead()) {
        result.error = reader.errorString();
        return result;
    }
    if (page < 0 || (page > 0 && !reader.jumpToImage(page))) {
        result.error = QStringLiteral("Страница недоступна.");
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
    const auto originalPixels = static_cast<std::uint64_t>(original.width()) *
                                static_cast<std::uint64_t>(original.height());
    QSize target = original;
    // Qt applies EXIF orientation after codec scaling. Express the display
    // bounds in encoded coordinates before asking the reader to downsample.
    const bool swapsAxes = reader.transformation().testFlag(QImageIOHandler::TransformationRotate90);
    const QSize encodedBounds = swapsAxes ? maximumSize.transposed() : maximumSize;
    if (target.width() > encodedBounds.width() || target.height() > encodedBounds.height()) {
        target.scale(encodedBounds, Qt::KeepAspectRatio);
        target = target.expandedTo(QSize(1, 1));
    }
    const bool needsScaling = target.isValid() && target != original;
    const bool canScaleBeforeDecode = reader.supportsOption(QImageIOHandler::ScaledSize);

    if (needsScaling && canScaleBeforeDecode) {
        reader.setScaledSize(target);
    } else if (originalPixels >
               static_cast<std::uint64_t>(MaxUnscaledDecodeBytes / 4)) {
        result.error = QStringLiteral(
            "The decoder cannot safely downscale this image before loading; "
            "estimated unscaled memory exceeds the preview budget.");
        return result;
    }

    result.image = reader.read();
    if (result.image.isNull()) {
        result.error = reader.errorString();
        return result;
    }

    const auto decodedPixels = static_cast<std::uint64_t>(result.image.width()) *
                               static_cast<std::uint64_t>(result.image.height());
    if (decodedPixels > static_cast<std::uint64_t>(MaxPixels)) {
        result.image = QImage();
        result.error = QStringLiteral("Decoder returned an image above the configured pixel limit.");
        return result;
    }

    if (result.image.width() > maximumSize.width() ||
        result.image.height() > maximumSize.height()) {
        if (!canScaleBeforeDecode && needsScaling) {
            // Small non-scalable formats may be decoded in full within the strict
            // 128 MiB estimate, then reduced in memory for the preview.
            result.image = result.image.scaled(
                maximumSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        } else {
            result.image = QImage();
            result.error = QStringLiteral(
                "Decoder returned an image larger than the requested preview bounds.");
            return result;
        }
    }
    return result;
}
} // namespace iep::core
