#include "iep/app/MainWindow.h"
#include "iep/core/ImageMetadataReader.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QDir>
#include <QList>
#include <QVariant>
#include <QVariantList>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QListView>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScreen>
#include <QShortcut>
#include <QSizePolicy>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QTabWidget>
#include <QTextBrowser>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <system_error>
#include <functional>
#include <utility>

namespace iep::app {
namespace {

QAction* addMenuAction(QMenu* menu, const QString& text, QObject* owner,
                       const std::function<void()>& callback,
                       const QKeySequence& shortcut = {}) {
    auto* action = new QAction(text, owner);
    if (!shortcut.isEmpty()) action->setShortcut(shortcut);
    QObject::connect(action, &QAction::triggered, owner, [callback]() {
        if (callback) callback();
    });
    menu->addAction(action);
    return action;
}

QToolButton* makeToolButton(QWidget* parent, const QString& text,
                            const QString& tooltip,
                            const std::function<void()>& callback) {
    auto* button = new QToolButton(parent);
    button->setText(text);
    button->setToolTip(tooltip);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    QObject::connect(button, &QToolButton::clicked, parent, [callback]() {
        if (callback) callback();
    });
    return button;
}

void setTreeColumns(QTreeWidget* tree, const QStringList& headers) {
    tree->setColumnCount(headers.size());
    tree->setHeaderLabels(headers);
    if (headers.size() > 1) {
        tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        for (int i = 1; i < headers.size() - 1; ++i)
            tree->header()->setSectionResizeMode(i, QHeaderView::ResizeToContents);
        tree->header()->setSectionResizeMode(headers.size() - 1, QHeaderView::Stretch);
    }
}

} // namespace

void MainWindow::buildUi() {
    const int screenWidth = QGuiApplication::primaryScreen()
        ? QGuiApplication::primaryScreen()->geometry().width() : 1280;
    const int desiredLibraryWidth = screenWidth >= 1500 ? 232 : 220;
    const int desiredPropertiesWidth = 120;
    setWindowTitle(tr("Image Explorer Professional — 0.4.6 C++20"));
    setMinimumSize(1280, 800);
    resize(1700, 1050);
    setStyleSheet(QStringLiteral(
        "QMainWindow::separator { width:9px; height:9px; background:#526275; }"
        "QMainWindow::separator:hover { background:#459ce2; }"));
    setDockNestingEnabled(true);
    setAnimated(true);

    mainToolbar_ = addToolBar(tr("Основные действия"));
    mainToolbar_->setObjectName(QStringLiteral("IEPMainToolbar"));
    mainToolbar_->setMovable(false);
    mainToolbar_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);

    const auto addToolbarAction = [this](const QString& text, QStyle::StandardPixmap icon,
                                         const QString& tooltip,
                                         const std::function<void()>& callback) {
        auto* action = mainToolbar_->addAction(style()->standardIcon(icon), text);
        action->setToolTip(tooltip);
        connect(action, &QAction::triggered, this, [callback]() {
            if (callback) callback();
        });
        return action;
    };

    addToolbarAction(tr("Добавить папку"), QStyle::SP_DirOpenIcon,
        tr("Добавить папку изображений в библиотеку и запустить сканирование."),
        [this]() { chooseFolderAndScan(); });
    scanButton_ = addToolbarAction(tr("Сканировать"), QStyle::SP_BrowserReload,
        tr("Повторно просканировать выбранную папку."),
        [this]() { chooseFolderAndScan(); });
    auto* exactDuplicatesAction = addToolbarAction(tr("Точные дубликаты"), QStyle::SP_FileDialogDetailedView,
        tr("Найти побайтно одинаковые изображения по SHA-256."),
        [this]() { findSimilarImages(SimilaritySearchMode::ExactOnly); });
    exactDuplicatesAction->setObjectName(QStringLiteral("IEPExactDuplicatesAction"));
    auto* visualSimilarAction = addToolbarAction(tr("Похожие фото"), QStyle::SP_FileDialogContentsView,
        tr("Найти визуально похожие изображения по pHash/dHash и заданному порогу."),
        [this]() { findSimilarImages(SimilaritySearchMode::VisualOnly); });
    visualSimilarAction->setObjectName(QStringLiteral("IEPVisualSimilarAction"));
    auto* compareAction = addToolbarAction(tr("Сравнить"), QStyle::SP_FileDialogInfoView,
        tr("Сравнить два выбранных изображения: рядом, наложение или разница."),
        [this]() { compareSelectedImages(); });
    compareAction->setObjectName(QStringLiteral("IEPCompareImagesAction"));
    addToolbarAction(tr("Редактор"), QStyle::SP_FileDialogContentsView,
        tr("Открыть редактор изображения."),
        [this]() { editLevels(); });
    ocrButton_ = addToolbarAction(tr("Распознавание"), QStyle::SP_MessageBoxInformation,
        tr("Распознать текст на выбранном изображении локально."),
        [this]() {
            if (recognitionDock_) recognitionDock_->show();
            recognizeSelected();
        });
    ocrButton_->setObjectName(QStringLiteral("IEPToolbarOcr"));
    addToolbarAction(tr("Карантин"), QStyle::SP_TrashIcon,
        tr("Создать резерв карантина без удаления оригинала."),
        [this]() { stageQuarantineReserve(); });
    addToolbarAction(tr("Конвертация"), QStyle::SP_DriveHDIcon,
        tr("Пакетная конвертация выбранных изображений."),
        [this]() { exportOriginals(true); });

    mainToolbar_->addSeparator();
    searchEdit_ = new QLineEdit(mainToolbar_);
    searchEdit_->setObjectName(QStringLiteral("IEPLibrarySearch"));
    searchEdit_->setPlaceholderText(tr("Поиск по библиотеке… Например: найди чеки за март"));
    searchEdit_->setToolTip(tr("Локальный поиск по имени, пути, тегам и OCR. Фильтры: ext:png, rating:4+, fav:1/fav:0, size>1mb, size<1mb, ocr:смета."));
    searchEdit_->setClearButtonEnabled(true);
    searchEdit_->setMaximumWidth(330);
    mainToolbar_->addWidget(searchEdit_);
    searchTimer_ = new QTimer(this);
    searchTimer_->setSingleShot(true);
    searchTimer_->setInterval(250);
    connect(searchEdit_, &QLineEdit::textChanged, searchTimer_, qOverload<>(&QTimer::start));
    connect(searchTimer_, &QTimer::timeout, this, [this]() {
        const QString query = searchEdit_->text().trimmed();
        if (!query.isEmpty())
            statusBar()->showMessage(tr("Поиск по библиотеке: %1").arg(query), 5000);
    });
    connect(searchEdit_, &QLineEdit::returnPressed, this, [this]() {
        const QString query = searchEdit_->text().trimmed();
        if (!query.isEmpty()) searchLibrary(query, false);
    });

    auto* central = new QWidget(this);
    auto* outer = new QVBoxLayout(central);
    outer->setContentsMargins(6, 6, 6, 6);
    outer->setSpacing(6);
    mainSplitter_ = new QSplitter(Qt::Horizontal, central);
    mainSplitter_->setObjectName(QStringLiteral("IEPMainSplitter"));
    mainSplitter_->setChildrenCollapsible(false);

    auto* leftPanel = new QWidget(mainSplitter_);
    leftPanel->setObjectName(QStringLiteral("IEPLeftWorkspace"));
    leftPanel->setMinimumWidth(220);
    buildAlbumWorkspace(leftPanel);
    mainSplitter_->addWidget(leftPanel);

    previewPanel_ = new QWidget(mainSplitter_);
    previewPanel_->setObjectName(QStringLiteral("IEPPreviewWorkspace"));
    auto* previewLayout = new QVBoxLayout(previewPanel_);
    previewLayout->setContentsMargins(0, 0, 0, 0);
    previewLayout->setSpacing(6);

    auto* previewHeaderWidget = new QWidget(previewPanel_);
    previewHeaderWidget->setObjectName(QStringLiteral("IEPPreviewHeaderContent"));
    auto* previewHeader = new QHBoxLayout(previewHeaderWidget);
    previewHeader->setContentsMargins(0, 0, 0, 0);
    previewHeader->setSpacing(6);
    previewTitle_ = new QLabel(tr("ПРЕДВАРИТЕЛЬНЫЙ ПРОСМОТР"), previewPanel_);
    previewTitle_->setObjectName(QStringLiteral("IEPPreviewTitle"));
    previewTitle_->setStyleSheet(QStringLiteral("font-weight:600; letter-spacing:1px;"));
    previewHeader->addWidget(previewTitle_, 1);

    auto* brightnessButton = makeToolButton(previewPanel_, tr("☀ Яркость"),
        tr("Яркость только в просмотре."),
        [this]() { adjustPreview(QuickControl::Brightness); });

    brightnessButton->setObjectName(QStringLiteral("IEPQuickBrightness"));
    auto* contrastButton = makeToolButton(previewPanel_, tr("◐ Контраст"),
        tr("Контраст только в просмотре."),
        [this]() { adjustPreview(QuickControl::Contrast); });

    contrastButton->setObjectName(QStringLiteral("IEPQuickContrast"));
    auto* rotateButton = makeToolButton(previewPanel_, tr("↻ 90°"),
        tr("Поворот направо на 90°."),
        [this]() { adjustPreview(QuickControl::Rotate); });

    rotateButton->setObjectName(QStringLiteral("IEPQuickRotate"));
    auto* mirrorButton = makeToolButton(previewPanel_, tr("⇆ Отразить"),
        tr("Отражение по горизонтали."),
        [this]() { adjustPreview(QuickControl::Mirror); });

    mirrorButton->setObjectName(QStringLiteral("IEPQuickMirror"));
    auto* resetViewButton = makeToolButton(previewPanel_, tr("↺ Сброс"),
        tr("Сброс визуальных поправок."),
        [this]() { adjustPreview(QuickControl::Reset); });

    resetViewButton->setObjectName(QStringLiteral("IEPQuickReset"));
    previewHeader->addWidget(brightnessButton);
    previewHeader->addWidget(contrastButton);
    previewHeader->addWidget(rotateButton);
    previewHeader->addWidget(mirrorButton);
    previewHeader->addWidget(resetViewButton);

    previousButton_ = makeToolButton(previewPanel_, tr("◀ Назад"),
        tr("Назад (стрелка влево)."),
        [this]() {
            if (!assetList_ || assetModel_->rowCount() <= 0) return;
            const int row = std::max(0, assetList_->currentIndex().row() - 1);
            assetList_->setCurrentIndex(assetModel_->index(row, 0));
        });
    previousButton_->setObjectName(QStringLiteral("IEPPreviousImage"));
    slideshowButton_ = makeToolButton(previewPanel_, tr("▶"),
        tr("Автопросмотр: запуск / пауза."),
        [this]() { toggleSlideshow(); });
    slideshowButton_->setObjectName(QStringLiteral("IEPSlideshowButton"));
    slideshowTimer_ = new QTimer(this);
    slideshowTimer_->setObjectName(QStringLiteral("IEPSlideshowTimer"));
    slideshowTimer_->setTimerType(Qt::CoarseTimer);
    const int legacyInterval = std::clamp(
        settings_.value(QStringLiteral("slideshow_interval_ms"), 3000).toInt(), 1000, 60000);
    const int slideshowSeconds = std::clamp(
        settings_.value(QStringLiteral("slideshow_interval"), legacyInterval / 1000).toInt(), 1, 60);
    slideshowTimer_->setInterval(slideshowSeconds * 1000);
    connect(slideshowTimer_, &QTimer::timeout, this, &MainWindow::advanceSlideshow);
    nextButton_ = makeToolButton(previewPanel_, tr("Вперёд ▶"),
        tr("Вперёд (стрелка вправо)."),
        [this]() {
            if (!assetList_ || assetModel_->rowCount() <= 0) return;
            const int row = std::min(assetModel_->rowCount() - 1, assetList_->currentIndex().row() + 1);
            assetList_->setCurrentIndex(assetModel_->index(row, 0));
        });
    nextButton_->setObjectName(QStringLiteral("IEPNextImage"));
    fullscreenButton_ = makeToolButton(previewPanel_, QStringLiteral("⛶"),
        tr("Полноэкранный просмотр без панелей и элементов управления (F11)."),
        [this]() { showFullscreenPreview(); });
    fullscreenButton_->setObjectName(QStringLiteral("IEPFullscreenButton"));
    previewHeader->addWidget(previousButton_);
    previewHeader->addWidget(slideshowButton_);
    previewHeader->addWidget(nextButton_);
    previewHeader->addWidget(fullscreenButton_);
    previewHeader->addWidget(new QLabel(tr("Масштаб"), previewPanel_));
    zoomSlider_ = new QSlider(Qt::Horizontal, previewPanel_);
    zoomSlider_->setObjectName(QStringLiteral("IEPZoomSlider"));
    zoomSlider_->setRange(10, 1000);
    zoomSlider_->setValue(100);
    zoomSlider_->setMaximumWidth(150);
    connect(zoomSlider_, &QSlider::valueChanged, this, [this](int value) {
        zoomPercent_ = value;
        if (zoomLabel_) zoomLabel_->setText(QStringLiteral("%1%").arg(value));
        if (previewCanvas_) previewCanvas_->setZoom(value);
        refreshPreviewPixmap();
    });
    previewHeader->addWidget(zoomSlider_);
    zoomLabel_ = new QLabel(QStringLiteral("100%"), previewPanel_);
    previewHeader->addWidget(zoomLabel_);
    // Keep the preview header compact and non-constraining. Its buttons may
    // compress slightly as the preview pane narrows, while the workspace and
    // dock splitters remain independently resizable.
    previewHeader->setSpacing(3);
    previewHeaderWidget->setMinimumWidth(0);
    previewHeaderWidget->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    previewLayout->addWidget(previewHeaderWidget);
    previewLayout->setSizeConstraint(QLayout::SetNoConstraint);
    previewPanel_->setMinimumWidth(260);

    previewCanvas_ = new PreviewCanvas(previewPanel_);
    previewCanvas_->setMessage(tr("Выберите изображение"));
    previewCanvas_->setZoomChangedCallback([this](int value) {
        zoomPercent_ = value;
        if (zoomSlider_ && zoomSlider_->value() != value) zoomSlider_->setValue(value);
        if (zoomLabel_) zoomLabel_->setText(QStringLiteral("%1%").arg(value));
    });
    previewLayout->addWidget(previewCanvas_, 1);

    detailLabel_ = new QLabel(tr("Выберите изображение в каталоге"), previewPanel_);
    detailLabel_->setObjectName(QStringLiteral("IEPPreviewInfo"));
    detailLabel_->setWordWrap(true);
    detailLabel_->setMaximumHeight(48);
    detailLabel_->setMinimumHeight(20);
    previewLayout->addWidget(detailLabel_);

