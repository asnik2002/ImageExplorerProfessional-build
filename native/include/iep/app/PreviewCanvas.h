#pragma once

#include <QImage>
#include <QPoint>
#include <QString>
#include <QWidget>

#include <functional>

class QMouseEvent;
class QPaintEvent;
class QWheelEvent;

namespace iep::app {

class PreviewCanvas final : public QWidget {
public:
    explicit PreviewCanvas(QWidget* parent = nullptr);

    void setMessage(const QString& message);
    void setImage(const QImage& image, bool resetView = true);
    void setZoom(int value);
    int zoom() const noexcept { return zoom_; }
    void setZoomChangedCallback(std::function<void(int)> callback);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    qreal fitScale() const;
    void notifyZoomChanged();

    QImage image_;
    QString message_{QStringLiteral("Выберите изображение")};
    QPoint offset_;
    QPoint dragOrigin_;
    QPoint dragOffset_;
    bool dragging_{false};
    int zoom_{100};
    std::function<void(int)> zoomChangedCallback_;
};

} // namespace iep::app
