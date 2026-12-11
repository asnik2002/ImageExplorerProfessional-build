#pragma once
#include "iep/core/Database.h"
#include "iep/app/AssetListModel.h"
#include "iep/core/FileScanner.h"
#include "iep/core/ImageDecoder.h"
#include "iep/core/OcrEngine.h"
#include "iep/core/PreviewCache.h"
#include "iep/core/SessionJournal.h"
#include <QFutureWatcher>
#include <QImage>
#include <QMainWindow>
#include <QString>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

class QLabel;
class QListView;
class QPushButton;
class QLineEdit;
class QPlainTextEdit;
class QResizeEvent;

namespace iep::app {
class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(std::filesystem::path databasePath,
                        QWidget* parent = nullptr,
                        std::shared_ptr<iep::core::OcrEngine> ocrEngine = {});
    ~MainWindow() override;
protected:
    void resizeEvent(QResizeEvent* event) override;
private:
    struct PreviewTaskResult {
        std::uint64_t requestId{0};
        std::filesystem::path path;
        iep::core::PreviewResult preview;
    };
    struct OcrTaskResult {
        iep::core::OcrResult result;
        std::int64_t assetId{0};
        QString error;
        QString persistenceError;
        bool persisted{false};
    };

    void buildUi();
    void chooseFolderAndScan();
    void chooseAndOpenImage();
    void recognizeSelected();
    void applyOcrResult(const OcrTaskResult& result);
    void searchOcr();
    void loadLibrary();
    void showSelectedPreview();
    void showImage(const std::filesystem::path& path);
    void applyPreview(const std::filesystem::path& path,
                      const iep::core::PreviewResult& result);
    void updateStatus(const iep::core::ScanSummary& summary);
    void showJournal();

    std::filesystem::path databasePath_;
    std::unique_ptr<iep::core::Database> database_;
    std::shared_ptr<iep::core::SessionJournal> journal_;
    std::shared_ptr<iep::core::PreviewCache> previewCache_;
    std::shared_ptr<iep::core::OcrEngine> ocrEngine_;
    std::filesystem::path currentAssetPath_;
    std::int64_t currentAssetId_{0};
    std::int64_t currentAssetMtimeNs_{0};
    std::shared_ptr<std::atomic_bool> activePreviewCancel_;
    QFutureWatcher<iep::core::ScanSummary> scanWatcher_;
    QFutureWatcher<OcrTaskResult> ocrWatcher_;
    std::uint64_t previewRequestId_{0};
    std::vector<QFutureWatcher<PreviewTaskResult>*> previewWatchers_;
    QListView* assetList_{nullptr};
    iep::app::AssetListModel* assetModel_{nullptr};
    QLabel* previewLabel_{nullptr};
    QLabel* detailLabel_{nullptr};
    QPushButton* scanButton_{nullptr};
    QPushButton* ocrButton_{nullptr};
    QLineEdit* ocrSearchInput_{nullptr};
    QPushButton* ocrSearchButton_{nullptr};
    QPlainTextEdit* ocrText_{nullptr};
    QImage currentPreview_;
};
} // namespace iep::app
