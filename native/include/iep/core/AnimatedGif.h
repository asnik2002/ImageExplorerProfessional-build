#pragma once
#include <QStringList>
#include <QSize>
#include <atomic>

namespace iep::core {
enum class GifEffect { Cut, Dissolve, Wipe, Slide };
struct GifOptions {
    QSize size{640, 480};
    int holdMs{1000};
    GifEffect effect{GifEffect::Dissolve};
    bool loop{true};
};
QString writeAnimatedGif(const QStringList& sources, const QString& output,
                         const GifOptions& options, const std::atomic_bool& cancel);
}
