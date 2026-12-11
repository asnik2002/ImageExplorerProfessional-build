#pragma once
#include "iep/core/Database.h"
#include "iep/app/AssetListModel.h"
#include "iep/core/FileScanner.h"
#include "iep/core/ImageDecoder.h"
#include "iep/core/PreviewCache.h"
#include "iep/core/SessionJournal.h"
#include <QFutureWatcher>
#include <QImage>
#include <QMainWindow>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

class QLabel;
class QListView;
class QPushButton;
class QResizeEvent;

namespace iep::app {
class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(std::filesystem::path databasePath, QWidget* parent = nullptr);
    ~MainWindow() override;
protected:
    void resizeEvent(QResizeEvent* event) override;
private:
    struct PreviewTaskResult {
        std::uint64_t requestId{0};
        std::filesystem::path path;
        iep::core::PreviewResult preview;
    };

    void buildUi();
    void chooseFolderAndScan();
    void chooseAndOpenImage();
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
    std::shared_ptr<std::atomic_bool> activePreviewCancel_;
    QFutureWatcher<iep::core::ScanSummary> scanWatcher_;
    std::uint64_t previewRequestId_{0};
    std::vector<QFutureWatcher<PreviewTaskResult>*> previewWatchers_;
    QListView* assetList_{nullptr};
    iep::app::AssetListModel* assetModel_{nullptr};
    QLabel* previewLabel_{nullptr};
    QLabel* detailLabel_{nullptr};
    QPushButton* scanButton_{nullptr};
    QImage currentPreview_;
};
} // namespace iep::app
