#include "iep/app/MainWindow.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <QFileDialog>
#include <QDialog>
#include <QPlainTextEdit>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QItemSelectionModel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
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
        const auto summary = scanWatcher_.result();
        scanButton_->setEnabled(true);
        updateStatus(summary);
        loadLibrary();
        if (!summary.fatalError.empty()) {
            QMessageBox::warning(this, tr("Сканирование"), QString::fromStdString(summary.fatalError));
        }
    });
    connect(&ocrWatcher_, &QFutureWatcher<OcrTaskResult>::finished, this, [this]() {
        applyOcrResult(ocrWatcher_.result());
    });
}

MainWindow::~MainWindow() {
    if (activePreviewCancel_) activePreviewCancel_->store(true, std::memory_order_relaxed);
    if (scanWatcher_.isRunning()) scanWatcher_.waitForFinished();
    if (ocrWatcher_.isRunning()) ocrWatcher_.waitForFinished();
    for (auto* watcher : previewWatchers_) {
        if (watcher != nullptr && watcher->isRunning()) watcher->waitForFinished();
    }
    previewWatchers_.clear();
}

void MainWindow::buildUi() {
    setWindowTitle(tr("Image Explorer Professional — C++20"));
    resize(1280, 820);
    auto* toolbar = addToolBar(tr("Основные команды"));
    toolbar->setMovable(false);
    scanButton_ = new QPushButton(tr("Добавить папку"));
    auto* openButton = new QPushButton(tr("Открыть изображение"));
    ocrButton_ = new QPushButton(tr("Распознать текст"));
    ocrButton_->setEnabled(false);
    ocrSearchInput_ = new QLineEdit;
    ocrSearchInput_->setMinimumWidth(220);
    ocrSearchInput_->setPlaceholderText(tr("Поиск OCR: точная фраза"));
    auto* journalButton = new QPushButton(tr("Журнал сеанса"));
    ocrSearchButton_ = new QPushButton(tr("Найти OCR"));
    toolbar->addWidget(scanButton_);
    toolbar->addWidget(openButton);
    toolbar->addWidget(ocrButton_);
    toolbar->addWidget(ocrSearchInput_);
    toolbar->addWidget(ocrSearchButton_);
    toolbar->addWidget(journalButton);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    assetList_ = new QListView(splitter);
    assetList_->setMinimumWidth(300);
    assetList_->setViewMode(QListView::IconMode);
    assetList_->setFlow(QListView::LeftToRight);
    assetList_->setWrapping(true);
    assetList_->setResizeMode(QListView::Adjust);
    assetList_->setMovement(QListView::Static);
    assetList_->setIconSize(QSize(160, 120));
    assetList_->setGridSize(QSize(190, 160));
    assetList_->setSpacing(6);
    assetList_->setWordWrap(true);
    assetList_->setUniformItemSizes(true);
    assetModel_ = new iep::app::AssetListModel(database_.get(), 500, assetList_, previewCache_);
    assetList_->setModel(assetModel_);

    auto* previewPanel = new QWidget(splitter);
    auto* previewLayout = new QVBoxLayout(previewPanel);
    previewLabel_ = new QLabel(tr("Выберите изображение или добавьте папку"));
    previewLabel_->setAlignment(Qt::AlignCenter);
    previewLabel_->setMinimumSize(400, 300);
    previewLabel_->setStyleSheet(QStringLiteral(
        "QLabel { background: #20242b; color: #d7dce2; border: 1px solid #424a55; }"));
    detailLabel_ = new QLabel;
    detailLabel_->setWordWrap(true);
    auto* ocrLabel = new QLabel(tr("Распознанный текст (русский / английский)"));
    ocrText_ = new QPlainTextEdit(previewPanel);
    ocrText_->setReadOnly(true);
    ocrText_->setPlaceholderText(tr("Выберите изображение и нажмите «Распознать текст». Результат будет сохранён в локальный поисковый индекс."));
    ocrText_->setMinimumHeight(90);
    ocrText_->setMaximumHeight(180);
    previewLayout->addWidget(previewLabel_, 1);
    previewLayout->addWidget(detailLabel_);
    previewLayout->addWidget(ocrLabel);
    previewLayout->addWidget(ocrText_);
    splitter->addWidget(previewPanel);
    splitter->setStretchFactor(1, 1);
    setCentralWidget(splitter);
    statusBar()->showMessage(tr("Локальная обработка. Облачная передача отключена."));

    connect(journalButton, &QPushButton::clicked, this, [this]() { showJournal(); });
    connect(scanButton_, &QPushButton::clicked, this, [this]() { chooseFolderAndScan(); });
    connect(openButton, &QPushButton::clicked, this, [this]() { chooseAndOpenImage(); });
    connect(ocrButton_, &QPushButton::clicked, this, [this]() { recognizeSelected(); });
    connect(ocrSearchButton_, &QPushButton::clicked, this, [this]() { searchOcr(); });
    connect(ocrSearchInput_, &QLineEdit::returnPressed, this, [this]() { searchOcr(); });
    connect(assetList_->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex&, const QModelIndex&) { showSelectedPreview(); });
}

