#pragma once

#include "iep/core/Database.h"
#include "iep/app/AssetListModel.h"
#include "iep/app/PreviewCanvas.h"
#include "iep/core/FileScanner.h"
#include "iep/core/ImageDecoder.h"
#include "iep/core/OcrEngine.h"
#include "iep/core/PreviewCache.h"
#include "iep/core/PreviewAdjustments.h"
#include "iep/core/SessionJournal.h"

#include <QFutureWatcher>
#include <QImage>
#include <QMainWindow>
#include <QSettings>
#include <QString>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

class QAction;
class QCheckBox;
class QComboBox;
class QDockWidget;
class QFileSystemModel;
class QLabel;
class QLineEdit;
class QListView;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QProgressDialog;
class QPushButton;
class QResizeEvent;
class QSlider;
class QSpinBox;
class QSplitter;
class QTabWidget;
class QToolBar;
class QToolButton;
class QTreeView;
class QTreeWidget;
class QTimer;
class QWidget;

namespace iep::app {

class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(std::filesystem::path databasePath,
                        QWidget* parent = nullptr,
                        std::shared_ptr<iep::core::OcrEngine> ocrEngine = {});
    ~MainWindow() override;
    void scanFolder(const QString& folder);

protected:
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct PreviewTaskResult {
        std::uint64_t requestId{0};
        std::filesystem::path path;
        iep::core::PreviewResult preview;
    };
    struct OcrTaskResult {
        iep::core::OcrResult result;
        std::filesystem::path path;
        int page{0};
        std::int64_t sourceMtime{0};
        std::int64_t assetId{0};
        QString error;
        QString persistenceError;
        int batchTotal{0};
        int batchSaved{0};
        int batchFailed{0};
        int batchPagesSaved{0};
        bool persisted{false};
        bool cancelled{false};
    };
    enum class SimilaritySearchMode { Both, ExactOnly, VisualOnly };
    struct SimilarityMatch {
        iep::core::AssetRecord asset;
        int score{0};
        bool exact{false};
    };
    struct SimilarityTaskResult {
        SimilaritySearchMode mode{SimilaritySearchMode::Both};
        std::vector<SimilarityMatch> exactMatches;
        std::vector<SimilarityMatch> similarMatches;
        int processed{0};
        int total{0};
        int errors{0};
        int exactCount{0};
        int similarCount{0};
        bool globalRehash{false};
        std::vector<iep::core::CachedDuplicateGroup> freshGroups;
        bool cancelled{false};
        std::string error;
    };

    void requestWorkerStop();
    void buildUi();
    void buildMenus();
    void buildAlbumWorkspace(QWidget* leftPanel);
    void buildDockPanels();
    void chooseFolderAndScan();
    void chooseAndOpenImage();
    void openExternalImage(const QString& file, iep::core::PreviewAdjustments settings = {}, int page = 0);
    void projectFile(bool save);
    void exportOriginals(bool batch, bool allPages = false);
    void chooseTiffPage();
    void recognizeSelected();
    void recognizeBatch();
    void showCachedDuplicateGroups();
    void showCachedVisualGroups();
    void showIsolatedWicPreview(bool useQt = false);
    void rehashCatalogue();
    void recoverQuarantineReserve();
    void stageQuarantineReserve();
    void restoreQuarantineReserve();
    void toggleSlideshow();
    void advanceSlideshow();
    void stopSlideshow();
    bool showSlideshowAsset(std::int64_t id);
    void applyOcrResult(const OcrTaskResult& result);
    void searchOcr();
    void searchLibrary(const QString& rawQuery = QString(), bool useAlbumFilters = false);
    void findSimilarImages(SimilaritySearchMode mode = SimilaritySearchMode::Both);
    void applySimilaritySearchResult(const SimilarityTaskResult& result);
    void compareSelectedImages();
    void loadLibrary();
    void showSelectedPreview();
    void copySelectedToAlbum();
    void moveSelectedToAlbum();
    void refreshCurrentAnnotationControls();
    void saveCurrentAnnotation();
    void applyAnnotationsToSelection();
    void assignCurrentCategory();
    void showImage(const std::filesystem::path& path, iep::core::PreviewAdjustments settings = {}, int page = 0);
    void applyPreview(const std::filesystem::path& path,
                      const iep::core::PreviewResult& result);
    void updateStatus(const iep::core::ScanSummary& summary);
    void showJournal();
    void showPlaceholderDialog(const QString& title, const QString& description);
    enum class QuickControl { Brightness, Contrast, Rotate, Mirror, Reset };
    void adjustPreview(QuickControl control);
    void editLevels();
    void recordEdit(const iep::core::PreviewAdjustments& previous);
    void resetEditHistory();
    void stepEditHistory(bool redo);
    void showHistogram();
    void createImageSheet(bool captions);
    void createAnimatedGif();
    void exportPreviewCopy();
    void showCodecRegistry(bool runSamples);
    void showSettingsDialog();
    void showHelpDialog();
    void showFullscreenPreview();
    void applyTheme(const QString& theme);
    void updateThumbPositionButton();
    void applyThumbnailSettings();
    void refreshPreviewPixmap();
    void updatePropertiesPanel();
    void addLibraryRoot(const QString& path);

    std::filesystem::path databasePath_;
    std::unique_ptr<iep::core::Database> database_;
    std::shared_ptr<iep::core::SessionJournal> journal_;
    std::shared_ptr<iep::core::PreviewCache> previewCache_;
    std::shared_ptr<iep::core::OcrEngine> ocrEngine_;
    QSettings settings_;
    bool closing_{false};
    QTimer* closeRetry_{nullptr};
    std::shared_ptr<std::atomic_bool> scanCancel_;
    std::shared_ptr<std::atomic_bool> ocrCancel_;
    QTimer* batchOcrTimer_{nullptr};
    std::shared_ptr<std::atomic_int> batchOcrProgress_;