    mainSplitter_->addWidget(previewPanel_);
    // Restore the saved pane sizes first, then explicitly keep both panes
    // stretchable. A legacy splitter state can contain a zero stretch factor
    // and otherwise make the library/preview boundary appear fixed.
    mainSplitter_->setHandleWidth(7);
    albumSplitter_->setHandleWidth(7);
    const QByteArray savedMainSplitterState = settings_.value(QStringLiteral("main_splitter")).toByteArray();
    if (savedMainSplitterState.isEmpty()
        || !mainSplitter_->restoreState(savedMainSplitterState)) {
        mainSplitter_->setSizes({desiredLibraryWidth, std::max(1, width() - desiredLibraryWidth)});
    }
    mainSplitter_->setStretchFactor(0, 1);
    mainSplitter_->setStretchFactor(1, 1);
    mainSplitter_->setCollapsible(0, false);
    mainSplitter_->setCollapsible(1, false);
    mainSplitter_->setOpaqueResize(true);
    connect(mainSplitter_, &QSplitter::splitterMoved, this, [this] {
        settings_.setValue(QStringLiteral("main_splitter"), mainSplitter_->saveState());
    });
    outer->addWidget(mainSplitter_, 1);
    setCentralWidget(central);

    buildDockPanels();
    buildMenus();

    auto* emergencyExit = makeToolButton(menuBar(), QStringLiteral("×"),
        tr("Аварийный выход без сохранения. Немедленно завершить этот экземпляр."), [] {
#ifdef _WIN32
            TerminateProcess(GetCurrentProcess(), 86);
#endif
            std::_Exit(86);
        });
    emergencyExit->setObjectName(QStringLiteral("IEPEmergencyExit"));
    emergencyExit->setAccessibleName(tr("Аварийный выход без сохранения"));
    emergencyExit->setFocusPolicy(Qt::NoFocus);
    emergencyExit->setStyleSheet(QStringLiteral(
        "QToolButton#IEPEmergencyExit{background:#ad202a;color:white;font-weight:bold;padding:0 5px;}"
        "QToolButton#IEPEmergencyExit:hover{background:#d02635;}"));
    menuBar()->setCornerWidget(emergencyExit, Qt::TopLeftCorner);

    auto* corner = new QWidget(menuBar());
    auto* cornerLayout = new QHBoxLayout(corner);
    cornerLayout->setContentsMargins(4, 0, 4, 0);
    cornerLayout->setSpacing(6);
    languageCombo_ = new QComboBox(corner);
    languageCombo_->setObjectName(QStringLiteral("IEPLanguageSelector"));
    languageCombo_->addItem(QStringLiteral("RU"), QStringLiteral("ru"));
    languageCombo_->addItem(QStringLiteral("EN"), QStringLiteral("en"));
    languageCombo_->setCurrentIndex(settings_.value(QStringLiteral("language"), QStringLiteral("ru")).toString() == QStringLiteral("en") ? 1 : 0);
    connect(languageCombo_, &QComboBox::currentIndexChanged, this, [this](int) {
        settings_.setValue(QStringLiteral("language"), languageCombo_->currentData().toString());
        statusBar()->showMessage(languageCombo_->currentData().toString() == QStringLiteral("en")
            ? tr("English interface selected; complete translation is being migrated.")
            : tr("Выбран русский язык интерфейса."), 5000);
        updateThumbPositionButton();
    });
    cornerLayout->addWidget(languageCombo_);

    themeCombo_ = new QComboBox(corner);
    themeCombo_->setObjectName(QStringLiteral("IEPThemeSelector"));
    themeCombo_->addItem(tr("Системная"), QStringLiteral("system"));
    themeCombo_->addItem(tr("Тёмная"), QStringLiteral("dark"));
    themeCombo_->addItem(tr("Светлая"), QStringLiteral("light"));
    const QString savedTheme = settings_.value(QStringLiteral("theme"), QStringLiteral("system")).toString();
    themeCombo_->setCurrentIndex(std::max(0, themeCombo_->findData(savedTheme)));
    connect(themeCombo_, &QComboBox::currentIndexChanged, this, [this](int) {
        const QString theme = themeCombo_->currentData().toString();
        settings_.setValue(QStringLiteral("theme"), theme);
        applyTheme(theme);
    });
    cornerLayout->addWidget(themeCombo_);

    voiceButton_ = new QToolButton(corner);
    voiceButton_->setObjectName(QStringLiteral("IEPVoiceButton"));
    voiceButton_->setText(QStringLiteral("🎙"));
    voiceButton_->setToolTip(tr("Голосовое управление"));
    connect(voiceButton_, &QToolButton::clicked, this, [this]() {
        showPlaceholderDialog(tr("Голосовое управление"), tr("Настройка локального голосового управления. В этой сборке отображается интерфейс-заглушка."));
    });
    cornerLayout->addWidget(voiceButton_);

    helpButton_ = new QToolButton(corner);
    helpButton_->setObjectName(QStringLiteral("IEPHelpButton"));
    helpButton_->setText(QStringLiteral("?"));
    helpButton_->setToolTip(tr("Справка (F1)"));
    connect(helpButton_, &QToolButton::clicked, this, [this]() { showHelpDialog(); });
    cornerLayout->addWidget(helpButton_);
    menuBar()->setCornerWidget(corner, Qt::TopRightCorner);

    statusLabel_ = new QLabel(tr("Готово"), this);
    statusLabel_->setObjectName(QStringLiteral("IEPStatusLabel"));
    progressBar_ = new QProgressBar(this);
    progressBar_->setObjectName(QStringLiteral("IEPProgressBar"));
    progressBar_->setMaximumWidth(220);
    progressBar_->setRange(0, 1);
    progressBar_->setValue(0);
    progressBar_->setVisible(false);
    statsLabel_ = new QLabel(QString(), this);
    statsLabel_->setObjectName(QStringLiteral("IEPStatsLabel"));
    ocrCancelButton_ = new QPushButton(tr("Отменить OCR"), this);
    ocrCancelButton_->setObjectName(QStringLiteral("IEPOcrCancelButton"));
    ocrCancelButton_->setToolTip(tr("Остановить текущее распознавание. Незавершённый результат не будет сохранён."));
    ocrCancelButton_->setEnabled(false);
    ocrCancelButton_->setVisible(false);
    statusBar()->addWidget(statusLabel_, 1);
    statusBar()->addPermanentWidget(progressBar_);
    statusBar()->addPermanentWidget(statsLabel_);
    statusBar()->addPermanentWidget(ocrCancelButton_);

    connect(ocrCancelButton_, &QPushButton::clicked, this, [this]() {
        if (!ocrCancel_) return;
        ocrCancel_->store(true, std::memory_order_relaxed);
        ocrCancelButton_->setEnabled(false);
        ocrCancelButton_->setText(tr("Отмена..."));
        statusBar()->showMessage(tr("Запрошена отмена OCR. Текущий этап завершается безопасно..."), 8000);
        if (journal_) journal_->log(QStringLiteral("ocr.cancel.requested"));
    });
    connect(thumbnailsDock_, &QDockWidget::dockLocationChanged, this, [this](Qt::DockWidgetArea) {
        updateThumbPositionButton();
        settings_.setValue(QStringLiteral("window_state"), saveState());
    });
    connect(thumbPositionButton_, &QToolButton::clicked, this, [this]() {
        if (!thumbnailsDock_) return;
        if (dockWidgetArea(thumbnailsDock_) == Qt::RightDockWidgetArea)
            addDockWidget(Qt::BottomDockWidgetArea, thumbnailsDock_);
        else
            addDockWidget(Qt::RightDockWidgetArea, thumbnailsDock_);
        updateThumbPositionButton();
        settings_.setValue(QStringLiteral("thumbnail_dock_area"),
            dockWidgetArea(thumbnailsDock_) == Qt::RightDockWidgetArea ? QStringLiteral("right") : QStringLiteral("bottom"));
        settings_.setValue(QStringLiteral("window_state"), saveState());
    });

    const QByteArray savedState = settings_.value(QStringLiteral("window_state")).toByteArray();
    if (!savedState.isEmpty()) restoreState(savedState);
    const QByteArray savedGeometry = settings_.value(QStringLiteral("window_geometry")).toByteArray();
    if (!savedGeometry.isEmpty()) restoreGeometry(savedGeometry);
    if (settings_.value(QStringLiteral("thumbnail_dock_area"), QStringLiteral("bottom")).toString() == QStringLiteral("right"))
        addDockWidget(Qt::RightDockWidgetArea, thumbnailsDock_);

    updateThumbPositionButton();
    // Keep the original properties-dock target; the dock's own minimum size
    // and platform style determine its final visible width.
    if (savedState.isEmpty() && thumbnailsDock_ &&
        dockWidgetArea(thumbnailsDock_) == Qt::BottomDockWidgetArea) {
        // The Python 0.4.5 reference uses a 220px bottom thumbnail dock at 1280x800.
        resizeDocks({thumbnailsDock_}, {220}, Qt::Vertical);
    }
    if (savedState.isEmpty()) QTimer::singleShot(0, this, [this, desiredPropertiesWidth] {
        resizeDocks({infoDock_}, {desiredPropertiesWidth}, Qt::Horizontal);
    });
    applyThumbnailSettings();
    applyTheme(savedTheme);

    auto* helpShortcut = new QShortcut(QKeySequence(Qt::Key_F1), this);
    connect(helpShortcut, &QShortcut::activated, this, [this]() { showHelpDialog(); });
    auto* previousShortcut = new QShortcut(QKeySequence(Qt::Key_Left), this);
    previousShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(previousShortcut, &QShortcut::activated, this, [this]() { if (previousButton_) previousButton_->click(); });
    auto* nextShortcut = new QShortcut(QKeySequence(Qt::Key_Right), this);
    nextShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(nextShortcut, &QShortcut::activated, this, [this]() { if (nextButton_) nextButton_->click(); });
    auto* journalShortcut = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+L")), this);
    connect(journalShortcut, &QShortcut::activated, this, [this]() { showJournal(); });

}

