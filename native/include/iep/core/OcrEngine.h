#pragma once

#include <QImage>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace tesseract {
class TessBaseAPI;
}

namespace iep::core {

struct OcrOptions {
    int dpi{300};
    int pageSegMode{3}; // Tesseract PSM_AUTO for mixed-layout images
    std::uint64_t maxPixels{12'000'000};
    bool collectWordRegions{true};
    std::atomic_bool* cancel{nullptr};
};

struct OcrRegion {
    std::string text;
    float confidence{0.0F};
    int left{0};
    int top{0};
    int width{0};
    int height{0};
    int ordinal{0};
};

struct OcrResult {
    bool ok{false};
    std::string text;
    int meanConfidence{0};
    std::vector<OcrRegion> regions;
    std::string error;
};

class OcrEngine final {
public:
    OcrEngine();
    ~OcrEngine();
    OcrEngine(const OcrEngine&) = delete;
    OcrEngine& operator=(const OcrEngine&) = delete;

    [[nodiscard]] bool initialize(const std::filesystem::path& tessdataDirectory,
                                  const std::string& languages = "rus+eng");
    [[nodiscard]] bool isReady() const;
    [[nodiscard]] std::string languages() const;
    [[nodiscard]] std::string lastError() const;
    void shutdown() noexcept;

    [[nodiscard]] OcrResult recognize(const QImage& image,
                                      const OcrOptions& options = {});
    [[nodiscard]] OcrResult recognizeFile(const std::filesystem::path& imagePath,
                                          const OcrOptions& options = {}, int page = 0);

private:
    mutable std::mutex mutex_;
    std::unique_ptr<tesseract::TessBaseAPI> api_;
    std::string languages_;
    std::string lastError_;
};

} // namespace iep::core