    std::filesystem::path currentAssetPath_;
    QString currentRoot_;
    std::int64_t currentAssetId_{0};
    std::int64_t currentAssetMtimeNs_{0};
    std::shared_ptr<std::atomic_bool> activePreviewCancel_;
    QFutureWatcher<iep::core::ScanSummary> scanWatcher_;
    QFutureWatcher<OcrTaskResult> ocrWatcher_;
    QFutureWatcher<SimilarityTaskResult> similarityWatcher_;
    std::shared_ptr<std::atomic_bool> similarityCancel_;
    std::shared_ptr<std::atomic_int> similarityProgress_;
    std::uint64_t previewRequestId_{0};
    std::vector<QFutureWatcher<PreviewTaskResult>*> previewWatchers_;
    std::shared_ptr<std::atomic_bool> exportCancel_;
    int currentPage_{0};
    std::string previewSourceKey_;
    std::vector<iep::core::PreviewAdjustments> undoEdits_, redoEdits_;
    QAction* undoEditAction_{nullptr};
    QAction* redoEditAction_{nullptr};
    QImage currentPreview_;
    iep::core::PreviewAdjustments adjustments_;
    int zoomPercent_{100};

    // Main 0.4.5-compatible workspace
    QToolBar* mainToolbar_{nullptr};
    QMenu* fileMenu_{nullptr};
    QMenu* viewMenu_{nullptr};
    QMenu* toolsMenu_{nullptr};
    QMenu* helpMenu_{nullptr};
    QMenu* settingsMenu_{nullptr};
    QAction* scanButton_{nullptr};
    QAction* ocrButton_{nullptr};
    QAction* fullscreenAction_{nullptr};
    QLineEdit* searchEdit_{nullptr};
    QTimer* searchTimer_{nullptr};
    QTimer* slideshowTimer_{nullptr};
    std::vector<std::int64_t> slideshowIds_;
    int slideshowPosition_{-1};

    QSplitter* mainSplitter_{nullptr};
    QSplitter* albumSplitter_{nullptr};
    QWidget* previewPanel_{nullptr};
    QLabel* previewTitle_{nullptr};
    PreviewCanvas* previewCanvas_{nullptr};
    QLabel* detailLabel_{nullptr};
    QLabel* zoomLabel_{nullptr};
    QToolButton* previousButton_{nullptr};
    QToolButton* nextButton_{nullptr};
    QToolButton* slideshowButton_{nullptr};
    QToolButton* fullscreenButton_{nullptr};

    QListView* assetList_{nullptr};
    iep::app::AssetListModel* assetModel_{nullptr};
    QDockWidget* thumbnailsDock_{nullptr};
    QDockWidget* infoDock_{nullptr};
    QDockWidget* groupsDock_{nullptr};
    QDockWidget* recognitionDock_{nullptr};
    QSlider* thumbSizeSlider_{nullptr};
    QSlider* thumbSpacingSlider_{nullptr};
    QSlider* zoomSlider_{nullptr};
    QToolButton* thumbPositionButton_{nullptr};
    QTreeWidget* rootsTree_{nullptr};
    QTreeWidget* propertiesTree_{nullptr};
    QTreeWidget* metadataTree_{nullptr};
    QTreeWidget* groupsTree_{nullptr};
    QTreeWidget* recognitionTree_{nullptr};
    QTabWidget* infoTabs_{nullptr};
    QPlainTextEdit* ocrText_{nullptr};
    QLineEdit* ocrSearchInput_{nullptr};
    QPushButton* ocrSearchButton_{nullptr};

    QTabWidget* albumTabs_{nullptr};
    QFileSystemModel* albumFsModel_{nullptr};
    QTreeView* albumTree_{nullptr};
    QLabel* albumDestinationLabel_{nullptr};
    QLineEdit* albumSearchInput_{nullptr};
    QComboBox* albumCategoryCombo_{nullptr};
    QComboBox* albumFormatCombo_{nullptr};
    QComboBox* albumRatingCombo_{nullptr};
    QComboBox* albumScopeCombo_{nullptr};
    QSpinBox* albumSimilaritySpin_{nullptr};
    QPushButton* albumCopyButton_{nullptr};
    QPushButton* albumMoveButton_{nullptr};
    QPushButton* albumSearchButton_{nullptr};
    QPushButton* albumSimilarButton_{nullptr};
    QPushButton* albumAssignCategoryButton_{nullptr};
    QCheckBox* albumFavoriteCheck_{nullptr};
    QComboBox* albumRatingEditCombo_{nullptr};
    QPushButton* albumSaveAnnotationButton_{nullptr};
    QPushButton* albumApplyAnnotationsButton_{nullptr};
    QPushButton* albumResetSearchButton_{nullptr};

    QComboBox* languageCombo_{nullptr};
    QComboBox* themeCombo_{nullptr};
    QToolButton* voiceButton_{nullptr};
    QToolButton* helpButton_{nullptr};
    QLabel* statusLabel_{nullptr};
    QLabel* statsLabel_{nullptr};
    QProgressBar* progressBar_{nullptr};
    QPushButton* ocrCancelButton_{nullptr};
    QProgressDialog* similarityProgressDialog_{nullptr};
    QTimer* similarityProgressTimer_{nullptr};
};

} // namespace iep::app
