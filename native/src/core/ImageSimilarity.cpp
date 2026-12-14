#include "iep/core/ImageSimilarity.h"

#include "iep/core/ImageDecoder.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <vector>

#include <QCryptographicHash>
#include <QFile>
#include <QImage>

namespace iep::core {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kDctSize = 32;
constexpr int kLowFrequencySize = 8;

const std::array<std::array<double, kDctSize>, kLowFrequencySize>& cosineTable() {
    static const auto table = [] {
        std::array<std::array<double, kDctSize>, kLowFrequencySize> values{};
        for (int frequency = 0; frequency < kLowFrequencySize; ++frequency) {
            for (int position = 0; position < kDctSize; ++position) {
                values[static_cast<std::size_t>(frequency)][static_cast<std::size_t>(position)] =
                    std::cos(kPi * static_cast<double>((2 * position + 1) * frequency) /
                             static_cast<double>(2 * kDctSize));
            }
        }
        return values;
    }();
    return table;
}

std::string toHex64(std::uint64_t value) {
    std::ostringstream stream;
    stream << std::hex << std::nouppercase << std::setw(16) << std::setfill('0') << value;
    return stream.str();
}

bool parseHex64(const std::string& text, std::uint64_t& value) {
    if (text.size() != 16) return false;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value, 16);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

std::string computeDHash(const QImage& source) {
    const QImage image = source.scaled(9, 8, Qt::IgnoreAspectRatio,
                                       Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_Grayscale8);
    if (image.isNull()) return {};

    std::uint64_t hash = 0;
    int bit = 0;
    for (int y = 0; y < 8; ++y) {
        const uchar* row = image.constScanLine(y);
        for (int x = 0; x < 8; ++x, ++bit) {
            if (row[x] > row[x + 1])
                hash |= (std::uint64_t{1} << static_cast<unsigned int>(bit));
        }
    }
    return toHex64(hash);
}

std::string computePHash(const QImage& source) {
    const QImage image = source.scaled(kDctSize, kDctSize, Qt::IgnoreAspectRatio,
                                       Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_Grayscale8);
    if (image.isNull()) return {};

    const auto& cosine = cosineTable();
    std::array<std::array<double, kLowFrequencySize>, kDctSize> horizontal{};
    for (int y = 0; y < kDctSize; ++y) {
        const uchar* row = image.constScanLine(y);
        for (int u = 0; u < kLowFrequencySize; ++u) {
            double sum = 0.0;
            for (int x = 0; x < kDctSize; ++x) {
                sum += static_cast<double>(row[x]) *
                       cosine[static_cast<std::size_t>(u)][static_cast<std::size_t>(x)];
            }
            horizontal[static_cast<std::size_t>(y)][static_cast<std::size_t>(u)] = sum;
        }
    }

    std::array<double, 64> coefficients{};
    for (int v = 0; v < kLowFrequencySize; ++v) {
        for (int u = 0; u < kLowFrequencySize; ++u) {
            double sum = 0.0;
            for (int y = 0; y < kDctSize; ++y) {
                sum += horizontal[static_cast<std::size_t>(y)][static_cast<std::size_t>(u)] *
                       cosine[static_cast<std::size_t>(v)][static_cast<std::size_t>(y)];
            }
            coefficients[static_cast<std::size_t>(v * kLowFrequencySize + u)] = sum;
        }
    }

    std::vector<double> acCoefficients;
    acCoefficients.reserve(63);
    for (std::size_t index = 1; index < coefficients.size(); ++index)
        acCoefficients.push_back(coefficients[index]);
    const auto medianPosition = acCoefficients.begin() +
        static_cast<std::ptrdiff_t>(acCoefficients.size() / 2);
    std::nth_element(acCoefficients.begin(), medianPosition, acCoefficients.end());
    const double median = *medianPosition;

    std::uint64_t hash = 0;
    int bit = 0;
    for (int v = 0; v < kLowFrequencySize; ++v) {
        for (int u = 0; u < kLowFrequencySize; ++u) {
            if (v == 0 && u == 0) continue;
            if (coefficients[static_cast<std::size_t>(v * kLowFrequencySize + u)] > median)
                hash |= (std::uint64_t{1} << static_cast<unsigned int>(bit));
            ++bit;
        }
    }
    return toHex64(hash);
}

} // namespace

