#include "iep/app/MainWindow.h"
#include "iep/core/SafeFileOps.h"
#include "iep/core/QuarantineReserve.h"
#include "iep/core/ImageMetadataReader.h"
#include "iep/core/ImageSimilarity.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <QAbstractItemModel>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QMenuBar>
#include <QFileDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QProgressDialog>
#include <QScrollArea>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QSlider>
#include <QPainter>
#include <QColor>
#include <QTimer>
#include <QPlainTextEdit>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QItemSelectionModel>
#include <QMessageBox>
#include <QRegularExpression>
#include <QStringList>
#include <QPixmap>
#include <QPushButton>
#include <QToolButton>
#include <QAction>
#include <QDockWidget>
#include <QFileInfo>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QDataStream>
#include <QFileSystemModel>
#include <QCheckBox>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QProgressBar>
#include <QSpinBox>
#include <QResizeEvent>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <map>
#include <random>
#include <QGridLayout>
#include <cmath>
#include <limits>
#include <chrono>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace iep::app {
namespace {
std::string pathUtf8(const std::filesystem::path& path) {
#ifdef _WIN32
    const std::wstring wide = path.native();
    const int needed = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (needed <= 1) return {};
    std::string result(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, result.data(), needed, nullptr, nullptr);
    result.pop_back();
    return result;
#else
    const auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
#endif
}
std::int64_t modifiedNs(const std::filesystem::path& path) {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path, error);
    if (error) return 0;
    return std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count();
}
bool readModifiedNs(const std::filesystem::path& path, std::int64_t& value) {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path, error);
    if (error) return false;
    value = std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count();
    return true;
}
std::filesystem::path pathFromQString(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    const QByteArray utf8 = value.toUtf8();
    const auto* first = reinterpret_cast<const char8_t*>(utf8.constData());
    return std::filesystem::path(std::u8string(first, first + utf8.size()));
#endif
}
std::filesystem::path pathFromUtf8(const std::string& value) {
    return pathFromQString(QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size())));
}
} // namespace

MainWindow::MainWindow(std::filesystem::path databasePath, QWidget* parent,
                       std::shared_ptr<iep::core::OcrEngine> ocrEngine)
    : QMainWindow(parent), databasePath_(std::move(databasePath)),
      database_(std::make_unique<iep::core::Database>(databasePath_)),
      journal_(std::make_shared<iep::core::SessionJournal>()),
      previewCache_(std::make_shared<iep::core::PreviewCache>()),
      ocrEngine_(ocrEngine ? std::move(ocrEngine) : std::make_shared<iep::core::OcrEngine>()) {
    journal_->log(QStringLiteral("app.start"), QStringLiteral("C++20 0.4.6 native preview"));
    if (!database_->open()) {
        journal_->log(QStringLiteral("database.open.failed"),
                      QString::fromStdString(database_->lastError()),
                      iep::core::SessionLogLevel::Error);
        throw std::runtime_error("Cannot initialize local database: " + database_->lastError());
    }
    journal_->log(QStringLiteral("database.open"), QStringLiteral("Local catalog ready"));
    buildUi();
    loadLibrary();

    connect(&scanWatcher_, &QFutureWatcher<iep::core::ScanSummary>::finished, this, [this]() {
        if (closing_) return;
        const auto summary = scanWatcher_.result();
        if (scanButton_) scanButton_->setEnabled(true);
        if (progressBar_) progressBar_->setVisible(false);
        updateStatus(summary);
        loadLibrary();
        if (!summary.fatalError.empty()) {
            QMessageBox::warning(this, tr("Сканирование"), QString::fromStdString(summary.fatalError));
        }
    });
    connect(&ocrWatcher_, &QFutureWatcher<OcrTaskResult>::finished, this, [this]() {
        if (closing_) return;
        applyOcrResult(ocrWatcher_.result());
    });

    batchOcrTimer_ = new QTimer(this);
    batchOcrTimer_->setInterval(200);
    connect(batchOcrTimer_, &QTimer::timeout, this, [this]() {
        if (batchOcrProgress_ && progressBar_) progressBar_->setValue(batchOcrProgress_->load());
    });
    similarityProgressTimer_ = new QTimer(this);
    similarityProgressTimer_->setInterval(100);
    connect(similarityProgressTimer_, &QTimer::timeout, this, [this]() {
        if (similarityProgressDialog_ && similarityProgress_) {
            const int value = similarityProgress_->load(std::memory_order_relaxed);
            similarityProgressDialog_->setValue(std::clamp(value, 0, similarityProgressDialog_->maximum()));
        }
    });
    connect(&similarityWatcher_, &QFutureWatcher<SimilarityTaskResult>::finished, this, [this]() {
        if (closing_) return;
        if (similarityProgressTimer_) similarityProgressTimer_->stop();
        if (similarityProgressDialog_) {
            similarityProgressDialog_->setValue(similarityProgressDialog_->maximum());
            similarityProgressDialog_->close();
            similarityProgressDialog_->deleteLater();
            similarityProgressDialog_ = nullptr;
        }
        if (scanButton_) scanButton_->setEnabled(true);
        if (albumSimilarButton_) albumSimilarButton_->setEnabled(true);
        const SimilarityTaskResult result = similarityWatcher_.result();
        similarityCancel_.reset();
        similarityProgress_.reset();
        applySimilaritySearchResult(result);
    });
}

void MainWindow::requestWorkerStop() {
    if (exportCancel_) exportCancel_->store(true);
    stopSlideshow();
    if (ocrCancel_) ocrCancel_->store(true, std::memory_order_relaxed);
    if (scanCancel_) scanCancel_->store(true, std::memory_order_relaxed);
    if (activePreviewCancel_) activePreviewCancel_->store(true);
    if (similarityCancel_) similarityCancel_->store(true);
    if (assetModel_) assetModel_->stopThumbnails();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!closing_) {
        closing_ = true;
        requestWorkerStop();
        if (searchTimer_) searchTimer_->stop();
        if (batchOcrTimer_) batchOcrTimer_->stop();
        if (similarityProgressTimer_) similarityProgressTimer_->stop();
        if (similarityProgressDialog_) similarityProgressDialog_->hide();
        centralWidget()->setEnabled(false);
        for (auto* action : findChildren<QAction*>()) action->setEnabled(false);
        for (auto* dock : findChildren<QDockWidget*>()) dock->setEnabled(false);
        statusBar()->showMessage(tr("Завершение фоновых операций… Красный × позволяет выйти немедленно."));
        closeRetry_ = new QTimer(this);
        closeRetry_->setInterval(50);
        connect(closeRetry_, &QTimer::timeout, this, [this] { close(); });
    }
    if (scanWatcher_.isRunning() || ocrWatcher_.isRunning() ||
        similarityWatcher_.isRunning() || (assetModel_ && assetModel_->thumbnailsBusy()) ||
        QThreadPool::globalInstance()->activeThreadCount() > 0) {
        event->ignore();
        if (!closeRetry_->isActive()) closeRetry_->start();
        return;
    }
    closeRetry_->stop();
    QMainWindow::closeEvent(event);
    if (event->isAccepted()) QCoreApplication::quit();
}

MainWindow::~MainWindow() {
    requestWorkerStop();
    settings_.setValue(QStringLiteral("window_geometry"), saveGeometry());
    settings_.setValue(QStringLiteral("window_state"), saveState());
    settings_.sync();
    if (similarityWatcher_.isRunning()) similarityWatcher_.waitForFinished();
    if (scanWatcher_.isRunning()) scanWatcher_.waitForFinished();
    if (ocrWatcher_.isRunning()) ocrWatcher_.waitForFinished();
    for (auto* watcher : previewWatchers_) {
        if (watcher != nullptr && watcher->isRunning()) watcher->waitForFinished();
    }
    previewWatchers_.clear();
}

void MainWindow::chooseFolderAndScan() {
    if (scanWatcher_.isRunning() || similarityWatcher_.isRunning()) return;
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Выберите папку с изображениями"));
    if (!folder.isEmpty()) scanFolder(folder);
}

void MainWindow::scanFolder(const QString& folder) {
    if (closing_ || scanWatcher_.isRunning() || similarityWatcher_.isRunning() || ocrWatcher_.isRunning()) return;
    addLibraryRoot(folder);
    const std::filesystem::path root(folder.toStdWString());
    const auto databasePath = databasePath_;
    const auto journal = journal_;
    journal_->log(QStringLiteral("scan.start"), QString::fromStdWString(root.native()));
    if (scanButton_) scanButton_->setEnabled(false);
    if (statusLabel_) statusLabel_->setText(tr("Сканирование выполняется в фоновом потоке..."));
    if (progressBar_) {
        progressBar_->setRange(0, 0);
        progressBar_->setVisible(true);
    }
    statusBar()->showMessage(tr("Сканирование выполняется в фоновом потоке..."));

    scanCancel_ = std::make_shared<std::atomic_bool>(false);
    scanWatcher_.setFuture(QtConcurrent::run([root, databasePath, journal, cancel = scanCancel_]() {
        iep::core::ScanSummary summary;
        iep::core::Database workerDatabase(databasePath);
        if (!workerDatabase.open()) {
            summary.fatalError = workerDatabase.lastError();
            journal->log(QStringLiteral("scan.database.failed"),
                         QString::fromStdString(summary.fatalError),
                         iep::core::SessionLogLevel::Error);
            return summary;
        }
        journal->log(QStringLiteral("scan.worker.started"));
        constexpr std::size_t batchSize = 256;
        std::vector<iep::core::AssetRecord> pendingAssets;
        pendingAssets.reserve(batchSize);
        auto& cancelRequested = *cancel;
        bool batchWriteFailed = false;
        bool failedDuringCallback = false;
        std::string batchWriteError;

        const auto flushBatch = [&]() {
            if (pendingAssets.empty()) return true;
            if (!workerDatabase.upsertAssets(pendingAssets)) {
                batchWriteFailed = true;
                batchWriteError = workerDatabase.lastError();
                return false;
            }
            pendingAssets.clear();
            return true;
        };

        iep::core::FileScanner scanner;
        summary = scanner.scan(root, [&](const std::filesystem::path& path) {
            if (batchWriteFailed) return false;
            const auto sourceKey = iep::core::ImageDecoder::cacheKey(path);
            if (sourceKey.empty()) return false;
            const auto info = iep::core::ImageDecoder::probe(path);
            if (!info.ok) return false;

            iep::core::AssetRecord asset;
            asset.pathUtf8 = pathUtf8(path);
            asset.rootUtf8 = pathUtf8(root);
            asset.nameUtf8 = pathUtf8(path.filename());
            asset.extension = pathUtf8(path.extension());
            asset.format = info.format.toStdString();

            std::error_code error;
            const auto size = std::filesystem::file_size(path, error);
            if (error) return false;
            asset.size = static_cast<std::int64_t>(size);
            if (size > static_cast<std::uintmax_t>(std::numeric_limits<std::int64_t>::max()) ||
                !readModifiedNs(path, asset.mtimeNs)) return false;
            asset.metadataJson = iep::core::ImageMetadataReader::readJson(path);
            if (sourceKey != iep::core::ImageDecoder::cacheKey(path)) return false;
            asset.width = info.width;
            asset.height = info.height;
            pendingAssets.push_back(std::move(asset));

            if (pendingAssets.size() >= batchSize && !flushBatch()) {
                failedDuringCallback = true;
                cancelRequested.store(true, std::memory_order_relaxed);
                return false;
            }
            return true;
        }, &cancelRequested);

        if (!batchWriteFailed && !pendingAssets.empty()) {
            const auto uncommitted = static_cast<std::uint64_t>(pendingAssets.size());
            if (!flushBatch()) {
                const auto counted = std::min(summary.indexedImages, uncommitted);
                summary.indexedImages -= counted;
                summary.errors += uncommitted;
            }
        } else if (batchWriteFailed && failedDuringCallback) {
            // The current callback returned false and FileScanner already counted its error.
            // Earlier items in the failed transaction were counted as indexed, but rolled back.
            const auto previouslyCounted = pendingAssets.empty()
                ? std::uint64_t(0)
                : static_cast<std::uint64_t>(pendingAssets.size() - 1);
            const auto counted = std::min(summary.indexedImages, previouslyCounted);
            summary.indexedImages -= counted;
            summary.errors += previouslyCounted;
        }

        if (batchWriteFailed) {
            summary.fatalError = "Database batch write failed: " + batchWriteError;
        }
        journal->log(QStringLiteral("scan.worker.completed"),
            QStringLiteral("candidates=%1 indexed=%2 errors=%3")
                .arg(summary.candidateImages).arg(summary.indexedImages).arg(summary.errors));
        return summary;
    }));
}

void MainWindow::chooseAndOpenImage() {
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Открыть изображение"), QString(), tr("Изображения (*.*)"));
    if (!file.isEmpty()) openExternalImage(file);
}

void MainWindow::openExternalImage(const QString& file, iep::core::PreviewAdjustments settings, int page) {
    stopSlideshow();
    journal_->log(QStringLiteral("image.open.requested"), file);
    currentAssetPath_ = std::filesystem::path(file.toStdWString());
    currentAssetId_ = 0;
    currentAssetMtimeNs_ = 0;
    if (albumCopyButton_) albumCopyButton_->setEnabled(true);
    if (albumMoveButton_) albumMoveButton_->setEnabled(false);
    if (albumAssignCategoryButton_) albumAssignCategoryButton_->setEnabled(false);
    refreshCurrentAnnotationControls();
    showImage(currentAssetPath_, settings, page);
}

void MainWindow::toggleSlideshow() {
    if (!slideshowTimer_ || closing_) return;
    if (slideshowTimer_->isActive()) {
        slideshowTimer_->stop();
        if (slideshowButton_) {
            slideshowButton_->setText(QStringLiteral("▶"));
            slideshowButton_->setToolTip(tr("Продолжить автопросмотр."));
        }
        statusBar()->showMessage(tr("Автопросмотр приостановлен."), 5000);
        return;
    }
    if (!assetList_ || !assetList_->model() || !database_) return;
    if (slideshowIds_.empty()) {
        const QString scope = settings_.value(QStringLiteral("slideshow_scope"), QStringLiteral("current")).toString();
        constexpr int maxItems = 100000;
        if (scope == QStringLiteral("selected")) {
            const auto selected = assetList_->selectionModel()->selectedRows();
            for (const auto& index : selected)
                slideshowIds_.push_back(index.data(Qt::UserRole + 1).toLongLong());
            std::sort(slideshowIds_.begin(), slideshowIds_.end());
            slideshowIds_.erase(std::unique(slideshowIds_.begin(), slideshowIds_.end()), slideshowIds_.end());
        } else {
            slideshowIds_ = database_->slideshowIds(
                scope == QStringLiteral("current") ? currentRoot_.toUtf8().toStdString() : std::string{}, maxItems + 1);
            if (!database_->lastError().empty()) {
                stopSlideshow();
                statusBar()->showMessage(tr("Ошибка чтения каталога для автопросмотра."), 6000);
                return;
            }
        }
        if (slideshowIds_.empty() || slideshowIds_.size() > maxItems) {
            stopSlideshow();
            statusBar()->showMessage(tr("Автопросмотр: пустая область или более 100 000 изображений."), 6000);
            return;
        }
        const bool random = settings_.value(QStringLiteral("slideshow_random"), false).toBool();
        if (random) {
            std::mt19937 generator(std::random_device{}());
            std::shuffle(slideshowIds_.begin(), slideshowIds_.end(), generator);
        }
        const auto current = std::find(slideshowIds_.begin(), slideshowIds_.end(), currentAssetId_);
        slideshowPosition_ = (!random && current != slideshowIds_.end())
            ? static_cast<int>(current - slideshowIds_.begin()) : -1;
    }
    slideshowTimer_->start();
    if (slideshowButton_) {
        slideshowButton_->setText(QStringLiteral("Ⅱ"));
        slideshowButton_->setToolTip(tr("Пауза автопросмотра."));
    }
    if (slideshowPosition_ < 0) advanceSlideshow();
}

void MainWindow::stopSlideshow() {
    if (slideshowTimer_) slideshowTimer_->stop();
    slideshowIds_.clear();
    slideshowPosition_ = -1;
    if (slideshowButton_) {
        slideshowButton_->setText(QStringLiteral("▶"));
        slideshowButton_->setToolTip(tr("Автопросмотр: запуск / пауза."));
    }
}