void MainWindow::buildAlbumWorkspace(QWidget* leftPanel) {
    auto* leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(0, 0, 0, 0);
    leftLayout->setSpacing(2);

    auto* libraryPanel = new QWidget(leftPanel);
    auto* libraryLayout = new QVBoxLayout(libraryPanel);
    libraryLayout->setContentsMargins(0, 0, 0, 0);
    libraryLayout->setSpacing(6);
    auto* libraryTitle = new QLabel(tr("БИБЛИОТЕКА"), libraryPanel);
    libraryTitle->setObjectName(QStringLiteral("IEPLibraryTitle"));
    libraryTitle->setStyleSheet(QStringLiteral("font-weight:600; letter-spacing:1px;"));
    libraryLayout->addWidget(libraryTitle);

    rootsTree_ = new QTreeWidget(libraryPanel);
    rootsTree_->setObjectName(QStringLiteral("IEPRootsTree"));
    rootsTree_->setHeaderHidden(true);
    rootsTree_->setMinimumWidth(180);
    rootsTree_->setMinimumHeight(74);
    rootsTree_->setContextMenuPolicy(Qt::CustomContextMenu);
    rootsTree_->setSelectionMode(QAbstractItemView::SingleSelection);
    auto* allImages = new QTreeWidgetItem(QStringList{tr("Все изображения")});
    allImages->setData(0, Qt::UserRole, QString());
    rootsTree_->addTopLevelItem(allImages);
    const QStringList roots = settings_.value(QStringLiteral("library_roots")).toStringList();
    for (const QString& root : roots) {
        const QFileInfo info(root);
        const QString rootName = info.fileName().isEmpty() ? root : info.fileName();
        const QString rootLabel = info.exists()
            ? QStringLiteral("%1 (0)").arg(rootName)
            : QStringLiteral("%1 — недоступна").arg(rootName);
        auto* item = new QTreeWidgetItem(QStringList{rootLabel});
        item->setData(0, Qt::UserRole, root);
        item->setToolTip(0, root);
        if (!info.exists()) item->setDisabled(true);
        rootsTree_->addTopLevelItem(item);
    }
    rootsTree_->setCurrentItem(allImages);
    const QString lastRoot = settings_.value(QStringLiteral("last_root")).toString();
    if (!lastRoot.isEmpty()) {
        for (int i = 1; i < rootsTree_->topLevelItemCount(); ++i) {
            auto* item = rootsTree_->topLevelItem(i);
            if (item->data(0, Qt::UserRole).toString() == lastRoot) {
                rootsTree_->setCurrentItem(item);
                currentRoot_ = lastRoot;
                break;
            }
        }
    }
    libraryLayout->addWidget(rootsTree_, 1);

    auto* addFolderButton = new QPushButton(tr("＋ Добавить папку"), libraryPanel);
    addFolderButton->setObjectName(QStringLiteral("IEPAddLibraryFolder"));
    addFolderButton->setToolTip(tr("Добавить каталог изображений в библиотеку."));
    connect(addFolderButton, &QPushButton::clicked, this, [this]() { chooseFolderAndScan(); });
    libraryLayout->addWidget(addFolderButton);
    connect(rootsTree_, &QTreeWidget::itemSelectionChanged, this, [this]() {
        const auto* item = rootsTree_ ? rootsTree_->currentItem() : nullptr;
        if (!item) return;
        const QString root = item->data(0, Qt::UserRole).toString();
        stopSlideshow();
        currentRoot_ = root;
        settings_.setValue(QStringLiteral("last_root"), root);
    });
    connect(rootsTree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& position) {
        auto* item = rootsTree_ ? rootsTree_->itemAt(position) : nullptr;
        if (!item) return;
        const QString root = item->data(0, Qt::UserRole).toString();
        if (root.isEmpty()) return;
        QMenu menu(this);
        QAction* remove = menu.addAction(tr("Убрать папку из библиотеки"));
        if (menu.exec(rootsTree_->viewport()->mapToGlobal(position)) == remove) {
            QStringList roots = settings_.value(QStringLiteral("library_roots")).toStringList();
            roots.removeAll(root);
            settings_.setValue(QStringLiteral("library_roots"), roots);
            if (currentRoot_ == root) currentRoot_.clear();
            delete item;
            loadLibrary();
        }
    });

    auto* albumPanel = new QWidget(leftPanel);
    auto* albumLayout = new QVBoxLayout(albumPanel);
    albumLayout->setContentsMargins(2, 2, 2, 2);
    albumTabs_ = new QTabWidget(albumPanel);
    albumTabs_->setObjectName(QStringLiteral("IEPAlbumWorkspaceTabs"));
    albumLayout->addWidget(albumTabs_, 1);

    // Album destination tab (same hierarchy and control order as 0.4.5).
    auto* destinationTab = new QWidget(albumTabs_);
    auto* destinationLayout = new QVBoxLayout(destinationTab);
    destinationLayout->setContentsMargins(4, 4, 4, 4);
    auto* rootRow = new QHBoxLayout;
    auto* rootButton = new QPushButton(tr("Корневая папка…"), destinationTab);
    rootButton->setToolTip(tr("Выбрать корневую папку для фотоальбомов."));
    auto* newFolderButton = new QPushButton(tr("＋ Новая папка"), destinationTab);
    newFolderButton->setToolTip(tr("Создать подпапку внутри выбранной папки назначения."));
    rootRow->addWidget(rootButton);
    rootRow->addWidget(newFolderButton);
    destinationLayout->addLayout(rootRow);

    albumDestinationLabel_ = new QLabel(destinationTab);
    albumDestinationLabel_->setObjectName(QStringLiteral("IEPAlbumDestinationLabel"));
    albumDestinationLabel_->setWordWrap(true);
    QString albumRoot = settings_.value(QStringLiteral("album_root"),
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).toString();
    if (albumRoot.isEmpty() || !QFileInfo(albumRoot).isDir())
        albumRoot = QDir::homePath();
    albumFsModel_ = new QFileSystemModel(this);
    albumFsModel_->setFilter(QDir::Dirs | QDir::NoDotAndDotDot);
    albumFsModel_->setRootPath(albumRoot);
    albumTree_ = new QTreeView(destinationTab);
    albumTree_->setObjectName(QStringLiteral("IEPAlbumFolderTree"));
    albumTree_->setModel(albumFsModel_);
    albumTree_->setRootIndex(albumFsModel_->index(albumRoot));
    albumTree_->setCurrentIndex(albumFsModel_->index(albumRoot));
    albumTree_->setHeaderHidden(true);
    albumTree_->setColumnHidden(1, true);
    albumTree_->setColumnHidden(2, true);
    albumTree_->setColumnHidden(3, true);
    albumTree_->setSelectionBehavior(QAbstractItemView::SelectRows);
    albumTree_->setAlternatingRowColors(true);
    albumTree_->setMinimumHeight(110);
    destinationLayout->addWidget(albumDestinationLabel_);
    destinationLayout->addWidget(albumTree_, 1);

    auto* albumActions = new QGridLayout;
    albumCopyButton_ = new QPushButton(tr("Копировать фото сюда"), destinationTab);
    albumCopyButton_->setObjectName(QStringLiteral("IEPAlbumCopyButton"));
    albumCopyButton_->setToolTip(tr("Создать проверенную копию выбранного изображения. Исходник останется без изменений; существующие файлы не перезаписываются."));
    albumMoveButton_ = new QPushButton(tr("Переместить фото сюда"), destinationTab);
    albumMoveButton_->setObjectName(QStringLiteral("IEPAlbumMoveButton"));
    albumMoveButton_->setToolTip(tr("Переместить выбранные изображения: проверенная копия, обновление SQLite и удаление исходника только после успешной проверки. Существующие файлы не перезаписываются."));
    albumActions->addWidget(albumCopyButton_, 0, 0);
    albumActions->addWidget(albumMoveButton_, 0, 1);
    destinationLayout->addLayout(albumActions);
    albumTabs_->addTab(destinationTab, tr("Альбомы"));

    const auto updateAlbumDestination = [this]() {
        if (!albumTree_ || !albumFsModel_ || !albumDestinationLabel_) return;
        QModelIndex index = albumTree_->currentIndex();
        QString path = index.isValid() ? albumFsModel_->filePath(index) : albumFsModel_->rootPath();
        if (path.isEmpty()) path = albumFsModel_->rootPath();
        albumDestinationLabel_->setText(tr("Папка назначения: %1").arg(QDir::toNativeSeparators(path)));
    };
    connect(albumTree_->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [updateAlbumDestination](const QModelIndex&, const QModelIndex&) { updateAlbumDestination(); });
    updateAlbumDestination();
    connect(rootButton, &QPushButton::clicked, this, [this, updateAlbumDestination]() {
        const QString folder = QFileDialog::getExistingDirectory(this, tr("Корневая папка фотоальбомов"), albumFsModel_->rootPath());
        if (folder.isEmpty()) return;
        albumFsModel_->setRootPath(folder);
        albumTree_->setRootIndex(albumFsModel_->index(folder));
        albumTree_->setCurrentIndex(albumFsModel_->index(folder));
        settings_.setValue(QStringLiteral("album_root"), folder);
        updateAlbumDestination();
    });
    connect(newFolderButton, &QPushButton::clicked, this, [this, updateAlbumDestination]() {
        const QString parent = albumFsModel_->filePath(albumTree_->currentIndex()).isEmpty()
            ? albumFsModel_->rootPath() : albumFsModel_->filePath(albumTree_->currentIndex());
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("Новая папка альбома"), tr("Название папки:"), QLineEdit::Normal, QString(), &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        const QString path = QDir(parent).filePath(name.trimmed());
        if (!QDir().mkpath(path)) {
            QMessageBox::warning(this, tr("Альбомы"), tr("Не удалось создать папку: %1").arg(path));
            return;
        }
        albumTree_->setCurrentIndex(albumFsModel_->index(path));
        updateAlbumDestination();
    });
    connect(albumCopyButton_, &QPushButton::clicked, this, [this]() { copySelectedToAlbum(); });
    connect(albumMoveButton_, &QPushButton::clicked, this, [this]() { moveSelectedToAlbum(); });
    albumMoveButton_->setEnabled(false);
    albumCopyButton_->setEnabled(false);

    // Parameterized local search tab.
    auto* searchTab = new QWidget(albumTabs_);
    auto* searchLayout = new QVBoxLayout(searchTab);
    searchLayout->setContentsMargins(4, 4, 4, 4);
    albumSearchInput_ = new QLineEdit(searchTab);
    albumSearchInput_->setObjectName(QStringLiteral("IEPAlbumSearchText"));
    albumSearchInput_->setPlaceholderText(tr("Имя, путь, теги или текст OCR…"));
    albumSearchInput_->setToolTip(tr("Поиск по имени, пути, тегам и OCR. Фильтры: ext:png, rating:4+, fav:1/fav:0, size>1mb, size<1mb, ocr:смета."));
    searchLayout->addWidget(albumSearchInput_);

    auto* searchForm = new QFormLayout;
    albumCategoryCombo_ = new QComboBox(searchTab);
    albumCategoryCombo_->setObjectName(QStringLiteral("IEPAlbumCategoryFilter"));
    albumCategoryCombo_->addItems({tr("Все категории"), tr("Фотографии"), tr("Документы"), tr("Чертежи"), tr("Счета"), tr("Другое")});
    searchForm->addRow(tr("Категория"), albumCategoryCombo_);
    albumFormatCombo_ = new QComboBox(searchTab);
    albumFormatCombo_->addItem(tr("Все форматы"), QString());
    for (const QString& ext : {QStringLiteral("JPG"), QStringLiteral("PNG"), QStringLiteral("WEBP"),
                               QStringLiteral("TIFF"), QStringLiteral("GIF"), QStringLiteral("HEIC"),
                               QStringLiteral("AVIF"), QStringLiteral("BMP"), QStringLiteral("PDF"), QStringLiteral("SVG")})
        albumFormatCombo_->addItem(ext, ext.toLower());
    searchForm->addRow(tr("Формат"), albumFormatCombo_);
    albumRatingCombo_ = new QComboBox(searchTab);
    albumRatingCombo_->addItem(tr("Любой рейтинг"), QString());
    albumRatingCombo_->addItem(tr("От 3 звёзд"), QStringLiteral("3+"));
    albumRatingCombo_->addItem(tr("От 4 звёзд"), QStringLiteral("4+"));
    albumRatingCombo_->addItem(tr("Только 5 звёзд"), QStringLiteral("5"));
    searchForm->addRow(tr("Рейтинг"), albumRatingCombo_);
    albumScopeCombo_ = new QComboBox(searchTab);
    albumScopeCombo_->addItem(tr("Вся библиотека"), QStringLiteral("all"));
    albumScopeCombo_->addItem(tr("Текущая папка"), QStringLiteral("current"));
    searchForm->addRow(tr("Область"), albumScopeCombo_);
    albumSimilaritySpin_ = new QSpinBox(searchTab);
    albumSimilaritySpin_->setRange(50, 99);
    albumSimilaritySpin_->setValue(88);
    albumSimilaritySpin_->setSuffix(QStringLiteral(" %"));
    searchForm->addRow(tr("Сходство"), albumSimilaritySpin_);
    searchLayout->addLayout(searchForm);

    auto* annotationActions = new QHBoxLayout;
    albumFavoriteCheck_ = new QCheckBox(tr("Избранное"), searchTab);
    albumFavoriteCheck_->setObjectName(QStringLiteral("IEPAlbumFavoriteCheck"));
    albumFavoriteCheck_->setToolTip(tr("Отметить выбранное изображение как избранное."));
    albumRatingEditCombo_ = new QComboBox(searchTab);
    albumRatingEditCombo_->setObjectName(QStringLiteral("IEPAlbumRatingEdit"));
    albumRatingEditCombo_->addItem(tr("Без оценки"), 0);
    for (int rating = 1; rating <= 5; ++rating)
        albumRatingEditCombo_->addItem(QStringLiteral("%1 ★").arg(rating), rating);
    albumRatingEditCombo_->setToolTip(tr("Личная оценка выбранного изображения от 1 до 5 звёзд."));
    albumSaveAnnotationButton_ = new QPushButton(tr("Сохранить метки"), searchTab);
    albumSaveAnnotationButton_->setObjectName(QStringLiteral("IEPAlbumSaveAnnotation"));
    albumSaveAnnotationButton_->setToolTip(tr("Сохранить избранное и рейтинг текущего изображения."));
    albumApplyAnnotationsButton_ = new QPushButton(tr("Применить к выделенным"), searchTab);
    albumApplyAnnotationsButton_->setObjectName(QStringLiteral("IEPAlbumApplyAnnotations"));
    albumApplyAnnotationsButton_->setToolTip(tr("Применить выбранные избранное и рейтинг ко всем выделенным изображениям."));
    annotationActions->addWidget(albumFavoriteCheck_);
    annotationActions->addWidget(albumRatingEditCombo_, 1);
    annotationActions->addWidget(albumSaveAnnotationButton_);
    annotationActions->addWidget(albumApplyAnnotationsButton_);
    searchLayout->addLayout(annotationActions);

    auto* searchActions = new QGridLayout;
    albumSearchButton_ = new QPushButton(tr("Найти"), searchTab);
    albumSimilarButton_ = new QPushButton(tr("Дубликаты и похожие"), searchTab);
    albumSimilarButton_->setObjectName(QStringLiteral("IEPAlbumSimilarButton"));
    albumSimilarButton_->setToolTip(tr("Поиск точных копий по SHA-256 и визуально похожих изображений по pHash/dHash. Первый поиск рассчитывает хэши и сохраняет их в SQLite; повторные используют кэш."));
    albumAssignCategoryButton_ = new QPushButton(tr("Назначить категорию выделенным фото"), searchTab);
    albumAssignCategoryButton_->setObjectName(QStringLiteral("IEPAlbumAssignCategory"));
    albumResetSearchButton_ = new QPushButton(tr("Сбросить поиск"), searchTab);
    searchActions->addWidget(albumSearchButton_, 0, 0);
    searchActions->addWidget(albumSimilarButton_, 0, 1);
    searchActions->addWidget(albumAssignCategoryButton_, 1, 0, 1, 2);
    searchActions->addWidget(albumResetSearchButton_, 2, 0, 1, 2);
    searchLayout->addLayout(searchActions);
    auto* searchHint = new QLabel(tr("Поиск выполняется по локальному индексу: имя и путь файла, теги, категория и актуальный OCR-текст. Можно ограничить формат, рейтинг, избранное, размер и текущую папку."), searchTab);
    searchHint->setWordWrap(true);
    searchHint->setStyleSheet(QStringLiteral("font-size: 8pt; color: palette(mid);"));
    searchLayout->addWidget(searchHint);
    searchLayout->addStretch(1);
    albumTabs_->addTab(searchTab, tr("Поиск"));

    connect(albumSearchButton_, &QPushButton::clicked, this, [this]() {
        searchLibrary(albumSearchInput_ ? albumSearchInput_->text() : QString(), true);
    });
    connect(albumSearchInput_, &QLineEdit::returnPressed, this, [this]() {
        if (albumSearchButton_) albumSearchButton_->click();
    });
    connect(albumSimilarButton_, &QPushButton::clicked, this, [this]() { findSimilarImages(); });
    connect(albumAssignCategoryButton_, &QPushButton::clicked, this, [this]() { assignCurrentCategory(); });
    albumAssignCategoryButton_->setEnabled(false);
    connect(albumSaveAnnotationButton_, &QPushButton::clicked, this, [this]() { saveCurrentAnnotation(); });
    connect(albumApplyAnnotationsButton_, &QPushButton::clicked, this, [this]() { applyAnnotationsToSelection(); });
    albumFavoriteCheck_->setEnabled(false);
    albumRatingEditCombo_->setEnabled(false);
    albumSaveAnnotationButton_->setEnabled(false);
    albumApplyAnnotationsButton_->setEnabled(false);
    connect(albumResetSearchButton_, &QPushButton::clicked, this, [this]() {
        albumSearchInput_->clear();
        albumCategoryCombo_->setCurrentIndex(0);
        albumFormatCombo_->setCurrentIndex(0);
        albumRatingCombo_->setCurrentIndex(0);
        albumScopeCombo_->setCurrentIndex(0);
        albumSimilaritySpin_->setValue(88);
    });

    albumSplitter_ = new QSplitter(Qt::Vertical, leftPanel);
    albumSplitter_->setObjectName(QStringLiteral("IEPLeftLibraryAlbumSplitter"));
    albumSplitter_->setChildrenCollapsible(false);
    albumSplitter_->addWidget(libraryPanel);
    albumSplitter_->addWidget(albumPanel);
    albumSplitter_->setStretchFactor(0, 3);
    albumSplitter_->setStretchFactor(1, 2);
    albumSplitter_->setSizes({560, 360});
    leftLayout->addWidget(albumSplitter_, 1);
    const QVariant savedSizes = settings_.value(QStringLiteral("left_album_splitter_sizes"));
    if (savedSizes.canConvert<QVariantList>()) {
        const QVariantList values = savedSizes.toList();
        if (values.size() == 2)
            albumSplitter_->setSizes({values[0].toInt(), values[1].toInt()});
    }
    connect(albumSplitter_, &QSplitter::splitterMoved, this, [this](int, int) {
        settings_.setValue(QStringLiteral("left_album_splitter_sizes"), QVariant::fromValue(albumSplitter_->sizes()));
    });
}

