#include "iep/app/MainWindow.h"
#include "iep/core/SafeFileOps.h"

#include "iep/core/ImageSheet.h"
#include "iep/core/AnimatedGif.h"
#include <QListWidget>
#include "iep/core/EditProject.h"
#include <QProgressDialog>
#include <QPromise>
#include <QInputDialog>
#include <QListView>
#include <QPushButton>
#include <QtConcurrent/QtConcurrentRun>
#include <QAction>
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

void MainWindow::resetEditHistory() {
    undoEdits_.clear();
    redoEdits_.clear();
    undoEditAction_->setEnabled(false);
    redoEditAction_->setEnabled(false);
}

void MainWindow::recordEdit(const iep::core::PreviewAdjustments& previous) {
    if (previous == adjustments_) return;
    if (undoEdits_.size() == 100) undoEdits_.erase(undoEdits_.begin());
    undoEdits_.push_back(previous);
    redoEdits_.clear();
    undoEditAction_->setEnabled(true);
    redoEditAction_->setEnabled(false);
}

void MainWindow::stepEditHistory(bool redo) {
    auto& source = redo ? redoEdits_ : undoEdits_;
    auto& destination = redo ? undoEdits_ : redoEdits_;
    if (currentPreview_.isNull() || source.empty()) return;
    destination.push_back(adjustments_);
    adjustments_ = source.back();
    source.pop_back();
    previewCanvas_->setImage(adjustments_.render(currentPreview_), false);
    undoEditAction_->setEnabled(!undoEdits_.empty());
    redoEditAction_->setEnabled(!redoEdits_.empty());
    journal_->log(redo ? QStringLiteral("preview.redo") : QStringLiteral("preview.undo"));
}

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
        const auto previous = adjustments_;
        adjustments_ = draft;
        recordEdit(previous);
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

void MainWindow::chooseTiffPage() {
    if (currentAssetPath_.empty()) return;
    stopSlideshow();
    const int count = iep::core::ImageDecoder::tiffPageCount(currentAssetPath_);
    if (count < 2) { statusBar()->showMessage(tr("Выберите многостраничный TIFF."), 5000); return; }
    bool ok = false;
    const int number = QInputDialog::getInt(this, tr("Страницы TIFF"),
        tr("Номер страницы (всего %1)").arg(count), currentPage_ + 1, 1, count, 1, &ok);
    if (ok && number != currentPage_ + 1) showImage(currentAssetPath_, adjustments_, number - 1);
}

