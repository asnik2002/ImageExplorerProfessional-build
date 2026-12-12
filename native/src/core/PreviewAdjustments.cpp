#include "iep/core/PreviewAdjustments.h"

#include <QTransform>

#include <algorithm>
#include <array>
#include <cstdint>

namespace iep::core {

QImage PreviewAdjustments::render(const QImage& original) const {
    if (original.isNull()) return {};
    QImage result = original;
    if (brightness != 100 || contrast != 100) {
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