ImageHashResult ImageSimilarity::compute(const std::filesystem::path& path, bool includePerceptual,
                                         const std::atomic_bool* cancel) {
    ImageHashResult result;
    const auto cancelled = [cancel] { return cancel && cancel->load(std::memory_order_relaxed); };
    if (cancelled()) return result;
    if (path.empty()) {
        result.error = "Image path is empty.";
        return result;
    }

    QFile file(ImageDecoder::toQString(path));
    if (!file.open(QIODevice::ReadOnly)) {
        result.error = file.errorString().toStdString();
        return result;
    }

    QCryptographicHash sha256(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        if (cancelled()) return result;
        const QByteArray chunk = file.read(1024 * 1024);
        if (chunk.isEmpty()) {
            if (file.error() != QFileDevice::NoError) {
                result.error = file.errorString().toStdString();
                return result;
            }
            break;
        }
        sha256.addData(chunk);
    }
    if (file.error() != QFileDevice::NoError) {
        result.error = file.errorString().toStdString();
        return result;
    }
    if (cancelled()) return result;
    result.sha256 = sha256.result().toHex().toStdString();
    result.sha256Ok = result.sha256.size() == 64;
    if (!includePerceptual) return result;

    const PreviewResult preview = ImageDecoder::decodePreview(path, QSize(256, 256));
    if (!preview.ok()) {
        if (result.error.empty()) result.error = preview.error.toStdString();
        return result;
    }

    result.phash = computePHash(preview.image);
    result.dhash = computeDHash(preview.image);
    result.perceptualOk = result.phash.size() == 16 && result.dhash.size() == 16;
    if (!result.perceptualOk && result.error.empty())
        result.error = "The image decoder did not produce a perceptual preview.";
    return result;
}

CachedVisualGroups ImageSimilarity::cachedVisualGroups(const std::vector<AssetRecord>& assets, int threshold) {
    CachedVisualGroups result;
    if (assets.size() > 1000 || threshold < 0 || threshold > 100) return result;
    std::vector<std::size_t> parent(assets.size());
    std::vector<bool> valid(assets.size(), false);
    for (std::size_t i = 0; i < assets.size(); ++i) {
        parent[i] = i;
        valid[i] = similarityPercent(assets[i].phash, assets[i].dhash, assets[i].phash, assets[i].dhash) == 100;
        if (!valid[i]) ++result.skipped;
    }
    const auto root = [&parent](std::size_t i) {
        while (parent[i] != i) { parent[i] = parent[parent[i]]; i = parent[i]; }
        return i;
    };
    for (std::size_t i = 0; i < assets.size(); ++i) {
        if (!valid[i]) continue;
        for (std::size_t j = i + 1; j < assets.size(); ++j) {
            if (!valid[j] || root(i) == root(j)) continue;
            if (similarityPercent(assets[i].phash, assets[i].dhash, assets[j].phash, assets[j].dhash) >= threshold)
                parent[root(j)] = root(i);
        }
    }
    std::vector<std::vector<std::size_t>> groups(assets.size());
    for (std::size_t i = 0; i < assets.size(); ++i)
        if (valid[i]) groups[root(i)].push_back(i);
    for (auto& group : groups)
        if (group.size() > 1) result.members.push_back(std::move(group));
    return result;
}

int ImageSimilarity::similarityPercent(const std::string& pHashA,
                                       const std::string& dHashA,
                                       const std::string& pHashB,
                                       const std::string& dHashB) {
    std::uint64_t pA = 0;
    std::uint64_t pB = 0;
    std::uint64_t dA = 0;
    std::uint64_t dB = 0;
    if (!parseHex64(pHashA, pA) || !parseHex64(pHashB, pB) ||
        !parseHex64(dHashA, dA) || !parseHex64(dHashB, dB))
        return -1;

    const double pDistance = static_cast<double>(std::popcount(pA ^ pB));
    const double dDistance = static_cast<double>(std::popcount(dA ^ dB));
    const double weightedDistance = pDistance * 0.7 + dDistance * 0.3;
    const int score = 100 - static_cast<int>(std::lround(weightedDistance * 100.0 / 64.0));
    return std::clamp(score, 0, 100);
}

} // namespace iep::core