void MainWindow::projectFile(bool save) {
    stopSlideshow();
    if (save && currentPreview_.isNull()) {
        statusBar()->showMessage(tr("Сначала откройте изображение."), 5000);
        return;
    }
    const QFileInfo image(iep::core::ImageDecoder::toQString(currentAssetPath_));
    QFileDialog picker(this, save ? tr("Сохранить новую версию проекта рядом с изображением") : tr("Открыть проект"),
                       image.absolutePath(), tr("Проекты коррекции (*.iepedit)"));
    picker.setAcceptMode(save ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
    picker.setFileMode(save ? QFileDialog::AnyFile : QFileDialog::ExistingFile);
    picker.setDefaultSuffix(QStringLiteral("iepedit"));
    if (save) {
        picker.setOption(QFileDialog::DontConfirmOverwrite);
        picker.selectFile(image.fileName() + QStringLiteral(".iepedit"));
    }
    if (!picker.exec() || picker.selectedFiles().isEmpty()) return;
    const auto file = picker.selectedFiles().first();
    iep::core::EditProject project{currentAssetPath_, adjustments_, currentPage_};
    QString error;
    if (save && previewSourceKey_ != iep::core::ImageDecoder::cacheKey(currentAssetPath_))
        error = tr("Исходный файл изменился после открытия.");
    else if (save && !file.endsWith(QStringLiteral(".iepedit"), Qt::CaseInsensitive))
        error = tr("Укажите расширение .iepedit.");
    else error = save ? iep::core::saveEditProject(file, project) : iep::core::loadEditProject(file, project);
    if (!error.isEmpty()) { QMessageBox::warning(this, tr("Проект коррекции"), error); return; }
    if (!save) openExternalImage(iep::core::ImageDecoder::toQString(project.source), project.settings, project.page);
    journal_->log(save ? QStringLiteral("project.saved") : QStringLiteral("project.opened"), file);
    statusBar()->showMessage(file, 5000);
}

void MainWindow::exportOriginals(bool batch, bool allPages) {
    if (exportCancel_) { statusBar()->showMessage(tr("Экспорт уже выполняется."), 5000); return; }
    stopSlideshow();
    QStringList paths, outputs;
    int pageCount = 0;
    if (allPages) {
        if (currentPreview_.isNull()) return;
        const int count = iep::core::ImageDecoder::tiffPageCount(currentAssetPath_);
        if (count < 1) { statusBar()->showMessage(tr("Сначала откройте TIFF."), 5000); return; }
        const auto folder = QFileDialog::getExistingDirectory(this, tr("Папка для пронумерованных PNG-страниц"));
        if (folder.isEmpty()) return;
        const auto path = iep::core::ImageDecoder::toQString(currentAssetPath_);
        paths.append(path);
        outputs.append(folder);
        pageCount = count;
    } else if (batch) {
        auto selected = assetList_->selectionModel()->selectedRows();
        if (selected.isEmpty()) { statusBar()->showMessage(tr("Выберите файлы с помощью Ctrl или Shift."), 5000); return; }
        std::sort(selected.begin(), selected.end(), [](const QModelIndex& a, const QModelIndex& b) {
            return a.row() < b.row();
        });
        const auto folder = QFileDialog::getExistingDirectory(this, tr("Куда сохранить PNG-копии с текущей коррекцией?"));
        if (folder.isEmpty()) return;
        for (const auto& item : selected) {
            const QString path = item.data(Qt::UserRole).toString();
            paths.append(path);
            outputs.append(QDir(folder).filePath(QFileInfo(path).fileName() + QStringLiteral("-edited.png")));
        }
    } else {
        if (currentPreview_.isNull()) { statusBar()->showMessage(tr("Сначала откройте изображение."), 5000); return; }
        const auto path = iep::core::ImageDecoder::toQString(currentAssetPath_);
        QFileDialog picker(this, tr("Экспорт в исходном разрешении"), QFileInfo(path).absolutePath(), tr("PNG (*.png)"));
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(QStringLiteral("png"));
        picker.setOption(QFileDialog::DontConfirmOverwrite);
        picker.selectFile(QFileInfo(path).completeBaseName() + (currentPage_ ? QStringLiteral("-p%1").arg(currentPage_ + 1) : QString()) + QStringLiteral("-edited.png"));
        if (!picker.exec() || picker.selectedFiles().isEmpty()) return;
        const QString output = picker.selectedFiles().first();
        if (!output.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) {
            QMessageBox::warning(this, tr("Экспорт"), tr("Укажите расширение .png.")); return;
        }
        paths.append(path);
        outputs.append(output);
    }
    const int total = allPages ? pageCount : int(paths.size());
    auto* progress = new QProgressDialog(tr("Подготовка PNG-копий…"), tr("Отменить"), 0, total, this);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setWindowModality(Qt::NonModal);
    progress->show();
    auto* watcher = new QFutureWatcher<QString>(this);
    const auto cancel = exportCancel_ = std::make_shared<std::atomic_bool>(false);
    connect(progress, &QProgressDialog::canceled, this, [cancel] { cancel->store(true); });
    connect(watcher, &QFutureWatcher<QString>::progressValueChanged, progress, &QProgressDialog::setValue);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, progress] {
        const auto summary = watcher->result();
        watcher->deleteLater();
        progress->hide();
        progress->deleteLater();
        exportCancel_.reset();
        if (closing_) return;
        journal_->log(QStringLiteral("export.completed"), summary);
        statusBar()->showMessage(summary.section(u'\n', 0, 0), 15000);
        if (summary.contains(u'\n')) QMessageBox::information(this, tr("Отчёт экспорта"), summary);
    });
    watcher->setFuture(QtConcurrent::run([paths, outputs, settings = currentPreview_.isNull() ? iep::core::PreviewAdjustments{} : adjustments_,
                                        active = iep::core::ImageDecoder::toQString(currentAssetPath_), key = previewSourceKey_, page = currentPage_, batch, allPages, total, cancel]
                                        (QPromise<QString>& promise) {
        promise.setProgressRange(0, total);
        int saved = 0, failed = 0, processed = 0;
        QStringList details;
        for (int i = 0; i < total && !cancel->load(); ++i) {
            const QString path = paths[allPages ? 0 : i];
            const QString output = allPages ? QDir(outputs.first()).filePath(
                QFileInfo(path).completeBaseName() + QStringLiteral("-p%1.png").arg(i + 1, 4, 10, QLatin1Char('0'))) : outputs[i];
            iep::core::EditProject project{std::filesystem::path(path.toStdWString()), settings, allPages ? i : (batch ? 0 : page)};
            const auto stamp = path == active ? key : iep::core::ImageDecoder::cacheKey(project.source);
            const auto error = iep::core::exportFullPng(project, output, stamp, *cancel);
            if (error.isEmpty()) ++saved;
            else if (cancel->load()) break;
            else {
                ++failed;
                if (details.size() < 20) details.append(output + QStringLiteral(" — ") + error);
            }
            promise.setProgressValue(++processed);
        }
        const QString summary = QStringLiteral("PNG: сохранено %1, ошибок %2, осталось %3.")
            .arg(saved).arg(failed).arg(total - processed);
        details.prepend(summary);
        promise.addResult(details.join(u'\n'));
    }));
}

