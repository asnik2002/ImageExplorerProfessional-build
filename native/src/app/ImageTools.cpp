#include "iep/app/MainWindow.h"
#include "iep/core/SafeFileOps.h"

#include "iep/core/ImageSheet.h"
#include <QInputDialog>
#include <QListView>
#include <QPushButton>
#include <QtConcurrent/QtConcurrentRun>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QImageWriter>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QSpinBox>
#include <QStatusBar>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace iep::app {

void MainWindow::editLevels() {
    if (currentPreview_.isNull()) {
        statusBar()->showMessage(tr("Сначала откройте изображение."), 5000);
        return;
    }
    stopSlideshow();
    const auto request = previewRequestId_;
    const QImage sample = currentPreview_.scaled(480, 320, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    auto draft = adjustments_;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Редактор — уровни и тон"));
    auto* form = new QFormLayout(&dialog);
    auto* preview = new QLabel(&dialog);
    preview->setAlignment(Qt::AlignCenter);
    form->addRow(preview);
    auto* before = new QCheckBox(tr("Показать исходный предпросмотр"), &dialog);
    form->addRow(before);
    const auto redraw = [&] {
        preview->setPixmap(QPixmap::fromImage(before->isChecked() ? sample : draft.render(sample)));
    };
    const auto control = [&](const QString& label, int minimum, int maximum, int& field) {
        auto* spin = new QSpinBox(&dialog);
        spin->setRange(minimum, maximum);
        spin->setValue(field);
        form->addRow(label, spin);
        connect(spin, &QSpinBox::valueChanged, &dialog, [&field, &redraw](int value) {
            field = value;
            redraw();
        });
        return spin;
    };
    control(tr("Яркость, %"), 0, 200, draft.brightness);
    control(tr("Контраст, %"), 0, 200, draft.contrast);
    auto* black = control(tr("Чёрная точка"), 0, draft.whitePoint - 1, draft.blackPoint);
    black->setObjectName(QStringLiteral("IEPBlackPoint"));
    auto* white = control(tr("Белая точка"), draft.blackPoint + 1, 255, draft.whitePoint);
    connect(black, &QSpinBox::valueChanged, white, [white](int v) { white->setMinimum(v + 1); });
    connect(white, &QSpinBox::valueChanged, black, [black](int v) { black->setMaximum(v - 1); });
    control(tr("Гамма, % (100 = 1,0)"), 10, 400, draft.gammaPercent);
    connect(before, &QCheckBox::toggled, &dialog, redraw);
    redraw();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() == QDialog::Accepted && request == previewRequestId_) {
        adjustments_ = draft;
        previewCanvas_->setImage(draft.render(currentPreview_), false);
        journal_->log(QStringLiteral("preview.levels.applied"));
    }
}

void MainWindow::showHistogram() {
    if (currentPreview_.isNull()) {
        statusBar()->showMessage(tr("Сначала откройте изображение."), 5000);
        return;
    }
    stopSlideshow();
    const QImage image = adjustments_.render(currentPreview_);
    const auto counts = iep::core::previewHistogram(image);
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Гистограмма предпросмотра"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* channel = new QComboBox(&dialog);
    channel->addItems({tr("Яркость"), tr("Красный"), tr("Зелёный"), tr("Синий")});
    layout->addWidget(channel);
    auto* plot = new QLabel(&dialog);
    layout->addWidget(plot);
    auto* stats = new QLabel(&dialog);
    layout->addWidget(stats);
    const auto draw = [&](int index) {
        const auto& bins = counts.at(index);
        const auto peak = *std::max_element(bins.begin(), bins.end());
        QPixmap pixmap(512, 160);
        pixmap.fill(QColor(31, 34, 39));
        QPainter painter(&pixmap);
        const QColor colors[]{Qt::white, QColor(255, 119, 114), QColor(124, 224, 133), QColor(127, 183, 255)};
        std::uint64_t total = 0;
        for (int i = 0; i < 256; ++i) {
            total += bins[i];
            if (!bins[i]) continue;
            const int height = std::max(1, static_cast<int>(std::lround(160.0 * bins[i] / peak)));
            painter.fillRect(i * 2, 160 - height, 2, height, colors[index]);
        }
        painter.end();
        plot->setPixmap(pixmap);
        stats->setText(tr("%1 × %2 · Видимых пикселей: %3\nУровень 0: %4 · Уровень 255: %5")
            .arg(image.width()).arg(image.height()).arg(total).arg(bins.front()).arg(bins.back()));
    };
    connect(channel, &QComboBox::currentIndexChanged, &dialog, draw);
    draw(0);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}