void MainWindow::buildDockPanels() {
    thumbnailsDock_ = new QDockWidget(tr("Миниатюры"), this);
    thumbnailsDock_->setObjectName(QStringLiteral("IEPThumbDock"));
    thumbnailsDock_->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);
    thumbnailsDock_->setFeatures(QDockWidget::DockWidgetMovable |
                                 QDockWidget::DockWidgetFloatable |
                                 QDockWidget::DockWidgetClosable);
    thumbnailsDock_->setMinimumHeight(100);
    thumbnailsDock_->setMinimumWidth(120);

    auto* thumbContainer = new QWidget(thumbnailsDock_);
    auto* thumbLayout = new QVBoxLayout(thumbContainer);
    thumbLayout->setContentsMargins(4, 4, 4, 4);
    thumbLayout->setSpacing(6);
    assetList_ = new QListView(thumbContainer);
    assetList_->setObjectName(QStringLiteral("IEPThumbnailList"));
    assetList_->setViewMode(QListView::IconMode);
    assetList_->setFlow(QListView::LeftToRight);
    assetList_->setWrapping(true);
    assetList_->setResizeMode(QListView::Adjust);
    assetList_->setMovement(QListView::Static);
    assetList_->setIconSize(QSize(132, 95));
    assetList_->setGridSize(QSize(160, 153));
    assetList_->setSpacing(settings_.value(QStringLiteral("thumb_spacing"), 8).toInt());
    assetList_->setWordWrap(true);
    assetList_->setUniformItemSizes(true);
    assetList_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    assetModel_ = new iep::app::AssetListModel(database_.get(), 500, assetList_, previewCache_);
    assetList_->setModel(assetModel_);
    thumbLayout->addWidget(assetList_, 1);
    auto* loadMoreButton = new QPushButton(tr("Загрузить ещё"), thumbContainer);
    loadMoreButton->setObjectName(QStringLiteral("IEPLoadMoreThumbnails"));
    loadMoreButton->setVisible(false);
    connect(loadMoreButton, &QPushButton::clicked, this, [this, loadMoreButton]() {
        if (assetModel_ && assetModel_->canFetchMore(QModelIndex()))
            assetModel_->fetchMore(QModelIndex());
        loadMoreButton->setVisible(assetModel_ && assetModel_->canFetchMore(QModelIndex()));
    });
    thumbLayout->addWidget(loadMoreButton);
    connect(assetList_->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex&, const QModelIndex&) { showSelectedPreview(); });
    connect(assetList_, &QListView::doubleClicked, this, [](const QModelIndex& index) {
        const QString path = index.data(Qt::UserRole).toString();
        if (!path.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });

    auto* thumbTitle = new QWidget(thumbnailsDock_);
    auto* thumbTitleLayout = new QHBoxLayout(thumbTitle);
    thumbTitleLayout->setContentsMargins(8, 2, 8, 2);
    thumbTitleLayout->setSpacing(6);
    auto* thumbTitleLabel = new QLabel(tr("МИНИАТЮРЫ"), thumbTitle);
    thumbTitleLayout->addWidget(thumbTitleLabel);
    thumbTitleLayout->addStretch(1);
    thumbTitleLayout->addWidget(new QLabel(tr("Размер"), thumbTitle));
    thumbSizeSlider_ = new QSlider(Qt::Horizontal, thumbTitle);
    thumbSizeSlider_->setObjectName(QStringLiteral("IEPThumbnailSize"));
    thumbSizeSlider_->setRange(64, 260);
    thumbSizeSlider_->setValue(settings_.value(QStringLiteral("thumb_size"), 132).toInt());
    thumbSizeSlider_->setMaximumWidth(140);
    thumbTitleLayout->addWidget(thumbSizeSlider_);
    thumbTitleLayout->addWidget(new QLabel(tr("Интервал"), thumbTitle));
    thumbSpacingSlider_ = new QSlider(Qt::Horizontal, thumbTitle);
    thumbSpacingSlider_->setObjectName(QStringLiteral("IEPThumbnailSpacing"));
    thumbSpacingSlider_->setRange(0, 28);
    thumbSpacingSlider_->setValue(settings_.value(QStringLiteral("thumb_spacing"), 8).toInt());
    thumbSpacingSlider_->setMaximumWidth(90);
    thumbTitleLayout->addWidget(thumbSpacingSlider_);
    thumbPositionButton_ = new QToolButton(thumbTitle);
    thumbPositionButton_->setObjectName(QStringLiteral("IEPThumbnailPosition"));
    thumbPositionButton_->setText(tr("Справа ▸"));
    thumbTitleLayout->addWidget(thumbPositionButton_);
    thumbnailsDock_->setTitleBarWidget(thumbTitle);
    thumbnailsDock_->setWidget(thumbContainer);
    addDockWidget(Qt::BottomDockWidgetArea, thumbnailsDock_);

    const auto updateThumbMetrics = [this]() {
        if (!assetList_ || !thumbSizeSlider_ || !thumbSpacingSlider_) return;
        const int size = thumbSizeSlider_->value();
        const int spacing = thumbSpacingSlider_->value();
        assetList_->setIconSize(QSize(size, static_cast<int>(size * 0.72)));
        assetList_->setGridSize(QSize(size + std::max(28, spacing * 2 + 16),
                                      static_cast<int>(size * 0.72) + 58));
        assetList_->setSpacing(spacing);
        settings_.setValue(QStringLiteral("thumb_size"), size);
        settings_.setValue(QStringLiteral("thumb_spacing"), spacing);
    };
    connect(thumbSizeSlider_, &QSlider::valueChanged, this, [updateThumbMetrics](int) { updateThumbMetrics(); });
    connect(thumbSpacingSlider_, &QSlider::valueChanged, this, [updateThumbMetrics](int) { updateThumbMetrics(); });
    updateThumbMetrics();

    infoDock_ = new QDockWidget(tr("Свойства и метаданные"), this);
    infoDock_->setObjectName(QStringLiteral("IEPInfoDock"));
    // Match the 0.4.5 reference properties dock at the 1280x800 viewport.
    infoDock_->setMinimumWidth(120);

    infoTabs_ = new QTabWidget(infoDock_);
    infoTabs_->setMinimumWidth(1); // Dock controls the minimum; tab labels may elide.
    infoTabs_->setObjectName(QStringLiteral("IEPInfoTabs"));
    propertiesTree_ = new QTreeWidget(infoTabs_);
    propertiesTree_->setObjectName(QStringLiteral("IEPPropertiesTree"));
    setTreeColumns(propertiesTree_, {tr("Параметр"), tr("Значение")});
    metadataTree_ = new QTreeWidget(infoTabs_);
    metadataTree_->setObjectName(QStringLiteral("IEPMetadataTree"));
    setTreeColumns(metadataTree_, {tr("Тег"), tr("Значение")});
    infoTabs_->addTab(propertiesTree_, tr("Свойства"));
    infoTabs_->addTab(metadataTree_, tr("Метаданные"));
    infoDock_->setWidget(infoTabs_);
    addDockWidget(Qt::RightDockWidgetArea, infoDock_);

    groupsDock_ = new QDockWidget(tr("Группы совпадений"), this);
    groupsDock_->setObjectName(QStringLiteral("IEPGroupsDock"));
    auto* groupsContainer = new QWidget(groupsDock_);
    auto* groupsLayout = new QVBoxLayout(groupsContainer);
    groupsLayout->setContentsMargins(4, 4, 4, 4);
    auto* groupsToolbar = new QHBoxLayout;
    auto* groupsStatus = new QLabel(tr("Фильтр: нет · Выбрано: 0"), groupsContainer);
    groupsStatus->setObjectName(QStringLiteral("IEPGroupsStatus"));
    groupsToolbar->addWidget(groupsStatus, 1);
    auto* showAllButton = new QPushButton(tr("Показать всё"), groupsContainer);
    auto* clearFilterButton = new QPushButton(tr("Очистить фильтр"), groupsContainer);
    auto* backToLibraryButton = new QPushButton(tr("Назад к библиотеке"), groupsContainer);
    groupsToolbar->addWidget(showAllButton);
    groupsToolbar->addWidget(clearFilterButton);
    groupsToolbar->addWidget(backToLibraryButton);
    groupsLayout->addLayout(groupsToolbar);
    auto* groupThumbs = new QCheckBox(tr("Отображать миниатюры"), groupsContainer);
    groupThumbs->setChecked(true);
    groupsLayout->addWidget(groupThumbs);
    groupsTree_ = new QTreeWidget(groupsContainer);
    groupsTree_->setObjectName(QStringLiteral("IEPGroupsTree"));
    setTreeColumns(groupsTree_, {tr("Группа / файл"), tr("Сходство"), tr("Путь")});
    groupsTree_->header()->setSectionResizeMode(1, QHeaderView::Interactive);
    groupsTree_->setRootIsDecorated(true);
    groupsLayout->addWidget(groupsTree_, 1);
    groupsDock_->setWidget(groupsContainer);
    addDockWidget(Qt::RightDockWidgetArea, groupsDock_);
    groupsDock_->hide();
    connect(showAllButton, &QPushButton::clicked, this, [this]() {
        if (searchEdit_) searchEdit_->clear();
        loadLibrary();
        if (groupsDock_) groupsDock_->hide();
    });
    connect(clearFilterButton, &QPushButton::clicked, this, [this]() {
        if (searchEdit_) searchEdit_->clear();
        if (albumSearchInput_) albumSearchInput_->clear();
    });
    connect(backToLibraryButton, &QPushButton::clicked, this, [this]() {
        if (groupsDock_) groupsDock_->hide();
        if (rootsTree_) rootsTree_->setCurrentItem(rootsTree_->topLevelItem(0));
    });
    connect(groupThumbs, &QCheckBox::toggled, this, [this](bool checked) {
        if (groupsTree_) groupsTree_->setIconSize(checked ? QSize(96, 68) : QSize(0, 0));
    });

    recognitionDock_ = new QDockWidget(tr("Результаты распознавания"), this);
    recognitionDock_->setObjectName(QStringLiteral("IEPRecognitionDock"));
    recognitionTree_ = new QTreeWidget(recognitionDock_);
    recognitionTree_->setObjectName(QStringLiteral("IEPRecognitionTree"));
    setTreeColumns(recognitionTree_, {tr("Файл"), tr("Найдено"), tr("Распознанный текст")});
    recognitionTree_->header()->setSectionResizeMode(1, QHeaderView::Interactive);
    recognitionTree_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(recognitionTree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        auto* item = recognitionTree_->itemAt(at);
        if (!item) return;
        const QString text = item->toolTip(2);
        if (text.isEmpty()) return;
        QMenu menu(this);
        auto* copy = menu.addAction(tr("Копировать полный текст"));
        if (menu.exec(recognitionTree_->viewport()->mapToGlobal(at)) == copy)
            QApplication::clipboard()->setText(text);
    });
    recognitionDock_->setWidget(recognitionTree_);
    addDockWidget(Qt::RightDockWidgetArea, recognitionDock_);
    recognitionDock_->hide();

    ocrText_ = new QPlainTextEdit(this);
    ocrText_->setObjectName(QStringLiteral("IEPOcrText"));
    ocrText_->setReadOnly(true);
    ocrText_->hide();
    ocrSearchInput_ = searchEdit_;
    ocrSearchButton_ = nullptr;
    connect(recognitionTree_, &QTreeWidget::itemDoubleClicked, this,
        [this](QTreeWidgetItem* item, int) {
            if (!item) return;
            const QString path = item->data(0, Qt::UserRole).toString();
            if (path.isEmpty()) return;
            currentAssetPath_ = std::filesystem::path(path.toStdWString());
            currentAssetId_ = item->data(0, Qt::UserRole + 1).toLongLong();
            currentAssetMtimeNs_ = item->data(0, Qt::UserRole + 2).toLongLong();
            showImage(currentAssetPath_, {}, item->data(0, Qt::UserRole + 3).toInt());
            if (ocrButton_) ocrButton_->setEnabled(currentAssetId_ > 0 && !ocrWatcher_.isRunning());
        });
}