void MainWindow::createAnimatedGif() {
    if (exportCancel_) { statusBar()->showMessage(tr("Экспорт уже выполняется."), 5000); return; }
    stopSlideshow();
    auto selected = assetList_->selectionModel()->selectedRows();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Создать анимированный GIF"));
    auto* form = new QFormLayout(&dialog);
    auto* photos = new QListWidget(&dialog);
    photos->setDragDropMode(QAbstractItemView::InternalMove);
    form->addRow(tr("Порядок кадров\n(перетащите мышью)"), photos);
    auto* add = new QPushButton(tr("Добавить фотографии…"), &dialog);
    form->addRow(add);
    auto append = [photos](const QString& path) {
        auto* item = new QListWidgetItem(QFileInfo(path).fileName(), photos);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
    };
    std::sort(selected.begin(), selected.end(), [](const QModelIndex& a, const QModelIndex& b) { return a.row() < b.row(); });
    for (const auto& index : selected) append(index.data(Qt::UserRole).toString());
    connect(add, &QPushButton::clicked, &dialog, [&] {
        for (const auto& path : QFileDialog::getOpenFileNames(&dialog, tr("Выберите фотографии"))) append(path);
    });
    auto* remove = new QPushButton(tr("Убрать выбранный кадр"), &dialog);
    form->addRow(remove);
    connect(remove, &QPushButton::clicked, &dialog, [photos] { delete photos->takeItem(photos->currentRow()); });
    auto* effect = new QComboBox(&dialog);
    effect->addItems({tr("Без перехода"), tr("Растворение"), tr("Шторка"), tr("Сдвиг")});
    effect->setCurrentIndex(1);
    form->addRow(tr("Переход"), effect);
    auto* size = new QComboBox(&dialog);
    size->addItems({QStringLiteral("320 × 240"),QStringLiteral("640 × 480"),QStringLiteral("960 × 540"),QStringLiteral("1280 × 720")});
    size->setCurrentIndex(1);
    form->addRow(tr("Размер GIF"), size);
    auto* hold = new QSpinBox(&dialog);
    hold->setRange(100,10000);
    hold->setValue(1000);
    form->addRow(tr("Показ фото, мс"), hold);
    auto* loop = new QCheckBox(tr("Повторять по кругу"), &dialog);
    loop->setChecked(true);
    form->addRow(loop);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (photos->count() < 2 || photos->count() > 100)
            QMessageBox::information(&dialog, tr("Кадры"), tr("Выберите от 2 до 100 фотографий."));
        else dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (!dialog.exec()) return;
    QFileDialog picker(this, tr("Новый анимированный GIF"), QFileInfo(photos->item(0)->data(Qt::UserRole).toString()).absolutePath(), tr("GIF (*.gif)"));
    picker.setAcceptMode(QFileDialog::AcceptSave);
    picker.setDefaultSuffix(QStringLiteral("gif"));
    picker.selectFile(QStringLiteral("animation.gif"));
    picker.setOption(QFileDialog::DontConfirmOverwrite);
    if (!picker.exec() || picker.selectedFiles().isEmpty()) return;
    const QString output = picker.selectedFiles().first();
    if (!output.endsWith(QStringLiteral(".gif"), Qt::CaseInsensitive)) {
        QMessageBox::warning(this, tr("Экспорт GIF"), tr("Укажите расширение .gif.")); return;
    }
    QStringList paths;
    for (int i = 0; i < photos->count(); ++i) paths.append(photos->item(i)->data(Qt::UserRole).toString());
    const QSize sizes[]{QSize(320,240),QSize(640,480),QSize(960,540),QSize(1280,720)};
    iep::core::GifOptions options{sizes[size->currentIndex()], hold->value(),
        static_cast<iep::core::GifEffect>(effect->currentIndex()), loop->isChecked()};
    auto cancel = exportCancel_ = std::make_shared<std::atomic_bool>(false);
    auto* progress = new QProgressDialog(tr("Создание анимации…"), tr("Отменить"), 0, 0, this);
    progress->show();
    connect(progress, &QProgressDialog::canceled, this, [cancel] { cancel->store(true); });
    auto* watcher = new QFutureWatcher<QString>(this);
    connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, progress, output] {
        const QString error = watcher->result();
        exportCancel_.reset();
        progress->hide();
        progress->deleteLater();
        watcher->deleteLater();
        if (closing_) return;
        const QString message = error.isEmpty() ? tr("GIF сохранён: %1").arg(output) : error;
        statusBar()->showMessage(message, 15000);
        journal_->log(QStringLiteral("gif.export"), message);
    });
    watcher->setFuture(QtConcurrent::run([paths, output, options, cancel] {
        return iep::core::writeAnimatedGif(paths, output, options, *cancel);
    }));
}

} // namespace iep::app