void MainWindow::exportPreviewCopy() {
    if (currentPreview_.isNull()) {
        statusBar()->showMessage(tr("Сначала откройте изображение."), 5000);
        return;
    }
    stopSlideshow();
    const QImage source = adjustments_.render(currentPreview_);
    const QFileInfo original(iep::core::ImageDecoder::toQString(currentAssetPath_));
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Экспорт уменьшенной копии"));
    auto* form = new QFormLayout(&dialog);
    form->addRow(new QLabel(tr("Источник — обработанный предпросмотр %1 × %2.").arg(source.width()).arg(source.height()), &dialog));
    auto* format = new QComboBox(&dialog);
    format->addItems({QStringLiteral("PNG"), QStringLiteral("JPEG")});
    form->addRow(tr("Формат копии"), format);
    auto* edge = new QSpinBox(&dialog);
    const int longest = std::max(source.width(), source.height());
    edge->setObjectName(QStringLiteral("IEPExportEdge"));
    edge->setRange(1, longest);
    edge->setValue(longest);
    form->addRow(tr("Длинная сторона, пикс."), edge);
    auto* quality = new QSpinBox(&dialog);
    quality->setRange(1, 100);
    quality->setValue(85);
    form->addRow(tr("Качество JPEG"), quality);
    auto* summary = new QLabel(&dialog);
    form->addRow(summary);
    const auto size = [&] {
        const auto dim = source.size().scaled(edge->value(), edge->value(), Qt::KeepAspectRatio);
        return dim.expandedTo(QSize(1,1));
    };
    const auto update = [&] {
        const auto dim = size();
        quality->setEnabled(format->currentIndex() == 1);
        summary->setText(tr("Копия: %1 × %2%3").arg(dim.width()).arg(dim.height())
            .arg(format->currentIndex() == 1 ? tr(" · прозрачные области станут белыми") : QString()));
    };
    connect(edge, &QSpinBox::valueChanged, &dialog, update);
    connect(format, &QComboBox::currentIndexChanged, &dialog, update);
    update();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        const bool jpeg = format->currentIndex() == 1;
        const QString ext = jpeg ? QStringLiteral("jpg") : QStringLiteral("png");
        QFileDialog picker(&dialog, tr("Сохранить новую копию"), original.absolutePath(),
                           jpeg ? tr("JPEG (*.jpg *.jpeg)") : tr("PNG (*.png)"));
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setOption(QFileDialog::DontConfirmOverwrite);
        picker.setDefaultSuffix(ext);
        picker.selectFile(original.completeBaseName() + QStringLiteral("-preview.") + ext);
        if (!picker.exec() || picker.selectedFiles().isEmpty()) return;
        const auto path = picker.selectedFiles().front();
        const auto suffix = QFileInfo(path).suffix().toLower();
        if (suffix != ext && !(jpeg && suffix == QStringLiteral("jpeg"))) {
            QMessageBox::warning(&dialog, tr("Экспорт"), tr("Расширение имени должно соответствовать выбранному формату."));
            return;
        }
        QImage output = source.scaled(size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (jpeg && output.hasAlphaChannel()) {
            QImage opaque(output.size(), QImage::Format_RGB32);
            opaque.fill(Qt::white);
            QPainter painter(&opaque);
            painter.drawImage(0, 0, output);
            painter.end();
            output = opaque;
        }
        QBuffer encoded;
        encoded.open(QIODevice::WriteOnly);
        QImageWriter writer(&encoded, jpeg ? "jpeg" : "png");
        if (jpeg) writer.setQuality(quality->value());
        if (!writer.write(output)) {
            QMessageBox::warning(&dialog, tr("Экспорт"), writer.errorString());
            return;
        }
        const auto saved = iep::core::SafeFileOps::writeNewAtomically(
            std::filesystem::path(path.toStdWString()), encoded.data());
        if (!saved.ok) {
            QMessageBox::warning(&dialog, tr("Экспорт"), QString::fromStdString(saved.message));
            return;
        }
        journal_->log(QStringLiteral("preview.export"), QFileInfo(path).fileName());
        statusBar()->showMessage(tr("Копия сохранена: %1 (%2 байт)").arg(path).arg(encoded.size()), 8000);
        dialog.accept();
    });
    dialog.exec();
}