bool MainWindow::showSlideshowAsset(std::int64_t id) {
    const auto asset = database_->assetById(id);
    if (!asset) return false;
    const auto path = pathFromUtf8(asset->pathUtf8);
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) return false;
    auto* model = assetList_->model();
    // The thumbnail model is ordered by ID. Do not fetch thousands of
    // thumbnails merely to show an image outside the loaded page.
    int low = 0, high = model->rowCount();
    while (low < high) {
        const int mid = low + (high - low) / 2;
        if (model->index(mid, 0).data(Qt::UserRole + 1).toLongLong() < id) low = mid + 1;
        else high = mid;
    }
    if (low < model->rowCount()) {
        const auto index = model->index(low, 0);
        if (index.data(Qt::UserRole + 1).toLongLong() == id) {
            const bool same = assetList_->currentIndex() == index;
            assetList_->selectionModel()->setCurrentIndex(index,
                QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            if (same) showSelectedPreview();
            return true;
        }
    }
    assetList_->selectionModel()->clear();
    currentAssetPath_ = path;
    currentAssetId_ = id;
    currentAssetMtimeNs_ = asset->mtimeNs;
    showImage(path);
    if (ocrButton_) ocrButton_->setEnabled(!ocrWatcher_.isRunning());
    if (albumCopyButton_) albumCopyButton_->setEnabled(true);
    if (albumMoveButton_) albumMoveButton_->setEnabled(true);
    if (albumAssignCategoryButton_) albumAssignCategoryButton_->setEnabled(true);
    refreshCurrentAnnotationControls();
    updatePropertiesPanel();
    return true;
}

void MainWindow::advanceSlideshow() {
    if (!slideshowTimer_ || !slideshowTimer_->isActive()) return;
    const int count = static_cast<int>(slideshowIds_.size());
    const bool loop = settings_.value(QStringLiteral("slideshow_loop"), true).toBool();
    // Bound work per timer tick even if many catalogue paths are missing.
    for (int checked = 0; checked < std::min(count, 32); ++checked) {
        if (++slideshowPosition_ >= count) {
            if (!loop) break;
            slideshowPosition_ = 0;
        }
        if (showSlideshowAsset(slideshowIds_[static_cast<std::size_t>(slideshowPosition_)])) {
            statusBar()->showMessage(tr("Автопросмотр %1 / %2").arg(slideshowPosition_ + 1).arg(count), 5000);
            return;
        }
    }
    stopSlideshow();
    statusBar()->showMessage(tr("Автопросмотр завершён или файлы недоступны."), 5000);
}

void MainWindow::recognizeSelected() {
    if (closing_ || ocrWatcher_.isRunning() || scanWatcher_.isRunning() || similarityWatcher_.isRunning()) return;
    const std::int64_t assetId = currentAssetId_;
    std::int64_t indexedMtime = currentAssetMtimeNs_;
    const auto path = currentAssetPath_;
    if (path.empty() || currentPreview_.isNull()) {
        statusBar()->showMessage(tr("Выберите изображение из каталога или результата OCR-поиска."));
        return;
    }
    std::int64_t currentMtime = 0;
    if (!readModifiedNs(path, currentMtime) || (assetId > 0 && currentMtime != indexedMtime) ||
        previewSourceKey_ != iep::core::ImageDecoder::cacheKey(path)) {
        statusBar()->showMessage(tr("Файл изменился после индексации. Сначала обновите каталог."));
        return;
    }

    indexedMtime = currentMtime;
    const auto engine = ocrEngine_;
    const auto databasePath = databasePath_;
    const auto journal = journal_;
    const auto tessdataPath = pathFromQString(QCoreApplication::applicationDirPath()) / "tessdata";
    ocrCancel_ = std::make_shared<std::atomic_bool>(false);
    if (ocrButton_) ocrButton_->setEnabled(false);
    if (ocrCancelButton_) {
        ocrCancelButton_->setText(tr("Отменить OCR"));
        ocrCancelButton_->setEnabled(true);
        ocrCancelButton_->setVisible(true);
    }
    if (ocrText_) ocrText_->setPlainText(tr("Распознавание выполняется в фоновом потоке..."));
    if (recognitionDock_) recognitionDock_->show();
    statusBar()->showMessage(tr("OCR: распознавание русского и английского текста..."));

    ocrWatcher_.setFuture(QtConcurrent::run([engine, databasePath, journal, tessdataPath, cancel = ocrCancel_,
                                              path, assetId, indexedMtime, page = currentPage_]() {
        OcrTaskResult task;
        task.assetId = assetId;
        task.path = path;
        task.page = page;
        task.sourceMtime = indexedMtime;
        std::int64_t beforeMtime = 0;
        if (!readModifiedNs(path, beforeMtime) || beforeMtime != indexedMtime) {
            task.error = QStringLiteral("Файл изменился после индексации. Обновите каталог и повторите OCR.");
            return task;
        }
        if (cancel->load(std::memory_order_relaxed)) {
            task.cancelled = true;
            return task;
        }
        if (!engine->isReady() && !engine->initialize(tessdataPath, "eng+rus")) {
            task.error = QString::fromStdString(engine->lastError());
            journal->log(QStringLiteral("ocr.initialize.failed"), task.error,
                         iep::core::SessionLogLevel::Error);
            return task;
        }

        iep::core::OcrOptions options;
        options.cancel = cancel.get();
        options.dpi = 300;
        options.pageSegMode = 3;
        task.result = engine->recognizeFile(path, options, page);
        if (cancel->load(std::memory_order_relaxed)) {
            task.cancelled = true;
            return task;
        }
        if (!task.result.ok) {
            task.error = QString::fromStdString(task.result.error);
            journal->log(QStringLiteral("ocr.recognition.failed"), task.error,
                         iep::core::SessionLogLevel::Warning);
            return task;
        }

        std::int64_t afterMtime = 0;
        if (!readModifiedNs(path, afterMtime) || afterMtime != beforeMtime) {
            task.error = QStringLiteral("Файл изменился во время распознавания. Результат не сохранён.");
            return task;
        }

        if (assetId <= 0) return task;
        std::vector<iep::core::RecognitionRegionRecord> regions;
        regions.reserve(task.result.regions.size());
        for (const auto& source : task.result.regions) {
            if (cancel->load(std::memory_order_relaxed)) {
                task.cancelled = true;
                return task;
            }
            iep::core::RecognitionRegionRecord region;
            region.ordinal = source.ordinal;
            region.text = source.text;
            region.confidence = source.confidence;
            region.leftPx = source.left;
            region.topPx = source.top;
            region.widthPx = source.width;
            region.heightPx = source.height;
            regions.push_back(std::move(region));
        }

        const std::string optionsJson =
            "{\"dpi\":300,\"pageSegMode\":3,\"maxPixels\":12000000,\"collectWordRegions\":true}";
        const std::string metricsJson =
            "{\"meanConfidence\":" + std::to_string(task.result.meanConfidence) +
            ",\"regionCount\":" + std::to_string(regions.size()) + "}";
        if (cancel->load(std::memory_order_relaxed)) {
            task.cancelled = true;
            return task;
        }
        iep::core::Database writer(databasePath);
        if (!writer.open()) {
            task.persistenceError = QString::fromStdString(writer.lastError());
            journal->log(QStringLiteral("ocr.persistence.failed"), task.persistenceError,
                         iep::core::SessionLogLevel::Error);
            return task;
        }
        if (!writer.saveRecognition(assetId, indexedMtime, "Tesseract 5.5.5", "eng+rus",
                                     optionsJson, task.result.text, metricsJson, regions, page)) {
            task.persistenceError = QString::fromStdString(writer.lastError());
            journal->log(QStringLiteral("ocr.persistence.failed"), task.persistenceError,
                         iep::core::SessionLogLevel::Error);
            return task;
        }
        task.persisted = true;
        journal->log(QStringLiteral("ocr.completed"),
            QStringLiteral("asset=%1 confidence=%2 words=%3")
                .arg(assetId).arg(task.result.meanConfidence).arg(regions.size()));
        return task;
    }));
}

void MainWindow::recognizeBatch() {
    if (closing_ || ocrWatcher_.isRunning() || scanWatcher_.isRunning() ||
        similarityWatcher_.isRunning() || !assetList_ || !assetList_->selectionModel()) return;
    std::vector<iep::core::AssetRecord> sources;
    for (const auto& index : assetList_->selectionModel()->selectedIndexes()) {
        const auto id = index.data(Qt::UserRole + 1).toLongLong();
        const auto asset = database_->assetById(id);
        if (asset && asset->status == "ok" &&
            std::none_of(sources.begin(), sources.end(), [id](const auto& a){ return a.id == id; }))
            sources.push_back(*asset);
        if (sources.size() > 500) {
            statusBar()->showMessage(tr("Выберите не более 500 изображений для одного задания OCR."), 9000);
            return;
        }
    }
    if (sources.empty()) {
        statusBar()->showMessage(tr("Выберите изображения в каталоге."), 8000); return;
    }
    const auto engine = ocrEngine_;
    const auto dbPath = databasePath_;
    const auto tessdata = pathFromQString(QCoreApplication::applicationDirPath()) / "tessdata";
    ocrCancel_ = std::make_shared<std::atomic_bool>(false);
    batchOcrProgress_ = std::make_shared<std::atomic_int>(0);
    if (ocrButton_) ocrButton_->setEnabled(false);
    if (scanButton_) scanButton_->setEnabled(false);
    if (ocrCancelButton_) {
        ocrCancelButton_->setEnabled(true);
        ocrCancelButton_->setText(tr("Отменить OCR"));
        ocrCancelButton_->show();
    }
    if (progressBar_) {
        progressBar_->setRange(0, static_cast<int>(sources.size()));
        progressBar_->setValue(0);
        progressBar_->show();
    }
    batchOcrTimer_->start();
    statusBar()->showMessage(tr("Пакетное OCR: все страницы TIFF (до 200 на файл), первая страница остальных форматов."));
    ocrWatcher_.setFuture(QtConcurrent::run([sources = std::move(sources), engine, dbPath, tessdata,
        cancel = ocrCancel_, progress = batchOcrProgress_]() {
        OcrTaskResult task;
        task.batchTotal = static_cast<int>(sources.size());
        iep::core::Database writer(dbPath);
        if (!writer.open() || (!engine->isReady() && !engine->initialize(tessdata, "eng+rus"))) {
            task.error = QStringLiteral("Не удалось открыть каталог или инициализировать OCR.");
            return task;
        }
        for (const auto& source : sources) {
            if (cancel->load()) break;
            const auto path = pathFromUtf8(source.pathUtf8);
            std::int64_t mtime = 0;
            std::error_code ec;
            const auto size = std::filesystem::file_size(path, ec);
            const auto key = iep::core::ImageDecoder::cacheKey(path);
            bool complete = false;
            if (!ec && source.size >= 0 && size == static_cast<std::uintmax_t>(source.size) &&
                !key.empty() && readModifiedNs(path, mtime) && mtime == source.mtimeNs) {
                const int tiffPages = iep::core::ImageDecoder::tiffPageCount(path);
                const bool indexedTiff = source.format == "tiff" || source.extension == ".tif" ||
                    source.extension == ".tiff";
                const int pages = tiffPages > 0 ? tiffPages : (indexedTiff ? 0 : 1);
                if (pages > 0 && pages <= 200) {
                    complete = true;
                    for (int page = 0; page < pages; ++page) {
                        if (cancel->load() || key != iep::core::ImageDecoder::cacheKey(path)) {
                            complete = false; break;
                        }
                        iep::core::OcrOptions options;
                        options.cancel = cancel.get();
                        const auto result = engine->recognizeFile(path, options, page);
                        if (cancel->load() || !result.ok) { complete=false; break; }
                        std::vector<iep::core::RecognitionRegionRecord> regions;
                        regions.reserve(result.regions.size());
                        for (const auto& word : result.regions) {
                            if (cancel->load()) break;
                            iep::core::RecognitionRegionRecord row;
                            row.ordinal=word.ordinal; row.text=word.text; row.confidence=word.confidence;
                            row.leftPx=word.left; row.topPx=word.top; row.widthPx=word.width; row.heightPx=word.height;
                            regions.push_back(std::move(row));
                        }
                        const auto current = writer.assetById(source.id);
                        if (cancel->load() || !current || current->pathUtf8 != source.pathUtf8 ||
                            current->size != source.size || current->mtimeNs != source.mtimeNs ||
                            key != iep::core::ImageDecoder::cacheKey(path) ||
                            !writer.saveRecognition(source.id, source.mtimeNs, "Tesseract 5.5.5",
                                engine->languages(), R"({"dpi":300,"pageSegMode":3,"maxPixels":12000000})",
                                result.text, "{\"meanConfidence\":" + std::to_string(result.meanConfidence) + "}", regions, page)) {
                            complete=false; break;
                        }
                        ++task.batchPagesSaved;
                    }
                }
            }
            if (complete) ++task.batchSaved;
            else if (!cancel->load()) ++task.batchFailed;
            else break;
            progress->fetch_add(1);
        }
        task.cancelled = cancel->load();
        return task;
    }));
}

void MainWindow::stageQuarantineReserve() {
    if (currentAssetPath_.empty()) { statusBar()->showMessage(tr("Выберите изображение."),5000); return; }
    const auto source = currentAssetPath_;
    const auto root = QFileDialog::getExistingDirectory(this, tr("Папка резервных копий карантина"));
    if (root.isEmpty()) return;
    if (QMessageBox::question(this,tr("Резерв карантина"),
        tr("Создать проверенную копию выбранного файла? Оригинал не удаляется и остаётся в каталоге."),
        QMessageBox::Yes | QMessageBox::No,QMessageBox::No)!=QMessageBox::Yes) return;
    const auto result = iep::core::QuarantineReserve::stage(source,pathFromQString(root));
    if (result.ok)
        QMessageBox::information(this,tr("Резерв создан"),
            tr("Оригинал сохранён. Папка резерва:\n%1").arg(iep::core::ImageDecoder::toQString(result.entry)));
    else QMessageBox::warning(this,tr("Резерв не завершён"),QString::fromStdString(result.error));
}
void MainWindow::recoverQuarantineReserve() {
    const auto entry=QFileDialog::getExistingDirectory(this,tr("Незавершённая запись резерва"));
    if(entry.isEmpty())return;
    const auto original=QFileDialog::getOpenFileName(this,tr("Укажите сохранившийся оригинал для проверки"));
    if(original.isEmpty())return;
    const auto result=iep::core::QuarantineReserve::recover(pathFromQString(entry),pathFromQString(original));
    if(result.ok) QMessageBox::information(this,tr("Восстановление резерва"),tr("Манифест восстановлен. Оригинал и проверочные копии сохранены."));
    else QMessageBox::warning(this,tr("Восстановление не выполнено"),QString::fromStdString(result.error));
}
void MainWindow::restoreQuarantineReserve() {
    const auto entry = QFileDialog::getExistingDirectory(this,tr("Выберите папку записи резерва"));
    if (entry.isEmpty()) return;
    const auto destination = QFileDialog::getSaveFileName(this,tr("Восстановить в новый файл"));
    if (destination.isEmpty()) return;
    const auto result = iep::core::QuarantineReserve::restore(pathFromQString(entry),pathFromQString(destination));
    if (result.ok) QMessageBox::information(this,tr("Восстановление"),tr("Проверенная копия восстановлена. Резерв сохранён."));
    else QMessageBox::warning(this,tr("Восстановление не завершено"),QString::fromStdString(result.error));
}

