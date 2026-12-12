#include "iep/core/PreviewAdjustments.h"

#include <QTransform>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>

namespace iep::core {

Histogram previewHistogram(const QImage& source) {
    Histogram counts{};
    const QImage image = source.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb p = row[x];
            if (qAlpha(p) == 0) continue;
            const int r = qRed(p), g = qGreen(p), b = qBlue(p);
            ++counts[0][(2126*r + 7152*g + 722*b + 5000) / 10000];
            ++counts[1][r];
            ++counts[2][g];
            ++counts[3][b];
        }
    }
    return counts;
}

QImage PreviewAdjustments::render(const QImage& original) const {
    if (original.isNull()) return {};
    QImage result = original;
    if (brightness != 100 || contrast != 100 || blackPoint != 0 || whitePoint != 255 || gammaPercent != 100) {
        result = original.convertToFormat(QImage::Format_ARGB32);
        if (result.isNull()) return {};
        std::array<int, 256> tone{};
        for (int i = 0; i < 256; ++i)
            tone[i] = std::clamp(i * brightness / 100, 0, 255);

        if (contrast != 100) {
            // The Python reference blends against mean grayscale luminance
            // after brightness correction. Use a 64-bit sum for large screens.
            std::uint64_t sum = 0;
            for (int y = 0; y < result.height(); ++y) {
                const auto* row = reinterpret_cast<const QRgb*>(result.constScanLine(y));
                for (int x = 0; x < result.width(); ++x) {
                    const QRgb p = row[x];
                    sum += (19595 * tone[qRed(p)] + 38470 * tone[qGreen(p)] +
                            7471 * tone[qBlue(p)] + 32768) >> 16;
                }
            }
            const auto count = static_cast<std::uint64_t>(result.width()) * result.height();
            const int mean = static_cast<int>((sum + count / 2) / count);
            for (auto& v : tone)
                v = std::clamp((mean * 100 + (v - mean) * contrast) / 100, 0, 255);
        }
        if (blackPoint != 0 || whitePoint != 255 || gammaPercent != 100) {
            const int low = std::clamp(blackPoint, 0, 254);
            const int high = std::clamp(whitePoint, low + 1, 255);
            const double exponent = 100.0 / std::clamp(gammaPercent, 10, 400);
            for (int& value : tone) {
                const double level = std::clamp(double(value - low) / (high - low), 0.0, 1.0);
                value = static_cast<int>(std::lround(255 * std::pow(level, exponent)));
            }
        }
        for (int y = 0; y < result.height(); ++y) {
            auto* row = reinterpret_cast<QRgb*>(result.scanLine(y));
            for (int x = 0; x < result.width(); ++x) {
                const QRgb p = row[x];
                row[x] = qRgba(tone[qRed(p)], tone[qGreen(p)], tone[qBlue(p)], qAlpha(p));
            }
        }
    }
    if (mirror) result = result.flipped(Qt::Horizontal);
    if (quarterTurns % 4 != 0)
        result = result.transformed(QTransform().rotate(90 * (quarterTurns % 4)));
    return result;
}
}
