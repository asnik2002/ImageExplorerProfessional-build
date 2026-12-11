#pragma once

#include <QImage>
#include <QString>

#include <array>

namespace iep::core::test {

inline std::array<const char*, 7> bitmapGlyph(char32_t codepoint) {
    switch (codepoint) {
    case U'A': return {"01110", "10001", "10001", "11111", "10001", "10001", "10001"};
    case U'B': return {"11110", "10001", "10001", "11110", "10001", "10001", "11110"};
    case U'E': case U'Е': return {"11111", "10000", "10000", "11110", "10000", "10000", "11111"};
    case U'G': return {"01111", "10000", "10000", "10111", "10001", "10001", "01111"};
    case U'I': return {"11111", "00100", "00100", "00100", "00100", "00100", "11111"};
    case U'M': case U'М': return {"10001", "11011", "10101", "10101", "10001", "10001", "10001"};
    case U'P': case U'П': return {"11111", "10001", "10001", "10001", "10001", "10001", "10001"};
    case U'R': case U'Р': return {"11110", "10001", "10001", "11110", "10100", "10010", "10001"};
    case U'T': case U'Т': return {"11111", "00100", "00100", "00100", "00100", "00100", "00100"};
    case U'В': return {"11110", "10001", "10001", "11110", "10001", "10001", "11110"};
    case U'И': return {"10001", "10011", "10101", "10101", "11001", "10001", "10001"};
    case U'1': return {"00100", "01100", "00100", "00100", "00100", "00100", "01110"};
    case U'2': return {"01110", "10001", "00001", "00010", "00100", "01000", "11111"};
    case U'3': return {"11110", "00001", "00001", "01110", "00001", "00001", "11110"};
    case U'4': return {"00010", "00110", "01010", "10010", "11111", "00010", "00010"};
    case U'5': return {"11111", "10000", "10000", "11110", "00001", "00001", "11110"};
    default: return {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
    }
}

// Deterministic, font-independent OCR fixture for CI and the real-EXE smoke test.
inline void drawBitmapText(QImage& image, const QString& text, int scale = 12) {
    image.fill(Qt::white);
    const int glyphHeight = 7 * scale;
    const int y = (image.height() - glyphHeight) / 2;
    int x = 24;
    for (const QChar character : text) {
        if (character == QChar(u' ')) {
            x += 4 * scale;
            continue;
        }
        const auto glyph = bitmapGlyph(character.unicode());
        if (glyph[0] != nullptr) {
            for (int row = 0; row < 7; ++row) {
                for (int column = 0; column < 5; ++column) {
                    if (glyph[static_cast<std::size_t>(row)][column] != '1') continue;
                    for (int dy = 0; dy < scale; ++dy) {
                        for (int dx = 0; dx < scale; ++dx) {
                            const int px = x + column * scale + dx;
                            const int py = y + row * scale + dy;
                            if (px >= 0 && px < image.width() && py >= 0 && py < image.height())
                                image.setPixel(px, py, qRgb(0, 0, 0));
                        }
                    }
                }
            }
        }
        x += 6 * scale;
    }
}

} // namespace iep::core::test