void MainWindow::showIsolatedWicPreview(bool useQt) {
    if (currentAssetPath_.empty()) {
        statusBar()->showMessage(tr("Выберите изображение."), 5000); return;
    }
    const auto key = iep::core::ImageDecoder::cacheKey(currentAssetPath_);
    if (key.empty()) return;
    QTemporaryDir temporary;
    if (!temporary.isValid()) return;
    const QString output = QDir(temporary.path()).filePath(QStringLiteral("preview.rgba"));
    QDialog dialog(this);
    dialog.setWindowTitle(useQt ? tr("Qt — отдельный процесс (эксперимент)") : tr("WIC — отдельный процесс (эксперимент)"));
    dialog.resize(840, 620);
    auto* layout = new QVBoxLayout(&dialog);
    auto* label = new QLabel(tr("Декодирование первой страницы…"), &dialog);
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    layout->addWidget(label, 1);
    auto* close = new QPushButton(tr("Закрыть / отменить"), &dialog);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    layout->addWidget(close);
    QProcess worker;
    worker.setProgram(QCoreApplication::applicationFilePath());
    worker.setArguments({useQt ? QStringLiteral("--qt-preview-worker") : QStringLiteral("--wic-preview-worker"),
        iep::core::ImageDecoder::toQString(currentAssetPath_), output});
    worker.setStandardOutputFile(QProcess::nullDevice());
    worker.setStandardErrorFile(QProcess::nullDevice());
    QTimer timeout;
    timeout.setSingleShot(true);
    bool timedOut = false;
    connect(&timeout, &QTimer::timeout, &dialog, [&]() {
        timedOut = true; worker.kill();
        label->setText(tr("Превышено время декодирования (15 секунд)."));
    });
    connect(&worker, &QProcess::errorOccurred, &dialog, [&](QProcess::ProcessError) {
        if (!timedOut) label->setText(tr("Процесс декодирования не удалось запустить или он аварийно завершился."));
    });
    connect(&worker, qOverload<int,QProcess::ExitStatus>(&QProcess::finished), &dialog,
        [&](int code, QProcess::ExitStatus status) {
        timeout.stop();
        if (timedOut) return;
        if (status != QProcess::NormalExit || code != 0 ||
            key != iep::core::ImageDecoder::cacheKey(currentAssetPath_)) {
            label->setText(tr("Декодирование не выполнено, Job Object недоступен или файл изменился.")); return;
        }
        QFile file(output);
        if (!file.open(QIODevice::ReadOnly) || file.size() < 12 || file.size() > 12+2048ll*2048ll*4) {
            label->setText(tr("Некорректный ответ процесса.")); return;
        }
        QDataStream stream(&file);
        stream.setByteOrder(QDataStream::LittleEndian);
        quint32 magic=0, width=0, height=0;
        stream >> magic >> width >> height;
        if (stream.status()!=QDataStream::Ok || magic!=0x31504549 || !width || !height ||
            width>2048 || height>2048 || file.size()!=12+4ll*width*height) {
            label->setText(tr("Некорректные размеры ответа.")); return;
        }
        QImage image(static_cast<int>(width), static_cast<int>(height), QImage::Format_RGBA8888);
        if (image.isNull() || file.read(reinterpret_cast<char*>(image.bits()), image.sizeInBytes()) != image.sizeInBytes()) {
            label->setText(tr("Не удалось прочитать ответ.")); return;
        }
        label->setPixmap(QPixmap::fromImage(image.scaled(800, 520, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    });
    timeout.start(15000);
    worker.start();
    dialog.exec();
    timeout.stop();
    if (worker.state()!=QProcess::NotRunning) { worker.kill(); worker.waitForFinished(2000); }
}

void MainWindow::rehashCatalogue() {
    if (closing_ || scanWatcher_.isRunning() || similarityWatcher_.isRunning() || ocrWatcher_.isRunning()) return;
    const auto total = database_->assetCount();
    if (total <= 0 || total > 1000000) {
        statusBar()->showMessage(tr("Для полного хеширования требуется каталог от 1 до 1 000 000 файлов."),9000); return;
    }
    similarityCancel_ = std::make_shared<std::atomic_bool>(false);
    similarityProgress_ = std::make_shared<std::atomic_int>(0);
    const auto cancel = similarityCancel_;
    const auto progress = similarityProgress_;
    similarityProgressDialog_ = new QProgressDialog(tr("Повторное вычисление SHA-256 всех файлов..."),
        tr("Отмена"), 0, static_cast<int>(total), this);
    similarityProgressDialog_->setWindowModality(Qt::WindowModal);
    similarityProgressDialog_->setMinimumDuration(0);
    similarityProgressDialog_->setAutoClose(false);
    similarityProgressDialog_->setAutoReset(false);
    connect(similarityProgressDialog_, &QProgressDialog::canceled, this, [cancel]{cancel->store(true);});
    similarityProgressDialog_->show();
    similarityProgressTimer_->start();
    if (scanButton_) scanButton_->setEnabled(false);
    if (albumSimilarButton_) albumSimilarButton_->setEnabled(false);
    const auto dbPath = databasePath_;
    similarityWatcher_.setFuture(QtConcurrent::run([dbPath,cancel,progress,total] {
        SimilarityTaskResult task; task.globalRehash=true; task.total=static_cast<int>(total);
        iep::core::Database db(dbPath);
        if (!db.open()) {task.error=db.lastError(); return task;}
        std::map<std::pair<std::string,std::int64_t>,std::int64_t> counts;
        std::int64_t cursor=0;
        while (!cancel->load()) {
            auto page=db.listAssetsAfterIdForHashing(cursor,256);
            if (!db.lastError().empty()) {task.error=db.lastError(); break;}
            if (page.empty()) break;
            std::vector<iep::core::AssetHashUpdate> batch;
            batch.reserve(page.size());
            for (const auto& item:page) {
                if (cancel->load()) break;
                if (task.processed>=task.total) {task.error="Catalogue changed during hashing."; break;}
                cursor=item.id;
                ++task.processed; progress->store(task.processed);
                const auto path=pathFromUtf8(item.pathUtf8);
                std::int64_t mtime=0; std::error_code ec;
                const auto size=std::filesystem::file_size(path,ec);
                const auto key=iep::core::ImageDecoder::cacheKey(path);
                if (ec || item.size<0 || size!=static_cast<std::uintmax_t>(item.size) ||
                    key.empty() || !readModifiedNs(path,mtime) || mtime!=item.mtimeNs) {++task.errors;continue;}
                const auto hash=iep::core::ImageSimilarity::compute(path,false,cancel.get());
                if (cancel->load()) break;
                if (!hash.sha256Ok || key!=iep::core::ImageDecoder::cacheKey(path)) {++task.errors;continue;}
                const auto current=db.assetById(item.id);
                if (!current || current->pathUtf8!=item.pathUtf8 || current->size!=item.size ||
                    current->mtimeNs!=item.mtimeNs) {++task.errors;continue;}
                batch.push_back({item.id,item.mtimeNs,hash.sha256,{},{},item.size,item.pathUtf8});
            }
            if (!batch.empty()) {
                // Atomic batch; if a guarded row changed, retry entries individually.
                if (db.updateAssetHashes(batch)) {
                    for (const auto& update:batch) ++counts[{update.sha256,update.expectedSize}];
                } else {
                    for (const auto& update:batch) {
                        if (db.updateAssetHashes({update})) ++counts[{update.sha256,update.expectedSize}];
                        else ++task.errors;
                    }
                }
            }
            if (!task.error.empty()) break;
        }
        task.cancelled=cancel->load();
        for (const auto& [key,count]:counts) if (count>1) task.freshGroups.push_back({key.first,key.second,count});
        std::sort(task.freshGroups.begin(),task.freshGroups.end(),[](const auto& a,const auto& b){
            return a.count!=b.count ? a.count>b.count : a.sha256<b.sha256;
        });
        task.exactCount=static_cast<int>(task.freshGroups.size());
        if (task.freshGroups.size()>500) task.freshGroups.resize(500);
        return task;
    }));
}

void MainWindow::showCachedVisualGroups() {
    if (closing_ || scanWatcher_.isRunning() || similarityWatcher_.isRunning() || ocrWatcher_.isRunning()) return;
    // Never silently report a truncated catalogue as a global grouping.
    constexpr int maximum = 1000;
    const auto assets = database_->listAssetsAfterIdForHashing(0, maximum + 1);
    if (!database_->lastError().empty() || assets.size() > maximum) {
        QMessageBox::information(this, tr("Группы похожих изображений"),
            tr("Отчёт пока поддерживает каталоги до 1000 записей. Большой каталог не был обработан."));
        return;
    }
    const int threshold = albumSimilaritySpin_ ? albumSimilaritySpin_->value() : 88;
    const auto groups = iep::core::ImageSimilarity::cachedVisualGroups(assets, threshold);
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("IEPCachedVisualGroupsDialog"));
    dialog.setWindowTitle(tr("Визуальные группы — кэш каталога"));
    dialog.resize(950, 650);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(tr("Порог %1%. Связные группы: не каждая пара внутри группы обязана "
        "достигать порога. Используются только сохранённые pHash/dHash; файлы не перепроверяются и не удаляются. "
        "Записей без корректных визуальных хэшей: %2.").arg(threshold).arg(groups.skipped), &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* tree = new QTreeWidget(&dialog);
    tree->setHeaderLabels({tr("Группа / файл"), tr("Путь")});
    int ordinal = 0;
    for (const auto& group : groups.members) {
        auto* parent = new QTreeWidgetItem(tree, {tr("Группа %1 (%2)").arg(++ordinal).arg(group.size()), QString()});
        for (const auto index : group) {
            const auto& asset = assets[index];
            new QTreeWidgetItem(parent, {QString::fromUtf8(asset.nameUtf8.data(), static_cast<qsizetype>(asset.nameUtf8.size())),
                QString::fromUtf8(asset.pathUtf8.data(), static_cast<qsizetype>(asset.pathUtf8.size()))});
        }
    }
    layout->addWidget(tree, 1);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(close);
    dialog.exec();
}

void MainWindow::showCachedDuplicateGroups() {
    if (scanWatcher_.isRunning() || similarityWatcher_.isRunning()) return;
    const auto groups = database_->cachedDuplicateGroups(200);
    if (!database_->lastError().empty()) {
        statusBar()->showMessage(tr("Ошибка отчёта дубликатов."), 8000); return;
    }
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Группы точных дубликатов — кэш каталога"));
    dialog.resize(800, 500);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(tr("До 200 групп по сохранённым SHA-256 и размеру. "
        "Неиндексированные хэши не учитываются. Это отчёт, не проверка файлов и не удаление."), &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* tree = new QTreeWidget(&dialog);
    tree->setHeaderLabels({tr("SHA-256"), tr("Размер, байт"), tr("Файлов")});
    for (const auto& group : groups)
        new QTreeWidgetItem(tree, {QString::fromStdString(group.sha256),
            QString::number(group.size), QString::number(group.count)});
    layout->addWidget(tree);
    auto* close = new QPushButton(tr("Закрыть"), &dialog);
    connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addWidget(close);
    dialog.exec();
}

void MainWindow::applyOcrResult(const OcrTaskResult& result) {
    if (ocrCancelButton_) {
        ocrCancelButton_->setVisible(false);
        ocrCancelButton_->setEnabled(true);
        ocrCancelButton_->setText(tr("Отменить OCR"));
    }
    ocrCancel_.reset();
    if (result.batchTotal > 0) {
        batchOcrTimer_->stop();
        batchOcrProgress_.reset();
        if (progressBar_) progressBar_->hide();
        if (scanButton_) scanButton_->setEnabled(true);
        if (ocrButton_) ocrButton_->setEnabled(!currentPreview_.isNull());
        statusBar()->showMessage(tr("Пакетное OCR: сохранено %1, ошибок %2, не обработано %3 из %4. Страниц сохранено: %5. %6")
            .arg(result.batchSaved).arg(result.batchFailed)
            .arg(result.batchTotal - result.batchSaved - result.batchFailed).arg(result.batchTotal)
            .arg(result.batchPagesSaved)
            .arg(result.error.isEmpty() ? (result.cancelled ? tr("Отменено.") : tr("Завершено.")) : result.error), 15000);
        return;
    }
    if (ocrButton_) ocrButton_->setEnabled(!currentPreview_.isNull() && !ocrWatcher_.isRunning());
    if (result.cancelled) {
        if (ocrText_) ocrText_->setPlainText(tr("Распознавание отменено. Результат не сохранён."));
        statusBar()->showMessage(tr("OCR отменён пользователем. Результат не сохранён."), 8000);
        journal_->log(QStringLiteral("ocr.cancelled"), QStringLiteral("asset=%1").arg(result.assetId),
                      iep::core::SessionLogLevel::Info);
        return;
    }
    const bool stillSelected = result.path == currentAssetPath_ && result.page == currentPage_;
    if (!result.error.isEmpty()) {
        if (stillSelected) ocrText_->setPlainText(tr("Ошибка OCR: %1").arg(result.error));
        statusBar()->showMessage(tr("Распознавание не завершено: %1").arg(result.error), 15000);
        journal_->log(QStringLiteral("ocr.ui.failed"), result.error,
                      iep::core::SessionLogLevel::Warning);
        return;
    }
    const QString recognized = QString::fromUtf8(
        result.result.text.data(), static_cast<qsizetype>(result.result.text.size()));
    const QString displayText = recognized.trimmed().isEmpty()
        ? tr("Текст не обнаружен.") : recognized;
    if (stillSelected && ocrText_) ocrText_->setPlainText(displayText);
    if (recognitionTree_) {
        for (int i = recognitionTree_->topLevelItemCount() - 1; i >= 0; --i) {
            auto* existing = recognitionTree_->topLevelItem(i);
            if (existing->data(0, Qt::UserRole).toString() == iep::core::ImageDecoder::toQString(result.path) &&
                existing->data(0, Qt::UserRole + 3).toInt() == result.page)
                delete recognitionTree_->takeTopLevelItem(i);
        }
        const QString path = iep::core::ImageDecoder::toQString(result.path);
        auto* row = new QTreeWidgetItem(recognitionTree_, QStringList{
            QFileInfo(path).fileName() + (result.page ? tr(" · стр. %1").arg(result.page + 1) : QString()),
            QString::number(result.result.regions.size()),
            displayText.left(320).replace(QChar::LineFeed, QChar::Space)
        });
        row->setData(0, Qt::UserRole, path);
        row->setData(0, Qt::UserRole + 1, QVariant::fromValue<qlonglong>(result.assetId));
        row->setData(0, Qt::UserRole + 2, QVariant::fromValue<qlonglong>(result.sourceMtime));
        row->setData(0, Qt::UserRole + 3, result.page);
        row->setToolTip(2, displayText);
        recognitionTree_->setCurrentItem(row);
        if (recognitionDock_) recognitionDock_->show();
    }
    const QString indexStatus = result.persisted
        ? tr("сохранено в поисковый индекс")
        : (result.persistenceError.isEmpty()
            ? tr("текст доступен в панели текущего сеанса")
            : tr("индекс не обновлён: %1").arg(result.persistenceError));
    statusBar()->showMessage(
        tr("OCR завершён · уверенность %1% · слов: %2 · %3")
            .arg(result.result.meanConfidence)
            .arg(result.result.regions.size())
            .arg(indexStatus),
        15000);
    journal_->log(QStringLiteral("ocr.ui.displayed"),
        QStringLiteral("confidence=%1 persisted=%2")
            .arg(result.result.meanConfidence).arg(result.persisted));
}

void MainWindow::searchOcr() {
    const QString query = ocrSearchInput_->text().trimmed();
    if (query.isEmpty()) {
        statusBar()->showMessage(tr("Введите фразу для поиска по OCR."));
        return;
    }
    const auto results = database_->searchRecognition(query.toUtf8().toStdString(), 200);
    if (results.empty()) {
        const std::string error = database_->lastError();
        statusBar()->showMessage(error.empty()
            ? tr("По фразе «%1» совпадений не найдено.").arg(query)
            : tr("Ошибка OCR-поиска: %1").arg(QString::fromStdString(error)), 12000);
        journal_->log(QStringLiteral("ocr.search.empty"), query);
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Результаты поиска по распознанному тексту"));
    dialog.resize(820, 520);
    auto* layout = new QVBoxLayout(&dialog);
    auto* summary = new QLabel(tr("Найдено совпадений: %1. Дважды щёлкните результат, чтобы открыть изображение.")
                                   .arg(results.size()), &dialog);
    auto* list = new QListWidget(&dialog);
    std::size_t displayedResults = 0;
    for (const auto& result : results) {
        const QString name = QString::fromUtf8(result.nameUtf8.data(),
                                                static_cast<qsizetype>(result.nameUtf8.size()));
        const QString snippet = QString::fromUtf8(result.snippet.data(),
                                                   static_cast<qsizetype>(result.snippet.size()));
        const QString path = QString::fromUtf8(result.pathUtf8.data(),
                                                static_cast<qsizetype>(result.pathUtf8.size()));
        std::int64_t currentMtime = 0;
        if (!readModifiedNs(pathFromQString(path), currentMtime) ||
            currentMtime != result.sourceMtimeNs) {
            continue;
        }
        auto* item = new QListWidgetItem(name + tr(" · стр. %1").arg(result.page + 1) + QStringLiteral("\n") + snippet, list);
        item->setData(Qt::UserRole + 3, result.page);
        item->setData(Qt::UserRole, path);
        item->setData(Qt::UserRole + 1, QVariant::fromValue<qlonglong>(result.assetId));
        item->setData(Qt::UserRole + 2, QVariant::fromValue<qlonglong>(result.sourceMtimeNs));
        item->setToolTip(path);
        ++displayedResults;
    }
    if (displayedResults == 0) {
        statusBar()->showMessage(tr("Найденные OCR-записи устарели или файлы недоступны. Обновите каталог и повторите поиск."), 12000);
        journal_->log(QStringLiteral("ocr.search.stale_results"), query);
        return;
    }
    summary->setText(tr("Найдено актуальных совпадений: %1. Дважды щёлкните результат, чтобы открыть изображение.")
                         .arg(displayedResults));
    auto* closeButton = new QPushButton(tr("Закрыть"), &dialog);
    layout->addWidget(summary);
    layout->addWidget(list, 1);
    layout->addWidget(closeButton);
    connect(list, &QListWidget::itemDoubleClicked, &dialog,
            [this, &dialog](QListWidgetItem* item) {
                const QString path = item->data(Qt::UserRole).toString();
                currentAssetPath_ = pathFromQString(path);
                currentAssetId_ = item->data(Qt::UserRole + 1).toLongLong();
                currentAssetMtimeNs_ = item->data(Qt::UserRole + 2).toLongLong();
                const int page = item->data(Qt::UserRole + 3).toInt();
                dialog.accept();
                showImage(currentAssetPath_, {}, page);
                if (ocrButton_) ocrButton_->setEnabled(currentAssetId_ > 0 && !ocrWatcher_.isRunning());
                if (albumCopyButton_) albumCopyButton_->setEnabled(true);
                if (albumMoveButton_) albumMoveButton_->setEnabled(false);
                if (albumAssignCategoryButton_) albumAssignCategoryButton_->setEnabled(currentAssetId_ > 0);
                refreshCurrentAnnotationControls();
                updatePropertiesPanel();
            });
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    journal_->log(QStringLiteral("ocr.search.completed"),
                  QStringLiteral("query=%1 results=%2").arg(query).arg(results.size()));
    dialog.exec();
}

void MainWindow::findSimilarImages(SimilaritySearchMode mode) {
    if (!database_ || currentAssetPath_.empty() || !albumSimilaritySpin_) {
        QMessageBox::information(this, tr("Поиск дубликатов"),
                                 tr("Сначала выберите изображение для сравнения."));
        return;
    }
    if (scanWatcher_.isRunning() || similarityWatcher_.isRunning() || ocrWatcher_.isRunning()) {
        statusBar()->showMessage(tr("Другая фоновая операция ещё выполняется."), 4000);
        return;
    }

    std::int64_t referenceMtimeNs = 0;
    if (!readModifiedNs(currentAssetPath_, referenceMtimeNs)) {
        QMessageBox::warning(this, tr("Поиск дубликатов"),
                             tr("Не удалось прочитать время изменения выбранного файла."));
        return;
    }
    std::int64_t referenceAssetId = currentAssetId_;
    if (referenceAssetId > 0) {
        const auto indexed = database_->assetById(referenceAssetId);
        if (!indexed || indexed->pathUtf8 != pathUtf8(currentAssetPath_)) {
            referenceAssetId = 0;
            currentAssetId_ = 0;
        } else if (indexed->mtimeNs != referenceMtimeNs) {
            QMessageBox::warning(this, tr("Поиск дубликатов"),
                tr("Файл изменился после индексирования. Сначала обновите каталог, затем повторите поиск."));
            return;
        }
    }

    const std::filesystem::path referencePath = currentAssetPath_;
    const std::string referencePathUtf8 = pathUtf8(referencePath);
    const int threshold = albumSimilaritySpin_->value();
    const bool includePerceptual = mode != SimilaritySearchMode::ExactOnly;
    const std::int64_t assetCount = database_->assetCount();
    const int progressMaximum = std::max(1, static_cast<int>(
        std::min<std::int64_t>(assetCount + 1, std::numeric_limits<int>::max())));

    similarityCancel_ = std::make_shared<std::atomic_bool>(false);
    similarityProgress_ = std::make_shared<std::atomic_int>(0);
    const auto cancel = similarityCancel_;
    const auto progress = similarityProgress_;
    const QString progressText = mode == SimilaritySearchMode::ExactOnly
        ? tr("Вычисление SHA-256 для поиска точных копий...")
        : tr("Вычисление SHA-256 и визуальных хэшей для библиотеки...");
    similarityProgressDialog_ = new QProgressDialog(
        progressText,
        tr("Отмена"), 0, progressMaximum, this);
    similarityProgressDialog_->setWindowTitle(tr("Поиск дубликатов и похожих изображений"));
    similarityProgressDialog_->setWindowModality(Qt::WindowModal);
    similarityProgressDialog_->setMinimumDuration(0);
    similarityProgressDialog_->setAutoClose(false);
    similarityProgressDialog_->setAutoReset(false);
    connect(similarityProgressDialog_, &QProgressDialog::canceled, this, [cancel]() {
        cancel->store(true, std::memory_order_relaxed);
    });
    similarityProgressDialog_->show();
    if (similarityProgressTimer_) similarityProgressTimer_->start();
    if (scanButton_) scanButton_->setEnabled(false);
    if (albumSimilarButton_) albumSimilarButton_->setEnabled(false);
    statusBar()->showMessage(tr("Поиск точных дубликатов и визуально похожих изображений..."));

    auto* database = database_.get();
    similarityWatcher_.setFuture(QtConcurrent::run(
        [database, referencePath, referencePathUtf8, referenceAssetId, referenceMtimeNs,
         threshold, mode, includePerceptual, progressMaximum, cancel, progress]() {
            SimilarityTaskResult task;
            task.mode = mode;
            task.total = progressMaximum;
            std::vector<iep::core::AssetHashUpdate> pending;
            pending.reserve(100);
            const auto flushPending = [&]() {
                if (pending.empty()) return;
                if (!database->updateAssetHashes(pending)) ++task.errors;
                pending.clear();
            };

            std::int64_t referenceMtimeBefore = 0;
            if (!readModifiedNs(referencePath, referenceMtimeBefore) ||
                referenceMtimeBefore != referenceMtimeNs) {
                task.error = "The reference image changed before hashing started.";
                return task;
            }
            const auto referenceHash = iep::core::ImageSimilarity::compute(referencePath, includePerceptual, cancel.get());
            if (cancel->load(std::memory_order_relaxed)) {
                task.cancelled = true;
                return task;
            }
            std::int64_t referenceMtimeAfter = 0;
            if (!referenceHash.sha256Ok) {
                task.error = referenceHash.error.empty()
                    ? "Cannot calculate SHA-256 for the reference image."
                    : referenceHash.error;
                return task;
            }
            if (!readModifiedNs(referencePath, referenceMtimeAfter) ||
                referenceMtimeAfter != referenceMtimeNs) {
                task.error = "The reference image changed while it was being hashed.";
                return task;
            }
            if (referenceAssetId > 0) {
                pending.push_back({referenceAssetId, referenceMtimeNs, referenceHash.sha256,
                                   referenceHash.perceptualOk ? referenceHash.phash : std::string{},
                                   referenceHash.perceptualOk ? referenceHash.dhash : std::string{}});
            }
            int processed = 1;
            progress->store(processed, std::memory_order_relaxed);

            std::int64_t lastId = 0;
            while (!cancel->load(std::memory_order_relaxed)) {
                auto page = database->listAssetsAfterIdForHashing(lastId, 500);
                if (page.empty()) break;
                for (auto& asset : page) {
                    lastId = asset.id;
                    if (cancel->load(std::memory_order_relaxed)) break;
                    ++processed;
                    progress->store(std::min(processed, progressMaximum), std::memory_order_relaxed);
                    if (asset.id == referenceAssetId || asset.pathUtf8 == referencePathUtf8) continue;

                    const std::filesystem::path assetPath = pathFromUtf8(asset.pathUtf8);
                    std::int64_t actualMtimeBefore = 0;
                    if (!readModifiedNs(assetPath, actualMtimeBefore) ||
                        actualMtimeBefore != asset.mtimeNs) {
                        ++task.errors;
                        continue;
                    }

                    if (asset.sha256.empty() ||
                        (includePerceptual && (asset.phash.empty() || asset.dhash.empty()))) {
                        const auto hash = iep::core::ImageSimilarity::compute(assetPath, includePerceptual, cancel.get());
                        if (cancel->load(std::memory_order_relaxed)) break;
                        if (!hash.sha256Ok) {
                            ++task.errors;
                            continue;
                        }
                        std::int64_t actualMtimeAfter = 0;
                        if (!readModifiedNs(assetPath, actualMtimeAfter) ||
                            actualMtimeAfter != asset.mtimeNs) {
                            ++task.errors;
                            continue;
                        }
                        asset.sha256 = hash.sha256;
                        if (includePerceptual) {
                            asset.phash = hash.perceptualOk ? hash.phash : std::string{};
                            asset.dhash = hash.perceptualOk ? hash.dhash : std::string{};
                        }
                        pending.push_back({asset.id, asset.mtimeNs, asset.sha256,
                                           includePerceptual ? asset.phash : std::string{},
                                           includePerceptual ? asset.dhash : std::string{}});
                    }

                    const bool exactMatch = !asset.sha256.empty() &&
                                            asset.sha256 == referenceHash.sha256;
                    if (exactMatch) {
                        if (mode != SimilaritySearchMode::VisualOnly) {
                            ++task.exactCount;
                            if (task.exactMatches.size() < 500)
                                task.exactMatches.push_back({asset, 100, true});
                        }
                    } else if (mode != SimilaritySearchMode::ExactOnly &&
                               referenceHash.perceptualOk &&
                               !asset.phash.empty() && !asset.dhash.empty()) {
                        const int score = iep::core::ImageSimilarity::similarityPercent(
                            referenceHash.phash, referenceHash.dhash, asset.phash, asset.dhash);
                        if (score >= threshold) {
                            ++task.similarCount;
                            if (task.similarMatches.size() < 500)
                                task.similarMatches.push_back({asset, score, false});
                        }
                    }
                    if (pending.size() >= 100) flushPending();
                }
                if (cancel->load(std::memory_order_relaxed) || page.size() < 500) break;
            }
            flushPending();
            task.processed = processed;
            task.cancelled = cancel->load(std::memory_order_relaxed);
            std::sort(task.exactMatches.begin(), task.exactMatches.end(),
                [](const SimilarityMatch& left, const SimilarityMatch& right) {
                    return left.asset.nameUtf8 < right.asset.nameUtf8;
                });
            std::sort(task.similarMatches.begin(), task.similarMatches.end(),
                [](const SimilarityMatch& left, const SimilarityMatch& right) {
                    return left.score > right.score;
                });
            return task;
        }));
}

void MainWindow::applySimilaritySearchResult(const SimilarityTaskResult& result) {
    if (result.globalRehash) {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Свежие группы SHA-256"));
        dialog.resize(850,520);
        auto* layout=new QVBoxLayout(&dialog);
        auto* label=new QLabel(tr("Обработано %1 из %2; ошибок %3; групп %4 (показано до 500). %5 %6. "
            "Только хэши текущего прохода, не гарантия неизменности файлов после проверки.")
            .arg(result.processed).arg(result.total).arg(result.errors).arg(result.exactCount)
            .arg(result.cancelled ? tr("Отменено.") : QString())
            .arg(QString::fromStdString(result.error)),&dialog);
        label->setWordWrap(true); layout->addWidget(label);
        auto* tree=new QTreeWidget(&dialog);
        tree->setHeaderLabels({tr("SHA-256"),tr("Размер"),tr("Файлов")});
        for(const auto& group:result.freshGroups)
            new QTreeWidgetItem(tree,{QString::fromStdString(group.sha256),QString::number(group.size),QString::number(group.count)});
        layout->addWidget(tree);
        auto* close=new QPushButton(tr("Закрыть"),&dialog);
        connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
        layout->addWidget(close); dialog.exec(); return;
    }
    if (!result.error.empty()) {
        QMessageBox::warning(this, tr("Поиск дубликатов"),
                             QString::fromStdString(result.error));
        statusBar()->showMessage(tr("Поиск не выполнен."), 5000);
        return;
    }

    const bool english = settings_.value(QStringLiteral("language"), QStringLiteral("ru")).toString()
                             .compare(QStringLiteral("en"), Qt::CaseInsensitive) == 0;
    QString summary = english
        ? QStringLiteral("Processed %1 of %2 files. Exact duplicates: %3. Similar images: %4 (threshold %5%). Skipped/changed files: %6.")
              .arg(result.processed).arg(result.total).arg(result.exactCount)
              .arg(result.similarCount).arg(albumSimilaritySpin_ ? albumSimilaritySpin_->value() : 88)
              .arg(result.errors)
        : QStringLiteral("Проверено %1 из %2 файлов. Точных дубликатов: %3. Похожих изображений: %4 (порог %5%). Пропущено/изменено файлов: %6.")
              .arg(result.processed).arg(result.total).arg(result.exactCount)
              .arg(result.similarCount).arg(albumSimilaritySpin_ ? albumSimilaritySpin_->value() : 88)
              .arg(result.errors);
    if (result.cancelled)
        summary += english ? QStringLiteral(" Search cancelled; partial results are shown.")
                           : QStringLiteral(" Поиск отменён; показаны частичные результаты.");
    if (result.exactCount > static_cast<int>(result.exactMatches.size()) ||
        result.similarCount > static_cast<int>(result.similarMatches.size()))
        summary += english ? QStringLiteral(" Display is limited to 500 results per category.")
                           : QStringLiteral(" Отображение ограничено 500 результатами в каждой категории.");

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("IEPSimilarityResultsDialog"));
    QString dialogTitle;
    if (result.mode == SimilaritySearchMode::ExactOnly)
        dialogTitle = english ? QStringLiteral("Exact duplicate results")
                              : QStringLiteral("Точные дубликаты");
    else if (result.mode == SimilaritySearchMode::VisualOnly)
        dialogTitle = english ? QStringLiteral("Visual similarity results")
                              : QStringLiteral("Визуально похожие изображения");
    else
        dialogTitle = english ? QStringLiteral("Duplicate and visual similarity results")
                              : QStringLiteral("Результаты поиска дубликатов и похожих изображений");
    dialog.setWindowTitle(dialogTitle);
    dialog.resize(900, 580);
    auto* layout = new QVBoxLayout(&dialog);
    auto* summaryLabel = new QLabel(summary, &dialog);
    summaryLabel->setWordWrap(true);
    layout->addWidget(summaryLabel);

    auto* resultsList = new QListWidget(&dialog);
    resultsList->setObjectName(QStringLiteral("IEPSimilarityResults"));
    const auto addMatch = [resultsList, english](const SimilarityMatch& match) {
        const QString name = QString::fromUtf8(match.asset.nameUtf8.data(),
                                                static_cast<qsizetype>(match.asset.nameUtf8.size()));
        const QString label = match.exact
            ? (english ? QStringLiteral("Exact duplicate · 100% · %1").arg(name)
                       : QStringLiteral("Точный дубликат · 100% · %1").arg(name))
            : (english ? QStringLiteral("Similarity %1% · %2").arg(match.score).arg(name)
                       : QStringLiteral("Сходство %1% · %2").arg(match.score).arg(name));
        auto* item = new QListWidgetItem(label, resultsList);
        const QString path = iep::core::ImageDecoder::toQString(pathFromUtf8(match.asset.pathUtf8));
        item->setToolTip(path);
        item->setData(Qt::UserRole, QString::fromUtf8(match.asset.pathUtf8.data(),
                                                      static_cast<qsizetype>(match.asset.pathUtf8.size())));
        item->setData(Qt::UserRole + 1, QVariant::fromValue<qlonglong>(match.asset.id));
        item->setData(Qt::UserRole + 2, QVariant::fromValue<qlonglong>(match.asset.mtimeNs));
    };
    if (result.mode != SimilaritySearchMode::VisualOnly)
        for (const auto& match : result.exactMatches) addMatch(match);
    if (result.mode != SimilaritySearchMode::ExactOnly)
        for (const auto& match : result.similarMatches) addMatch(match);
    if (resultsList->count() == 0) {
        new QListWidgetItem(english ? QStringLiteral("No duplicates or similar images found.")
                                    : QStringLiteral("Дубликаты и похожие изображения не найдены."),
                            resultsList);
    }
    layout->addWidget(resultsList, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    connect(resultsList, &QListWidget::itemDoubleClicked, &dialog,
        [this, &dialog](QListWidgetItem* item) {
            if (item == nullptr || !item->data(Qt::UserRole).isValid()) return;
            const auto path = pathFromUtf8(item->data(Qt::UserRole).toString().toUtf8().toStdString());
            currentAssetPath_ = path;
            currentAssetId_ = item->data(Qt::UserRole + 1).toLongLong();
            currentAssetMtimeNs_ = item->data(Qt::UserRole + 2).toLongLong();
            showImage(path);
            updatePropertiesPanel();
            dialog.accept();
        });
    dialog.exec();
    statusBar()->showMessage(summary, 8000);
}

namespace {
// Proportional scroll synchronization also works when panes differ in size.
// Guard the synchronization callback, not scrollbar signals: QScrollArea
// must still receive valueChanged to move the actual viewport.
void linkCompareScrollbars(const std::vector<QScrollArea*>& panes, QCheckBox* enabled, QObject* context) {
    const auto updating = std::make_shared<bool>(false);
    for (auto* source : panes) {
        for (const bool horizontal : {true, false}) {
            auto* bar = horizontal ? source->horizontalScrollBar() : source->verticalScrollBar();
            QObject::connect(bar, &QScrollBar::valueChanged, context,
                [panes, source, bar, horizontal, enabled, updating](int value) {
                    if (*updating || !enabled->isChecked() || bar->maximum() <= bar->minimum()) return;
                    const QScopedValueRollback<bool> guard(*updating, true);
                    const double fraction = static_cast<double>(value - bar->minimum()) /
                        (bar->maximum() - bar->minimum());
                    for (auto* peer : panes) {
                        if (peer == source) continue;
                        auto* target = horizontal ? peer->horizontalScrollBar() : peer->verticalScrollBar();
                        target->setValue(target->minimum() + static_cast<int>(std::lround(
                            fraction * (target->maximum() - target->minimum()))));
                    }
                });
        }
    }
}
} // namespace

void MainWindow::compareSelectedImages() {
    if (!assetList_ || !assetList_->selectionModel()) return;
    QModelIndexList selected = assetList_->selectionModel()->selectedRows();
    if (selected.size() < 2 || selected.size() > 4) {
        QMessageBox::information(this, tr("Сравнение изображений"),
            tr("Выберите от двух до четырёх изображений в панели миниатюр. Для выбора нескольких файлов используйте Ctrl или Shift."));
        return;
    }
    std::sort(selected.begin(), selected.end(),
        [](const QModelIndex& left, const QModelIndex& right) { return left.row() < right.row(); });
    if (selected.size() > 2) {
        std::vector<QImage> images;
        QStringList names;
        for (const auto& index : selected) {
            const auto preview = iep::core::ImageDecoder::decodePreview(
                pathFromQString(index.data(Qt::UserRole).toString()), QSize(1200, 1200));
            if (!preview.ok()) {
                QMessageBox::warning(this, tr("Сравнение изображений"),
                    tr("Не удалось открыть %1: %2").arg(index.data(Qt::DisplayRole).toString(), preview.error));
                return;
            }
            images.push_back(preview.image);
            names.push_back(index.data(Qt::DisplayRole).toString());
        }
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("IEPMultiCompareDialog"));
        dialog.setWindowTitle(tr("Сравнение 3–4 изображений"));
        dialog.resize(1250, 850);
        auto* layout = new QVBoxLayout(&dialog);
        auto* zoom = new QSlider(Qt::Horizontal, &dialog);
        zoom->setObjectName(QStringLiteral("IEPMultiCompareZoom"));
        zoom->setRange(25, 200);
        zoom->setValue(50);
        layout->addWidget(new QLabel(tr("Общий масштаб (%)"), &dialog));
        layout->addWidget(zoom);
        auto* sync = new QCheckBox(tr("Синхронная прокрутка"), &dialog);
        sync->setObjectName(QStringLiteral("IEPMultiCompareSync"));
        sync->setChecked(true);
        layout->addWidget(sync);
        auto* grid = new QGridLayout();
        std::vector<QLabel*> labels;
        std::vector<QScrollArea*> scrolls;
        for (int i = 0; i < static_cast<int>(images.size()); ++i) {
            auto* panel = new QWidget(&dialog);
            auto* column = new QVBoxLayout(panel);
            auto* name = new QLabel(names.at(i), panel);
            name->setTextFormat(Qt::PlainText);
            column->addWidget(name);
            auto* scroll = new QScrollArea(panel);
            scroll->setObjectName(QStringLiteral("IEPMultiCompareScroll%1").arg(i));
            scroll->setWidgetResizable(false);
            scroll->setAlignment(Qt::AlignCenter);
            scrolls.push_back(scroll);
            auto* label = new QLabel();
            label->setObjectName(QStringLiteral("IEPMultiCompareImage%1").arg(i));
            scroll->setWidget(label);
            column->addWidget(scroll, 1);
            grid->addWidget(panel, i / 2, i % 2);
            labels.push_back(label);
        }
        layout->addLayout(grid, 1);
        linkCompareScrollbars(scrolls, sync, &dialog);
        const auto render = [&]() {
            for (std::size_t i = 0; i < images.size(); ++i) {
                const QSize size(std::max(1, images[i].width()*zoom->value()/100),
                                 std::max(1, images[i].height()*zoom->value()/100));
                const auto pixmap = QPixmap::fromImage(images[i]).scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                labels[i]->setPixmap(pixmap);
                labels[i]->resize(pixmap.size());
            }
        };
        connect(zoom, &QSlider::valueChanged, &dialog, render);
        auto* close = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        layout->addWidget(close);
        render();
        dialog.exec();
        return;
    }
    const auto firstPath = pathFromQString(selected.at(0).data(Qt::UserRole).toString());
    const auto secondPath = pathFromQString(selected.at(1).data(Qt::UserRole).toString());
    if (firstPath.empty() || secondPath.empty()) {
        QMessageBox::warning(this, tr("Сравнение изображений"),
                             tr("Не удалось определить пути выбранных изображений."));
        return;
    }

    const auto firstPreview = iep::core::ImageDecoder::decodePreview(firstPath, QSize(1600, 1600));
    if (!firstPreview.ok()) {
        QMessageBox::warning(this, tr("Сравнение изображений"),
            tr("Не удалось открыть первое изображение: %1").arg(firstPreview.error));
        return;
    }
    const auto secondPreview = iep::core::ImageDecoder::decodePreview(secondPath, QSize(1600, 1600));
    if (!secondPreview.ok()) {
        QMessageBox::warning(this, tr("Сравнение изображений"),
            tr("Не удалось открыть второе изображение: %1").arg(secondPreview.error));
        return;
    }

    const QImage imageA = firstPreview.image.convertToFormat(QImage::Format_ARGB32);
    const QImage imageB = secondPreview.image.convertToFormat(QImage::Format_ARGB32);
    if (imageA.isNull() || imageB.isNull()) {
        QMessageBox::warning(this, tr("Сравнение изображений"),
                             tr("Декодер вернул пустое изображение."));
        return;
    }

    QSize canvasSize(std::max(imageA.width(), imageB.width()),
                     std::max(imageA.height(), imageB.height()));
    canvasSize.scale(QSize(1600, 1600), Qt::KeepAspectRatio);
    const auto normalize = [canvasSize](const QImage& source) {
        QImage canvas(canvasSize, QImage::Format_ARGB32);
        canvas.fill(QColor(28, 30, 34));
        const QImage scaled = source.scaled(canvasSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QPainter painter(&canvas);
        painter.drawImage(QPoint((canvas.width() - scaled.width()) / 2,
                                 (canvas.height() - scaled.height()) / 2), scaled);
        return canvas;
    };
    const QImage normalizedA = normalize(imageA);
    const QImage normalizedB = normalize(imageB);

    const bool english = settings_.value(QStringLiteral("language"), QStringLiteral("ru")).toString()
                             .compare(QStringLiteral("en"), Qt::CaseInsensitive) == 0;
    const QString firstName = selected.at(0).data(Qt::DisplayRole).toString();
    const QString secondName = selected.at(1).data(Qt::DisplayRole).toString();
    const QString imageInfo = QStringLiteral("%1  (%2 × %3)    ↔    %4  (%5 × %6)")
        .arg(firstName).arg(imageA.width()).arg(imageA.height())
        .arg(secondName).arg(imageB.width()).arg(imageB.height());

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("IEPImageCompareDialog"));
    dialog.setWindowTitle(english ? QStringLiteral("Image comparison")
                                  : QStringLiteral("Сравнение изображений"));
    dialog.resize(1250, 820);
    auto* root = new QVBoxLayout(&dialog);
    auto* infoLabel = new QLabel(imageInfo, &dialog);
    infoLabel->setWordWrap(true);
    root->addWidget(infoLabel);

    auto* controls = new QHBoxLayout();
    auto* modeLabel = new QLabel(english ? QStringLiteral("View:") : QStringLiteral("Режим:"), &dialog);
    auto* modeCombo = new QComboBox(&dialog);
    modeCombo->setObjectName(QStringLiteral("IEPCompareMode"));
    modeCombo->addItem(english ? QStringLiteral("Side by side") : QStringLiteral("Рядом"), 0);
    modeCombo->addItem(english ? QStringLiteral("Overlay") : QStringLiteral("Наложение"), 1);
    modeCombo->addItem(english ? QStringLiteral("Difference") : QStringLiteral("Разница"), 2);
    controls->addWidget(modeLabel);
    controls->addWidget(modeCombo);

    auto* zoomLabel = new QLabel(english ? QStringLiteral("Zoom:") : QStringLiteral("Масштаб:"), &dialog);
    auto* zoomSlider = new QSlider(Qt::Horizontal, &dialog);
    zoomSlider->setObjectName(QStringLiteral("IEPCompareZoom"));
    zoomSlider->setRange(25, 200);
    zoomSlider->setSingleStep(5);
    zoomSlider->setValue(100);
    zoomSlider->setMaximumWidth(220);
    controls->addWidget(zoomLabel);
    controls->addWidget(zoomSlider);

    auto* opacityLabel = new QLabel(english ? QStringLiteral("Overlay:") : QStringLiteral("Прозрачность:"), &dialog);
    auto* opacitySlider = new QSlider(Qt::Horizontal, &dialog);
    opacitySlider->setObjectName(QStringLiteral("IEPCompareOpacity"));
    opacitySlider->setRange(0, 100);
    opacitySlider->setValue(50);
    opacitySlider->setMaximumWidth(180);
    controls->addWidget(opacityLabel);
    controls->addWidget(opacitySlider);
    auto* sync = new QCheckBox(tr("Синхронная прокрутка"), &dialog);
    sync->setObjectName(QStringLiteral("IEPCompareSync"));
    sync->setChecked(true);
    controls->addWidget(sync);
    controls->addStretch(1);
    root->addLayout(controls);

    auto makeImagePane = [&dialog](const QString& objectName, const QString& labelName,
                                   QLabel*& imageLabel) {
        auto* scroll = new QScrollArea(&dialog);
        scroll->setObjectName(objectName);
        scroll->setWidgetResizable(false);
        scroll->setAlignment(Qt::AlignCenter);
        imageLabel = new QLabel();
        imageLabel->setObjectName(labelName);
        imageLabel->setAlignment(Qt::AlignCenter);
        imageLabel->setMinimumSize(1, 1);
        scroll->setWidget(imageLabel);
        return scroll;
    };
    QLabel* leftImageLabel = nullptr;
    QLabel* rightImageLabel = nullptr;
    QLabel* combinedImageLabel = nullptr;
    auto* leftScroll = makeImagePane(QStringLiteral("IEPCompareLeftScroll"),
                                     QStringLiteral("IEPCompareLeftImage"), leftImageLabel);
    auto* rightScroll = makeImagePane(QStringLiteral("IEPCompareRightScroll"),
                                      QStringLiteral("IEPCompareRightImage"), rightImageLabel);
    auto* combinedScroll = makeImagePane(QStringLiteral("IEPCompareCombinedScroll"),
                                         QStringLiteral("IEPCompareCombinedImage"), combinedImageLabel);
    auto* panes = new QHBoxLayout();
    panes->addWidget(leftScroll, 1);
    panes->addWidget(rightScroll, 1);
    panes->addWidget(combinedScroll, 1);
    root->addLayout(panes, 1);
    linkCompareScrollbars({leftScroll, rightScroll}, sync, &dialog);

    const auto render = [=]() {
        const int mode = modeCombo->currentData().toInt();
        const int zoom = zoomSlider->value();
        const auto setScaledPixmap = [zoom](QLabel* label, const QImage& image) {
            const QSize target(std::max(1, image.width() * zoom / 100),
                               std::max(1, image.height() * zoom / 100));
            const auto pixmap = QPixmap::fromImage(image).scaled(
                target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            label->setPixmap(pixmap);
            label->resize(pixmap.size());
        };
        leftScroll->setVisible(mode == 0);
        rightScroll->setVisible(mode == 0);
        combinedScroll->setVisible(mode != 0);
        opacitySlider->setEnabled(mode == 1);
        sync->setEnabled(mode == 0);
        if (mode == 0) {
            setScaledPixmap(leftImageLabel, normalizedA);
            setScaledPixmap(rightImageLabel, normalizedB);
            return;
        }

        QImage combined;
        if (mode == 1) {
            combined = normalizedA.copy();
            QPainter painter(&combined);
            painter.setOpacity(opacitySlider->value() / 100.0);
            painter.drawImage(0, 0, normalizedB);
        } else {
            combined = QImage(canvasSize, QImage::Format_ARGB32);
            for (int y = 0; y < canvasSize.height(); ++y) {
                const auto* a = reinterpret_cast<const QRgb*>(normalizedA.constScanLine(y));
                const auto* b = reinterpret_cast<const QRgb*>(normalizedB.constScanLine(y));
                auto* out = reinterpret_cast<QRgb*>(combined.scanLine(y));
                for (int x = 0; x < canvasSize.width(); ++x) {
                    const int red = std::min(255, std::abs(qRed(a[x]) - qRed(b[x])) * 3);
                    const int green = std::min(255, std::abs(qGreen(a[x]) - qGreen(b[x])) * 3);
                    const int blue = std::min(255, std::abs(qBlue(a[x]) - qBlue(b[x])) * 3);
                    out[x] = qRgb(red, green, blue);
                }
            }
        }
        setScaledPixmap(combinedImageLabel, combined);
    };
    connect(modeCombo, &QComboBox::currentIndexChanged, &dialog, [render](int) { render(); });
    connect(zoomSlider, &QSlider::valueChanged, &dialog, [render](int) { render(); });
    connect(opacitySlider, &QSlider::valueChanged, &dialog, [render](int) { render(); });
    render();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    root->addWidget(buttons);
    dialog.exec();
}

void MainWindow::searchLibrary(const QString& rawQuery, bool useAlbumFilters) {
    QString source = rawQuery.trimmed();
    if (source.isEmpty()) {
        if (useAlbumFilters && albumSearchInput_) source = albumSearchInput_->text().trimmed();
        else if (searchEdit_) source = searchEdit_->text().trimmed();
    }
    if (source.isEmpty() && !useAlbumFilters) {
        statusBar()->showMessage(tr("Введите текст или выберите фильтр для поиска."), 6000);
        return;
    }

    iep::core::AssetSearchQuery query;
    QStringList textTerms;
    QStringList ocrTerms;
    QString exifTerm;
    QString exifKey;
    const QRegularExpression tokenPattern(QStringLiteral(R"iep((?:[\w-]+:)?"[^"]*"|\S+)iep"));
    auto tokens = tokenPattern.globalMatch(source);
    const QRegularExpression sizePattern(
        QStringLiteral("^size(>=|>|<=|<)([0-9]+(?:[.,][0-9]+)?)(b|kb|kib|mb|mib|gb|gib|tb|tib)?$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression ratingPattern(
        QStringLiteral("^rating:([1-5])\\+?$"), QRegularExpression::CaseInsensitiveOption);

    const auto parseSizeBytes = [](const QString& numberText, const QString& unitText,
                                   std::int64_t& bytes) {
        bool ok = false;
        const double number = numberText.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
        if (!ok || number < 0.0) return false;
        const QString unit = unitText.toLower();
        long double multiplier = 1.0L;
        if (unit == QStringLiteral("kb") || unit == QStringLiteral("kib")) multiplier = 1024.0L;
        else if (unit == QStringLiteral("mb") || unit == QStringLiteral("mib")) multiplier = 1024.0L * 1024.0L;
        else if (unit == QStringLiteral("gb") || unit == QStringLiteral("gib")) multiplier = 1024.0L * 1024.0L * 1024.0L;
        else if (unit == QStringLiteral("tb") || unit == QStringLiteral("tib")) multiplier = 1024.0L * 1024.0L * 1024.0L * 1024.0L;
        const long double value = static_cast<long double>(number) * multiplier;
        const long double rounded = std::round(value);
        // 2^63 is exactly representable even where MSVC long double equals double.
        if (!std::isfinite(rounded) || rounded >= 9223372036854775808.0L) return false;
        bytes = static_cast<std::int64_t>(rounded);
        return true;
    };

    while (tokens.hasNext()) {
        const auto match = tokens.next();
        QString token = match.captured(0);
        if (token.startsWith(QLatin1Char('"')) && token.endsWith(QLatin1Char('"')))
            token = token.mid(1, token.size() - 2);
        token = token.trimmed();
        if (token.isEmpty()) continue;

        if (token.startsWith(QStringLiteral("ext:"), Qt::CaseInsensitive) ||
            token.startsWith(QStringLiteral("extension:"), Qt::CaseInsensitive)) {
            const qsizetype separator = token.indexOf(QLatin1Char(':'));
            query.extension = token.mid(separator + 1).trimmed().toUtf8().toStdString();
            continue;
        }
        const auto ratingMatch = ratingPattern.match(token);
        if (ratingMatch.hasMatch()) {
            query.minRating = ratingMatch.captured(1).toInt();
            continue;
        }
        if (token.startsWith(QStringLiteral("fav:"), Qt::CaseInsensitive) ||
            token.startsWith(QStringLiteral("favorite:"), Qt::CaseInsensitive)) {
            const QString value = token.mid(token.indexOf(QLatin1Char(':')) + 1).toCaseFolded();
            const bool includeFavorites =
                value == QStringLiteral("1") || value == QStringLiteral("true") ||
                value == QStringLiteral("yes") || value == QStringLiteral("да");
            const bool excludeFavoriteItems =
                value == QStringLiteral("0") || value == QStringLiteral("false") ||
                value == QStringLiteral("no") || value == QStringLiteral("нет");
            if (!includeFavorites && !excludeFavoriteItems) {
                statusBar()->showMessage(tr("Фильтр избранного: используйте fav:1 или fav:0."), 8000);
                return;
            }
            if ((includeFavorites && query.excludeFavorites) ||
                (excludeFavoriteItems && query.favoritesOnly)) {
                statusBar()->showMessage(tr("Нельзя одновременно указать fav:1 и fav:0."), 8000);
                return;
            }
            query.favoritesOnly = includeFavorites;
            query.excludeFavorites = excludeFavoriteItems;
            continue;
        }
        const auto sizeMatch = sizePattern.match(token);
        if (sizeMatch.hasMatch()) {
            std::int64_t bytes = 0;
            if (!parseSizeBytes(sizeMatch.captured(2), sizeMatch.captured(3), bytes)) {
                statusBar()->showMessage(tr("Не удалось разобрать размер в фильтре: %1").arg(token), 8000);
                return;
            }
            const QString operation = sizeMatch.captured(1);
            if (operation == QStringLiteral(">") || operation == QStringLiteral(">=")) {
                if (operation == QStringLiteral(">") && bytes == std::numeric_limits<std::int64_t>::max()) {
                    statusBar()->showMessage(tr("Размер в фильтре слишком велик."), 8000);
                    return;
                }
                const std::int64_t minimum = operation == QStringLiteral(">") ? bytes + 1 : bytes;
                query.minSizeBytes = std::max(query.minSizeBytes, minimum);
            } else {
                const std::int64_t maximum = operation == QStringLiteral("<")
                    ? (bytes > 0 ? bytes - 1 : -1)
                    : bytes;
                if (maximum < 0) {
                    statusBar()->showMessage(tr("Верхняя граница размера должна быть больше нуля."), 8000);
                    return;
                }
                query.maxSizeBytes = query.hasMaxSize
                    ? std::min(query.maxSizeBytes, maximum) : maximum;
                query.hasMaxSize = true;
            }
            continue;
        }
        const auto colon = token.indexOf(QLatin1Char(':'));
        const QString fieldName = colon > 0 ? token.left(colon).toLower() : QString();
        static const QStringList exifFields{QStringLiteral("make"), QStringLiteral("model"),
            QStringLiteral("iso"), QStringLiteral("lens"), QStringLiteral("focal"),
            QStringLiteral("exposure"), QStringLiteral("aperture"), QStringLiteral("taken"),
            QStringLiteral("orientation"), QStringLiteral("software")};
        if (exifFields.contains(fieldName)) {
            QString value = token.mid(colon + 1).trimmed();
            if (value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
                value = value.mid(1, value.size() - 2).trimmed();
            if (value.isEmpty() || query.exifFields.size() >= 8) {
                statusBar()->showMessage(tr("EXIF: до восьми непустых фильтров."), 8000);
                return;
            }
            query.exifFields.push_back({fieldName.toUtf8().toStdString(), value.toUtf8().toStdString()});
            continue;
        }
        if (token.startsWith(QStringLiteral("exifkey:"), Qt::CaseInsensitive)) {
            QString value=token.mid(8).trimmed();
            if (value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
                value=value.mid(1,value.size()-2).trimmed();
            if (value.isEmpty() || !exifKey.isEmpty()) {
                statusBar()->showMessage(tr("Укажите один непустой фильтр exifkey:."),8000);return;
            }
            exifKey=value;continue;
        }
        if (token.startsWith(QStringLiteral("exif:"), Qt::CaseInsensitive)) {
            QString value = token.mid(5).trimmed();
            if (value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"')))
                value = value.mid(1, value.size() - 2).trimmed();
            if (value.isEmpty() || !exifTerm.isEmpty()) {
                statusBar()->showMessage(tr("Укажите один непустой фильтр exif:."), 8000); return;
            }
            exifTerm = value;
            continue;
        }
        if (token.startsWith(QStringLiteral("ocr:"), Qt::CaseInsensitive)) {
            token = token.mid(4).trimmed();
            if (token.startsWith(QLatin1Char('"')) && token.endsWith(QLatin1Char('"')))
                token = token.mid(1, token.size() - 2).trimmed();
            if (token.isEmpty()) {
                statusBar()->showMessage(tr("Введите текст после ocr:."), 8000);
                return;
            }
            ocrTerms.push_back(token);
            continue;
        }
        const QString folded = token.toCaseFolded();
        static const QStringList commandWords{
            QStringLiteral("найди"), QStringLiteral("покажи"), QStringLiteral("ищи"),
            QStringLiteral("find"), QStringLiteral("show"), QStringLiteral("search"),
            QStringLiteral("фото"), QStringLiteral("фотографии"), QStringLiteral("изображения"),
            QStringLiteral("photos"), QStringLiteral("images"), QStringLiteral("in"),
            QStringLiteral("for"), QStringLiteral("during"), QStringLiteral("в"),
            QStringLiteral("за"), QStringLiteral("на"), QStringLiteral("по"),
            QStringLiteral("с"), QStringLiteral("со"), QStringLiteral("и")
        };
        if (!commandWords.contains(folded)) textTerms.push_back(token);
    }
    if (query.hasMaxSize && query.minSizeBytes > query.maxSizeBytes) {
        statusBar()->showMessage(tr("Диапазон размера пуст: нижняя граница больше верхней."), 8000);
        return;
    }
    query.text = textTerms.join(QLatin1Char(' ')).toUtf8().toStdString();
    query.ocrText = ocrTerms.join(QLatin1Char(' ')).toUtf8().toStdString();
    query.exifText = exifTerm.toUtf8().toStdString();
    query.exifKey = exifKey.toUtf8().toStdString();

    if (useAlbumFilters) {
        if (albumFormatCombo_ && !albumFormatCombo_->currentData().toString().isEmpty())
            query.extension = albumFormatCombo_->currentData().toString().toStdString();
        if (albumRatingCombo_) {
            const QString rating = albumRatingCombo_->currentData().toString();
            if (rating.endsWith(QLatin1Char('+')) || rating == QStringLiteral("5"))
                query.minRating = rating.left(1).toInt();
        }
        if (albumCategoryCombo_ && albumCategoryCombo_->currentIndex() > 0) {
            query.categoryTag = (QStringLiteral("category:") +
                albumCategoryCombo_->currentText().trimmed()).toUtf8().toStdString();
        }
        if (albumScopeCombo_ && albumScopeCombo_->currentData().toString() == QStringLiteral("current")) {
            if (currentRoot_.isEmpty()) {
                statusBar()->showMessage(tr("Сначала выберите текущую папку библиотеки."), 8000);
                return;
            }
            query.rootUtf8 = currentRoot_.toUtf8().toStdString();
        }
    }

    if (query.text.empty() && query.ocrText.empty() && query.exifText.empty() && query.exifKey.empty() && query.exifFields.empty() && query.extension.empty() && query.rootUtf8.empty() &&
        query.minRating == 0 && !query.favoritesOnly && !query.excludeFavorites &&
        query.categoryTag.empty() && query.minSizeBytes == 0 &&
        !query.hasMaxSize && query.maxSizeBytes == 0) {
        statusBar()->showMessage(tr("Поиск не содержит текста или активных фильтров."), 7000);
        return;
    }

    query.limit = 500;
    const auto results = database_->searchAssets(query);
    if (results.empty()) {
        const std::string error = database_->lastError();
        statusBar()->showMessage(error.empty()
            ? tr("Совпадений не найдено.")
            : tr("Ошибка поиска: %1").arg(QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size()))),
            12000);
        journal_->log(QStringLiteral("catalog.search.empty"), source);
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Результаты поиска по библиотеке"));
    dialog.resize(860, 560);
    auto* layout = new QVBoxLayout(&dialog);
    auto* summary = new QLabel(tr("Найдено изображений: %1. Дважды щёлкните результат, чтобы открыть его.")
                                   .arg(results.size()), &dialog);
    auto* list = new QListWidget(&dialog);
    list->setUniformItemSizes(true);
    for (const auto& result : results) {
        const QString name = QString::fromUtf8(result.nameUtf8.data(),
                                                static_cast<qsizetype>(result.nameUtf8.size()));
        const QString path = QString::fromUtf8(result.pathUtf8.data(),
                                                static_cast<qsizetype>(result.pathUtf8.size()));
        const QString details = QStringLiteral("%1 × %2 · %3 · %4 KiB")
            .arg(result.width).arg(result.height)
            .arg(QString::fromStdString(result.format))
            .arg(static_cast<double>(result.size) / 1024.0, 0, 'f', 1);
        auto* item = new QListWidgetItem(name + QStringLiteral("  —  ") + details +
                                         QStringLiteral("\n") + path, list);
        item->setData(Qt::UserRole, path);
        item->setData(Qt::UserRole + 1, QVariant::fromValue<qlonglong>(result.id));
        item->setData(Qt::UserRole + 2, QVariant::fromValue<qlonglong>(result.mtimeNs));
        item->setToolTip(path);
    }
    auto* closeButton = new QPushButton(tr("Закрыть"), &dialog);
    layout->addWidget(summary);
    layout->addWidget(list, 1);
    layout->addWidget(closeButton);
    connect(list, &QListWidget::itemDoubleClicked, &dialog,
            [this, &dialog](QListWidgetItem* item) {
                const QString path = item->data(Qt::UserRole).toString();
                const auto filePath = pathFromQString(path);
                std::int64_t actualMtime = 0;
                const std::int64_t indexedMtime = item->data(Qt::UserRole + 2).toLongLong();
                if (!readModifiedNs(filePath, actualMtime) || actualMtime != indexedMtime) {
                    statusBar()->showMessage(
                        tr("Файл изменён или недоступен. Обновите библиотеку перед открытием результата."),
                        10000);
                    return;
                }
                currentAssetPath_ = filePath;
                currentAssetId_ = item->data(Qt::UserRole + 1).toLongLong();
                currentAssetMtimeNs_ = indexedMtime;
                dialog.accept();
                showImage(currentAssetPath_);
                if (ocrButton_) ocrButton_->setEnabled(currentAssetId_ > 0 && !ocrWatcher_.isRunning());
                if (albumCopyButton_) albumCopyButton_->setEnabled(true);
                if (albumMoveButton_) albumMoveButton_->setEnabled(false);
                if (albumAssignCategoryButton_) albumAssignCategoryButton_->setEnabled(currentAssetId_ > 0);
                refreshCurrentAnnotationControls();
                updatePropertiesPanel();
            });
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    journal_->log(QStringLiteral("catalog.search.completed"),
                  QStringLiteral("query=%1 results=%2").arg(source).arg(results.size()));
    dialog.exec();
}

void MainWindow::loadLibrary() {
    stopSlideshow();
    resetEditHistory();
    if (activePreviewCancel_) activePreviewCancel_->store(true, std::memory_order_relaxed);
    ++previewRequestId_;
    currentPreview_ = QImage();
    currentAssetPath_.clear();
    currentAssetId_ = 0;
    currentAssetMtimeNs_ = 0;
    if (albumCopyButton_) albumCopyButton_->setEnabled(false);
    if (albumMoveButton_) albumMoveButton_->setEnabled(false);
    if (albumAssignCategoryButton_) albumAssignCategoryButton_->setEnabled(false);
    refreshCurrentAnnotationControls();
    if (assetModel_) assetModel_->reload();
    const auto count = database_->assetCount();
    if (statsLabel_) statsLabel_->setText(tr("В каталоге: %1").arg(count));
    if (statusLabel_) statusLabel_->setText(tr("Готово"));
    if (count == 0) {
        if (previewCanvas_) previewCanvas_->setMessage(
            tr("В каталоге пока нет изображений. Добавьте папку и запустите сканирование."));
        if (detailLabel_) detailLabel_->clear();
    }
    updatePropertiesPanel();
}

void MainWindow::showSelectedPreview() {
    const QModelIndex current = assetList_->currentIndex();
    if (!current.isValid()) {
        resetEditHistory();
        if (activePreviewCancel_) activePreviewCancel_->store(true, std::memory_order_relaxed);
        ++previewRequestId_;
        currentPreview_ = QImage();
        currentAssetPath_.clear();
        currentAssetId_ = 0;
        currentAssetMtimeNs_ = 0;
        if (albumCopyButton_) albumCopyButton_->setEnabled(false);
        if (albumMoveButton_) albumMoveButton_->setEnabled(false);
        if (albumAssignCategoryButton_) albumAssignCategoryButton_->setEnabled(false);
        refreshCurrentAnnotationControls();
        if (previewCanvas_) previewCanvas_->setMessage(tr("Выберите изображение"));
        if (detailLabel_) detailLabel_->setText(tr("Выберите изображение в каталоге"));
        updatePropertiesPanel();
        return;
    }
    const QString path = current.data(Qt::UserRole).toString();
    currentAssetPath_ = pathFromQString(path);
    currentAssetId_ = current.data(Qt::UserRole + 1).toLongLong();
    currentAssetMtimeNs_ = current.data(Qt::UserRole + 2).toLongLong();
    showImage(currentAssetPath_);
    if (ocrButton_) ocrButton_->setEnabled(currentAssetId_ > 0 && !ocrWatcher_.isRunning());
    if (albumCopyButton_) albumCopyButton_->setEnabled(true);
    if (albumMoveButton_) albumMoveButton_->setEnabled(currentAssetId_ > 0);
    if (albumAssignCategoryButton_) albumAssignCategoryButton_->setEnabled(currentAssetId_ > 0);
    refreshCurrentAnnotationControls();
    if (statsLabel_) statsLabel_->setText(tr("%1 изображений · 1 выбрано").arg(database_->assetCount()));
    updatePropertiesPanel();
}

void MainWindow::refreshCurrentAnnotationControls() {
    if (!albumFavoriteCheck_ || !albumRatingEditCombo_ || !albumSaveAnnotationButton_) return;
    const bool hasIndexedAsset = currentAssetId_ > 0;
    albumFavoriteCheck_->setEnabled(hasIndexedAsset);
    albumRatingEditCombo_->setEnabled(hasIndexedAsset);
    albumSaveAnnotationButton_->setEnabled(hasIndexedAsset);
    if (albumApplyAnnotationsButton_) albumApplyAnnotationsButton_->setEnabled(hasIndexedAsset);
    if (!hasIndexedAsset) {
        albumFavoriteCheck_->setChecked(false);
        albumRatingEditCombo_->setCurrentIndex(0);
        return;
    }

    const auto stored = database_->annotationForAsset(currentAssetId_);
    if (!stored) {
        if (!database_->lastError().empty()) {
            const QString error = QString::fromStdString(database_->lastError());
            statusBar()->showMessage(tr("Не удалось загрузить метки изображения: %1").arg(error), 10000);
            albumFavoriteCheck_->setEnabled(false);
            albumRatingEditCombo_->setEnabled(false);
            albumSaveAnnotationButton_->setEnabled(false);
            return;
        }
        albumFavoriteCheck_->setChecked(false);
        albumRatingEditCombo_->setCurrentIndex(0);
        return;
    }

    albumFavoriteCheck_->setChecked(stored->favorite);
    const int ratingIndex = albumRatingEditCombo_->findData(stored->rating);
    albumRatingEditCombo_->setCurrentIndex(ratingIndex >= 0 ? ratingIndex : 0);
}

void MainWindow::saveCurrentAnnotation() {
    if (currentAssetId_ <= 0 || !albumFavoriteCheck_ || !albumRatingEditCombo_) {
        statusBar()->showMessage(tr("Выберите изображение из каталога."), 7000);
        return;
    }
    const auto stored = database_->annotationForAsset(currentAssetId_);
    if (!stored && !database_->lastError().empty()) {
        statusBar()->showMessage(tr("Не удалось прочитать метки: %1")
            .arg(QString::fromStdString(database_->lastError())), 10000);
        return;
    }
    iep::core::AssetAnnotationRecord annotation =
        stored.value_or(iep::core::AssetAnnotationRecord{});
    annotation.assetId = currentAssetId_;
    annotation.favorite = albumFavoriteCheck_->isChecked();
    annotation.rating = albumRatingEditCombo_->currentData().toInt();
    if (!database_->upsertAnnotation(annotation)) {
        const QString error = QString::fromStdString(database_->lastError());
        journal_->log(QStringLiteral("album.annotation.save_failed"), error,
                      iep::core::SessionLogLevel::Error);
        statusBar()->showMessage(tr("Не удалось сохранить метки: %1").arg(error), 10000);
        return;
    }
    journal_->log(QStringLiteral("album.annotation.saved"),
                  QStringLiteral("asset=%1 favorite=%2 rating=%3")
                      .arg(currentAssetId_)
                      .arg(annotation.favorite ? QStringLiteral("true") : QStringLiteral("false"))
                      .arg(annotation.rating));
    statusBar()->showMessage(tr("Избранное и рейтинг сохранены."), 7000);
    updatePropertiesPanel();
}

void MainWindow::applyAnnotationsToSelection() {
    if (!albumFavoriteCheck_ || !albumRatingEditCombo_) {
        statusBar()->showMessage(tr("Панель меток недоступна."), 7000);
        return;
    }

    std::vector<std::int64_t> assetIds;
    if (assetList_ && assetList_->selectionModel()) {
        const QModelIndexList selected = assetList_->selectionModel()->selectedIndexes();
        assetIds.reserve(static_cast<std::size_t>(selected.size()));
        for (const QModelIndex& index : selected) {
            const auto id = index.data(Qt::UserRole + 1).toLongLong();
            if (id > 0 && std::find(assetIds.begin(), assetIds.end(),
                                    static_cast<std::int64_t>(id)) == assetIds.end()) {
                assetIds.push_back(static_cast<std::int64_t>(id));
            }
        }
    }
    if (assetIds.empty()) {
        if (currentAssetId_ > 0) {
            assetIds.push_back(currentAssetId_);
        } else {
            statusBar()->showMessage(tr("Выберите изображения в библиотеке."), 7000);
            return;
        }
    }

    int savedCount = 0;
    int failedCount = 0;
    QString firstFailure;
    for (const std::int64_t id : assetIds) {
        const auto stored = database_->annotationForAsset(id);
        if (!stored && !database_->lastError().empty()) {
            ++failedCount;
            const QString error = QString::fromStdString(database_->lastError());
            if (firstFailure.isEmpty()) firstFailure = error;
            journal_->log(QStringLiteral("album.annotation.batch_read_failed"),
                QStringLiteral("asset=%1 error=%2")
                    .arg(static_cast<qlonglong>(id)).arg(error),
                iep::core::SessionLogLevel::Error);
            continue;
        }
        iep::core::AssetAnnotationRecord annotation =
            stored.value_or(iep::core::AssetAnnotationRecord{});
        annotation.assetId = id;
        annotation.favorite = albumFavoriteCheck_->isChecked();
        annotation.rating = albumRatingEditCombo_->currentData().toInt();
        if (!database_->upsertAnnotation(annotation)) {
            ++failedCount;
            const QString error = QString::fromStdString(database_->lastError());
            if (firstFailure.isEmpty()) firstFailure = error;
            journal_->log(QStringLiteral("album.annotation.batch_save_failed"),
                QStringLiteral("asset=%1 error=%2")
                    .arg(static_cast<qlonglong>(id)).arg(error),
                iep::core::SessionLogLevel::Error);
            continue;
        }
        ++savedCount;
        journal_->log(QStringLiteral("album.annotation.batch_saved"),
            QStringLiteral("asset=%1 favorite=%2 rating=%3")
                .arg(static_cast<qlonglong>(id))
                .arg(annotation.favorite ? QStringLiteral("true") : QStringLiteral("false"))
                .arg(annotation.rating));
    }

    const QString summary = tr("Метки применены: успешно %1 из %2; ошибок: %3.")
        .arg(savedCount).arg(static_cast<qulonglong>(assetIds.size())).arg(failedCount);
    statusBar()->showMessage(failedCount > 0
        ? QStringLiteral("%1 %2").arg(summary, firstFailure) : summary, 12000);
    refreshCurrentAnnotationControls();
    updatePropertiesPanel();
}

void MainWindow::copySelectedToAlbum() {
    if (currentAssetPath_.empty()) {
        statusBar()->showMessage(tr("Сначала выберите одно или несколько изображений."), 7000);
        return;
    }
    if (!albumFsModel_ || !albumTree_) {
        statusBar()->showMessage(tr("Рабочая область альбомов недоступна."), 7000);
        return;
    }
    QString destinationFolder = albumFsModel_->filePath(albumTree_->currentIndex());
    if (destinationFolder.isEmpty()) destinationFolder = albumFsModel_->rootPath();
    const QFileInfo destinationInfo(destinationFolder);
    if (!destinationInfo.exists() || !destinationInfo.isDir()) {
        statusBar()->showMessage(tr("Папка назначения не существует или недоступна."), 9000);
        return;
    }

    struct CopySource {
        std::filesystem::path path;
        std::int64_t assetId{0};
        std::int64_t expectedMtimeNs{0};
    };
    std::vector<CopySource> sources;
    if (currentAssetId_ > 0 && assetList_ && assetList_->selectionModel()) {
        const QModelIndexList selected = assetList_->selectionModel()->selectedIndexes();
        sources.reserve(static_cast<std::size_t>(selected.size()));
        for (const QModelIndex& index : selected) {
            const QString selectedPath = index.data(Qt::UserRole).toString();
            const auto assetId = index.data(Qt::UserRole + 1).toLongLong();
            const auto expectedMtime = index.data(Qt::UserRole + 2).toLongLong();
            if (selectedPath.isEmpty() || assetId <= 0) continue;
            // A zero timestamp means that the catalogue has no baseline timestamp.
            // Keep the selected asset and rely on SafeFileOps in-copy stability/hash checks.
            sources.push_back({pathFromQString(selectedPath), assetId, expectedMtime});
        }
    }
    // An image opened directly from disk is not necessarily part of the
    // library model. Preserve the single-file action in that case.
    if (sources.empty()) {
        sources.push_back({currentAssetPath_, currentAssetId_, currentAssetMtimeNs_});
    }

    int copiedCount = 0;
    int skippedCount = 0;
    QStringList failureDetails;
    for (const auto& source : sources) {
        std::int64_t actualMtime = 0;
        if (source.assetId > 0 &&
            (!readModifiedNs(source.path, actualMtime) ||
             (source.expectedMtimeNs != 0 && actualMtime != source.expectedMtimeNs))) {
            ++skippedCount;
            const QString message = tr("Файл изменён или недоступен; сначала обновите каталог: %1")
                .arg(iep::core::ImageDecoder::toQString(source.path));
            failureDetails.append(message);
            journal_->log(QStringLiteral("album.copy.stale_source"), message,
                          iep::core::SessionLogLevel::Warning);
            continue;
        }

        const QString sourcePath = iep::core::ImageDecoder::toQString(source.path);
        const QFileInfo sourceInfo(sourcePath);
        if (!sourceInfo.exists() || !sourceInfo.isFile()) {
            ++skippedCount;
            const QString message = tr("Исходный файл недоступен: %1").arg(sourcePath);
            failureDetails.append(message);
            journal_->log(QStringLiteral("album.copy.source_missing"), message,
                          iep::core::SessionLogLevel::Warning);
            continue;
        }

        const QString destinationPath = QDir(destinationFolder).filePath(sourceInfo.fileName());
        const auto result = iep::core::SafeFileOps::copyVerified(
            source.path, pathFromQString(destinationPath));
        if (!result.ok) {
            ++skippedCount;
            const QString reason = QString::fromUtf8(
                result.message.data(), static_cast<qsizetype>(result.message.size()));
            const QString message = tr("%1: %2").arg(sourceInfo.fileName(), reason);
            if (failureDetails.size() < 3) failureDetails.append(message);
            journal_->log(QStringLiteral("album.copy.failed"),
                QStringLiteral("asset=%1 source=%2 reason=%3")
                    .arg(source.assetId).arg(sourcePath, reason),
                iep::core::SessionLogLevel::Warning);
            continue;
        }

        ++copiedCount;
        journal_->log(QStringLiteral("album.copy.completed"),
            QStringLiteral("asset=%1 source=%2 destination=%3")
                .arg(source.assetId).arg(sourcePath, destinationPath));
    }

    const int total = static_cast<int>(sources.size());
    const QString summary = tr("Копирование завершено: успешно %1 из %2; пропущено/ошибок: %3.")
        .arg(copiedCount).arg(total).arg(skippedCount);
    if (copiedCount > 0 && skippedCount > 0 && !failureDetails.isEmpty()) {
        statusBar()->showMessage(tr("%1 Первая ошибка: %2").arg(summary, failureDetails.front()), 15000);
    } else if (copiedCount > 0) {
        statusBar()->showMessage(summary, 12000);
    } else {
        const QString detail = failureDetails.isEmpty()
            ? tr("Нет доступных файлов для копирования.")
            : failureDetails.front();
        statusBar()->showMessage(tr("%1 %2").arg(summary, detail), 15000);
    }
}

void MainWindow::moveSelectedToAlbum() {
    if (!albumFsModel_ || !albumTree_) {
        statusBar()->showMessage(tr("Рабочая область альбомов недоступна."), 9000);
        return;
    }
    QString destinationFolder = albumFsModel_->filePath(albumTree_->currentIndex());
    if (destinationFolder.isEmpty()) destinationFolder = albumFsModel_->rootPath();
    const QFileInfo destinationInfo(destinationFolder);
    if (!destinationInfo.exists() || !destinationInfo.isDir()) {
        statusBar()->showMessage(tr("Папка назначения не существует или недоступна."), 9000);
        return;
    }

    struct MoveSource {
        std::filesystem::path path;
        std::int64_t assetId{0};
        std::int64_t expectedMtimeNs{0};
    };
    std::vector<MoveSource> sources;
    if (assetList_ && assetList_->selectionModel()) {
        const QModelIndexList selected = assetList_->selectionModel()->selectedIndexes();
        sources.reserve(static_cast<std::size_t>(selected.size()));
        for (const QModelIndex& index : selected) {
            const QString selectedPath = index.data(Qt::UserRole).toString();
            const auto assetId = index.data(Qt::UserRole + 1).toLongLong();
            const auto expectedMtime = index.data(Qt::UserRole + 2).toLongLong();
            if (selectedPath.isEmpty() || assetId <= 0) continue;
            const auto duplicate = std::find_if(sources.begin(), sources.end(),
                [assetId](const MoveSource& item) { return item.assetId == assetId; });
            if (duplicate == sources.end())
                sources.push_back({pathFromQString(selectedPath), assetId, expectedMtime});
        }
    }
    if (sources.empty() && currentAssetId_ > 0 && !currentAssetPath_.empty())
        sources.push_back({currentAssetPath_, currentAssetId_, currentAssetMtimeNs_});
    if (sources.empty()) {
        statusBar()->showMessage(tr("Перемещать можно только изображения, зарегистрированные в каталоге."), 9000);
        return;
    }

    const auto confirmation = QMessageBox::question(
        this, tr("Подтверждение перемещения"),
        tr("Переместить %1 изображений в папку:\n%2\n\nСначала будет создана и проверена копия, затем обновится каталог SQLite. Исходник удаляется только после успешного обновления.")
            .arg(static_cast<qulonglong>(sources.size()))
            .arg(QDir::toNativeSeparators(destinationFolder)),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (confirmation != QMessageBox::Yes) return;

    journal_->log(QStringLiteral("album.move.started"),
                  QStringLiteral("count=%1 destination=%2")
                      .arg(static_cast<qulonglong>(sources.size())).arg(destinationFolder));

    int movedCount = 0;
    int skippedCount = 0;
    bool catalogChanged = false;
    QStringList failureDetails;
    const auto rememberFailure = [&](const QString& event, const QString& message) {
        ++skippedCount;
        if (failureDetails.size() < 3) failureDetails.append(message);
        journal_->log(event, message, iep::core::SessionLogLevel::Warning);
    };

    for (const auto& source : sources) {
        const auto stored = database_->assetById(source.assetId);
        if (!stored || stored->pathUtf8 != pathUtf8(source.path)) {
            const QString reason = !database_->lastError().empty()
                ? QString::fromStdString(database_->lastError())
                : tr("Запись каталога не найдена или путь уже изменился.");
            rememberFailure(QStringLiteral("album.move.catalog_mismatch"),
                tr("Изображение ID %1 пропущено: %2").arg(source.assetId).arg(reason));
            continue;
        }

        std::int64_t actualMtime = 0;
        if (!readModifiedNs(source.path, actualMtime) ||
            (source.expectedMtimeNs != 0 && actualMtime != source.expectedMtimeNs) ||
            (stored->mtimeNs != 0 && actualMtime != stored->mtimeNs)) {
            rememberFailure(QStringLiteral("album.move.stale_source"),
                tr("Файл изменён после индексирования; сначала обновите каталог: %1")
                    .arg(iep::core::ImageDecoder::toQString(source.path)));
            continue;
        }

        const QString sourcePathText = iep::core::ImageDecoder::toQString(source.path);
        const QFileInfo sourceInfo(sourcePathText);
        if (!sourceInfo.exists() || !sourceInfo.isFile()) {
            rememberFailure(QStringLiteral("album.move.source_missing"),
                tr("Исходный файл недоступен: %1").arg(sourcePathText));
            continue;
        }

        const QString destinationPathText = QDir(destinationFolder).filePath(sourceInfo.fileName());
        const std::filesystem::path destinationPath = pathFromQString(destinationPathText);
        const auto copied = iep::core::SafeFileOps::copyVerified(source.path, destinationPath);
        if (!copied.ok) {
            const QString reason = QString::fromUtf8(
                copied.message.data(), static_cast<qsizetype>(copied.message.size()));
            rememberFailure(QStringLiteral("album.move.copy_failed"),
                tr("%1: %2").arg(sourceInfo.fileName(), reason));
            continue;
        }

        std::error_code fileError;
        auto destinationTime = std::filesystem::last_write_time(destinationPath, fileError);
        if (fileError) {
            rememberFailure(QStringLiteral("album.move.destination_stat_failed"),
                tr("Не удалось проверить время копии; копия оставлена: %1").arg(destinationPathText));
            continue;
        }
        if (destinationTime != copied.lastWriteTime) {
            std::error_code preserveTimeError;
            std::filesystem::last_write_time(destinationPath, copied.lastWriteTime, preserveTimeError);
            if (!preserveTimeError) {
                std::error_code rereadTimeError;
                const auto preservedTime = std::filesystem::last_write_time(destinationPath, rereadTimeError);
                if (!rereadTimeError) destinationTime = preservedTime;
            }
        }

        const auto destinationSize = std::filesystem::file_size(destinationPath, fileError);
        if (fileError || destinationSize != copied.sizeBytes ||
            copied.sizeBytes > static_cast<std::uintmax_t>(std::numeric_limits<std::int64_t>::max())) {
            rememberFailure(QStringLiteral("album.move.destination_verify_failed"),
                tr("Размер копии не совпадает; копия оставлена: %1").arg(destinationPathText));
            continue;
        }
        std::int64_t destinationMtimeNs = 0;
        if (!readModifiedNs(destinationPath, destinationMtimeNs)) {
            rememberFailure(QStringLiteral("album.move.destination_time_failed"),
                tr("Не удалось прочитать время копии; копия оставлена: %1").arg(destinationPathText));
            continue;
        }

        const std::string newPathUtf8 = pathUtf8(destinationPath);
        const std::string newNameUtf8 = sourceInfo.fileName().toUtf8().toStdString();
        const auto newSize = static_cast<std::int64_t>(destinationSize);
        const auto cleanupDestination = [&]() {
            return iep::core::SafeFileOps::removeVerified(
                destinationPath, copied.sha256, copied.sizeBytes, destinationTime);
        };

        // If the catalog already has a SHA-256, require the copied bytes to match it.
        // This catches same-size/same-timestamp source replacement since the last scan.
        if (!stored->sha256.empty()) {
            const QString indexedHash = QString::fromStdString(stored->sha256).toLower();
            const QString copiedHash = QString::fromLatin1(copied.sha256.toHex());
            if (indexedHash != copiedHash) {
                const auto cleanup = cleanupDestination();
                QString message = tr("SHA-256 исходника не совпадает с контрольной суммой каталога; перемещение отменено, оригинал сохранён.");
                if (!cleanup.ok) {
                    message += tr(" Проверенная копия оставлена для восстановления: %1").arg(destinationPathText);
                }
                rememberFailure(QStringLiteral("album.move.source_hash_mismatch"), message);
                continue;
            }
        }

        if (!database_->updateAssetLocation(source.assetId, stored->pathUtf8,
                                             newPathUtf8, newNameUtf8, stored->extension,
                                             newSize, destinationMtimeNs)) {
            const QString reason = QString::fromStdString(database_->lastError());
            const auto cleanup = cleanupDestination();
            QString message = tr("Не удалось обновить SQLite для %1: %2")
                .arg(sourceInfo.fileName(), reason);
            if (!cleanup.ok)
                message += tr(" Проверенная копия оставлена для восстановления: %1").arg(destinationPathText);
            rememberFailure(QStringLiteral("album.move.database_update_failed"), message);
            continue;
        }
        catalogChanged = true;

        const auto removed = iep::core::SafeFileOps::removeSourceAfterVerifiedCopy(
            source.path, destinationPath, copied, destinationTime);
        if (!removed.ok) {
            const QString reason = QString::fromUtf8(
                removed.message.data(), static_cast<qsizetype>(removed.message.size()));
            std::error_code sourceCheckError;
            const bool sourceStillExists = std::filesystem::exists(source.path, sourceCheckError);
            const QString message = (!sourceCheckError && !sourceStillExists)
                ? tr("Исходник уже отсутствует; каталог оставлен на проверенной копии: %1").arg(destinationPathText)
                : tr("Не удалось удалить исходник: %1. Каталог оставлен на проверенной копии %2; исходник сохранён, если доступен.")
                    .arg(reason, destinationPathText);
            rememberFailure(QStringLiteral("album.move.source_delete_failed"), message);
            continue;
        }

        ++movedCount;
        journal_->log(QStringLiteral("album.move.completed"),
            QStringLiteral("asset=%1 source=%2 destination=%3")
                .arg(source.assetId).arg(sourcePathText, destinationPathText));
    }

    if (catalogChanged) loadLibrary();
    const QString summary = tr("Перемещение завершено: успешно %1 из %2; пропущено/ошибок: %3.")
        .arg(movedCount).arg(static_cast<qulonglong>(sources.size())).arg(skippedCount);
    if (movedCount > 0 && skippedCount > 0 && !failureDetails.isEmpty()) {
        statusBar()->showMessage(tr("%1 Первая ошибка: %2").arg(summary, failureDetails.front()), 15000);
    } else if (movedCount > 0) {
        statusBar()->showMessage(summary, 12000);
    } else {
        const QString detail = failureDetails.isEmpty()
            ? tr("Нет файлов, которые можно безопасно переместить.")
            : failureDetails.front();
        statusBar()->showMessage(tr("%1 %2").arg(summary, detail), 15000);
    }
}

void MainWindow::assignCurrentCategory() {
    if (currentAssetId_ <= 0) {
        statusBar()->showMessage(tr("Категорию можно назначить изображению из библиотеки."), 8000);
        return;
    }
    if (!albumCategoryCombo_ || albumCategoryCombo_->currentIndex() <= 0) {
        statusBar()->showMessage(tr("Выберите категорию перед назначением."), 8000);
        return;
    }

    std::vector<std::int64_t> assetIds;
    if (assetList_ && assetList_->selectionModel()) {
        const QModelIndexList selected = assetList_->selectionModel()->selectedIndexes();
        assetIds.reserve(static_cast<std::size_t>(selected.size()));
        for (const QModelIndex& index : selected) {
            const auto assetId = index.data(Qt::UserRole + 1).toLongLong();
            if (assetId > 0 &&
                std::find(assetIds.begin(), assetIds.end(), static_cast<std::int64_t>(assetId)) == assetIds.end()) {
                assetIds.push_back(static_cast<std::int64_t>(assetId));
            }
        }
    }
    if (assetIds.empty()) assetIds.push_back(currentAssetId_);

    const QString categoryTag = QStringLiteral("category:") + albumCategoryCombo_->currentText().trimmed();
    int assignedCount = 0;
    int failedCount = 0;
    QString firstFailure;
    for (const std::int64_t assetId : assetIds) {
        auto stored = database_->annotationForAsset(assetId);
        if (!stored && !database_->lastError().empty()) {
            ++failedCount;
            const QString error = QString::fromStdString(database_->lastError());
            if (firstFailure.isEmpty()) firstFailure = error;
            journal_->log(QStringLiteral("album.category.read_failed"),
                QStringLiteral("asset=%1 error=%2").arg(assetId).arg(error),
                iep::core::SessionLogLevel::Error);
            continue;
        }

        iep::core::AssetAnnotationRecord annotation =
            stored.value_or(iep::core::AssetAnnotationRecord{});
        annotation.assetId = assetId;
        QJsonParseError parseError;
        const QByteArray sourceTags(annotation.tagsJson.data(),
                                    static_cast<qsizetype>(annotation.tagsJson.size()));
        const QJsonDocument document = QJsonDocument::fromJson(sourceTags, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
            ++failedCount;
            if (firstFailure.isEmpty())
                firstFailure = tr("Повреждён список тегов изображения ID %1.").arg(assetId);
            journal_->log(QStringLiteral("album.category.invalid_tags"),
                QStringLiteral("asset=%1 parse=%2").arg(assetId).arg(parseError.errorString()),
                iep::core::SessionLogLevel::Error);
            continue;
        }

        QJsonArray updatedTags;
        for (const QJsonValue& value : document.array()) {
            if (value.isString() &&
                value.toString().startsWith(QStringLiteral("category:"), Qt::CaseInsensitive)) {
                continue;
            }
            updatedTags.append(value);
        }
        updatedTags.append(categoryTag);
        annotation.tagsJson = QJsonDocument(updatedTags).toJson(QJsonDocument::Compact).toStdString();
        if (!database_->upsertAnnotation(annotation)) {
            ++failedCount;
            const QString error = QString::fromStdString(database_->lastError());
            if (firstFailure.isEmpty()) firstFailure = error;
            journal_->log(QStringLiteral("album.category.save_failed"),
                QStringLiteral("asset=%1 error=%2").arg(assetId).arg(error),
                iep::core::SessionLogLevel::Error);
            continue;
        }

        ++assignedCount;
        journal_->log(QStringLiteral("album.category.assigned"),
            QStringLiteral("asset=%1 category=%2").arg(assetId).arg(categoryTag));
    }

    const QString summary = tr("Категория «%1» назначена: успешно %2 из %3; ошибок: %4.")
        .arg(categoryTag)
        .arg(assignedCount)
        .arg(static_cast<qulonglong>(assetIds.size()))
        .arg(failedCount);
    if (failedCount > 0 && assignedCount == 0) {
        statusBar()->showMessage(tr("%1 %2").arg(summary, firstFailure), 15000);
    } else if (failedCount > 0) {
        statusBar()->showMessage(tr("%1 Причина первой ошибки: %2").arg(summary, firstFailure), 15000);
    } else {
        statusBar()->showMessage(summary, 12000);
    }
}
void MainWindow::showImage(const std::filesystem::path& path, iep::core::PreviewAdjustments settings, int page) {
    resetEditHistory();
    currentPage_ = page;
    adjustments_ = settings;
    currentPreview_ = QImage();
    if (ocrText_) ocrText_->clear();
    if (activePreviewCancel_) activePreviewCancel_->store(true, std::memory_order_relaxed);
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    activePreviewCancel_ = cancel;
    const std::uint64_t requestId = ++previewRequestId_;
    journal_->log(QStringLiteral("image.preview.requested"), iep::core::ImageDecoder::toQString(path));

    const std::string key = iep::core::ImageDecoder::cacheKey(path);
    previewSourceKey_ = key;
    const auto previewKey = page == 0 ? key : "page:" + std::to_string(page) + ":" + key;
    if (!key.empty()) {
        const auto cached = previewCache_->get(previewKey);
        if (cached.has_value()) {
            iep::core::PreviewResult result;
            result.image = *cached;
            applyPreview(path, result);
            return;
        }
    }

    if (previewCanvas_) previewCanvas_->setMessage(tr("Загрузка изображения..."));
    detailLabel_->setText(iep::core::ImageDecoder::toQString(path));

    auto* watcher = new QFutureWatcher<PreviewTaskResult>(this);
    previewWatchers_.push_back(watcher);
    connect(watcher, &QFutureWatcher<PreviewTaskResult>::finished, this, [this, watcher]() {
        const auto task = watcher->result();
        const auto found = std::find(previewWatchers_.begin(), previewWatchers_.end(), watcher);
        if (found != previewWatchers_.end()) previewWatchers_.erase(found);
        watcher->deleteLater();
        if (task.requestId != previewRequestId_) return;
        applyPreview(task.path, task.preview);
    });

    const auto cache = previewCache_;
    watcher->setFuture(QtConcurrent::run([path, key, previewKey, page, cache, cancel, requestId]() {
        PreviewTaskResult task;
        task.requestId = requestId;
        task.path = path;
        if (cancel->load(std::memory_order_relaxed)) {
            task.preview.error = QStringLiteral("Preview request superseded.");
            return task;
        }
        task.preview = iep::core::ImageDecoder::decodeIsolatedPreview(path, QSize(2400, 1600), page, cancel.get());
        if (cancel->load(std::memory_order_relaxed)) {
            task.preview.image = QImage();
            task.preview.error = QStringLiteral("Preview request superseded.");
            return task;
        }
        if (task.preview.ok() && !key.empty()) {
            if (iep::core::ImageDecoder::cacheKey(path) == key) cache->put(previewKey, task.preview.image);
            else task.preview = {{}, QStringLiteral("Файл изменился при загрузке. Откройте его повторно.")};
        }
        return task;
    }));
}

void MainWindow::applyPreview(const std::filesystem::path& path,
                              const iep::core::PreviewResult& result) {
    if (!result.ok()) {
        currentPreview_ = QImage();
        if (previewCanvas_) previewCanvas_->setMessage(tr("Не удалось декодировать изображение: %1").arg(result.error));
        detailLabel_->clear();
        journal_->log(QStringLiteral("image.preview.failed"), result.error,
                      iep::core::SessionLogLevel::Warning);
        return;
    }

    currentPreview_ = result.image;
    if (ocrButton_) ocrButton_->setEnabled(!ocrWatcher_.isRunning());
    if (previewCanvas_) previewCanvas_->setImage(adjustments_.render(currentPreview_));
    journal_->log(QStringLiteral("image.preview.ready"),
        QStringLiteral("%1x%2").arg(currentPreview_.width()).arg(currentPreview_.height()));
    refreshPreviewPixmap();
    detailLabel_->setText(tr("%1 × %2 px · %3")
        .arg(currentPreview_.width()).arg(currentPreview_.height())
        .arg(iep::core::ImageDecoder::toQString(path.filename())));
    if (currentPage_ > 0) detailLabel_->setText(detailLabel_->text() + tr(" · Страница %1").arg(currentPage_ + 1));
    updatePropertiesPanel();
}

void MainWindow::updateStatus(const iep::core::ScanSummary& summary) {
    if (rootsTree_ && !currentRoot_.isEmpty()) {
        for (int i = 1; i < rootsTree_->topLevelItemCount(); ++i) {
            auto* item = rootsTree_->topLevelItem(i);
            if (item->data(0, Qt::UserRole).toString() == currentRoot_) {
                const QFileInfo rootInfo(currentRoot_);
                const QString rootName = rootInfo.fileName().isEmpty() ? currentRoot_ : rootInfo.fileName();
                item->setText(0, QStringLiteral("%1 (%2)").arg(rootName).arg(summary.indexedImages));
                break;
            }
        }
    }
    journal_->log(QStringLiteral("scan.finished"),
        QStringLiteral("candidates=%1 indexed=%2 errors=%3 cancelled=%4")
            .arg(summary.candidateImages).arg(summary.indexedImages)
            .arg(summary.errors).arg(summary.cancelled));
    const QString message = tr("Кандидатов: %1 · добавлено/обновлено: %2 · ошибок: %3 · папок: %4")
        .arg(summary.candidateImages).arg(summary.indexedImages)
        .arg(summary.errors).arg(summary.directoriesVisited);
    if (statusLabel_) statusLabel_->setText(message);
    if (statsLabel_) statsLabel_->setText(tr("%1 изображений · %2 ошибок")
        .arg(database_->assetCount()).arg(summary.errors));
    statusBar()->showMessage(message, 12000);
}

void MainWindow::showJournal() {
    journal_->log(QStringLiteral("journal.opened"));
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Журнал текущего сеанса"));
    dialog.resize(900, 560);
    auto* layout = new QVBoxLayout(&dialog);
    auto* filter = new QLineEdit(&dialog);
    filter->setPlaceholderText(tr("Поиск по времени, событию или сообщению"));
    filter->setClearButtonEnabled(true);
    layout->addWidget(filter);
    auto* output = new QPlainTextEdit(&dialog);
    output->setReadOnly(true);
    output->setLineWrapMode(QPlainTextEdit::NoWrap);
    const auto refresh = [this, output, filter]() {
        const auto rows = journal_->formattedEntries();
        output->setPlainText(rows.filter(filter->text(), Qt::CaseInsensitive).join(QChar(u'\n')));
    };
    connect(filter, &QLineEdit::textChanged, &dialog, refresh);
    refresh();
    layout->addWidget(output, 1);

    auto* buttons = new QHBoxLayout;
    auto* clearButton = new QPushButton(tr("Очистить журнал"), &dialog);
    auto* closeButton = new QPushButton(tr("Закрыть"), &dialog);
    buttons->addWidget(clearButton);
    buttons->addStretch();
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);
    connect(clearButton, &QPushButton::clicked, &dialog, [this, refresh]() {
        journal_->clear();
        journal_->log(QStringLiteral("journal.cleared"));
        refresh();
    });
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    refreshPreviewPixmap();
}
} // namespace iep::app