void MainWindow::createImageSheet(bool captions) {
    auto selected = assetList_->selectionModel()->selectedRows();
    const QString title = captions ? tr("Контактный лист") : tr("Коллаж");
    if (selected.isEmpty() || selected.size() > 64) {
        QMessageBox::information(this, title, tr("Выберите от 1 до 64 файлов в миниатюрах с помощью Ctrl или Shift."));
        return;
    }
    stopSlideshow();
    std::sort(selected.begin(), selected.end(), [](const QModelIndex& a, const QModelIndex& b) {
        return a.row() < b.row();
    });
    QStringList paths;
    for (const auto& item : selected) paths.append(item.data(Qt::UserRole).toString());
    bool accepted = false;
    const int maxColumns = std::min(8, static_cast<int>(paths.size()));
    const int columns = QInputDialog::getInt(this, title, tr("Количество столбцов"),
        std::min(4, maxColumns), 1, maxColumns, 1, &accepted);
    if (!accepted) return;
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    dialog.setObjectName(QStringLiteral("IEPSheetPreview"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* preview = new QLabel(tr("Подготовка изображений…"), &dialog);
    preview->setAlignment(Qt::AlignCenter);
    layout->addWidget(preview);
    auto* info = new QLabel(&dialog);
    layout->addWidget(info);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    buttons->button(QDialogButtonBox::Save)->setEnabled(false);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QFutureWatcher<iep::core::PreviewResult> watcher;
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    connect(&watcher, &QFutureWatcher<iep::core::PreviewResult>::finished, &dialog, [&] {
        const auto result = watcher.result();
        if (!result.ok()) { preview->setTextFormat(Qt::PlainText); preview->setText(result.error); return; }
        preview->setPixmap(QPixmap::fromImage(result.image.scaled(700, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
        info->setText(tr("%1 изображений · %2 × %3 пикс.").arg(paths.size()).arg(result.image.width()).arg(result.image.height()));
        buttons->button(QDialogButtonBox::Save)->setEnabled(true);
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QFileDialog picker(&dialog, tr("Сохранить новую копию PNG"), QFileInfo(paths.first()).absolutePath(), tr("PNG (*.png)"));
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(QStringLiteral("png"));
        picker.setOption(QFileDialog::DontConfirmOverwrite);
        picker.selectFile(captions ? QStringLiteral("contact-sheet.png") : QStringLiteral("collage.png"));
        if (!picker.exec() || picker.selectedFiles().isEmpty()) return;
        const QString path = picker.selectedFiles().first();
        if (QFileInfo(path).suffix().compare(QStringLiteral("png"), Qt::CaseInsensitive) != 0) {
            QMessageBox::warning(&dialog, title, tr("Укажите имя с расширением .png."));
            return;
        }
        QBuffer encoded;
        encoded.open(QIODevice::WriteOnly);
        QImageWriter writer(&encoded, "png");
        if (!writer.write(watcher.result().image)) {
            QMessageBox::warning(&dialog, title, writer.errorString());
            return;
        }
        const auto saved = iep::core::SafeFileOps::writeNewAtomically(std::filesystem::path(path.toStdWString()), encoded.data());
        if (!saved.ok) { QMessageBox::warning(&dialog, title, QString::fromStdString(saved.message)); return; }
        journal_->log(captions ? QStringLiteral("sheet.export") : QStringLiteral("collage.export"), QFileInfo(path).fileName());
        statusBar()->showMessage(tr("Копия сохранена: %1").arg(path), 8000);
        dialog.accept();
    });
    watcher.setFuture(QtConcurrent::run([paths, columns, captions, cancelled] {
        return iep::core::buildImageSheet(paths, columns, captions, *cancelled);
    }));
    dialog.exec();
    cancelled->store(true, std::memory_order_relaxed);
}

} // namespace iep::app