void MainWindow::chooseFolderAndScan() {
    if (scanWatcher_.isRunning()) return;
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Выберите папку с изображениями"));
    if (folder.isEmpty()) return;

    const std::filesystem::path root(folder.toStdWString());
    const auto databasePath = databasePath_;
    const auto journal = journal_;
    journal_->log(QStringLiteral("scan.start"), QString::fromStdWString(root.native()));
    scanButton_->setEnabled(false);
    statusBar()->showMessage(tr("Сканирование выполняется в фоновом потоке..."));

    scanWatcher_.setFuture(QtConcurrent::run([root, databasePath, journal]() {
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
        std::atomic_bool cancelRequested{false};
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
            asset.mtimeNs = modifiedNs(path);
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
    if (!file.isEmpty()) {
        journal_->log(QStringLiteral("image.open.requested"), file);
        currentAssetPath_ = std::filesystem::path(file.toStdWString());
        currentAssetId_ = 0;
        currentAssetMtimeNs_ = 0;
        ocrButton_->setEnabled(false);
        showImage(currentAssetPath_);
    }
}

void MainWindow::recognizeSelected() {
    if (ocrWatcher_.isRunning()) return;
    const std::int64_t assetId = currentAssetId_;
    const std::int64_t indexedMtime = currentAssetMtimeNs_;
    const auto path = currentAssetPath_;
    if (assetId <= 0 || path.empty()) {
        statusBar()->showMessage(tr("Выберите изображение из каталога или результата OCR-поиска."));
        return;
    }
    std::int64_t currentMtime = 0;
    if (!readModifiedNs(path, currentMtime) || currentMtime != indexedMtime) {
        statusBar()->showMessage(tr("Файл изменился после индексации. Сначала обновите каталог."));
        return;
    }

    const auto engine = ocrEngine_;
    const auto databasePath = databasePath_;
    const auto journal = journal_;
    const auto tessdataPath = pathFromQString(QCoreApplication::applicationDirPath()) / "tessdata";
    ocrButton_->setEnabled(false);
    ocrText_->setPlainText(tr("Распознавание выполняется в фоновом потоке..."));
    statusBar()->showMessage(tr("OCR: распознавание русского и английского текста..."));

    ocrWatcher_.setFuture(QtConcurrent::run([engine, databasePath, journal, tessdataPath,
                                              path, assetId, indexedMtime]() {
        OcrTaskResult task;
        task.assetId = assetId;
        std::int64_t beforeMtime = 0;
        if (!readModifiedNs(path, beforeMtime) || beforeMtime != indexedMtime) {
            task.error = QStringLiteral("Файл изменился после индексации. Обновите каталог и повторите OCR.");
            return task;
        }
        if (!engine->isReady() && !engine->initialize(tessdataPath, "eng+rus")) {
            task.error = QString::fromStdString(engine->lastError());
            journal->log(QStringLiteral("ocr.initialize.failed"), task.error,
                         iep::core::SessionLogLevel::Error);
            return task;
        }

        iep::core::OcrOptions options;
        options.dpi = 300;
        options.pageSegMode = 3;
        task.result = engine->recognizeFile(path, options);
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

        std::vector<iep::core::RecognitionRegionRecord> regions;
        regions.reserve(task.result.regions.size());
        for (const auto& source : task.result.regions) {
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
        iep::core::Database writer(databasePath);
        if (!writer.open()) {
            task.persistenceError = QString::fromStdString(writer.lastError());
            journal->log(QStringLiteral("ocr.persistence.failed"), task.persistenceError,
                         iep::core::SessionLogLevel::Error);
            return task;
        }
        if (!writer.saveRecognition(assetId, indexedMtime, "Tesseract 5.5.5", "eng+rus",
                                     optionsJson, task.result.text, metricsJson, regions)) {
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

void MainWindow::applyOcrResult(const OcrTaskResult& result) {
    ocrButton_->setEnabled(currentAssetId_ > 0 && !ocrWatcher_.isRunning());
    if (result.assetId > 0 && result.assetId != currentAssetId_) {
        statusBar()->showMessage(tr("OCR завершён для ранее выбранного изображения; результат сохранён в каталоге."), 10000);
        journal_->log(QStringLiteral("ocr.ui.result_for_previous_selection"),
                      QStringLiteral("asset=%1 persisted=%2").arg(result.assetId).arg(result.persisted));
        return;
    }
    if (!result.error.isEmpty()) {
        ocrText_->setPlainText(tr("Ошибка OCR: %1").arg(result.error));
        statusBar()->showMessage(tr("Распознавание не завершено: %1").arg(result.error), 15000);
        journal_->log(QStringLiteral("ocr.ui.failed"), result.error,
                      iep::core::SessionLogLevel::Warning);
        return;
    }
    const QString recognized = QString::fromUtf8(
        result.result.text.data(), static_cast<qsizetype>(result.result.text.size()));
    ocrText_->setPlainText(recognized.trimmed().isEmpty()
        ? tr("Текст не обнаружен.") : recognized);
    const QString indexStatus = result.persisted
        ? tr("сохранено в поисковый индекс")
        : (result.persistenceError.isEmpty()
            ? tr("не сохранено")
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
        auto* item = new QListWidgetItem(name + QStringLiteral("\n") + snippet, list);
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
                dialog.accept();
                showImage(currentAssetPath_);
                ocrButton_->setEnabled(currentAssetId_ > 0 && !ocrWatcher_.isRunning());
            });
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    journal_->log(QStringLiteral("ocr.search.completed"),
                  QStringLiteral("query=%1 results=%2").arg(query).arg(results.size()));
    dialog.exec();
}

void MainWindow::loadLibrary() {
    currentAssetPath_.clear();
    currentAssetId_ = 0;
    currentAssetMtimeNs_ = 0;
    ocrButton_->setEnabled(false);
    assetModel_->reload();
    statusBar()->showMessage(tr("В каталоге: %1 изображений").arg(database_->assetCount()));
}

void MainWindow::showSelectedPreview() {
    const QModelIndex current = assetList_->currentIndex();
    if (!current.isValid()) {
        currentAssetPath_.clear();
        currentAssetId_ = 0;
        currentAssetMtimeNs_ = 0;
        ocrButton_->setEnabled(false);
        return;
    }
    const QString path = current.data(Qt::UserRole).toString();
    currentAssetPath_ = pathFromQString(path);
    currentAssetId_ = current.data(Qt::UserRole + 1).toLongLong();
    currentAssetMtimeNs_ = current.data(Qt::UserRole + 2).toLongLong();
    showImage(currentAssetPath_);
    ocrButton_->setEnabled(currentAssetId_ > 0 && !ocrWatcher_.isRunning());
}

void MainWindow::showImage(const std::filesystem::path& path) {
    if (ocrText_) ocrText_->clear();
    if (activePreviewCancel_) activePreviewCancel_->store(true, std::memory_order_relaxed);
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    activePreviewCancel_ = cancel;
    const std::uint64_t requestId = ++previewRequestId_;
    journal_->log(QStringLiteral("image.preview.requested"), iep::core::ImageDecoder::toQString(path));

    const std::string key = iep::core::ImageDecoder::cacheKey(path);
    if (!key.empty()) {
        const auto cached = previewCache_->get(key);
        if (cached.has_value()) {
            iep::core::PreviewResult result;
            result.image = *cached;
            applyPreview(path, result);
            return;
        }
    }

    previewLabel_->setPixmap(QPixmap());
    previewLabel_->setText(tr("Загрузка изображения..."));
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
    watcher->setFuture(QtConcurrent::run([path, key, cache, cancel, requestId]() {
        PreviewTaskResult task;
        task.requestId = requestId;
        task.path = path;
        if (cancel->load(std::memory_order_relaxed)) {
            task.preview.error = QStringLiteral("Preview request superseded.");
            return task;
        }
        task.preview = iep::core::ImageDecoder::decodePreview(path, QSize(2400, 1600));
        if (cancel->load(std::memory_order_relaxed)) {
            task.preview.image = QImage();
            task.preview.error = QStringLiteral("Preview request superseded.");
            return task;
        }
        if (task.preview.ok() && !key.empty()) cache->put(key, task.preview.image);
        return task;
    }));
}

void MainWindow::applyPreview(const std::filesystem::path& path,
                              const iep::core::PreviewResult& result) {
    if (!result.ok()) {
        currentPreview_ = QImage();
        previewLabel_->setPixmap(QPixmap());
        previewLabel_->setText(tr("Не удалось декодировать изображение: %1").arg(result.error));
        detailLabel_->clear();
        journal_->log(QStringLiteral("image.preview.failed"), result.error,
                      iep::core::SessionLogLevel::Warning);
        return;
    }

    currentPreview_ = result.image;
    journal_->log(QStringLiteral("image.preview.ready"),
        QStringLiteral("%1x%2").arg(currentPreview_.width()).arg(currentPreview_.height()));
    previewLabel_->setPixmap(QPixmap::fromImage(currentPreview_).scaled(
        previewLabel_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    detailLabel_->setText(tr("%1 × %2 px · %3")
        .arg(currentPreview_.width()).arg(currentPreview_.height())
        .arg(iep::core::ImageDecoder::toQString(path.filename())));
}

void MainWindow::updateStatus(const iep::core::ScanSummary& summary) {
    journal_->log(QStringLiteral("scan.finished"),
        QStringLiteral("candidates=%1 indexed=%2 errors=%3 cancelled=%4")
            .arg(summary.candidateImages).arg(summary.indexedImages)
            .arg(summary.errors).arg(summary.cancelled));
    statusBar()->showMessage(
        tr("Кандидатов: %1 · добавлено/обновлено: %2 · ошибок: %3 · папок: %4")
            .arg(summary.candidateImages).arg(summary.indexedImages)
            .arg(summary.errors).arg(summary.directoriesVisited), 12000);
}

void MainWindow::showJournal() {
    journal_->log(QStringLiteral("journal.opened"));
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Журнал текущего сеанса"));
    dialog.resize(900, 560);
    auto* layout = new QVBoxLayout(&dialog);
    auto* output = new QPlainTextEdit(&dialog);
    output->setReadOnly(true);
    output->setLineWrapMode(QPlainTextEdit::NoWrap);
    output->setPlainText(journal_->formattedEntries().join(QStringLiteral("\n")));
    layout->addWidget(output, 1);

    auto* buttons = new QHBoxLayout;
    auto* clearButton = new QPushButton(tr("Очистить журнал"), &dialog);
    auto* closeButton = new QPushButton(tr("Закрыть"), &dialog);
    buttons->addWidget(clearButton);
    buttons->addStretch();
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);
    connect(clearButton, &QPushButton::clicked, &dialog, [this, output]() {
        journal_->clear();
        output->clear();
        journal_->log(QStringLiteral("journal.cleared"));
        output->setPlainText(journal_->formattedEntries().join(QStringLiteral("\n")));
    });
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    dialog.exec();
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (!currentPreview_.isNull()) {
        previewLabel_->setPixmap(QPixmap::fromImage(currentPreview_).scaled(
            previewLabel_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}
} // namespace iep::app