void MainWindow::buildMenus() {
    fileMenu_ = menuBar()->addMenu(tr("Файл"));
    viewMenu_ = menuBar()->addMenu(tr("Вид"));
    toolsMenu_ = menuBar()->addMenu(tr("Инструменты"));
    helpMenu_ = menuBar()->addMenu(tr("Справка"));
    settingsMenu_ = menuBar()->addMenu(tr("Настройки"));

    addMenuAction(fileMenu_, tr("Открыть изображение…"), this, [this] { chooseAndOpenImage(); })->setObjectName(QStringLiteral("IEPOpenImage"));
    addMenuAction(fileMenu_, tr("Добавить папку…"), this, [this]() { chooseFolderAndScan(); }, QKeySequence::Open);
    addMenuAction(fileMenu_, tr("Сканировать выбранную папку"), this, [this]() { chooseFolderAndScan(); });
    fileMenu_->addSeparator();
    addMenuAction(fileMenu_, tr("Сохранить проект коррекции как…"), this,
        [this] { projectFile(true); })->setObjectName(QStringLiteral("IEPSaveProject"));
    addMenuAction(fileMenu_, tr("Открыть проект коррекции…"), this,
        [this] { projectFile(false); })->setObjectName(QStringLiteral("IEPOpenProject"));
    addMenuAction(fileMenu_, tr("Экспорт PNG в исходном разрешении…"), this,
        [this] { exportOriginals(false); })->setObjectName(QStringLiteral("IEPFullExport"));
    addMenuAction(fileMenu_, tr("Выход"), this, [this]() { close(); }, QKeySequence::Quit);

    addMenuAction(viewMenu_, tr("Перейти к странице TIFF…"), this,
        [this] { chooseTiffPage(); })->setObjectName(QStringLiteral("IEPChoosePage"));
    addMenuAction(fileMenu_, tr("Экспорт всех страниц TIFF в PNG…"), this,
        [this] { exportOriginals(false, true); })->setObjectName(QStringLiteral("IEPExportPages"));
    fullscreenAction_ = addMenuAction(viewMenu_, tr("Полноэкранный режим"), this,
        [this]() { showFullscreenPreview(); }, QKeySequence(QStringLiteral("F11")));
    fullscreenAction_->setObjectName(QStringLiteral("IEPFullscreenAction"));
    viewMenu_->addAction(thumbnailsDock_->toggleViewAction());
    thumbnailsDock_->toggleViewAction()->setText(tr("Панель миниатюр"));
    viewMenu_->addAction(infoDock_->toggleViewAction());
    infoDock_->toggleViewAction()->setText(tr("Свойства и метаданные"));
    viewMenu_->addAction(groupsDock_->toggleViewAction());
    groupsDock_->toggleViewAction()->setText(tr("Группы совпадений"));
    viewMenu_->addAction(recognitionDock_->toggleViewAction());
    recognitionDock_->toggleViewAction()->setText(tr("Результаты распознавания"));
    auto* thumbnailLayoutMenu = viewMenu_->addMenu(tr("Положение миниатюр"));
    addMenuAction(thumbnailLayoutMenu, tr("Снизу"), this, [this]() {
        addDockWidget(Qt::BottomDockWidgetArea, thumbnailsDock_);
        updateThumbPositionButton();
    });
    addMenuAction(thumbnailLayoutMenu, tr("Справа"), this, [this]() {
        addDockWidget(Qt::RightDockWidgetArea, thumbnailsDock_);
        updateThumbPositionButton();
    });

    undoEditAction_ = addMenuAction(toolsMenu_, tr("Отменить коррекцию"), this,
        [this] { stepEditHistory(false); }, QKeySequence::Undo);
    redoEditAction_ = addMenuAction(toolsMenu_, tr("Повторить коррекцию"), this,
        [this] { stepEditHistory(true); }, QKeySequence::Redo);
    undoEditAction_->setObjectName(QStringLiteral("IEPUndoEdit"));
    redoEditAction_->setObjectName(QStringLiteral("IEPRedoEdit"));
    resetEditHistory();
    addMenuAction(toolsMenu_, tr("Редактировать выбранное…"), this,
        [this]() { editLevels(); })->setObjectName(QStringLiteral("IEPLevelsAction"));
    auto* exactMenuAction = addMenuAction(toolsMenu_, tr("Поиск точных дубликатов"), this,
        [this]() { findSimilarImages(SimilaritySearchMode::ExactOnly); });
    exactMenuAction->setObjectName(QStringLiteral("IEPExactDuplicatesMenuAction"));
    auto* visualMenuAction = addMenuAction(toolsMenu_, tr("Поиск похожих изображений"), this,
        [this]() { findSimilarImages(SimilaritySearchMode::VisualOnly); });
    visualMenuAction->setObjectName(QStringLiteral("IEPVisualSimilarMenuAction"));
    auto* compareMenuAction = addMenuAction(toolsMenu_, tr("Сравнить выбранные изображения"), this,
        [this]() { compareSelectedImages(); });
    compareMenuAction->setObjectName(QStringLiteral("IEPCompareImagesMenuAction"));
    addMenuAction(toolsMenu_, tr("Реестр графических форматов"), this,
        [this]() { showCodecRegistry(false); });
    addMenuAction(toolsMenu_, tr("Распознавание содержимого…"), this,
        [this]() { recognitionDock_->show(); recognizeSelected(); });
    addMenuAction(toolsMenu_, tr("Резерв карантина без удаления…"), this,
        [this]() { stageQuarantineReserve(); });
    addMenuAction(toolsMenu_, tr("Восстановить резерв в новый файл…"), this,
        [this]() { restoreQuarantineReserve(); });
    addMenuAction(toolsMenu_, tr("Восстановить незавершённый резерв…"), this,
        [this]() { recoverQuarantineReserve(); });
    addMenuAction(toolsMenu_, tr("Qt-просмотр в отдельном процессе…"), this,
        [this]() { showIsolatedWicPreview(true); });
    addMenuAction(toolsMenu_, tr("Полное хеширование каталога…"), this,
        [this]() { rehashCatalogue(); });
    addMenuAction(toolsMenu_, tr("WIC-просмотр в отдельном процессе…"), this,
        [this]() { showIsolatedWicPreview(); })->setObjectName(QStringLiteral("IEPWicPreviewWorker"));
    addMenuAction(toolsMenu_, tr("Пакетное OCR выбранных…"), this,
        [this]() { recognizeBatch(); })->setObjectName(QStringLiteral("IEPBatchOcrAction"));
    addMenuAction(toolsMenu_, tr("Группы точных дубликатов (кэш)…"), this,
        [this]() { showCachedDuplicateGroups(); })->setObjectName(QStringLiteral("IEPCachedDuplicateGroups"));
    addMenuAction(toolsMenu_, tr("Группы похожих изображений (кэш)…"), this,
        [this]() { showCachedVisualGroups(); })->setObjectName(QStringLiteral("IEPCachedVisualGroups"));
    addMenuAction(toolsMenu_, tr("Голосовое управление…"), this,
        [this]() { showPlaceholderDialog(tr("Голосовое управление"), tr("Настройка локального голосового управления.")); });
    addMenuAction(toolsMenu_, tr("Уменьшить размер файла…"), this,
        [this]() { exportPreviewCopy(); })->setObjectName(QStringLiteral("IEPExportPreviewAction"));
    addMenuAction(toolsMenu_, tr("Слои и ретушь…"), this,
        [this]() { showPlaceholderDialog(tr("Слои и ретушь"), tr("Рабочая область растровых слоёв и ретуши.")); });
    addMenuAction(toolsMenu_, tr("Разделить рабочую область…"), this,
        [this]() { showPlaceholderDialog(tr("Рабочие области"), tr("Разделение окна на 1–4 независимые области просмотра.")); });
    addMenuAction(toolsMenu_, tr("Интервал автопросмотра…"), this, [this]() {
        bool accepted = false;
        const int currentSeconds = slideshowTimer_ ? slideshowTimer_->interval() / 1000 : 3;
        const int seconds = QInputDialog::getInt(this, tr("Интервал автопросмотра"),
            tr("Время показа одного изображения (секунды):"), currentSeconds, 1, 60, 1, &accepted);
        if (!accepted) return;
        if (slideshowTimer_) slideshowTimer_->setInterval(seconds * 1000);
        settings_.setValue(QStringLiteral("slideshow_interval"), seconds);
        settings_.setValue(QStringLiteral("slideshow_interval_ms"), seconds * 1000);
        statusBar()->showMessage(tr("Интервал автопросмотра: %1 с.").arg(seconds), 5000);
    });
    addMenuAction(toolsMenu_, tr("Остановить автопросмотр"), this, [this]() {
        stopSlideshow();
        statusBar()->showMessage(tr("Автопросмотр остановлен."), 5000);
    });
    addMenuAction(toolsMenu_, tr("Журнал действий сеанса…"), this, [this]() { showJournal(); });
    addMenuAction(toolsMenu_, tr("Проверить графические форматы…"), this,
        [this]() { showCodecRegistry(true); });
    addMenuAction(toolsMenu_, tr("Хронологическая лента"), this,
        [this]() { showPlaceholderDialog(tr("Хронологическая лента"), tr("Просмотр изображений по временной шкале.")); });
    toolsMenu_->addSeparator();
    addMenuAction(toolsMenu_, tr("Пакетная обработка"), this,
        [this]() { exportOriginals(true); })->setObjectName(QStringLiteral("IEPBatchExport"));
    addMenuAction(toolsMenu_, tr("Создать контактный лист…"), this,
        [this]() { createImageSheet(true); })->setObjectName(QStringLiteral("IEPContactSheetAction"));
    addMenuAction(toolsMenu_, tr("Создать анимированный GIF…"), this,
        [this] { createAnimatedGif(); })->setObjectName(QStringLiteral("IEPAnimatedGifAction"));
    addMenuAction(toolsMenu_, tr("Склеить изображения…"), this,
        [this]() { createImageSheet(false); })->setObjectName(QStringLiteral("IEPCollageAction"));
    addMenuAction(toolsMenu_, tr("Гистограмма…"), this,
        [this]() { showHistogram(); })->setObjectName(QStringLiteral("IEPHistogramAction"));
    addMenuAction(toolsMenu_, tr("Редактировать EXIF…"), this,
        [this]() { showPlaceholderDialog(tr("Редактирование EXIF"), tr("Просмотр и редактирование EXIF/IPTC/XMP с сохранением копии.")); });

    addMenuAction(settingsMenu_, tr("Открыть настройки…"), this, [this]() { showSettingsDialog(); });
    addMenuAction(helpMenu_, tr("Руководство пользователя"), this, [this]() { showHelpDialog(); }, QKeySequence(Qt::Key_F1));
    addMenuAction(helpMenu_, tr("О программе"), this, [this]() {
        QMessageBox::about(this, tr("О программе — Image Explorer Professional"),
            tr("<b>Image Explorer Professional</b><br>Версия 0.4.6 C++20<br><br>UI Comparison Build: визуальное восстановление интерфейса 0.4.5. Некоторые инструменты временно представлены заглушками."));
    });
}

void MainWindow::showPlaceholderDialog(const QString& title, const QString& description) {
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    dialog.resize(860, 620);
    auto* root = new QVBoxLayout(&dialog);
    auto* heading = new QLabel(title, &dialog);
    heading->setStyleSheet(QStringLiteral("font-size:16pt; font-weight:600;"));
    root->addWidget(heading);
    auto* body = new QTextBrowser(&dialog);
    body->setOpenExternalLinks(false);
    body->setPlainText(description + QStringLiteral("\n\n") +
        tr("Это UI Comparison Build. Здесь временно отображается заглушка, чтобы проверить геометрию окна, расположение панелей, элементы управления и визуальное соответствие версии 0.4.5. Операции с оригиналами в этой сборке не выполняются."));
    root->addWidget(body, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    root->addWidget(buttons);
    dialog.exec();
}

void MainWindow::showSettingsDialog() {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Настройки Image Explorer Professional"));
    dialog.resize(900, 760);
    auto* root = new QVBoxLayout(&dialog);
    auto* search = new QLineEdit(&dialog);
    search->setPlaceholderText(tr("Поиск настроек…"));
    root->addWidget(search);

    auto* scroll = new QScrollArea(&dialog);
    scroll->setWidgetResizable(true);
    auto* page = new QWidget(scroll);
    auto* sections = new QVBoxLayout(page);
    sections->setContentsMargins(4, 4, 4, 4);
    scroll->setWidget(page);
    root->addWidget(scroll, 1);

    QHash<QString, QWidget*> controls;
    QList<QPair<QGroupBox*, QString>> filterGroups;
    const auto addCombo = [&](QGroupBox* group, const QString& key, const QString& label,
                              const QList<QPair<QString, QString>>& choices, const QString& fallback) {
        auto* combo = new QComboBox(group);
        for (const auto& choice : choices) combo->addItem(choice.first, choice.second);
        const QString value = settings_.value(key, fallback).toString();
        const int index = combo->findData(value);
        combo->setCurrentIndex(index >= 0 ? index : 0);
        combo->setMinimumWidth(155);
        combo->setMaximumWidth(230);
        combo->setToolTip(tr("Параметр интерфейса и поведения программы: %1.").arg(label));
        controls.insert(key, combo);
        group->layout();
        auto* form = qobject_cast<QFormLayout*>(group->layout());
        if (form) form->addRow(label, combo);
    };
    const auto addSpin = [&](QGroupBox* group, const QString& key, const QString& label,
                             int fallback, int minimum, int maximum) {
        auto* spin = new QSpinBox(group);
        spin->setRange(minimum, maximum);
        spin->setValue(settings_.value(key, fallback).toInt());
        spin->setFixedWidth(100);
        spin->setToolTip(tr("Параметр интерфейса и поведения программы: %1.").arg(label));
        controls.insert(key, spin);
        auto* form = qobject_cast<QFormLayout*>(group->layout());
        if (form) form->addRow(label, spin);
    };
    const auto addCheck = [&](QGroupBox* group, const QString& key, const QString& label,
                              bool fallback) {
        auto* check = new QCheckBox(group);
        check->setChecked(settings_.value(key, fallback).toBool());
        check->setToolTip(tr("Параметр интерфейса и поведения программы: %1.").arg(label));
        controls.insert(key, check);
        auto* form = qobject_cast<QFormLayout*>(group->layout());
        if (form) form->addRow(label, check);
    };
    const auto addGroup = [&](const QString& title, const std::function<void(QGroupBox*)>& populate,
                              const QString& filterText) {
        auto* group = new QGroupBox(title, page);
        auto* form = new QFormLayout(group);
        form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        form->setLabelAlignment(Qt::AlignLeft);
        populate(group);
        sections->addWidget(group);
        filterGroups.append(qMakePair(group, title + QStringLiteral(" ") + filterText));
    };

    addGroup(tr("Интерфейс"), [&](QGroupBox* group) {
        addCombo(group, QStringLiteral("language"), tr("Язык"),
            {{tr("Русский"), QStringLiteral("ru")}, {QStringLiteral("English"), QStringLiteral("en")}},
            QStringLiteral("ru"));
        addCombo(group, QStringLiteral("theme"), tr("Тема"),
            {{tr("Системная"), QStringLiteral("system")}, {tr("Тёмная"), QStringLiteral("dark")}, {tr("Светлая"), QStringLiteral("light")}},
            QStringLiteral("system"));
        addCombo(group, QStringLiteral("toolbar_mode"), tr("Панель инструментов"),
            {{tr("Иконки и текст"), QStringLiteral("icons_text")}, {tr("Только иконки"), QStringLiteral("icons")}, {tr("Только текст"), QStringLiteral("text")}},
            QStringLiteral("icons_text"));
    }, tr("язык тема панель инструментов"));
    addGroup(tr("Просмотр"), [&](QGroupBox* group) {
        addSpin(group, QStringLiteral("slideshow_interval"), tr("Интервал автопросмотра (сек.)"),
            slideshowTimer_ ? slideshowTimer_->interval() / 1000 : 3, 1, 60);
        addCombo(group, QStringLiteral("slideshow_scope"), tr("Область автопросмотра"),
            {{tr("Текущая папка"), QStringLiteral("current")}, {tr("Выбранные миниатюры"), QStringLiteral("selected")}, {tr("Вся библиотека"), QStringLiteral("all")}},
            QStringLiteral("current"));
        addCheck(group, QStringLiteral("slideshow_loop"), tr("Зацикливать автопросмотр"), true);
        addCheck(group, QStringLiteral("slideshow_random"), tr("Случайный порядок"), false);
        addSpin(group, QStringLiteral("default_zoom"), tr("Начальный масштаб (%)"), 100, 10, 1000);
    }, tr("слайдшоу масштаб изображение"));
    addGroup(tr("Библиотека"), [&](QGroupBox* group) {
        addCheck(group, QStringLiteral("auto_scan_on_add"), tr("Сканировать папку после добавления"), true);
        addCheck(group, QStringLiteral("show_missing_roots"), tr("Показывать недоступные папки"), true);
    }, tr("папки сканирование библиотека"));
    addGroup(tr("Производительность"), [&](QGroupBox* group) {
        addSpin(group, QStringLiteral("preview_cache_size"), tr("Кеш предпросмотра (изображений)"), 12, 2, 100);
        addSpin(group, QStringLiteral("preview_cache_mb"), tr("Лимит кеша предпросмотра (МиБ)"), 128, 16, 1024);
        addCheck(group, QStringLiteral("preview_prefetch"), tr("Предзагрузка соседних изображений"), true);
    }, tr("кеш память производительность"));
    addGroup(tr("Распознавание"), [&](QGroupBox* group) {
        addCombo(group, QStringLiteral("ocr_language"), tr("Языки OCR"),
            {{tr("Русский + английский"), QStringLiteral("rus+eng")}, {tr("Русский"), QStringLiteral("rus")}, {QStringLiteral("English"), QStringLiteral("eng")}, {tr("Немецкий + английский"), QStringLiteral("deu+eng")}, {tr("Французский + английский"), QStringLiteral("fra+eng")}},
            QStringLiteral("rus+eng"));
        addCombo(group, QStringLiteral("ocr_psm"), tr("Режим страницы Tesseract"),
            {{tr("Автоматически"), QStringLiteral("3")}, {tr("Единый блок"), QStringLiteral("6")}, {tr("Разреженный текст"), QStringLiteral("11")}, {tr("Разреженный текст OSD"), QStringLiteral("12")}},
            QStringLiteral("6"));
        addCheck(group, QStringLiteral("ocr_auto_tune"), tr("Автоподбор параметров OCR"), true);
    }, tr("ocr распознавание текст"));

    connect(search, &QLineEdit::textChanged, &dialog, [filterGroups](const QString& term) {
        const QString needle = term.trimmed().toCaseFolded();
        for (const auto& entry : filterGroups)
            entry.first->setVisible(needle.isEmpty() || entry.second.toCaseFolded().contains(needle));
    });

    auto* buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults, &dialog);
    buttons->button(QDialogButtonBox::Save)->setText(tr("Сохранить настройки"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Закрыть без сохранения"));
    buttons->button(QDialogButtonBox::RestoreDefaults)->setText(tr("Восстановить настройки по умолчанию"));
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dialog,
        [controls]() {
            const QHash<QString, QVariant> defaults{
                {QStringLiteral("language"), QStringLiteral("ru")},
                {QStringLiteral("theme"), QStringLiteral("system")},
                {QStringLiteral("toolbar_mode"), QStringLiteral("icons_text")},
                {QStringLiteral("slideshow_interval"), 3},
                {QStringLiteral("slideshow_scope"), QStringLiteral("current")},
                {QStringLiteral("slideshow_loop"), true},
                {QStringLiteral("slideshow_random"), false},
                {QStringLiteral("default_zoom"), 100},
                {QStringLiteral("auto_scan_on_add"), true},
                {QStringLiteral("show_missing_roots"), true},
                {QStringLiteral("preview_cache_size"), 12},
                {QStringLiteral("preview_cache_mb"), 128},
                {QStringLiteral("preview_prefetch"), true},
                {QStringLiteral("ocr_language"), QStringLiteral("rus+eng")},
                {QStringLiteral("ocr_psm"), QStringLiteral("6")},
                {QStringLiteral("ocr_auto_tune"), true}
            };
            for (auto it = defaults.cbegin(); it != defaults.cend(); ++it) {
                QWidget* widget = controls.value(it.key());
                if (auto* combo = qobject_cast<QComboBox*>(widget)) {
                    const int index = combo->findData(it.value());
                    if (index >= 0) combo->setCurrentIndex(index);
                } else if (auto* spin = qobject_cast<QSpinBox*>(widget)) {
                    spin->setValue(it.value().toInt());
                } else if (auto* check = qobject_cast<QCheckBox*>(widget)) {
                    check->setChecked(it.value().toBool());
                }
            }
        });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        for (auto it = controls.cbegin(); it != controls.cend(); ++it) {
            if (auto* combo = qobject_cast<QComboBox*>(it.value()))
                settings_.setValue(it.key(), combo->currentData());
            else if (auto* spin = qobject_cast<QSpinBox*>(it.value()))
                settings_.setValue(it.key(), spin->value());
            else if (auto* check = qobject_cast<QCheckBox*>(it.value()))
                settings_.setValue(it.key(), check->isChecked());
        }
        const int slideshowSeconds = std::clamp(
            settings_.value(QStringLiteral("slideshow_interval"), 3).toInt(), 1, 60);
        settings_.setValue(QStringLiteral("slideshow_interval_ms"), slideshowSeconds * 1000);
        stopSlideshow();
        if (slideshowTimer_) slideshowTimer_->setInterval(slideshowSeconds * 1000);
        settings_.sync();
        if (themeCombo_) {
            const int index = themeCombo_->findData(settings_.value(QStringLiteral("theme"), QStringLiteral("system")));
            if (index >= 0) themeCombo_->setCurrentIndex(index);
        }
        if (languageCombo_) {
            const int index = languageCombo_->findData(settings_.value(QStringLiteral("language"), QStringLiteral("ru")));
            if (index >= 0) languageCombo_->setCurrentIndex(index);
        }
        if (thumbSizeSlider_) thumbSizeSlider_->setValue(settings_.value(QStringLiteral("thumb_size"), 132).toInt());
        if (thumbSpacingSlider_) thumbSpacingSlider_->setValue(settings_.value(QStringLiteral("thumb_spacing"), 8).toInt());
        applyTheme(settings_.value(QStringLiteral("theme"), QStringLiteral("system")).toString());
        dialog.accept();
        statusBar()->showMessage(tr("Настройки сохранены."), 5000);
    });
    root->addWidget(buttons);
    dialog.exec();
}

