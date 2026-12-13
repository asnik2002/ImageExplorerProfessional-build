#include "iep/app/PreviewCanvas.h"

#include <QCursor>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QSizePolicy>
#include <QWheelEvent>

#include <algorithm>
#include <utility>

namespace iep::app {

PreviewCanvas::PreviewCanvas(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("IEPPreviewCanvas"));
    setMinimumSize(260, 220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::ArrowCursor);
}

void PreviewCanvas::setMessage(const QString& message) {
    image_ = QImage();
    message_ = message;
    offset_ = QPoint();
    update();
}

void PreviewCanvas::setImage(const QImage& image, bool resetView) {
    image_ = image;  // QImage shares immutable pixel storage until a writer detaches.
    message_ = tr("Предварительный просмотр недоступен");
    if (resetView) {
        offset_ = QPoint();
        zoom_ = 100;
    }
    update();
    notifyZoomChanged();
}

void PreviewCanvas::setZoom(int value) {
    const int next = std::clamp(value, 10, 1000);
    if (next == zoom_) return;
    zoom_ = next;
    update();
    notifyZoomChanged();
}

void PreviewCanvas::setZoomChangedCallback(std::function<void(int)> callback) {
    zoomChangedCallback_ = std::move(callback);
}

qreal PreviewCanvas::fitScale() const {
    if (image_.isNull() || width() <= 0 || height() <= 0) return 1.0;
    return std::min(static_cast<qreal>(width()) / image_.width(),
                    static_cast<qreal>(height()) / image_.height());
}

void PreviewCanvas::notifyZoomChanged() {
    if (zoomChangedCallback_) zoomChangedCallback_(zoom_);
}

void PreviewCanvas::paintEvent(QPaintEvent* event) {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.fillRect(rect(), QColor(QStringLiteral("#10141b")));
    if (image_.isNull()) {
        painter.setPen(QColor(QStringLiteral("#9ca8b8")));
        painter.drawText(rect(), Qt::AlignCenter, message_);
        return;
    }

    const qreal scale = fitScale() * (static_cast<qreal>(zoom_) / 100.0);
    const qreal imageWidth = static_cast<qreal>(image_.width()) * scale;
    const qreal imageHeight = static_cast<qreal>(image_.height()) * scale;
    const qreal x = (static_cast<qreal>(width()) - imageWidth) / 2.0 + offset_.x();
    const qreal y = (static_cast<qreal>(height()) - imageHeight) / 2.0 + offset_.y();
    const QRectF target(x, y, imageWidth, imageHeight);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(target, image_);
}

void PreviewCanvas::wheelEvent(QWheelEvent* event) {
    const int delta = event->angleDelta().y();
    if (delta != 0) setZoom(zoom_ + (delta > 0 ? 10 : -10));
    event->accept();
}

void PreviewCanvas::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) {
        dragging_ = true;
        dragOrigin_ = event->position().toPoint();
        dragOffset_ = offset_;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void PreviewCanvas::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        offset_ = dragOffset_ + event->position().toPoint() - dragOrigin_;
        update();
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void PreviewCanvas::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton) {
        dragging_ = false;
        setCursor(Qt::ArrowCursor);
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void PreviewCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        offset_ = QPoint();
        setZoom(zoom_ != 100 ? 100 : 200);
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

} // namespace iep::app
