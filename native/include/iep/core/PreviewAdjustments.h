#pragma once

#include <QImage>
#include <array>
#include <cstdint>

namespace iep::core {
// Channels are luminance (Rec. 709), red, green and blue. Ignore invisible pixels.
using Histogram = std::array<std::array<std::uint64_t, 256>, 4>;
[[nodiscard]] Histogram previewHistogram(const QImage& image);

struct PreviewAdjustments {
    int brightness{100};
    int contrast{100};
    int quarterTurns{0};
    bool mirror{false};
    int blackPoint{0};
    int whitePoint{255};
    int gammaPercent{100};

    bool operator==(const PreviewAdjustments&) const = default;
    [[nodiscard]] QImage render(const QImage& original) const;
};
}