void MainWindow::showHelpDialog() {
    // Keep navigation state alive until after the dialog and its child widgets
    // are destroyed; signal connections below capture these objects by reference.
    QStringList history;
    int historyIndex = -1;
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Справка — Image Explorer Professional"));
    dialog.resize(1000, 700);
    auto* root = new QVBoxLayout(&dialog);
    auto* search = new QLineEdit(&dialog);
    search->setPlaceholderText(tr("Поиск по справке…"));
    root->addWidget(search);

    auto* navigation = new QHBoxLayout;
    auto* backButton = new QPushButton(tr("Назад по справке"), &dialog);
    auto* forwardButton = new QPushButton(tr("Вперёд по справке"), &dialog);
    navigation->addWidget(backButton);
    navigation->addWidget(forwardButton);
    navigation->addStretch(1);
    root->addLayout(navigation);

    auto* body = new QHBoxLayout;
    auto* tree = new QTreeWidget(&dialog);
    tree->setHeaderHidden(true);
    tree->setMinimumWidth(210);
    tree->setMaximumWidth(300);
    auto* browser = new QTextBrowser(&dialog);
    body->addWidget(tree, 1);
    body->addWidget(browser, 3);
    root->addLayout(body, 1);

    const QList<QPair<QString, QString>> topics{
        {tr("С чего начать"), tr("Сначала добавьте папку с изображениями через Файл → Добавить папку. Дождитесь окончания сканирования, затем выберите файл в панели миниатюр. В центре откроется предварительный просмотр, справа — свойства и метаданные.")},
        {tr("Состояние этой сборки"), tr("Это UI_COMPARISON_ONLY — сравнительная сборка C++20, предназначенная для проверки интерфейса относительно Python/PySide6 0.4.5. Сканирование, каталог, миниатюры, предварительный просмотр, масштаб, полноэкранный режим и локальный OCR подключены. Команды с пометкой «временная заглушка» показывают интерфейс, но не выполняют рабочую операцию. Не заменяйте этой сборкой рабочую версию 0.4.5.")},
        {tr("Главное окно"), tr("Слева расположены библиотека папок и рабочая область альбомов. В центре находится предварительный просмотр. Панель миниатюр располагается снизу или справа. Справа доступны свойства, метаданные, группы совпадений и результаты распознавания.")},
        {tr("Добавление папок"), tr("Выберите Файл → Добавить папку или кнопку «Добавить папку». Укажите каталог, содержащий изображения. Каталог добавляется в локальную библиотеку, после чего запускается сканирование вложенных папок.")},
        {tr("Сканирование библиотеки"), tr("Сканирование выполняется в фоновом потоке, поэтому окно остаётся отзывчивым. Система проверяет вложенные каталоги и поддерживаемые расширения изображений. Символические ссылки и другие reparse points пропускаются, чтобы сканирование не выходило за пределы выбранного дерева. Ошибки и количество найденных файлов отображаются в строке состояния.")},
        {tr("Выбор изображений"), tr("Щёлкните по миниатюре, чтобы открыть изображение. Используйте Ctrl+щелчок или Shift+щелчок для выбора нескольких файлов. Команда «Копировать фото сюда» копирует все выбранные изображения; предпросмотр, свойства и категории относятся к текущему изображению.")},
        {tr("Предварительный просмотр"), tr("Изображение декодируется в фоновом потоке. Повторный запрос отменяет устаревшую задачу, а готовые миниатюры могут браться из ограниченного кэша. Если файл повреждён или превышает безопасные пределы декодирования, программа показывает сообщение вместо попытки выделить чрезмерный объём памяти.")},
        {tr("Масштаб и навигация"), tr("Ползунок масштаба задаёт увеличение от 10% до 1000%. Колесо мыши и область просмотра поддерживают масштабирование. Кнопки «Назад» и «Вперёд» переходят к соседним элементам библиотеки.")},
        {tr("Полноэкранный просмотр"), tr("Нажмите кнопку ⛶ или F11. Главное окно скрывается, а на экране остаётся только изображение — без меню, панелей и кнопок. Сначала появляется кэшированный просмотр, затем он заменяется декодированным изображением с разрешением, подходящим экрану. Для выхода нажмите Esc; главное окно восстанавливается.")},
        {tr("Панель миниатюр"), tr("Панель можно переместить вниз или вправо через меню Вид → Положение миниатюр. Ползунки меняют размер и расстояние между миниатюрами. Состояние и геометрия основных панелей сохраняются между запусками.")},
        {tr("Свойства и метаданные"), tr("Панель свойств показывает путь, имя файла, формат, размер, дату изменения и доступные сведения об изображении. В этой сборке отображаются базовые файловые сведения; расширенный разбор EXIF/IPTC/XMP ещё не считается завершённым.")},
        {tr("Распознавание текста OCR"), tr("OCR выполняется локально с помощью Tesseract. В сборку включены языковые данные English и Russian. Выберите изображение и нажмите «Распознавание». Результат и найденные текстовые области отображаются в панели распознавания; распознанный текст сохраняется в локальном каталоге. В меню Инструменты доступно пакетное OCR до 500 выбранных файлов (все страницы TIFF до 200 на файл, первая страница остальных), с прогрессом и отменой. Уже сохранённые результаты остаются в базе.")},
        {tr("Поиск по OCR"), tr("Для поиска по ранее распознанному тексту откройте панель распознавания, введите фразу и запустите поиск. Запрос ищет сохранённый текст OCR в локальной базе. Если распознавание для файла ещё не выполнялось, сначала запустите OCR.")},
        {tr("Строка общего поиска"), tr("Введите слова для поиска по имени файла, пути, тегам и ранее сохранённому OCR. Запрос выполняется локально по индексу SQLite/FTS5. Поддерживаются фильтры: ext:png — формат; rating:4+ — минимальный рейтинг; fav:1 — только избранное; fav:0 — исключить избранное; size>1mb и size<1mb — диапазон размера. Оператор ocr: ищет только актуальный сохранённый текст распознавания; например ocr:смета ext:jpg. Значение из нескольких слов можно заключить в кавычки (поиск всех слов на одной странице). Фильтр exif:Canon ищет буквальную подстроку в сохранённых EXIF-значениях (без учёта регистра ASCII). exifkey:make ограничивает путь метаданных; вместе с exif:Canon оба условия проверяются в одном поле. Дополнительно make:Canon model:\"EOS 5D\" iso:400 lens:EF taken:2026 orientation:1; до восьми полей, объединяемых AND. Это буквальные подстроки, не числовые диапазоны. Несколько условий можно объединять пробелами. Нажмите Enter для запуска поиска.")},
        {tr("Альбомы и операции с файлами"), tr("Вкладка альбомов позволяет просматривать папки назначения и создавать структуру папок. «Копировать фото сюда» создаёт проверенную копию, сверяет SHA-256 и не перезаписывает существующий файл. Назначение категории сохраняет её в локальной базе. Перемещение оригинала пока намеренно отключено до реализации атомарной операции с синхронным обновлением каталога.")},
        {tr("Избранное и рейтинг"), tr("Выберите изображение в библиотеке, откройте вкладку Поиск в рабочей области альбомов. Установите или снимите флажок «Избранное», выберите рейтинг от 1 до 5 звёзд (или «Без оценки») и нажмите «Сохранить метки». Значения хранятся в локальной базе и используются фильтрами fav:1, fav:0 и rating:4+. Изменение рейтинга и избранного не удаляет теги, категории или альбомы.")},
        {tr("Тема оформления"), tr("В правой части строки меню можно выбрать системную, тёмную или светлую тему. Тема применяется к окну и основным диалогам и сохраняется в настройках пользователя.")},
        {tr("Язык интерфейса"), tr("Переключатель RU/EN сохраняет выбор языка. В этой сравнительной сборке полный перевод ещё не завершён: переключатель пока подтверждает выбор и обновляет отдельные подписи, но не переводит весь интерфейс.")},
        {tr("Журнал текущего сеанса"), tr("Откройте Инструменты → Журнал действий сеанса или нажмите Ctrl+Shift+L. Журнал содержит время, тип события, уровень и сообщение. Он хранится только в оперативной памяти и не сохраняется после завершения программы. Кнопка «Очистить журнал» очищает текущую историю.")},
        {tr("Точные дубликаты и похожие фото"), tr("Поиск работает по выбранному изображению. Кнопка «Дубликаты и похожие» показывает оба типа результатов; отдельные команды панели инструментов запускают поиск только точных или только визуальных совпадений. Точные копии определяются по SHA-256; визуальное сходство — по pHash/dHash с настраиваемым порогом. Первый запуск вычисляет и сохраняет кэш в SQLite, последующие используют готовые хэши. Поиск выполняется в фоне, показывает прогресс и поддерживает отмену. Двойной щелчок по результату открывает найденный файл.")},
        {tr("Редактор, конвертация и карантин"), tr("Редактор применяет коррекцию тона к предпросмотру. Команда «Уменьшить размер файла…» сохраняет его в новую копию PNG или JPEG. Пакетная конвертация применяет текущую коррекцию к выбранным изображениям и создаёт полноразмерные PNG-копии. Резерв карантина создаёт проверенную копию с SHA-256 и позволяет восстановить её в новый файл; исходник не удаляется.")},
        {tr("Сравнение изображений и слайд-шоу"), tr("Для сравнения выберите два изображения с помощью Ctrl или Shift. Доступны режимы «Рядом», «Наложение» с регулировкой прозрачности и «Разница» с усилением отличающихся пикселей. Масштаб синхронно применяется к обеим сторонам. Полноценный таймер слайд-шоу остаётся отдельной задачей.")},
        {tr("Безопасность файлов"), tr("Копирование в альбом выполняется через временный файл с проверкой размера и SHA-256, повторной проверкой исходника и запретом перезаписи существующего назначения. Перед фиксацией проверяется, что исходный файл и каталог назначения не изменились. Перемещение оригинала остаётся отключённым, пока для него не будет отдельной атомарной операции с обновлением SQLite.")},
        {tr("Горячие клавиши"), tr("F11 — полноэкранный просмотр; Esc — выход из него; Ctrl+Shift+L — журнал текущего сеанса; Ctrl+O — добавление папки; Ctrl+Q — выход. Доступность остальных сочетаний зависит от активной панели.")},
        {tr("Локальные данные и диагностика"), tr("Каталог изображений не копируется в базу целиком: в локальном каталоге хранятся записи библиотеки и результаты OCR. При проблеме с файлом проверьте путь, доступ к папке и формат. Для диагностики откройте журнал сеанса и сохраните его содержимое до закрытия программы.")}
    };
    QTreeWidgetItem* overview = new QTreeWidgetItem(tree, QStringList{tr("Руководство пользователя")});
    for (const auto& topic : topics) {
        auto* item = new QTreeWidgetItem(overview, QStringList{topic.first});
        item->setData(0, Qt::UserRole, topic.second);
    }
    overview->setExpanded(true);
    auto* actions = new QTreeWidgetItem(tree, QStringList{tr("Описание кнопок и команд")});
    const QList<QPair<QString, QString>> actionTopics{
        {tr("Добавить папку"), tr("Работает: открывает выбор каталога, добавляет его в библиотеку и запускает фоновое сканирование.")},
        {tr("Сканировать"), tr("Работает: повторно сканирует выбранный каталог. Во время операции кнопка блокируется, а индикатор показывает выполнение.")},
        {tr("Точные дубликаты"), tr("Выберите изображение и запустите поиск SHA-256. Результаты показывают только побайтно одинаковые файлы.")},
        {tr("Похожие фото"), tr("Выберите изображение и запустите поиск pHash/dHash. Порог сходства настраивается в панели альбома.")},
        {tr("Сравнить"), tr("Выберите два изображения с помощью Ctrl или Shift. Используйте режимы «Рядом», «Наложение» и «Разница», а также общий масштаб.")},
        {tr("Редактор"), tr("Настройте яркость, контраст, чёрную и белую точки и гамму. Сравните с исходным предпросмотром и нажмите OK. Коррекция действует до смены изображения. Для записи копии выберите «Уменьшить размер файла…». Гистограмма показывает распределение уровней обработанного предпросмотра.")},
        {tr("Распознавание"), tr("Работает: запускает локальный Tesseract OCR для выбранного изображения и сохраняет результат в базе.")},
        {tr("Карантин"), tr("Резервирование и восстановление копии без удаления оригинала. Полное перемещение в карантин пока отключено.")},
        {tr("Конвертация"), tr("Заглушка: пакетное преобразование форматов ещё не подключено.")},
        {tr("Назад и Вперёд"), tr("Работают: переходят к предыдущему или следующему изображению в текущем списке.")},
        {tr("Автопросмотр"), tr("Автопросмотр: текущая папка, выбранные миниатюры или вся библиотека; случайный порядок, пауза, интервал и зацикливание. Не более 100 000 изображений за сеанс; при недоступных файлах выполняется ограниченный поиск следующего изображения.")},
        {tr("Полноэкранный просмотр"), tr("Работает: показывает только изображение; Esc закрывает полноэкранный режим.")},
        {tr("Масштаб"), tr("Работает: ползунок задаёт масштаб от 10% до 1000%; область просмотра поддерживает масштабирование.")},
        {tr("Яркость и контраст"), tr("Ползунок задаёт 0–200%. Отмена возвращает прежнее значение. Поправки действуют в обычном и полноэкранном просмотре.")},
        {tr("Поворот и отражение"), tr("Поверните изображение на 90° или отразите его по горизонтали. Изменения применяются к предпросмотру.")},
        {tr("Сброс обработки"), tr("Возвращает исходный вид, масштаб 100% и центрирует изображение.")},
        {tr("Размер миниатюр и интервал"), tr("Работают: ползунки меняют размер значков и расстояние между миниатюрами.")},
        {tr("Положение миниатюр"), tr("Работает: переносит панель вниз или вправо и обновляет подпись кнопки положения.")},
        {tr("Копировать фото сюда"), tr("Работает: создаёт безопасные копии одного или нескольких выбранных изображений в текущей папке альбома. Перед копированием проверяет актуальность записей каталога, проверяет SHA-256 и запрещает перезапись существующих файлов. Оригиналы не изменяются.")},
        {tr("Переместить фото сюда"), tr("Пока недоступна: кнопка отключена. Оригинал не удаляется и не переносится; перемещение будет подключено после реализации атомарной операции с обновлением каталога SQLite.")},
        {tr("Назначить категорию"), tr("Работает: назначает выбранную категорию всем выделенным изображениям (или текущему, если множественного выделения нет). Существующие избранное, рейтинг, цветовая метка, теги и альбомы сохраняются.")},
        {tr("Избранное и рейтинг"), tr("Работает: флажок «Избранное» и рейтинг 1–5 сохраняются в SQLite кнопкой «Сохранить метки». Сохранение не затирает категории, теги и альбомы.")},
        {tr("Общий поиск"), tr("Работает: обычный текст ищется по имени и пути файла, тегам и актуальным результатам OCR. Доступны фильтры ext:png, rating:4+, fav:1, fav:0, size>1mb и size<10mb. Несколько условий можно объединять в одном запросе.")},
        {tr("Тема"), tr("Работает: применяет системную, тёмную или светлую тему и сохраняет выбор.")},
        {tr("Язык"), tr("Частично работает: сохраняет выбор RU/EN; полный перевод интерфейса ещё выполняется.")},
        {tr("Журнал действий"), tr("Работает: Ctrl+Shift+L открывает временный журнал текущего сеанса с отметками времени.")}
    };
    for (const auto& topic : actionTopics) {
        auto* item = new QTreeWidgetItem(actions, QStringList{topic.first});
        item->setData(0, Qt::UserRole, topic.second);
    }
    actions->setExpanded(true);
    backButton->setEnabled(false);
    forwardButton->setEnabled(false);
    const auto updateHistoryButtons = [backButton, forwardButton, &history, &historyIndex]() {
        backButton->setEnabled(historyIndex > 0);
        forwardButton->setEnabled(historyIndex >= 0 && historyIndex + 1 < history.size());
    };
    auto showTopic = [browser, &history, &historyIndex, updateHistoryButtons](QTreeWidgetItem* item) {
        if (!item) return;
        const QString description = item->data(0, Qt::UserRole).toString();
        const QString html = description.isEmpty()
            ? QStringLiteral("<h2>%1</h2><p>%2</p>")
                .arg(item->text(0).toHtmlEscaped(), QObject::tr("Выберите подраздел слева, чтобы прочитать описание."))
            : QStringLiteral("<h2>%1</h2><p>%2</p><hr><p>%3</p>")
                .arg(item->text(0).toHtmlEscaped(), description.toHtmlEscaped(),
                     QObject::tr("Для конкретной команды используйте контекстную подсказку кнопки. Клавиша F1 открывает эту справку."));
        if (historyIndex >= 0 && history.at(historyIndex) == html) return;
        if (historyIndex + 1 < history.size()) history = history.mid(0, historyIndex + 1);
        history.append(html);
        historyIndex = static_cast<int>(history.size()) - 1;
        browser->setHtml(html);
        updateHistoryButtons();
    };
    connect(tree, &QTreeWidget::currentItemChanged, &dialog,
        [showTopic](QTreeWidgetItem* current, QTreeWidgetItem*) { showTopic(current); });
    connect(search, &QLineEdit::textChanged, &dialog, [tree](const QString& term) {
        const QString needle = term.trimmed().toCaseFolded();
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            auto* parent = tree->topLevelItem(i);
            bool anyVisible = needle.isEmpty() || parent->text(0).toCaseFolded().contains(needle);
            for (int j = 0; j < parent->childCount(); ++j) {
                auto* child = parent->child(j);
                const bool visible = needle.isEmpty() || child->text(0).toCaseFolded().contains(needle) ||
                    child->data(0, Qt::UserRole).toString().toCaseFolded().contains(needle);
                child->setHidden(!visible);
                anyVisible = anyVisible || visible;
            }
            parent->setHidden(!anyVisible);
        }
    });
    connect(backButton, &QPushButton::clicked, &dialog,
        [browser, &history, &historyIndex, updateHistoryButtons]() {
            if (historyIndex <= 0) return;
            --historyIndex;
            browser->setHtml(history.at(historyIndex));
            updateHistoryButtons();
        });
    connect(forwardButton, &QPushButton::clicked, &dialog,
        [browser, &history, &historyIndex, updateHistoryButtons]() {
            if (historyIndex < 0 || historyIndex + 1 >= history.size()) return;
            ++historyIndex;
            browser->setHtml(history.at(historyIndex));
            updateHistoryButtons();
        });
    tree->setCurrentItem(overview->child(0));
    auto* closeButton = new QPushButton(tr("Закрыть"), &dialog);
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    root->addWidget(closeButton);
    dialog.exec();
}

