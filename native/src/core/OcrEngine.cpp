#include "iep/core/OcrEngine.h"

#include <tesseract/baseapi.h>
#include <tesseract/ocrclass.h>
#include <tesseract/pageiterator.h>
#include <tesseract/resultiterator.h>

#include <QImageReader>
#include <QImageIOHandler>
#include <QString>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace iep::core {
namespace {
QString pathToQString(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.native());
#else
    const auto value = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(value.data()),
                             static_cast<qsizetype>(value.size()));
#endif
}
QSize boundedSize(const QSize& original, std::uint64_t maxPixels) {
    if (!original.isValid() || maxPixels == 0) return {};
    const auto pixels = static_cast<std::uint64_t>(original.width()) *
                        static_cast<std::uint64_t>(original.height());
    if (pixels <= maxPixels) return original;
    const double scale = std::sqrt(static_cast<double>(maxPixels) /
                                   static_cast<double>(pixels));
    return QSize(std::max(1, static_cast<int>(std::floor(original.width() * scale))),
                 std::max(1, static_cast<int>(std::floor(original.height() * scale))));
}
} // namespace

OcrEngine::OcrEngine() = default;
OcrEngine::~OcrEngine() { shutdown(); }

bool OcrEngine::initialize(const std::filesystem::path& tessdataDirectory,
                           const std::string& languages) {
    std::scoped_lock lock(mutex_);
    lastError_.clear();

    if (languages.empty()) {
        lastError_ = "At least one OCR language must be specified.";
        return false;
    }
    std::error_code error;
    if (!std::filesystem::is_directory(tessdataDirectory, error) || error) {
        lastError_ = "Tessdata directory does not exist or cannot be accessed.";
        return false;
    }

    auto candidate = std::make_unique<tesseract::TessBaseAPI>();
    const QString dataPath = pathToQString(tessdataDirectory);
#ifdef _WIN32
    const QByteArray dataPathUtf8 = dataPath.toUtf8();
    const int initResult = candidate->Init(dataPathUtf8.constData(), languages.c_str(),
                                           tesseract::OEM_LSTM_ONLY);
#else
    const QByteArray dataPathUtf8 = dataPath.toUtf8();
    const int initResult = candidate->Init(dataPathUtf8.constData(), languages.c_str(),
                                           tesseract::OEM_LSTM_ONLY);
#endif
    if (initResult != 0) {
        candidate->End();
        lastError_ = "Tesseract initialization failed for language set: " + languages;
        return false;
    }

    if (!candidate->SetVariable("preserve_interword_spaces", "1")) {
        candidate->End();
        lastError_ = "Tesseract rejected preserve_interword_spaces configuration.";
        return false;
    }
    candidate->SetPageSegMode(tesseract::PSM_AUTO);
    if (api_) api_->End();
    api_ = std::move(candidate);
    languages_ = languages;
    return true;
}

bool OcrEngine::isReady() const {
    std::scoped_lock lock(mutex_);
    return api_ != nullptr;
}

std::string OcrEngine::languages() const {
    std::scoped_lock lock(mutex_);
    return languages_;
}

std::string OcrEngine::lastError() const {
    std::scoped_lock lock(mutex_);
    return lastError_;
}

void OcrEngine::shutdown() noexcept {
    std::scoped_lock lock(mutex_);
    if (api_) {
        api_->End();
        api_.reset();
    }
    languages_.clear();
}

