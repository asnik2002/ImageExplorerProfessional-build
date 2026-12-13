#include "iep/core/ImageDecoder.h"
#include <QBuffer>
#include <QImageReader>
#include <QImageWriter>
#include <QImageIOHandler>
#include <QFile>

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

// TGA has no mandatory magic signature. A valid TGA can begin with the same
// bytes as a Windows CUR file, so Qt's content sniffer may select the wrong
// plugin. Validate the structural header and use the TGA plugin only for a
// plausible .tga file; all other formats retain content-based detection.
bool hasPlausibleTgaHeader(const QString& fileName) {
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly)) return false;

    const QByteArray header = file.read(18);
    if (header.size() != 18) return false;

    // Qt's bundled TGA handler accepts TrueVision TGA 2.0 files and requires
    // the 26-byte footer signature. Do not force this plugin for a legacy or
    // truncated file that only happens to have a TGA-like header.
    const qint64 fileSize = file.size();
    if (fileSize < 18 + 26 || !file.seek(fileSize - 18)) return false;
    const QByteArray footerSignature = file.read(18);
    if (footerSignature.size() != 18 ||
        footerSignature.left(17) != QByteArrayLiteral("TRUEVISION-XFILE.") ||
        footerSignature.at(17) != char(0)) return false;

    const auto byte = [&header](qsizetype index) -> std::uint32_t {
        return static_cast<unsigned char>(header.at(index));
    };
    const auto word = [&byte](qsizetype lowIndex) -> std::uint32_t {
        return byte(lowIndex) | (byte(lowIndex + 1) << 8);
    };

    const std::uint32_t colorMapType = byte(1);
    const std::uint32_t imageType = byte(2);
    const bool colorMapped = imageType == 1u || imageType == 9u;
    const bool trueColor = imageType == 2u || imageType == 10u;
    const bool grayscale = imageType == 3u || imageType == 11u;
    if (!(colorMapped || trueColor || grayscale)) return false;
    if (colorMapType != (colorMapped ? 1u : 0u)) return false;

    const std::uint32_t width = word(12);
    const std::uint32_t height = word(14);
    const std::uint32_t pixelDepth = byte(16);
    if (width == 0u || height == 0u) return false;
    if ((byte(17) & 0xC0u) != 0u) return false; // Reserved descriptor bits.

    const bool validPixelDepth =
        colorMapped ? (pixelDepth == 8u || pixelDepth == 16u) :
        trueColor ? (pixelDepth == 15u || pixelDepth == 16u ||
                     pixelDepth == 24u || pixelDepth == 32u) :
                    (pixelDepth == 8u || pixelDepth == 16u);
    if (!validPixelDepth) return false;

    qint64 dataOffset = 18 + static_cast<qint64>(byte(0)); // Optional image ID.
    if (colorMapType == 1u) {
        const std::uint32_t firstColor = word(3);
        const std::uint32_t colorCount = word(5);
        const std::uint32_t colorDepth = byte(7);
        const bool validColorDepth = colorDepth == 15u || colorDepth == 16u ||
                                     colorDepth == 24u || colorDepth == 32u;
        if (colorCount == 0u || !validColorDepth ||
            firstColor + colorCount > 65536u) return false;
        dataOffset += static_cast<qint64>(colorCount) *
                      static_cast<qint64>((colorDepth + 7u) / 8u);
    }

    const qint64 pixelBytes = static_cast<qint64>((pixelDepth + 7u) / 8u);
    const qint64 minimumPixelData =
        imageType >= 9u ? 1 + pixelBytes :
        static_cast<qint64>(width) * static_cast<qint64>(height) * pixelBytes;
    const qint64 footerStart = fileSize - 26;
    return dataOffset + minimumPixelData <= footerStart;
}

void configureImageReader(QImageReader& reader, const QString& fileName) {
    if (fileName.endsWith(QStringLiteral(".tga"), Qt::CaseInsensitive) &&
        hasPlausibleTgaHeader(fileName)) {
        reader.setFormat(QByteArrayLiteral("tga"));
        return;
    }
    reader.setDecideFormatFromContent(true);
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
    const QString fileName = toQString(path);
    QImageReader reader(fileName);
    configureImageReader(reader, fileName);
    if (!reader.canRead() || reader.format().toLower() != "tiff") return 0;
    return reader.imageCount();
}

ImageInfo ImageDecoder::probe(const std::filesystem::path& path, int page) {
    enforceDecoderAllocationLimit();
    ImageInfo info;
    const QString fileName = toQString(path);
    QImageReader reader(fileName);
    configureImageReader(reader, fileName);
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

    const QString fileName = toQString(path);
    QImageReader reader(fileName);
    configureImageReader(reader, fileName);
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
    if (decodedPixels > static_cast<std::uint64_t>(MaxPixels) ||
        result.image.sizeInBytes() > MaxUnscaledDecodeBytes) {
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
