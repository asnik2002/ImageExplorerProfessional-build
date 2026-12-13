#include "iep/core/ImageSheet.h"
#include <QFileInfo>
#include <QFontMetrics>
#include <QPainter>
#include <algorithm>

namespace iep::core {

PreviewResult buildImageSheet(const QStringList& paths, int columns, bool captions,
                              const std::atomic_bool& cancel) {
    if (paths.isEmpty() || paths.size() > 64 || columns < 1 || columns > 8)
        return {{}, QStringLiteral("Выберите от 1 до 64 изображений и от 1 до 8 столбцов.")};
    columns = std::min(columns, static_cast<int>(paths.size()));
    const int rows = (static_cast<int>(paths.size()) + columns - 1) / columns;
    const int width = captions ? 256 : 384;
    const int height = captions ? 192 : 288;
    const int margin = captions ? 6 : 0;
    const int label = captions ? 24 : 0;
    QImage sheet(columns * width, rows * (height + label), QImage::Format_RGB32);
    if (sheet.isNull()) return {{}, QStringLiteral("Недостаточно памяти для листа.")};
    sheet.fill(Qt::white);
    QPainter painter(&sheet);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    QFont font = painter.font();
    font.setPixelSize(14);
    painter.setFont(font);
    const QFontMetrics metrics(font);
    for (int i = 0; i < paths.size(); ++i) {
        if (cancel.load(std::memory_order_relaxed)) return {{}, QStringLiteral("Отменено.")};
        const QRect area((i % columns) * width, (i / columns) * (height + label), width, height);
        const auto box = area.adjusted(margin, margin, -margin, -margin);
        const auto decoded = ImageDecoder::decodePreview(std::filesystem::path(paths[i].toStdWString()), box.size());
        if (!decoded.ok()) return {{}, QStringLiteral("%1 — %2").arg(paths[i], decoded.error)};
        const QSize fit = decoded.image.size().scaled(box.size(), Qt::KeepAspectRatio);
        QRect target(QPoint(), fit.expandedTo(QSize(1, 1)));
        target.moveCenter(box.center());
        painter.drawImage(target, decoded.image);
        if (captions) {
            const QRect line(area.x() + margin, area.bottom() + 1, width - 2 * margin, label);
            painter.drawText(line, Qt::AlignCenter | Qt::TextSingleLine,
                metrics.elidedText(QFileInfo(paths[i]).fileName(), Qt::ElideMiddle, line.width()));
        }
    }
    painter.end();
    return {sheet, {}};
}
}
