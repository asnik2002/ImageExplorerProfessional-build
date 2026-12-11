#include "iep/app/MainWindow.h"
#include "iep/core/ImageDecoder.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <QFileDialog>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>

#include <chrono>
#include <stdexcept>
#include <system_error>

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
} // namespace

MainWindow::MainWindow(std::filesystem::path databasePath, QWidget* parent)
    : QMainWindow(parent), databasePath_(std::move(databasePath)),
      database_(std::make_unique<iep::core::Database>(databasePath_)) {
    if (!database_->open()) {
        throw std::runtime_error("Cannot initialize local database: " + database_->lastError());
    }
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
    if (scanWatcher_.isRunning()) scanWatcher_.waitForFinished();
}

void MainWindow::buildUi() {
    setWindowTitle(tr("Image Explorer Professional — C++20"));
    resize(1280, 820);
    auto* toolbar = addToolBar(tr("Основные команды"));
    toolbar->setMovable(false);
    scanButton_ = new QPushButton(tr("Добавить папку"));
    auto* openButton = new QPushButton(tr("Открыть изображение"));
    toolbar->addWidget(scanButton_);
    toolbar->addWidget(openButton);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    assetList_ = new QListWidget(splitter);
    assetList_->setMinimumWidth(300);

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
    statusBar()->showMessage(tr("Локальный режим. Сетевые запросы не используются."));

    connect(scanButton_, &QPushButton::clicked, this, [this]() { chooseFolderAndScan(); });
    connect(openButton, &QPushButton::clicked, this, [this]() { chooseAndOpenImage(); });
    connect(assetList_, &QListWidget::currentRowChanged, this, [this](int) { showSelectedPreview(); });
}

void MainWindow::chooseFolderAndScan() {
    if (scanWatcher_.isRunning()) return;
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Выберите папку с изображениями"));
    if (folder.isEmpty()) return;

    const std::filesystem::path root(folder.toStdWString());
    const auto databasePath = databasePath_;
    scanButton_->setEnabled(false);
    statusBar()->showMessage(tr("Сканирование выполняется в фоновом потоке..."));

    scanWatcher_.setFuture(QtConcurrent::run([root, databasePath]() {
        iep::core::ScanSummary summary;
        iep::core::Database workerDatabase(databasePath);
        if (!workerDatabase.open()) {
            summary.fatalError = workerDatabase.lastError();
            return summary;
        }

        iep::core::FileScanner scanner;
        summary = scanner.scan(root, [&workerDatabase, &root](const std::filesystem::path& path) {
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
            return workerDatabase.upsertAsset(asset);
        });
        return summary;
    }));
}

void MainWindow::chooseAndOpenImage() {
    const QString file = QFileDialog::getOpenFileName(
        this, tr("Открыть изображение"), QString(), tr("Изображения (*.*)"));
    if (!file.isEmpty()) showImage(std::filesystem::path(file.toStdWString()));
}

void MainWindow::loadLibrary() {
    assetList_->clear();
    const auto assets = database_->listAssets(0, 5000);
    for (const auto& asset : assets) {
        auto* item = new QListWidgetItem(QString::fromStdString(asset.nameUtf8));
        item->setData(Qt::UserRole, QString::fromStdString(asset.pathUtf8));
        item->setToolTip(QString::fromStdString(asset.pathUtf8));
        assetList_->addItem(item);
    }
    statusBar()->showMessage(tr("В каталоге: %1 изображений").arg(database_->assetCount()));
}

void MainWindow::showSelectedPreview() {
    const auto* item = assetList_->currentItem();
    if (item == nullptr) return;
    const QString path = item->data(Qt::UserRole).toString();
    showImage(std::filesystem::u8path(path.toUtf8().constData()));
}

void MainWindow::showImage(const std::filesystem::path& path) {
    const auto result = iep::core::ImageDecoder::decodePreview(path, QSize(2400, 1600));
    if (!result.ok()) {
        currentPreview_ = QImage();
        previewLabel_->setPixmap(QPixmap());
        previewLabel_->setText(tr("Не удалось декодировать изображение: %1").arg(result.error));
        detailLabel_->clear();
        return;
    }

    currentPreview_ = result.image;
    previewLabel_->setPixmap(QPixmap::fromImage(currentPreview_).scaled(
        previewLabel_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    detailLabel_->setText(tr("%1 × %2 px · %3")
        .arg(currentPreview_.width()).arg(currentPreview_.height())
        .arg(QString::fromStdWString(path.filename().native())));
}

void MainWindow::updateStatus(const iep::core::ScanSummary& summary) {
    statusBar()->showMessage(
        tr("Кандидатов: %1 · добавлено/обновлено: %2 · ошибок: %3 · папок: %4")
            .arg(summary.candidateImages).arg(summary.indexedImages)
            .arg(summary.errors).arg(summary.directoriesVisited), 12000);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (!currentPreview_.isNull()) {
        previewLabel_->setPixmap(QPixmap::fromImage(currentPreview_).scaled(
            previewLabel_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}
} // namespace iep::app
