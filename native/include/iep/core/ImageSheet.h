#pragma once
#include "iep/core/ImageDecoder.h"
#include <QStringList>
#include <atomic>

namespace iep::core {
// Paths are rendered in order; a failed input invalidates the entire sheet.
[[nodiscard]] PreviewResult buildImageSheet(const QStringList& paths, int columns,
                                            bool captions, const std::atomic_bool& cancel);
}
