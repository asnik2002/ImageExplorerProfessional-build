#include "iep/app/MainWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QStatusBar>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QColor>
#include <QFileInfo>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QLabel>
#include <QAction>
#include <QListView>
#include <QMenuBar>
#include <QSlider>
#include <QSplitter>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolBar>
#include <QToolButton>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest>

#include <filesystem>
#include <chrono>

class NativeUiParityTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QCoreApplication::setOrganizationName(QStringLiteral("IEP-Tests"));
        QCoreApplication::setApplicationName(QStringLiteral("ImageExplorerProfessional-UI-Comparison"));
    }

    void workspaceContains045PanelsAndCapturesScreenshot() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("ui-test.sqlite3"));
        iep::app::MainWindow window(std::filesystem::path(databasePath.toStdWString()));
        window.resize(1700, 1050);
        window.show();
        QTest::qWait(120);
        QCoreApplication::processEvents();

        QVERIFY(window.findChild<QToolBar*>(QStringLiteral("IEPMainToolbar")));
        QVERIFY(window.findChild<QLineEdit*>(QStringLiteral("IEPLibrarySearch")));
        QVERIFY(window.findChild<QTreeWidget*>(QStringLiteral("IEPRootsTree")));
        QVERIFY(window.findChild<QListView*>(QStringLiteral("IEPThumbnailList")));
        QVERIFY(window.findChild<QTabWidget*>(QStringLiteral("IEPAlbumWorkspaceTabs")));
        QVERIFY(window.findChild<QComboBox*>(QStringLiteral("IEPAlbumCategoryFilter")));
        QVERIFY(window.findChild<QCheckBox*>(QStringLiteral("IEPAlbumFavoritesOnly")));
        QVERIFY(window.findChild<QWidget*>(QStringLiteral("IEPPreviewCanvas")));
        QVERIFY(window.findChild<QTreeWidget*>(QStringLiteral("IEPPropertiesTree")));
        QVERIFY(window.findChild<QTreeWidget*>(QStringLiteral("IEPMetadataTree")));
        auto* ocrAction = window.findChild<QAction*>(QStringLiteral("IEPToolbarOcr"));
        auto* infoDock = window.findChild<QDockWidget*>(QStringLiteral("IEPInfoDock"));
        auto* mainSplitter = window.findChild<QSplitter*>(QStringLiteral("IEPMainSplitter"));
        auto* leftWorkspace = window.findChild<QWidget*>(QStringLiteral("IEPLeftWorkspace"));
        auto* destinationLabel = window.findChild<QLabel*>(QStringLiteral("IEPAlbumDestinationLabel"));
        QVERIFY(ocrAction && ocrAction->isEnabled());
        QVERIFY(mainSplitter && leftWorkspace);
        qInfo().noquote() << QStringLiteral("UI layout metrics: splitter=%1, left=%2, preview=%3, properties=%4")
            .arg(mainSplitter->width())
            .arg(leftWorkspace->width())
            .arg(mainSplitter->count() > 1 ? mainSplitter->widget(1)->width() : -1)
            .arg(infoDock ? infoDock->width() : -1);
        QVERIFY2(leftWorkspace->width() >= 218 && leftWorkspace->width() <= 222,
                 qPrintable(QStringLiteral("0.4.5 library pane width mismatch: %1 px").arg(leftWorkspace->width())));
        QVERIFY2(infoDock && infoDock->width() >= 120 && infoDock->width() <= 124,
                 qPrintable(QStringLiteral("0.4.5 properties pane width mismatch: %1 px").arg(infoDock ? infoDock->width() : -1)));
        QVERIFY(destinationLabel && destinationLabel->text().contains(QChar(u'\\')));
        QVERIFY(window.statusBar()->currentMessage().isEmpty());
        QCOMPARE(window.findChild<QLabel*>(QStringLiteral("IEPStatusLabel"))->text(), QStringLiteral("Готово"));
        QCOMPARE(window.findChild<QLabel*>(QStringLiteral("IEPStatsLabel"))->text(), QStringLiteral("В каталоге: 0"));
        QVERIFY(window.findChild<QLabel*>(QStringLiteral("IEPPreviewInfo"))->text().isEmpty());
        QVERIFY(window.findChild<QTreeWidget*>(QStringLiteral("IEPGroupsTree")));
        QVERIFY(window.findChild<QTreeWidget*>(QStringLiteral("IEPRecognitionTree")));
        auto* previousButton = window.findChild<QToolButton*>(QStringLiteral("IEPPreviousImage"));
        auto* nextButton = window.findChild<QToolButton*>(QStringLiteral("IEPNextImage"));
        QVERIFY(previousButton);
        QVERIFY(nextButton);
        QCOMPARE(previousButton->text(), QStringLiteral("◀ Назад"));
        QCOMPARE(nextButton->text(), QStringLiteral("Вперёд ▶"));
        QVERIFY(window.findChild<QToolButton*>(QStringLiteral("IEPQuickBrightness")));
        QVERIFY(window.findChild<QToolButton*>(QStringLiteral("IEPQuickContrast")));
        QVERIFY(window.findChild<QToolButton*>(QStringLiteral("IEPQuickRotate")));
        QVERIFY(window.findChild<QToolButton*>(QStringLiteral("IEPQuickMirror")));
        QVERIFY(window.findChild<QToolButton*>(QStringLiteral("IEPQuickReset")));
        QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("IEPQuickBrightness"))->text(), QStringLiteral("☀ Яркость"));
        QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("IEPQuickContrast"))->text(), QStringLiteral("◐ Контраст"));
        QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("IEPQuickRotate"))->text(), QStringLiteral("↻ 90°"));
        QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("IEPQuickMirror"))->text(), QStringLiteral("⇆ Отразить"));
        QCOMPARE(window.findChild<QToolButton*>(QStringLiteral("IEPQuickReset"))->text(), QStringLiteral("↺ Сброс"));
        auto* zoomSlider = window.findChild<QSlider*>(QStringLiteral("IEPZoomSlider"));
        QVERIFY(zoomSlider);
        QCOMPARE(zoomSlider->minimum(), 10);
        QCOMPARE(zoomSlider->maximum(), 1000);
        QVERIFY(window.findChild<QSlider*>(QStringLiteral("IEPThumbnailSize")));
        QVERIFY(window.findChild<QComboBox*>(QStringLiteral("IEPThemeSelector")));
        QVERIFY(window.findChild<QComboBox*>(QStringLiteral("IEPLanguageSelector")));

        auto* thumbnails = window.findChild<QDockWidget*>(QStringLiteral("IEPThumbDock"));
        auto* properties = window.findChild<QDockWidget*>(QStringLiteral("IEPInfoDock"));
        auto* groups = window.findChild<QDockWidget*>(QStringLiteral("IEPGroupsDock"));
        auto* recognition = window.findChild<QDockWidget*>(QStringLiteral("IEPRecognitionDock"));
        QVERIFY(thumbnails);
        QVERIFY(properties);
        QVERIFY(groups);
        QVERIFY(recognition);
        QCOMPARE(window.dockWidgetArea(thumbnails), Qt::BottomDockWidgetArea);
        QVERIFY(!groups->isVisible());
        QVERIFY(!recognition->isVisible());
        QVERIFY(window.menuBar()->actions().size() >= 5);

        const QImage screenshot = window.grab().toImage();
        QVERIFY(!screenshot.isNull());
        QVERIFY(screenshot.width() >= 1280);
        QVERIFY(screenshot.height() >= 800);

        QString output = qEnvironmentVariable("IEP_UI_SNAPSHOT");
        if (output.isEmpty())
            output = QDir::current().filePath(QStringLiteral("ui-comparison-cpp20.png"));
        QVERIFY2(screenshot.save(output), qPrintable(QStringLiteral("Cannot save UI screenshot: %1").arg(output)));
    }
    void annotationEditorPersistsLocalMetadata() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString imagePath = QDir(temporary.path()).filePath(QStringLiteral("annotation-test.png"));
        QImage source(320, 200, QImage::Format_RGB32);
        source.fill(QColor(70, 120, 170));
        QVERIFY(source.save(imagePath, "PNG"));

        const QString databaseFile = QDir(temporary.path()).filePath(QStringLiteral("annotation.sqlite3"));
        const std::filesystem::path databasePath(databaseFile.toStdWString());
        const std::filesystem::path nativeImagePath(imagePath.toStdWString());
        {
            iep::core::Database database(databasePath);
            QVERIFY2(database.open(), database.lastError().c_str());
            iep::core::AssetRecord asset;
            asset.pathUtf8 = imagePath.toUtf8().toStdString();
            asset.rootUtf8 = temporary.path().toUtf8().toStdString();
            asset.nameUtf8 = QFileInfo(imagePath).fileName().toUtf8().toStdString();
            asset.extension = ".png";
            asset.format = "png";
            asset.mode = "RGB";
            asset.size = QFileInfo(imagePath).size();
            const auto modified = std::filesystem::last_write_time(nativeImagePath);
            asset.mtimeNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                modified.time_since_epoch()).count();
            asset.width = 320;
            asset.height = 200;
            asset.frames = 1;
            asset.bitDepth = 24;
            QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
        }

        iep::app::MainWindow window(databasePath);
        window.resize(1500, 950);
        window.show();
        auto* list = window.findChild<QListView*>(QStringLiteral("IEPThumbnailList"));
        QVERIFY(list);
        QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(), 1, 5000);
        list->setCurrentIndex(list->model()->index(0, 0));

        auto* tabs = window.findChild<QTabWidget*>(QStringLiteral("IEPAlbumWorkspaceTabs"));
        auto* editButton = window.findChild<QPushButton*>(QStringLiteral("IEPAlbumAssignCategory"));
        QVERIFY(tabs);
        QVERIFY(editButton);
        tabs->setCurrentIndex(1);

        bool editorOpened = false;
        bool controlsFound = false;
        QTimer::singleShot(150, &window, [&]() {
            auto* editor = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!editor || editor->objectName() != QStringLiteral("IEPAnnotationEditor")) return;
            editorOpened = true;
            auto* category = editor->findChild<QComboBox*>(QStringLiteral("IEPAnnotationCategory"));
            auto* rating = editor->findChild<QComboBox*>(QStringLiteral("IEPAnnotationRating"));
            auto* favorite = editor->findChild<QCheckBox*>(QStringLiteral("IEPAnnotationFavorite"));
            auto* tags = editor->findChild<QPlainTextEdit*>(QStringLiteral("IEPAnnotationTags"));
            auto* buttons = editor->findChild<QDialogButtonBox*>();
            if (!category || !rating || !favorite || !tags || !buttons ||
                !buttons->button(QDialogButtonBox::Save)) {
                editor->reject();
                return;
            }
            controlsFound = true;
            category->setCurrentIndex(category->findData(QStringLiteral("drawing")));
            rating->setCurrentIndex(rating->findData(5));
            favorite->setChecked(true);
            tags->setPlainText(QStringLiteral("P&ID\nКИПиА\nP&ID"));
            buttons->button(QDialogButtonBox::Save)->click();
        });

        editButton->click();
        QVERIFY(editorOpened);
        QVERIFY(controlsFound);

        iep::core::Database verification(databasePath);
        QVERIFY2(verification.open(), verification.lastError().c_str());
        const auto annotation = verification.getAnnotation(1);
        QVERIFY2(verification.lastError().empty(), verification.lastError().c_str());
        QCOMPARE(annotation.category, std::string("drawing"));
        QCOMPARE(annotation.rating, 5);
        QVERIFY(annotation.favorite);
        const QJsonDocument tagDocument = QJsonDocument::fromJson(
            QByteArray(annotation.tagsJson.data(), static_cast<qsizetype>(annotation.tagsJson.size())));
        QVERIFY(tagDocument.isArray());
        QCOMPARE(tagDocument.array().size(), 2);
        QCOMPARE(tagDocument.array().at(0).toString(), QStringLiteral("P&ID"));
        QCOMPARE(tagDocument.array().at(1).toString(), QStringLiteral("КИПиА"));
    }

    void fullscreenShowsOnlyImageAndEscapeClosesIt() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString imagePath = QDir(temporary.path()).filePath(QStringLiteral("fullscreen-test.png"));
        QImage source(640, 360, QImage::Format_RGB32);
        source.fill(QColor(35, 110, 185));
        QVERIFY(source.save(imagePath, "PNG"));

        const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("fullscreen.sqlite3"));
        const std::filesystem::path nativeDatabasePath(databasePath.toStdWString());
        const std::filesystem::path nativeImagePath(imagePath.toStdWString());
        iep::core::Database database(nativeDatabasePath);
        QVERIFY2(database.open(), database.lastError().c_str());

        iep::core::AssetRecord asset;
        asset.pathUtf8 = imagePath.toUtf8().toStdString();
        asset.rootUtf8 = temporary.path().toUtf8().toStdString();
        asset.nameUtf8 = QFileInfo(imagePath).fileName().toUtf8().toStdString();
        asset.extension = ".png";
        asset.format = "png";
        asset.mode = "RGB";
        asset.size = QFileInfo(imagePath).size();
        const auto modified = std::filesystem::last_write_time(nativeImagePath);
        asset.mtimeNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
            modified.time_since_epoch()).count();
        asset.width = 640;
        asset.height = 360;
        asset.frames = 1;
        asset.bitDepth = 24;
        QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
        database.close();

        iep::app::MainWindow window(nativeDatabasePath);
        window.show();
        auto* list = window.findChild<QListView*>(QStringLiteral("IEPThumbnailList"));
        QVERIFY(list);
        QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(), 1, 5000);
        list->setCurrentIndex(list->model()->index(0, 0));

        auto* details = window.findChild<QLabel*>(QStringLiteral("IEPPreviewInfo"));
        QVERIFY(details);
        QTRY_VERIFY_WITH_TIMEOUT(details->text().contains(QStringLiteral("×")), 5000);

        auto* fullscreenAction = window.findChild<QAction*>(QStringLiteral("IEPFullscreenAction"));
        auto* fullscreenButton = window.findChild<QToolButton*>(QStringLiteral("IEPFullscreenButton"));
        QVERIFY(fullscreenAction);
        QVERIFY(fullscreenButton);
        QCOMPARE(fullscreenAction->shortcut().toString(), QStringLiteral("F11"));

        bool modalFound = false;
        bool onlyImageVisible = false;
        bool mainWindowHidden = false;
        bool escapeClosedDialog = false;
        QTimer::singleShot(150, &window, [&]() {
            QWidget* modal = QApplication::activeModalWidget();
            if (!modal) return;
            modalFound = modal->objectName() == QStringLiteral("IEPFullscreenPreview");
            const auto labels = modal->findChildren<QLabel*>();
            onlyImageVisible = modalFound &&
                modal->windowFlags().testFlag(Qt::FramelessWindowHint) &&
                labels.size() == 1 && !labels.front()->pixmap(Qt::ReturnByValue).isNull() &&
                modal->findChildren<QToolButton*>().isEmpty() &&
                modal->findChildren<QPushButton*>().isEmpty() &&
                modal->findChildren<QMenuBar*>().isEmpty();
            mainWindowHidden = !window.isVisible();
            QTest::keyClick(modal, Qt::Key_Escape);
            escapeClosedDialog = !modal->isVisible();
            if (!escapeClosedDialog) modal->close();
        });

        fullscreenAction->trigger();
        QVERIFY(modalFound);
        QVERIFY(onlyImageVisible);
        QVERIFY(mainWindowHidden);
        QVERIFY(escapeClosedDialog);
        QVERIFY(window.isVisible());
    }

};

QTEST_MAIN(NativeUiParityTests)
#include "test_ui.moc"