OcrResult OcrEngine::recognize(const QImage& sourceImage, const OcrOptions& options) {
    std::scoped_lock lock(mutex_);
    OcrResult result;
    if (options.cancel && options.cancel->load(std::memory_order_relaxed)) {
        result.error = "OCR cancelled.";
        return result;
    }
    if (!api_) {
        result.error = "OCR engine is not initialized.";
        return result;
    }
    if (sourceImage.isNull()) {
        result.error = "The supplied image is empty.";
        return result;
    }
    if (options.dpi < 70 || options.dpi > 1200 || options.maxPixels == 0 ||
        options.pageSegMode < 0 || options.pageSegMode > 13) {
        result.error = "OCR DPI or maximum pixel limit is outside the supported range.";
        return result;
    }

    QImage image = sourceImage;
    const QSize bounded = boundedSize(image.size(), options.maxPixels);
    if (!bounded.isValid()) {
        result.error = "Image dimensions are invalid.";
        return result;
    }
    if (bounded != image.size()) {
        image = image.scaled(bounded, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    image = image.convertToFormat(QImage::Format_RGB888);
    if (image.isNull()) {
        result.error = "Cannot convert the image to RGB for OCR.";
        return result;
    }

    api_->SetPageSegMode(static_cast<tesseract::PageSegMode>(options.pageSegMode));
    api_->SetImage(image.constBits(), image.width(), image.height(), 3, image.bytesPerLine());
    api_->SetSourceResolution(options.dpi);

    tesseract::ETEXT_DESC monitor;
    monitor.cancel_this = options.cancel;
    monitor.cancel = [](void* context, int) {
        return static_cast<std::atomic_bool*>(context)->load(std::memory_order_relaxed);
    };
    const int recognizeResult = api_->Recognize(options.cancel ? &monitor : nullptr);
    if (recognizeResult != 0) {
        api_->Clear();
        result.error = options.cancel && options.cancel->load(std::memory_order_relaxed)
            ? "OCR cancelled." : "Tesseract recognition failed.";
        return result;
    }
    if (options.cancel && options.cancel->load(std::memory_order_relaxed)) {
        api_->Clear();
        result.error = "OCR cancelled.";
        return result;
    }

    std::unique_ptr<char[]> text(api_->GetUTF8Text());
    result.text = text ? std::string(text.get()) : std::string{};
    result.meanConfidence = api_->MeanTextConf();
    result.ok = true;

    bool cancelledDuringRegionCollection = false;
    if (options.collectWordRegions) {
        if (tesseract::ResultIterator* iterator = api_->GetIterator()) {
            int ordinal = 0;
            do {
                if (options.cancel && options.cancel->load(std::memory_order_relaxed)) {
                    cancelledDuringRegionCollection = true;
                    break;
                }
                std::unique_ptr<char[]> word(iterator->GetUTF8Text(tesseract::RIL_WORD));
                if (!word || word[0] == '\0') continue;

                int left = 0;
                int top = 0;
                int right = 0;
                int bottom = 0;
                if (!iterator->BoundingBox(tesseract::RIL_WORD, &left, &top, &right, &bottom)) {
                    continue;
                }

                OcrRegion region;
                region.text = word.get();
                region.confidence = iterator->Confidence(tesseract::RIL_WORD);
                region.left = left;
                region.top = top;
                region.width = std::max(0, right - left);
                region.height = std::max(0, bottom - top);
                region.ordinal = ordinal++;
                result.regions.push_back(std::move(region));
            } while (iterator->Next(tesseract::RIL_WORD));
        }
    }

    api_->Clear();
    if (cancelledDuringRegionCollection ||
        (options.cancel && options.cancel->load(std::memory_order_relaxed))) {
        result = {};
        result.error = "OCR cancelled.";
    }
    return result;
}

OcrResult OcrEngine::recognizeFile(const std::filesystem::path& imagePath,
                                   const OcrOptions& options, int page) {
    if (options.cancel && options.cancel->load(std::memory_order_relaxed)) {
        OcrResult cancelled;
        cancelled.error = "OCR cancelled.";
        return cancelled;
    }
    const QString path = pathToQString(imagePath);
    QImageReader reader(path);
    reader.setAutoTransform(true);

    if (options.dpi < 70 || options.dpi > 1200 || options.maxPixels == 0 ||
        options.pageSegMode < 0 || options.pageSegMode > 13) {
        OcrResult result;
        result.error = "OCR DPI or maximum pixel limit is outside the supported range.";
        return result;
    }

    reader.setDecideFormatFromContent(true);
    if (page < 0 || (page > 0 && !reader.jumpToImage(page))) {
        OcrResult result;
        result.error = "Requested OCR page is unavailable.";
        return result;
    }
    const QSize original = reader.size();
    if (!original.isValid()) {
        OcrResult result;
        result.error = "The image decoder could not determine dimensions safely.";
        return result;
    }

    const QSize bounded = boundedSize(original, options.maxPixels);
    if (!bounded.isValid()) {
        OcrResult result;
        result.error = "Image dimensions exceed the OCR memory limit.";
        return result;
    }
    if (bounded != original) {
        if (!reader.supportsOption(QImageIOHandler::ScaledSize)) {
            OcrResult result;
            result.error = "The image decoder cannot downscale before loading; OCR stopped to protect memory.";
            return result;
        }
        reader.setScaledSize(bounded);
    }

    const QImage image = reader.read();
    if (options.cancel && options.cancel->load(std::memory_order_relaxed)) {
        OcrResult cancelled;
        cancelled.error = "OCR cancelled.";
        return cancelled;
    }
    if (image.isNull()) {
        OcrResult result;
        result.error = "Image decoding for OCR failed: " + reader.errorString().toStdString();
        return result;
    }
    const auto decodedPixels = static_cast<std::uint64_t>(image.width()) *
                               static_cast<std::uint64_t>(image.height());
    if (decodedPixels > options.maxPixels) {
        OcrResult result;
        result.error = "The decoder returned an image larger than the OCR pixel limit.";
        return result;
    }
    return recognize(image, options);
}

} // namespace iep::core