void MainWindow::adjustPreview(QuickControl control) {
    if (currentPreview_.isNull()) return;
    const auto before = adjustments_;
    const auto request = previewRequestId_;
    const auto redraw = [this](bool resetView = false) {
        previewCanvas_->setImage(adjustments_.render(currentPreview_), resetView);
    };
    switch (control) {
    case QuickControl::Brightness:
    case QuickControl::Contrast: {
        const bool brightness = control == QuickControl::Brightness;
        QDialog dialog(this);
        dialog.setWindowTitle(brightness ? tr("Яркость") : tr("Контраст"));
        auto* layout = new QVBoxLayout(&dialog);
        auto* percent = new QLabel(&dialog);
        auto* slider = new QSlider(Qt::Horizontal, &dialog);
        slider->setRange(0, 200);
        slider->setValue(brightness ? adjustments_.brightness : adjustments_.contrast);
        percent->setText(QStringLiteral("%1%").arg(slider->value()));
        layout->addWidget(percent);
        layout->addWidget(slider);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(slider, &QSlider::valueChanged, &dialog, [=, this](int value) {
            if (request != previewRequestId_) return;
            (brightness ? adjustments_.brightness : adjustments_.contrast) = value;
            percent->setText(QStringLiteral("%1%").arg(value));
            redraw();
        });
        const auto decision = dialog.exec();
        if (request != previewRequestId_) return;
        if (decision != QDialog::Accepted) adjustments_ = before;
        break;
    }
    case QuickControl::Rotate: adjustments_.quarterTurns = (adjustments_.quarterTurns + 1) % 4; break;
    case QuickControl::Mirror: adjustments_.mirror = !adjustments_.mirror; break;
    case QuickControl::Reset: adjustments_ = {}; break;
    }
    recordEdit(before);
    redraw(control == QuickControl::Reset);
    journal_->log(QStringLiteral("preview.adjust"),
        QStringLiteral("brightness=%1 contrast=%2 angle=%3 mirror=%4")
            .arg(adjustments_.brightness).arg(adjustments_.contrast)
            .arg(adjustments_.quarterTurns * 90).arg(adjustments_.mirror ? 1 : 0));
}

