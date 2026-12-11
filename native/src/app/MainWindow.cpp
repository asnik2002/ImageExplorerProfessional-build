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

MainWindow::MainWindow(std::filesystem::path databasePath, QWidget* parent)
    : QMainWindow(parent), databasePath_(std::move(databasePath)),
      database_(std::make_unique<iep::core::Database>(databasePath_)),
      journal_(std::make_shared<iep::core::SessionJournal>()),
      previewCache_(std::make_shared<iep::core::PreviewCache>()) {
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
}

MainWindow::~MainWindow() {
    if (activePreviewCancel_) activePreviewCancel_->store(true, std::memory_order_relaxed);
    if (scanWatcher_.isRunning()) scanWatcher_.waitForFinished();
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
    auto* journalButton = new QPushButton(tr("Журнал сеанса"));
    toolbar->addWidget(scanButton_);
    toolbar->addWidget(openButton);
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
    previewLayout->addWidget(previewLabel_, 1);
    previewLayout->addWidget(detailLabel_);
    splitter->addWidget(previewPanel);
    splitter->setStretchFactor(1, 1);
    setCentralWidget(splitter);
    statusBar()->showMessage(tr("Локальная обработка. Облачная передача отключена."));

    connect(journalButton, &QPushButton::clicked, this, [this]() { showJournal(); });
    connect(scanButton_, &QPushButton::clicked, this, [this]() { chooseFolderAndScan(); });
    connect(openButton, &QPushButton::clicked, this, [this]() { chooseAndOpenImage(); });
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
        showImage(std::filesystem::path(file.toStdWString()));
    }
}

void MainWindow::loadLibrary() {
    assetModel_->reload();
    statusBar()->showMessage(tr("В каталоге: %1 изображений").arg(database_->assetCount()));
}

void MainWindow::showSelectedPreview() {
    const QModelIndex current = assetList_->currentIndex();
    if (!current.isValid()) return;
    const QString path = current.data(Qt::UserRole).toString();
    showImage(pathFromQString(path));
}

void MainWindow::showImage(const std::filesystem::path& path) {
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
