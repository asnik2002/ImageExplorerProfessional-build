#pragma once

#include <QImage>

namespace iep::core {
struct PreviewAdjustments {
    int brightness{100};
    int contrast{100};
    int quarterTurns{0};
    bool mirror{false};

    [[nodiscard]] QImage render(const QImage& original) const;
};
}