void MainWindow::showCodecRegistry(bool runSamples) {
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Графические форматы этой сборки"));
    dialog.resize(680, 540);
    auto* layout = new QVBoxLayout(&dialog);
    auto* table = new QTreeWidget(&dialog);
    table->setRootIsDecorated(false);
    table->setHeaderLabels({tr("Формат"), tr("Чтение"), tr("Запись"), tr("Образец 16 × 16")});
    const auto capabilities = iep::core::ImageDecoder::codecCapabilities(runSamples);
    for (const auto& row : capabilities) {
        new QTreeWidgetItem(table, {row.format, row.readable ? tr("Да") : tr("—"),
            row.writable ? tr("Да") : tr("—"),
            row.sampleResult.isEmpty() ? tr("Без проверки") : row.sampleResult});
    }
    layout->addWidget(table);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(close, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(close);
    journal_->log(runSamples ? QStringLiteral("formats.sample") : QStringLiteral("formats.list"),
                  QString::number(capabilities.size()));
    dialog.exec();
}

void MainWindow::showFullscreenPreview() {
    if (currentPreview_.isNull() || currentAssetPath_.empty()) {
        statusBar()->showMessage(tr("Сначала выберите изображение для полноэкранного просмотра."), 5000);
        return;
    }

    QDialog fullscreen(this, Qt::Window | Qt::FramelessWindowHint);
    fullscreen.setObjectName(QStringLiteral("IEPFullscreenPreview"));
    fullscreen.setStyleSheet(QStringLiteral("QDialog { background: black; }"));
    auto* layout = new QVBoxLayout(&fullscreen);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* image = new QLabel(&fullscreen);
    image->setAlignment(Qt::AlignCenter);
    image->setStyleSheet(QStringLiteral("background:black;"));

    const QScreen* screen = QGuiApplication::primaryScreen();
    const QSize screenSize = screen ? screen->geometry().size() : QSize(1920, 1080);

    // Show the cached preview immediately, then replace it with a fresh decode
    // sized for the actual display. This keeps fullscreen responsive and avoids
    // enlarging the 2048 px library thumbnail on 4K/5K monitors.
    image->setPixmap(QPixmap::fromImage(adjustments_.render(currentPreview_)).scaled(
        screenSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    layout->addWidget(image);

    const auto sourcePath = currentAssetPath_;
    auto* fullResolutionWatcher = new QFutureWatcher<QImage>(&fullscreen);
    connect(fullResolutionWatcher, &QFutureWatcher<QImage>::finished, &fullscreen,
            [fullResolutionWatcher, image, screenSize, this]() {
        const QImage fullResolution = fullResolutionWatcher->result();
        if (!fullResolution.isNull()) {
            image->setPixmap(QPixmap::fromImage(fullResolution).scaled(
                screenSize, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            journal_->log(QStringLiteral("fullscreen.decode.completed"),
                          QStringLiteral("%1x%2").arg(fullResolution.width()).arg(fullResolution.height()));
        } else {
            journal_->log(QStringLiteral("fullscreen.decode.fallback"),
                          QStringLiteral("Original image could not be decoded within the safe preview budget."));
        }
        fullResolutionWatcher->deleteLater();
    });
    fullResolutionWatcher->setFuture(QtConcurrent::run([sourcePath, screenSize, settings = adjustments_, page = currentPage_]() {
        const auto decoded = iep::core::ImageDecoder::decodePreview(
            sourcePath, (settings.quarterTurns % 2) ? screenSize.transposed() : screenSize, page);
        return decoded.ok() ? settings.render(decoded.image) : QImage();
    }));

    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), &fullscreen);
    connect(escape, &QShortcut::activated, &fullscreen, &QDialog::accept);
    journal_->log(QStringLiteral("fullscreen.open"), QStringLiteral("image-only"));
    hide();
    fullscreen.showFullScreen();
    fullscreen.exec();
    show();
    raise();
    activateWindow();
}

void MainWindow::applyTheme(const QString& theme) {
    if (theme == QStringLiteral("system")) {
        qApp->setStyleSheet(QString());
        return;
    }
    if (theme == QStringLiteral("dark")) {
        qApp->setStyleSheet(QStringLiteral(R"QSS(
            QMainWindow, QDialog { background:#1b222c; color:#e7edf4; }
            QMenuBar, QToolBar, QStatusBar { background:#242d39; color:#e7edf4; }
            QMenuBar::item:selected, QMenu::item:selected { background:#35485e; }
            QMenu { background:#242d39; color:#e7edf4; border:1px solid #46576a; }
            QDockWidget::title { background:#283544; padding:6px 8px; border-bottom:1px solid #3b4b5d; }
            QTreeWidget, QTreeView, QListView, QPlainTextEdit, QTextBrowser, QLineEdit,
            QComboBox, QSpinBox { background:#151b23; color:#e7edf4; border:1px solid #3b4654; }
            QTreeWidget::item:selected, QListView::item:selected { background:#315c82; color:white; }
            QHeaderView::section { background:#293442; color:#e7edf4; border:1px solid #3b4654; padding:4px; }
            QPushButton, QToolButton { background:#2d3948; color:#e7edf4; border:1px solid #46566a; padding:4px 8px; }
            QPushButton:hover, QToolButton:hover { background:#3b5067; }
            QPushButton:pressed, QToolButton:pressed { background:#25445f; }
            QMainWindow::separator { width:9px; height:9px; background:#526275; }
            QMainWindow::separator:hover { background:#459ce2; }
            QGroupBox { border:1px solid #3b4654; margin-top:8px; padding-top:8px; }
            QGroupBox::title { subcontrol-origin:margin; left:8px; padding:0 4px; }
            QProgressBar { border:1px solid #46566a; text-align:center; background:#151b23; }
            QProgressBar::chunk { background:#3988c7; }
            QSlider::groove:horizontal { height:5px; background:#3b4654; }
            QSlider::handle:horizontal { width:12px; margin:-5px 0; background:#459ce2; border-radius:6px; }
        )QSS"));
        return;
    }
    qApp->setStyleSheet(QStringLiteral(R"QSS(
        QMainWindow, QDialog { background:#f2f4f7; color:#202833; }
        QMenuBar, QToolBar, QStatusBar { background:#e8edf3; color:#202833; }
        QMenuBar::item:selected, QMenu::item:selected { background:#d2e3f3; }
        QMenu { background:#f8fafc; color:#202833; border:1px solid #c6d0dc; }
        QDockWidget::title { background:#e2e8ef; padding:6px 8px; border-bottom:1px solid #c6d0dc; }
        QTreeWidget, QTreeView, QListView, QPlainTextEdit, QTextBrowser, QLineEdit,
        QComboBox, QSpinBox { background:#ffffff; color:#202833; border:1px solid #c6d0dc; }
        QTreeWidget::item:selected, QListView::item:selected { background:#c9e0f5; color:#142638; }
        QHeaderView::section { background:#e7edf3; color:#202833; border:1px solid #c6d0dc; padding:4px; }
        QPushButton, QToolButton { background:#f7f9fb; color:#202833; border:1px solid #b8c4d1; padding:4px 8px; }
        QPushButton:hover, QToolButton:hover { background:#e3edf7; }
        QMainWindow::separator { width:9px; height:9px; background:#9aaabd; }
        QMainWindow::separator:hover { background:#459ce2; }
        QGroupBox { border:1px solid #c6d0dc; margin-top:8px; padding-top:8px; }
        QGroupBox::title { subcontrol-origin:margin; left:8px; padding:0 4px; }
        QProgressBar { border:1px solid #b8c4d1; text-align:center; background:#ffffff; }
        QProgressBar::chunk { background:#3988c7; }
        QSlider::groove:horizontal { height:5px; background:#c6d0dc; }
        QSlider::handle:horizontal { width:12px; margin:-5px 0; background:#3988c7; border-radius:6px; }
    )QSS"));
}

void MainWindow::updateThumbPositionButton() {
    if (!thumbPositionButton_ || !thumbnailsDock_) return;
    const bool right = dockWidgetArea(thumbnailsDock_) == Qt::RightDockWidgetArea;
    const bool english = settings_.value(QStringLiteral("language"), QStringLiteral("ru")).toString() == QStringLiteral("en");
    thumbPositionButton_->setText(right
        ? (english ? QStringLiteral("Bottom ▾") : QStringLiteral("Снизу ▾"))
        : (english ? QStringLiteral("Right ▸") : QStringLiteral("Справа ▸")));
    thumbPositionButton_->setToolTip(right
        ? (english ? tr("Move thumbnails to the bottom") : tr("Переместить миниатюры вниз"))
        : (english ? tr("Move thumbnails to the right") : tr("Переместить миниатюры вправо")));
}

void MainWindow::applyThumbnailSettings() {
    if (!assetList_ || !thumbSizeSlider_ || !thumbSpacingSlider_) return;
    const int size = thumbSizeSlider_->value();
    const int spacing = thumbSpacingSlider_->value();
    const int imageHeight = static_cast<int>(size * 0.72);
    assetList_->setIconSize(QSize(size, imageHeight));
    assetList_->setGridSize(QSize(size + std::max(28, spacing * 2 + 16), imageHeight + 58));
    assetList_->setSpacing(spacing);
}

void MainWindow::refreshPreviewPixmap() {
    if (previewCanvas_) previewCanvas_->update();
}

void MainWindow::updatePropertiesPanel() {
    if (!propertiesTree_ || !metadataTree_) return;
    propertiesTree_->clear();
    metadataTree_->clear();
    if (currentAssetPath_.empty()) return;
    const QString path = iep::core::ImageDecoder::toQString(currentAssetPath_);
    const QFileInfo info(path);
    const auto addProperty = [this](const QString& key, const QString& value) {
        auto* row = new QTreeWidgetItem(propertiesTree_, QStringList{key, value});
        row->setToolTip(1, value);
    };
    addProperty(tr("Имя файла"), info.fileName());
    addProperty(tr("Путь"), info.absolutePath());
    addProperty(tr("Формат"), info.suffix().toUpper());
    addProperty(tr("Размер файла"), QStringLiteral("%1 КБ").arg(info.size() / 1024.0, 0, 'f', 1));
    addProperty(tr("Дата изменения"), info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
    if (currentAssetId_ > 0) {
        const auto annotation = database_->annotationForAsset(currentAssetId_);
        if (annotation) {
            addProperty(tr("Избранное"), annotation->favorite ? tr("Да") : tr("Нет"));
            addProperty(tr("Рейтинг"), annotation->rating > 0
                ? QStringLiteral("%1 / 5").arg(annotation->rating) : tr("Не задан"));
        }
    }
    if (!currentPreview_.isNull()) {
        addProperty(tr("Размер предпросмотра"), QStringLiteral("%1 × %2 px").arg(currentPreview_.width()).arg(currentPreview_.height()));
        addProperty(tr("Пикселей в предпросмотре"), QString::number(static_cast<qint64>(currentPreview_.width()) * currentPreview_.height()));
    }
    metadataTree_->setToolTip(tr("EXIF/IPTC/XMP читаются через Windows Imaging Component. Набор тегов зависит от формата файла и установленного WIC-кодека."));
    std::string metadataJson;
    std::int64_t indexedMtimeNs = 0;
    if (currentAssetId_ > 0 && database_) {
        const auto indexed = database_->assetById(currentAssetId_);
        if (indexed) {
            metadataJson = indexed->metadataJson;
            indexedMtimeNs = indexed->mtimeNs;
        }
    }
    if (metadataJson.empty() || metadataJson == "{}") {
        metadataJson = iep::core::ImageMetadataReader::readJson(currentAssetPath_);
        if (currentAssetId_ > 0 && database_ && !metadataJson.empty()) {
            std::error_code mtimeError;
            const auto currentMtime = std::filesystem::last_write_time(currentAssetPath_, mtimeError);
            if (!mtimeError) {
                const auto currentMtimeNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    currentMtime.time_since_epoch()).count();
                if (currentMtimeNs == indexedMtimeNs)
                    (void)database_->updateAssetMetadata(currentAssetId_, indexedMtimeNs, metadataJson);
            }
        }
    }

    const QJsonDocument metadataDocument = QJsonDocument::fromJson(QByteArray::fromStdString(metadataJson));
    const QJsonObject root = metadataDocument.isObject() ? metadataDocument.object() : QJsonObject{};
    const QJsonObject groups = root.value(QStringLiteral("groups")).toObject();
    const bool english = settings_.value(QStringLiteral("language"), QStringLiteral("ru")).toString()
                             .compare(QStringLiteral("en"), Qt::CaseInsensitive) == 0;
    const auto groupTitle = [english](const QString& group) {
        if (group == QStringLiteral("EXIF")) return QStringLiteral("EXIF");
        if (group == QStringLiteral("IPTC")) return QStringLiteral("IPTC");
        if (group == QStringLiteral("XMP")) return QStringLiteral("XMP");
        return english ? QStringLiteral("Other") : QStringLiteral("Другие");
    };
    const auto displayTag = [english](const QString& key) {
        const auto has = [&key](const QString& token) { return key.contains(token, Qt::CaseInsensitive); };
        if (has(QStringLiteral("{ushort=271}"))) return english ? QStringLiteral("Camera manufacturer") : QStringLiteral("Производитель камеры");
        if (has(QStringLiteral("{ushort=272}"))) return english ? QStringLiteral("Camera model") : QStringLiteral("Модель камеры");
        if (has(QStringLiteral("{ushort=274}"))) return english ? QStringLiteral("Orientation") : QStringLiteral("Ориентация");
        if (has(QStringLiteral("{ushort=306}"))) return english ? QStringLiteral("Date/time") : QStringLiteral("Дата и время");
        if (has(QStringLiteral("{ushort=36867}"))) return english ? QStringLiteral("Original capture time") : QStringLiteral("Дата съёмки");
        if (has(QStringLiteral("{ushort=33434}"))) return english ? QStringLiteral("Exposure time") : QStringLiteral("Выдержка");
        if (has(QStringLiteral("{ushort=33437}"))) return english ? QStringLiteral("F-number") : QStringLiteral("Диафрагма");
        if (has(QStringLiteral("{ushort=34855}"))) return QStringLiteral("ISO");
        if (has(QStringLiteral("{ushort=37386}"))) return english ? QStringLiteral("Focal length") : QStringLiteral("Фокусное расстояние");
        if (has(QStringLiteral("Caption-Abstract"))) return english ? QStringLiteral("IPTC caption") : QStringLiteral("Описание IPTC");
        if (has(QStringLiteral("Keywords"))) return english ? QStringLiteral("IPTC keywords") : QStringLiteral("Ключевые слова IPTC");
        if (has(QStringLiteral("By-line"))) return english ? QStringLiteral("IPTC author") : QStringLiteral("Автор IPTC");
        if (has(QStringLiteral("dc:title"))) return english ? QStringLiteral("XMP title") : QStringLiteral("Название XMP");
        if (has(QStringLiteral("dc:description"))) return english ? QStringLiteral("XMP description") : QStringLiteral("Описание XMP");
        if (has(QStringLiteral("dc:creator"))) return english ? QStringLiteral("XMP creator") : QStringLiteral("Автор XMP");
        if (has(QStringLiteral("xmp:Rating"))) return english ? QStringLiteral("XMP rating") : QStringLiteral("Рейтинг XMP");
        return key;
    };

    int displayedItems = 0;
    const QStringList orderedGroups{QStringLiteral("EXIF"), QStringLiteral("IPTC"),
                                    QStringLiteral("XMP"), QStringLiteral("Other")};
    for (const QString& groupName : orderedGroups) {
        const QJsonObject group = groups.value(groupName).toObject();
        if (group.isEmpty()) continue;
        auto* groupItem = new QTreeWidgetItem(metadataTree_,
            QStringList{groupTitle(groupName), QString::number(group.size())});
        groupItem->setExpanded(true);
        for (auto it = group.constBegin(); it != group.constEnd(); ++it) {
            const QString value = it.value().toString();
            auto* tagItem = new QTreeWidgetItem(groupItem, QStringList{displayTag(it.key()), value});
            tagItem->setToolTip(0, it.key());
            tagItem->setToolTip(1, value);
            ++displayedItems;
        }
    }
    for (auto it = groups.constBegin(); it != groups.constEnd(); ++it) {
        if (orderedGroups.contains(it.key())) continue;
        const QJsonObject group = it.value().toObject();
        if (group.isEmpty()) continue;
        auto* groupItem = new QTreeWidgetItem(metadataTree_,
            QStringList{groupTitle(it.key()), QString::number(group.size())});
        groupItem->setExpanded(true);
        for (auto tag = group.constBegin(); tag != group.constEnd(); ++tag) {
            const QString value = tag.value().toString();
            auto* tagItem = new QTreeWidgetItem(groupItem, QStringList{displayTag(tag.key()), value});
            tagItem->setToolTip(0, tag.key());
            tagItem->setToolTip(1, value);
            ++displayedItems;
        }
    }
    if (displayedItems == 0) {
        const QString message = english ? QStringLiteral("No supported metadata found")
                                        : QStringLiteral("Поддерживаемые метаданные не найдены");
        new QTreeWidgetItem(metadataTree_, QStringList{message, QString()});
    }
    if (root.value(QStringLiteral("truncated")).toBool()) {
        const QString message = english ? QStringLiteral("Metadata was truncated by the safety limit")
                                        : QStringLiteral("Метаданные сокращены по защитному ограничению");
        new QTreeWidgetItem(metadataTree_, QStringList{message, QString()});
    }
    metadataTree_->expandAll();
}

void MainWindow::addLibraryRoot(const QString& path) {
    if (path.isEmpty() || !rootsTree_) return;
    for (int i = 1; i < rootsTree_->topLevelItemCount(); ++i) {
        auto* item = rootsTree_->topLevelItem(i);
        if (item->data(0, Qt::UserRole).toString() == path) {
            rootsTree_->setCurrentItem(item);
            settings_.setValue(QStringLiteral("last_root"), path);
            currentRoot_ = path;
            return;
        }
    }
    const QFileInfo info(path);
    const QString rootName = info.fileName().isEmpty() ? path : info.fileName();
    auto* item = new QTreeWidgetItem(QStringList{QStringLiteral("%1 (0)").arg(rootName)});
    item->setData(0, Qt::UserRole, path);
    item->setToolTip(0, path);
    rootsTree_->addTopLevelItem(item);
    QStringList roots = settings_.value(QStringLiteral("library_roots")).toStringList();
    if (!roots.contains(path)) roots.append(path);
    settings_.setValue(QStringLiteral("library_roots"), roots);
    settings_.setValue(QStringLiteral("last_root"), path);
    currentRoot_ = path;
    rootsTree_->setCurrentItem(item);
}

} // namespace iep::app
