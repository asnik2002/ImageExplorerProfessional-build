#include "iep/app/MainWindow.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QInputDialog>
#include <QElapsedTimer>
#include <QSpinBox>
#include <QDialog>
#include <QComboBox>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QStatusBar>
#include <QImage>
#include <QColor>
#include <QFileInfo>
#include <QFile>
#include <QFileSystemModel>
#include <QMessageBox>
#include <QTreeView>
#include <QSettings>
#include <QLineEdit>
#include <QLabel>
#include <QAction>
#include <QListView>
#include <QListWidget>
#include <chrono>
#include <QItemSelectionModel>
#include <QMenuBar>
#include <QSlider>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QImageReader>
#include <QWindow>
#include <QMouseEvent>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QToolBar>
#include <QToolButton>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QtTest>

#include <filesystem>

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
        QVERIFY(window.findChild<QWidget*>(QStringLiteral("IEPPreviewCanvas")));
        QVERIFY(window.findChild<QTreeWidget*>(QStringLiteral("IEPPropertiesTree")));
        QVERIFY(window.findChild<QTreeWidget*>(QStringLiteral("IEPMetadataTree")));
        auto* ocrAction = window.findChild<QAction*>(QStringLiteral("IEPToolbarOcr"));
        auto* ocrCancelButton = window.findChild<QPushButton*>(QStringLiteral("IEPOcrCancelButton"));
        QVERIFY(ocrCancelButton);
        QVERIFY(!ocrCancelButton->isVisible());
        auto* slideshowButton = window.findChild<QToolButton*>(QStringLiteral("IEPSlideshowButton"));
        auto* slideshowTimer = window.findChild<QTimer*>(QStringLiteral("IEPSlideshowTimer"));
        QVERIFY(slideshowButton && slideshowTimer);
        QCOMPARE(slideshowButton->text(), QStringLiteral("▶"));
        QVERIFY(!slideshowTimer->isActive());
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
    void albumCopyAndCategoryAssignmentAreFunctional() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const QString sourcePath = QDir(temporary.path()).filePath(QStringLiteral("source.png"));
        const QString albumRoot = QDir(temporary.path()).filePath(QStringLiteral("albums"));
        QVERIFY(QDir().mkpath(albumRoot));
        QImage source(320, 180, QImage::Format_RGB32);
        source.fill(QColor(40, 90, 160));
        QVERIFY(source.save(sourcePath, "PNG"));
        const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("album-actions.sqlite3"));
        const std::filesystem::path nativeDatabasePath(databasePath.toStdWString());
        const std::filesystem::path nativeSourcePath(sourcePath.toStdWString());

        iep::core::Database seed(nativeDatabasePath);
        QVERIFY2(seed.open(), seed.lastError().c_str());
        iep::core::AssetRecord asset;
        asset.pathUtf8 = sourcePath.toUtf8().toStdString();
        asset.rootUtf8 = temporary.path().toUtf8().toStdString();
        asset.nameUtf8 = QFileInfo(sourcePath).fileName().toUtf8().toStdString();
        asset.extension = ".png";
        asset.format = "png";
        asset.mode = "RGB";
        asset.size = QFileInfo(sourcePath).size();
        const auto modified = std::filesystem::last_write_time(nativeSourcePath);
        asset.mtimeNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
            modified.time_since_epoch()).count();
        asset.width = 320;
        asset.height = 180;
        asset.metadataJson = R"({"source":"WIC","groups":{"EXIF":{"/app1/ifd/{ushort=271}":"OpenAI Test Camera"}},"itemCount":1,"truncated":false})";
        asset.frames = 1;
        asset.bitDepth = 24;
        QVERIFY2(seed.upsertAsset(asset), seed.lastError().c_str());

        const QString secondSourcePath = QDir(temporary.path()).filePath(QStringLiteral("second-source.png"));
        QImage secondSource(240, 140, QImage::Format_RGB32);
        secondSource.fill(QColor(150, 70, 30));
        QVERIFY(secondSource.save(secondSourcePath, "PNG"));
        iep::core::AssetRecord secondAsset = asset;
        secondAsset.id = 0;
        secondAsset.pathUtf8 = secondSourcePath.toUtf8().toStdString();
        secondAsset.nameUtf8 = QFileInfo(secondSourcePath).fileName().toUtf8().toStdString();
        secondAsset.size = QFileInfo(secondSourcePath).size();
        // Exercise the supported unknown-timestamp path: SafeFileOps still
        // verifies source stability and copied SHA-256 before committing.
        secondAsset.mtimeNs = 0;
        secondAsset.width = 240;
        secondAsset.height = 140;
        QVERIFY2(seed.upsertAsset(secondAsset), seed.lastError().c_str());

        iep::core::AssetAnnotationRecord annotation;
        annotation.assetId = 1;
        annotation.favorite = true;
        annotation.rating = 5;
        annotation.colorLabel = "blue";
        annotation.tagsJson = "[\"existing-tag\"]";
        annotation.albumsJson = "[\"Existing album\"]";
        QVERIFY2(seed.upsertAnnotation(annotation), seed.lastError().c_str());

        iep::core::AssetAnnotationRecord secondAnnotation;
        secondAnnotation.assetId = 2;
        secondAnnotation.favorite = false;
        secondAnnotation.rating = 2;
        secondAnnotation.colorLabel = "red";
        secondAnnotation.tagsJson = "[\"second-existing-tag\"]";
        secondAnnotation.albumsJson = "[\"Second album\"]";
        QVERIFY2(seed.upsertAnnotation(secondAnnotation), seed.lastError().c_str());
        seed.close();

        QSettings settings;
        settings.setValue(QStringLiteral("album_root"), albumRoot);
        settings.setValue(QStringLiteral("slideshow_interval"), 7);
        settings.setValue(QStringLiteral("slideshow_loop"), true);
        settings.setValue(QStringLiteral("slideshow_scope"), QStringLiteral("all"));
        settings.setValue(QStringLiteral("slideshow_random"), false);
        settings.sync();
        {
            iep::app::MainWindow window(nativeDatabasePath);
            window.resize(1500, 950);
            window.show();
            auto* list = window.findChild<QListView*>(QStringLiteral("IEPThumbnailList"));
            auto* metadataTree = window.findChild<QTreeWidget*>(QStringLiteral("IEPMetadataTree"));
            auto* copyButton = window.findChild<QPushButton*>(QStringLiteral("IEPAlbumCopyButton"));
            auto* moveButton = window.findChild<QPushButton*>(QStringLiteral("IEPAlbumMoveButton"));
            auto* categoryCombo = window.findChild<QComboBox*>(QStringLiteral("IEPAlbumCategoryFilter"));
            auto* categoryButton = window.findChild<QPushButton*>(QStringLiteral("IEPAlbumAssignCategory"));
            auto* favoriteCheck = window.findChild<QCheckBox*>(QStringLiteral("IEPAlbumFavoriteCheck"));
            auto* ratingEdit = window.findChild<QComboBox*>(QStringLiteral("IEPAlbumRatingEdit"));
            auto* saveAnnotationButton = window.findChild<QPushButton*>(QStringLiteral("IEPAlbumSaveAnnotation"));
            auto* applyAnnotationsButton = window.findChild<QPushButton*>(QStringLiteral("IEPAlbumApplyAnnotations"));
            QVERIFY(list && metadataTree && copyButton && moveButton && categoryCombo && categoryButton &&
                    favoriteCheck && ratingEdit && saveAnnotationButton && applyAnnotationsButton);
            QCOMPARE(categoryButton->text(), QStringLiteral("Назначить категорию выделенным фото"));
            QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(), 2, 5000);
            const QModelIndex firstIndex = list->model()->index(0, 0);
            const QModelIndex secondIndex = list->model()->index(1, 0);
            list->setCurrentIndex(firstIndex);
            QTRY_VERIFY_WITH_TIMEOUT(metadataTree->topLevelItemCount() >= 1, 5000);
            QCOMPARE(metadataTree->topLevelItem(0)->text(0), QStringLiteral("EXIF"));
            QCOMPARE(metadataTree->topLevelItem(0)->childCount(), 1);
            QCOMPARE(metadataTree->topLevelItem(0)->child(0)->text(1), QStringLiteral("OpenAI Test Camera"));
            list->selectionModel()->select(firstIndex,
                QItemSelectionModel::Select | QItemSelectionModel::Rows);
            list->selectionModel()->select(secondIndex,
                QItemSelectionModel::Select | QItemSelectionModel::Rows);
            QCOMPARE(list->selectionModel()->selectedIndexes().size(), 2);
            QTRY_VERIFY_WITH_TIMEOUT(copyButton->isEnabled(), 5000);
            QTRY_VERIFY_WITH_TIMEOUT(categoryButton->isEnabled(), 5000);
            QTRY_VERIFY_WITH_TIMEOUT(saveAnnotationButton->isEnabled(), 5000);
            QTRY_VERIFY_WITH_TIMEOUT(applyAnnotationsButton->isEnabled(), 5000);
            QVERIFY(favoriteCheck->isChecked());
            QCOMPARE(ratingEdit->currentData().toInt(), 5);
            QVERIFY(moveButton->isEnabled());

            copyButton->click();
            const QString copiedPath = QDir(albumRoot).filePath(QStringLiteral("source.png"));
            const QString secondCopiedPath = QDir(albumRoot).filePath(QStringLiteral("second-source.png"));
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(copiedPath), 5000);
            qInfo() << "Batch copy status:" << window.statusBar()->currentMessage();
            QTRY_VERIFY_WITH_TIMEOUT(QFileInfo::exists(secondCopiedPath), 5000);
            QFile original(sourcePath);
            QFile copied(copiedPath);
            QFile originalSecond(secondSourcePath);
            QFile copiedSecond(secondCopiedPath);
            QVERIFY(original.open(QIODevice::ReadOnly));
            QVERIFY(copied.open(QIODevice::ReadOnly));
            QVERIFY(originalSecond.open(QIODevice::ReadOnly));
            QVERIFY(copiedSecond.open(QIODevice::ReadOnly));
            const QByteArray sourceImageBytes = original.readAll();
            const QByteArray secondImageBytes = originalSecond.readAll();
            original.close();
            originalSecond.close();
            QCOMPARE(copied.readAll(), sourceImageBytes);
            QCOMPARE(copiedSecond.readAll(), secondImageBytes);
            QVERIFY(QFileInfo::exists(sourcePath));
            QVERIFY(QFileInfo::exists(secondSourcePath));
            QVERIFY(window.statusBar()->currentMessage().contains(QStringLiteral("успешно 2 из 2")));

            favoriteCheck->setChecked(false);
            ratingEdit->setCurrentIndex(ratingEdit->findData(3));
            saveAnnotationButton->click();
            QVERIFY(window.statusBar()->currentMessage().contains(QStringLiteral("сохранены")));

            categoryCombo->setCurrentIndex(1);
            categoryButton->click();
            QVERIFY(window.statusBar()->currentMessage().contains(QStringLiteral("назначена")));

            iep::core::Database verification(nativeDatabasePath);
            QVERIFY2(verification.open(), verification.lastError().c_str());
            const auto saved = verification.annotationForAsset(1);
            QVERIFY(saved.has_value());
            QVERIFY(!saved->favorite);
            QCOMPARE(saved->rating, 3);
            QVERIFY(saved->colorLabel == "blue");
            QVERIFY(saved->tagsJson.find("existing-tag") != std::string::npos);
            QVERIFY(saved->tagsJson.find("category:Фотографии") != std::string::npos);
            QVERIFY(saved->albumsJson.find("Existing album") != std::string::npos);

            favoriteCheck->setChecked(true);
            ratingEdit->setCurrentIndex(ratingEdit->findData(4));
            applyAnnotationsButton->click();
            QVERIFY(window.statusBar()->currentMessage().contains(QStringLiteral("успешно 2 из 2")));

            iep::core::AssetSearchQuery categoryQuery;
            categoryQuery.categoryTag = "category:Фотографии";
            const auto matches = verification.searchAssets(categoryQuery);
            QCOMPARE(matches.size(), std::size_t(2));
            const auto firstMatchId = matches[0].id;
            const auto secondMatchId = matches[1].id;
            QVERIFY((firstMatchId == 1 && secondMatchId == 2) ||
                    (firstMatchId == 2 && secondMatchId == 1));
            const auto firstAfterBatch = verification.annotationForAsset(1);
            const auto secondSaved = verification.annotationForAsset(2);
            QVERIFY(firstAfterBatch.has_value());
            QVERIFY(secondSaved.has_value());
            QVERIFY(firstAfterBatch->favorite);
            QCOMPARE(firstAfterBatch->rating, 4);
            QVERIFY(secondSaved->favorite);
            QCOMPARE(secondSaved->rating, 4);
            QVERIFY(secondSaved->tagsJson.find("category:Фотографии") != std::string::npos);
            QVERIFY(secondSaved->tagsJson.find("second-existing-tag") != std::string::npos);
            QVERIFY(secondSaved->colorLabel == "red");
            QVERIFY(secondSaved->albumsJson.find("Second album") != std::string::npos);

            // With no explicit selection, apply only to the current asset.
            list->selectionModel()->clearSelection();
            favoriteCheck->setChecked(false);
            ratingEdit->setCurrentIndex(ratingEdit->findData(2));
            applyAnnotationsButton->click();
            QVERIFY(window.statusBar()->currentMessage().contains(QStringLiteral("успешно 1 из 1")));
            const auto firstAfterFallback = verification.annotationForAsset(1);
            const auto secondAfterFallback = verification.annotationForAsset(2);
            QVERIFY(firstAfterFallback.has_value());
            QVERIFY(secondAfterFallback.has_value());
            QVERIFY(!firstAfterFallback->favorite);
            QCOMPARE(firstAfterFallback->rating, 2);
            QVERIFY(secondAfterFallback->favorite);
            QCOMPARE(secondAfterFallback->rating, 4);

            auto* albumTree = window.findChild<QTreeView*>(QStringLiteral("IEPAlbumFolderTree"));
            auto* fileSystemModel = albumTree
                ? qobject_cast<QFileSystemModel*>(albumTree->model()) : nullptr;
            QVERIFY(albumTree && fileSystemModel);
            const QString moveRoot = QDir(temporary.path()).filePath(QStringLiteral("move-destination"));
            QVERIFY(QDir().mkpath(moveRoot));
            const QModelIndex moveRootIndex = fileSystemModel->setRootPath(moveRoot);
            QVERIFY(moveRootIndex.isValid());
            albumTree->setRootIndex(moveRootIndex);
            albumTree->setCurrentIndex(moveRootIndex);

            list->selectionModel()->select(firstIndex,
                QItemSelectionModel::Select | QItemSelectionModel::Rows);
            list->selectionModel()->select(secondIndex,
                QItemSelectionModel::Select | QItemSelectionModel::Rows);
            QCOMPARE(list->selectionModel()->selectedIndexes().size(), 2);
            QCOMPARE(QDir::cleanPath(fileSystemModel->filePath(albumTree->currentIndex())),
                     QDir::cleanPath(moveRoot));
            QTRY_VERIFY_WITH_TIMEOUT(moveButton->isEnabled(), 5000);
            QTimer::singleShot(100, []() {
                for (QWidget* widget : QApplication::topLevelWidgets()) {
                    if (auto* dialog = qobject_cast<QMessageBox*>(widget)) {
                        if (auto* yesButton = dialog->button(QMessageBox::Yes)) {
                            yesButton->click();
                            return;
                        }
                    }
                }
            });
            moveButton->click();
            qInfo() << "Move operation status:" << window.statusBar()->currentMessage();

            const QString movedFirstPath = QDir(moveRoot).filePath(QStringLiteral("source.png"));
            const QString movedSecondPath = QDir(moveRoot).filePath(QStringLiteral("second-source.png"));
            QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(sourcePath), 5000);
            QTRY_VERIFY_WITH_TIMEOUT(!QFileInfo::exists(secondSourcePath), 5000);
            QVERIFY(QFileInfo::exists(movedFirstPath));
            QVERIFY(QFileInfo::exists(movedSecondPath));
            QFile movedFirstFile(movedFirstPath);
            QFile movedSecondFile(movedSecondPath);
            QVERIFY(movedFirstFile.open(QIODevice::ReadOnly));
            QVERIFY(movedSecondFile.open(QIODevice::ReadOnly));
            QCOMPARE(movedFirstFile.readAll(), sourceImageBytes);
            QCOMPARE(movedSecondFile.readAll(), secondImageBytes);
            QVERIFY(window.statusBar()->currentMessage().contains(QStringLiteral("успешно 2 из 2")));

            const auto movedFirst = verification.assetById(1);
            const auto movedSecond = verification.assetById(2);
            QVERIFY(movedFirst.has_value());
            QVERIFY(movedSecond.has_value());
            QCOMPARE(QDir::cleanPath(QString::fromStdString(movedFirst->pathUtf8)),
                     QDir::cleanPath(QFileInfo(movedFirstPath).absoluteFilePath()));
            QCOMPARE(QDir::cleanPath(QString::fromStdString(movedSecond->pathUtf8)),
                     QDir::cleanPath(QFileInfo(movedSecondPath).absoluteFilePath()));
            const auto firstMoveAnnotation = verification.annotationForAsset(1);
            const auto secondMoveAnnotation = verification.annotationForAsset(2);
            QVERIFY(firstMoveAnnotation.has_value());
            QVERIFY(secondMoveAnnotation.has_value());
            QVERIFY(firstMoveAnnotation->colorLabel == "blue");
            QVERIFY(firstMoveAnnotation->tagsJson.find("existing-tag") != std::string::npos);
            QVERIFY(secondMoveAnnotation->colorLabel == "red");
            QVERIFY(secondMoveAnnotation->tagsJson.find("second-existing-tag") != std::string::npos);

            // Slideshow must advance through the current library and wrap at its end.
            auto* slideshowButton = window.findChild<QToolButton*>(QStringLiteral("IEPSlideshowButton"));
            auto* slideshowTimer = window.findChild<QTimer*>(QStringLiteral("IEPSlideshowTimer"));
            QVERIFY(slideshowButton && slideshowTimer);
            QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(), 2, 5000);
            QCOMPARE(slideshowTimer->interval(), 7000);
            slideshowTimer->setInterval(200);
            list->setCurrentIndex(list->model()->index(0, 0));
            slideshowButton->click();
            QVERIFY(slideshowTimer->isActive());
            QCOMPARE(slideshowButton->text(), QStringLiteral("Ⅱ"));
            QTRY_COMPARE_WITH_TIMEOUT(list->currentIndex().row(), 1, 2000);
            QTRY_COMPARE_WITH_TIMEOUT(list->currentIndex().row(), 0, 2000);
            slideshowButton->click();
            QVERIFY(!slideshowTimer->isActive());
            QCOMPARE(slideshowButton->text(), QStringLiteral("▶"));
            // Paused snapshot is intentionally retained; catalogue reload is not required.
            settings.setValue(QStringLiteral("slideshow_loop"), false);
            settings.sync();
            list->setCurrentIndex(list->model()->index(1, 0));
            slideshowButton->click();
            QVERIFY(slideshowTimer->isActive());
            QTRY_VERIFY_WITH_TIMEOUT(!slideshowTimer->isActive(), 2000);
            QCOMPARE(list->currentIndex().row(), 1);
            QCOMPARE(slideshowButton->text(), QStringLiteral("▶"));
            // Selected scope must never include another catalogue entry.
            settings.setValue(QStringLiteral("slideshow_scope"), QStringLiteral("selected"));
            settings.setValue(QStringLiteral("slideshow_random"), true);
            settings.sync();
            list->selectionModel()->select(list->model()->index(0, 0),
                QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            slideshowButton->click();
            QTRY_COMPARE_WITH_TIMEOUT(list->currentIndex().row(), 0, 2000);
            QTRY_VERIFY_WITH_TIMEOUT(!slideshowTimer->isActive(), 2000);
        }
        settings.remove(QStringLiteral("slideshow_interval"));
        settings.remove(QStringLiteral("slideshow_loop"));
        settings.remove(QStringLiteral("slideshow_scope"));
        settings.remove(QStringLiteral("slideshow_random"));
        settings.remove(QStringLiteral("album_root"));
        settings.sync();
    }

    void similaritySearchFindsExactAndVisualDuplicates() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        QImage pattern(64, 64, QImage::Format_RGB32);
        for (int y = 0; y < pattern.height(); ++y) {
            for (int x = 0; x < pattern.width(); ++x) {
                pattern.setPixel(x, y, qRgb((x * 3 + y) & 0xff,
                                            (y * 4 + x / 2) & 0xff,
                                            ((x + y) * 2) & 0xff));
            }
        }

        const QString referencePath = QDir(temporary.path()).filePath(QStringLiteral("reference.png"));
        const QString exactPath = QDir(temporary.path()).filePath(QStringLiteral("exact-copy.png"));
        const QString visualPath = QDir(temporary.path()).filePath(QStringLiteral("same-pixels.bmp"));
        QVERIFY(pattern.save(referencePath, "PNG"));
        QVERIFY(QFile::copy(referencePath, exactPath));
        QVERIFY(pattern.save(visualPath, "BMP"));

        const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("similarity.sqlite3"));
        const std::filesystem::path nativeDatabasePath(databasePath.toStdWString());
        const auto toAsset = [&temporary](const QString& path) {
            iep::core::AssetRecord asset;
            const std::filesystem::path nativePath(path.toStdWString());
            asset.pathUtf8 = path.toUtf8().toStdString();
            asset.rootUtf8 = temporary.path().toUtf8().toStdString();
            asset.nameUtf8 = QFileInfo(path).fileName().toUtf8().toStdString();
            asset.extension = QFileInfo(path).suffix().toLower().prepend(QChar(u'.')).toStdString();
            asset.format = QFileInfo(path).suffix().toLower().toStdString();
            asset.mode = "RGB";
            asset.size = QFileInfo(path).size();
            const auto modified = std::filesystem::last_write_time(nativePath);
            asset.mtimeNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                modified.time_since_epoch()).count();
            asset.width = 64;
            asset.height = 64;
            asset.frames = 1;
            asset.bitDepth = 24;
            return asset;
        };

        iep::core::Database seed(nativeDatabasePath);
        QVERIFY2(seed.open(), seed.lastError().c_str());
        const std::vector<iep::core::AssetRecord> assets{
            toAsset(referencePath), toAsset(exactPath), toAsset(visualPath)};
        QVERIFY2(seed.upsertAssets(assets), seed.lastError().c_str());
        seed.close();

        QSettings settings;
        settings.setValue(QStringLiteral("language"), QStringLiteral("ru"));
        iep::app::MainWindow window(nativeDatabasePath);
        window.resize(1500, 950);
        window.show();
        auto* list = window.findChild<QListView*>(QStringLiteral("IEPThumbnailList"));
        auto* searchButton = window.findChild<QPushButton*>(QStringLiteral("IEPAlbumSimilarButton"));
        auto* exactAction = window.findChild<QAction*>(QStringLiteral("IEPExactDuplicatesAction"));
        auto* visualAction = window.findChild<QAction*>(QStringLiteral("IEPVisualSimilarAction"));
        QVERIFY(list && searchButton && exactAction && visualAction);
        QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(), 3, 5000);
        list->setCurrentIndex(list->model()->index(0, 0));
        QTRY_VERIFY_WITH_TIMEOUT(searchButton->isEnabled(), 5000);

        struct SearchCounts { bool dialogSeen{false}; int exact{0}; int visual{0}; };
        const auto runSearch = [&](const std::function<void()>& trigger) {
            SearchCounts counts;
            QEventLoop loop;
            QTimer poll;
            QTimer watchdog;
            poll.setInterval(30);
            watchdog.setSingleShot(true);
            connect(&poll, &QTimer::timeout, &window, [&]() {
                for (QWidget* widget : QApplication::topLevelWidgets()) {
                    auto* dialog = qobject_cast<QDialog*>(widget);
                    if (!dialog || dialog->objectName() != QStringLiteral("IEPSimilarityResultsDialog"))
                        continue;
                    auto* results = dialog->findChild<QListWidget*>(QStringLiteral("IEPSimilarityResults"));
                    if (!results) continue;
                    for (int index = 0; index < results->count(); ++index) {
                        const QString label = results->item(index)->text();
                        if (label.contains(QStringLiteral("Точный дубликат"))) ++counts.exact;
                        else if (label.contains(QStringLiteral("Сходство"))) ++counts.visual;
                    }
                    counts.dialogSeen = true;
                    dialog->accept();
                    poll.stop();
                    watchdog.stop();
                    loop.quit();
                    return;
                }
            });
            connect(&watchdog, &QTimer::timeout, &loop, &QEventLoop::quit);
            poll.start();
            watchdog.start(15000);
            trigger();
            loop.exec();
            return counts;
        };

        const auto both = runSearch([&]() { searchButton->click(); });
        QVERIFY(both.dialogSeen);
        QCOMPARE(both.exact, 1);
        QCOMPARE(both.visual, 1);

        const auto exactOnly = runSearch([&]() { exactAction->trigger(); });
        QVERIFY(exactOnly.dialogSeen);
        QCOMPARE(exactOnly.exact, 1);
        QCOMPARE(exactOnly.visual, 0);

        const auto visualOnly = runSearch([&]() { visualAction->trigger(); });
        QVERIFY(visualOnly.dialogSeen);
        QCOMPARE(visualOnly.exact, 0);
        QCOMPARE(visualOnly.visual, 1);
    }

    void compareThreeAndFourImagesShowsEverySelectedPane() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto databasePath = std::filesystem::path(temporary.filePath(QStringLiteral("multi.sqlite3")).toStdWString());
        iep::core::Database seed(databasePath);
        QVERIFY(seed.open());
        for (int i=0; i<4; ++i) {
            const QString file = temporary.filePath(QStringLiteral("image-%1.png").arg(i));
            QImage image(1000, 900, QImage::Format_RGB32);
            image.fill(QColor(20+i*40, 70, 110));
            QVERIFY(image.save(file));
            iep::core::AssetRecord asset;
            asset.pathUtf8 = file.toUtf8().toStdString();
            asset.nameUtf8 = QFileInfo(file).fileName().toUtf8().toStdString();
            asset.rootUtf8 = temporary.path().toUtf8().toStdString();
            asset.extension = ".png";
            asset.size = QFileInfo(file).size();
            asset.width = 1000; asset.height = 900;
            QVERIFY(seed.upsertAsset(asset));
        }
        seed.close();
        iep::app::MainWindow window(databasePath);
        window.show();
        auto* list = window.findChild<QListView*>(QStringLiteral("IEPThumbnailList"));
        auto* compare = window.findChild<QAction*>(QStringLiteral("IEPCompareImagesAction"));
        QVERIFY(list && compare);
        QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(), 4, 5000);
        for (int count : {3,4}) {
            list->selectionModel()->clearSelection();
            for (int i=0; i<count; ++i)
                list->selectionModel()->select(list->model()->index(i,0),
                    QItemSelectionModel::Select | QItemSelectionModel::Rows);
            bool seen = false, all = false;
            QTimer poll;
            poll.setInterval(25);
            connect(&poll,&QTimer::timeout,&window,[&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog || dialog->objectName()!=QStringLiteral("IEPMultiCompareDialog")) return;
                auto* zoom = dialog->findChild<QSlider*>(QStringLiteral("IEPMultiCompareZoom"));
                // Let the layout settle after zoom before inspecting scrollbar ranges.
                if (zoom && zoom->value() != 200) {
                    zoom->setValue(200);
                    return;
                }
                seen = true; all = zoom != nullptr;
                for (int i=0; i<count; ++i) {
                    auto* label = dialog->findChild<QLabel*>(QStringLiteral("IEPMultiCompareImage%1").arg(i));
                    all = all && label && !label->pixmap().isNull();
                }
                auto* sync = dialog->findChild<QCheckBox*>(QStringLiteral("IEPMultiCompareSync"));
                auto* first = dialog->findChild<QScrollArea*>(QStringLiteral("IEPMultiCompareScroll0"));
                auto* second = dialog->findChild<QScrollArea*>(QStringLiteral("IEPMultiCompareScroll1"));
                all = all && sync && first && second;
                if (sync && first && second) {
                    auto* a = first->horizontalScrollBar();
                    auto* b = second->horizontalScrollBar();
                    all = all && a->maximum() > 0 && b->maximum() > 0;
                    a->setValue(a->maximum());
                    all = all && b->value() == b->maximum();
                    sync->setChecked(false);
                    a->setValue(0);
                    all = all && b->value() == b->maximum();
                }
                dialog->accept();
            });
            QTimer watchdog;
            watchdog.setSingleShot(true);
            connect(&watchdog,&QTimer::timeout,&window,[] {
                if (auto* modal = QApplication::activeModalWidget()) modal->close();
            });
            poll.start(); watchdog.start(10000);
            compare->trigger();
            poll.stop(); watchdog.stop();
            QVERIFY(seen && all);
        }
    }

    void compareSelectedImagesProvidesSideBySideOverlayAndDifference() {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        QImage first(64, 48, QImage::Format_RGB32);
        QImage second(64, 48, QImage::Format_RGB32);
        for (int y = 0; y < first.height(); ++y) {
            for (int x = 0; x < first.width(); ++x) {
                first.setPixel(x, y, qRgb((x * 3) & 0xff, (y * 5) & 0xff, 40));
                second.setPixel(x, y, qRgb(30, (x * 2 + y) & 0xff, (y * 4) & 0xff));
            }
        }
        const QString firstPath = QDir(temporary.path()).filePath(QStringLiteral("compare-a.png"));
        const QString secondPath = QDir(temporary.path()).filePath(QStringLiteral("compare-b.png"));
        QVERIFY(first.save(firstPath, "PNG"));
        QVERIFY(second.save(secondPath, "PNG"));

        const QString databasePath = QDir(temporary.path()).filePath(QStringLiteral("compare.sqlite3"));
        const std::filesystem::path nativeDatabasePath(databasePath.toStdWString());
        const auto toAsset = [&temporary](const QString& path) {
            iep::core::AssetRecord asset;
            const std::filesystem::path nativePath(path.toStdWString());
            asset.pathUtf8 = path.toUtf8().toStdString();
            asset.rootUtf8 = temporary.path().toUtf8().toStdString();
            asset.nameUtf8 = QFileInfo(path).fileName().toUtf8().toStdString();
            asset.extension = QFileInfo(path).suffix().toLower().prepend(QChar(u'.')).toStdString();
            asset.format = QFileInfo(path).suffix().toLower().toStdString();
            asset.mode = "RGB";
            asset.size = QFileInfo(path).size();
            const auto modified = std::filesystem::last_write_time(nativePath);
            asset.mtimeNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                modified.time_since_epoch()).count();
            asset.width = 64;
            asset.height = 48;
            asset.frames = 1;
            asset.bitDepth = 24;
            return asset;
        };
        iep::core::Database seed(nativeDatabasePath);
        QVERIFY2(seed.open(), seed.lastError().c_str());
        const std::vector<iep::core::AssetRecord> assets{toAsset(firstPath), toAsset(secondPath)};
        QVERIFY2(seed.upsertAssets(assets), seed.lastError().c_str());
        seed.close();

        QSettings settings;
        settings.setValue(QStringLiteral("language"), QStringLiteral("ru"));
        iep::app::MainWindow window(nativeDatabasePath);
        window.resize(1400, 900);
        window.show();
        auto* list = window.findChild<QListView*>(QStringLiteral("IEPThumbnailList"));
        auto* compareAction = window.findChild<QAction*>(QStringLiteral("IEPCompareImagesAction"));
        QVERIFY(list && compareAction);
        QTRY_COMPARE_WITH_TIMEOUT(list->model()->rowCount(), 2, 5000);
        auto* selection = list->selectionModel();
        selection->select(list->model()->index(0, 0),
                          QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        selection->select(list->model()->index(1, 0),
                          QItemSelectionModel::Select | QItemSelectionModel::Rows);
        QCOMPARE(selection->selectedRows().size(), 2);

        bool dialogSeen = false;
        int modeCount = 0;
        int zoomMinimum = 0;
        int zoomMaximum = 0;
        bool overlayOpacityEnabled = false;
        bool differenceOpacityDisabled = false;
        bool combinedVisible = false;
        bool sideBySideHidden = false;
        QTimer poll;
        QTimer watchdog;
        poll.setInterval(30);
        watchdog.setSingleShot(true);
        connect(&poll, &QTimer::timeout, &window, [&]() {
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                auto* dialog = qobject_cast<QDialog*>(widget);
                if (!dialog || dialog->objectName() != QStringLiteral("IEPImageCompareDialog"))
                    continue;
                auto* mode = dialog->findChild<QComboBox*>(QStringLiteral("IEPCompareMode"));
                auto* zoom = dialog->findChild<QSlider*>(QStringLiteral("IEPCompareZoom"));
                auto* opacity = dialog->findChild<QSlider*>(QStringLiteral("IEPCompareOpacity"));
                auto* combined = dialog->findChild<QScrollArea*>(QStringLiteral("IEPCompareCombinedScroll"));
                auto* left = dialog->findChild<QScrollArea*>(QStringLiteral("IEPCompareLeftScroll"));
                if (!mode || !zoom || !opacity || !combined || !left) continue;
                modeCount = mode->count();
                zoomMinimum = zoom->minimum();
                zoomMaximum = zoom->maximum();
                mode->setCurrentIndex(1);
                QApplication::processEvents();
                overlayOpacityEnabled = opacity->isEnabled();
                mode->setCurrentIndex(2);
                QApplication::processEvents();
                differenceOpacityDisabled = !opacity->isEnabled();
                combinedVisible = combined->isVisible();
                sideBySideHidden = !left->isVisible();
                dialogSeen = true;
                dialog->accept();
                poll.stop();
                watchdog.stop();
                return;
            }
        });
        connect(&watchdog, &QTimer::timeout, &window, [&]() {
            if (auto* modal = QApplication::activeModalWidget()) {
                if (modal->objectName() == QStringLiteral("IEPImageCompareDialog"))
                    modal->close();
            }
        });
        poll.start();
        watchdog.start(10000);
        compareAction->trigger();
        poll.stop();
        watchdog.stop();

        QVERIFY(dialogSeen);
        QCOMPARE(modeCount, 3);
        QCOMPARE(zoomMinimum, 25);
        QCOMPARE(zoomMaximum, 200);
        QVERIFY(overlayOpacityEnabled);
        QVERIFY(differenceOpacityDisabled);
        QVERIFY(combinedVisible);
        QVERIFY(sideBySideHidden);
        auto* gifAction = window.findChild<QAction*>(QStringLiteral("IEPAnimatedGifAction"));
        QVERIFY(gifAction);
        const QString animation = temporary.filePath(QStringLiteral("Сравнение.gif"));
        const bool savedDialogPolicy = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QTimer gifTimeout;
        gifTimeout.setInterval(10000);
        connect(&gifTimeout, &QTimer::timeout, &window, [&] {
            if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                qWarning() << "GIF test modal timeout" << modal->windowTitle();
                modal->reject();
            }
        });
        gifTimeout.start();
        QTimer gifResponder;
        connect(&gifResponder, &QTimer::timeout, &window, [&] {
            auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!modal) return;
            if (auto* picker = qobject_cast<QFileDialog*>(modal)) {
                gifResponder.stop();
                picker->selectFile(animation);
                if (auto* name = picker->findChild<QLineEdit*>(QStringLiteral("fileNameEdit")))
                    name->setText(animation);
                QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
            } else if (auto* buttons = modal->findChild<QDialogButtonBox*>()) {
                if (auto* save = buttons->button(QDialogButtonBox::Save)) save->click();
            }
        });
        gifResponder.start(30);
        gifAction->trigger();
        gifTimeout.stop();
        gifResponder.stop();
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, savedDialogPolicy);
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(animation), 15000);
        QImageReader animationReader(animation);
        QCOMPARE(animationReader.imageCount(), 12);
        QCOMPARE(animationReader.size(), QSize(640,480));
        auto* batch = window.findChild<QAction*>(QStringLiteral("IEPBatchExport"));
        QVERIFY(batch);
        const bool previousDialogPolicy = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const QString outputDir = temporary.filePath(QStringLiteral("PNG"));
        QVERIFY(QDir().mkpath(outputDir));
        QTimer::singleShot(0, &window, [&] {
            if (auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                picker->setDirectory(outputDir);
                QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
            }
        });
        batch->trigger();
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previousDialogPolicy);
        const QString outputA = QDir(outputDir).filePath(QStringLiteral("compare-a.png-edited.png"));
        const QString outputB = QDir(outputDir).filePath(QStringLiteral("compare-b.png-edited.png"));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(outputA) && QFile::exists(outputB), 5000);
        QCOMPARE(QImage(outputA), first);
        QCOMPARE(QImage(outputB), second);
        // Drive the same asynchronous sheet preview used by both menu actions.
        for (const auto name : {QStringLiteral("IEPContactSheetAction"), QStringLiteral("IEPCollageAction")}) {
            auto* action = window.findChild<QAction*>(name);
            QVERIFY(action);
            bool ready = false;
            QTimer responder;
            QElapsedTimer elapsed;
            elapsed.start();
            connect(&responder, &QTimer::timeout, &window, [&] {
                auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!modal) return;
                if (elapsed.elapsed() > 8000) { modal->reject(); return; }
                if (auto* input = qobject_cast<QInputDialog*>(modal)) {
                    input->setIntValue(2);
                    input->accept();
                } else if (modal->objectName() == QStringLiteral("IEPSheetPreview")) {
                    auto* box = modal->findChild<QDialogButtonBox*>();
                    if (box && box->button(QDialogButtonBox::Save)->isEnabled()) {
                        ready = true;
                        modal->reject();
                    }
                } else {
                    modal->reject();
                }
            });
            responder.start(20);
            action->trigger();
            QVERIFY(ready);
        }
    }

    void mouseResizesWorkspaceBoundaries() {
        QSettings cleanSettings;
        cleanSettings.clear();
        cleanSettings.sync();
        QTemporaryDir tmp;
        iep::app::MainWindow window(std::filesystem::path(tmp.filePath(QStringLiteral("drag.db")).toStdWString()));
        window.resize(1850, 1250);
        window.show();
        window.setAnimated(false);
        auto* main = window.findChild<QSplitter*>(QStringLiteral("IEPMainSplitter"));
        auto* album = window.findChild<QSplitter*>(QStringLiteral("IEPLeftLibraryAlbumSplitter"));
        auto* thumbs = window.findChild<QDockWidget*>(QStringLiteral("IEPThumbDock"));
        auto* info = window.findChild<QDockWidget*>(QStringLiteral("IEPInfoDock"));
        QVERIFY(main && album && thumbs && info);
        QWindow* nativeWindow = window.windowHandle();
        QVERIFY(nativeWindow != nullptr);
        const auto drag = [&](QPoint at, QPoint delta) {
            qInfo() << "Mouse drag through top-level QWindow" << "from" << at << "to" << (at + delta)
                    << "under cursor" << (window.childAt(at) ? window.childAt(at)->metaObject()->className() : "QMainWindow separator");
            QTest::mousePress(nativeWindow, Qt::LeftButton, Qt::NoModifier, at);
            for (int i = 1; i <= 6; ++i) {
                const QPoint point = at + delta * i / 6;
                QTest::mouseMove(nativeWindow, point, 10);
            }
            QTest::mouseRelease(nativeWindow, Qt::LeftButton, Qt::NoModifier, at + delta);
            QCoreApplication::processEvents();
            QTest::qWait(80);
        };
        window.addDockWidget(Qt::BottomDockWidgetArea, thumbs);
        QTest::qWait(80);
        QStringList failed;
        int before = main->sizes().front();
        const QList<int> mainSizesBefore = main->sizes();
        qInfo() << "Main splitter diagnostics" << "enabled" << main->isEnabled()
                << "handle enabled" << main->handle(1)->isEnabled()
                << "first min/max" << main->widget(0)->minimumWidth() << main->widget(0)->maximumWidth()
                << "second min/max" << main->widget(1)->minimumWidth() << main->widget(1)->maximumWidth()
                << "first policy" << main->widget(0)->sizePolicy().horizontalPolicy();
        main->setSizes({before + 70, std::max(1, mainSizesBefore.at(1) - 70)});
        qInfo() << "Main splitter programmatic resize immediate" << mainSizesBefore << main->sizes();
        QTest::qWait(40);
        qInfo() << "Main splitter programmatic resize after events" << mainSizesBefore << main->sizes();
        main->setSizes(mainSizesBefore);
        QTest::qWait(30);
        drag(main->handle(1)->mapTo(&window, main->handle(1)->rect().center()), QPoint(70,0));
        qInfo() << "Main splitter sizes before/after mouse" << before << main->sizes();
        if (main->sizes().front() <= before + 10) failed << QStringLiteral("library vs preview");
        before = album->sizes().front();
        drag(album->handle(1)->mapTo(&window, album->handle(1)->rect().center()), QPoint(0,-55));
        qInfo() << "Album splitter sizes before/after" << before << album->sizes();
        if (album->sizes().front() >= before - 10) failed << QStringLiteral("library vs albums");
        before = thumbs->height();
        const QPoint thumbsTop = window.mapFromGlobal(
            thumbs->mapToGlobal(QPoint(thumbs->width() / 2, 0)));
        qInfo() << "Thumbnail dock mapped top" << thumbsTop << "parent"
                << (thumbs->parentWidget() ? thumbs->parentWidget()->metaObject()->className() : "none");
        drag(QPoint(thumbsTop.x(), thumbsTop.y()-5), QPoint(0,-55));
        qInfo() << "Thumbnail dock height before/after" << before << thumbs->height();
        if (thumbs->height() <= before + 10) failed << QStringLiteral("bottom thumbnails");
        const auto dockGrows = [&](QDockWidget* dock) {
            QTest::qWait(60);
            const int initial = dock->width();
            const QPoint dockTopLeft = window.mapFromGlobal(dock->mapToGlobal(QPoint(0, 0)));
            const QSize centralBefore = window.centralWidget()->size();
            window.resizeDocks({dock}, {initial + 70}, Qt::Horizontal);
            QTest::qWait(40);
            qInfo() << "Dock programmatic resize" << dock->objectName() << initial << dock->width()
                    << "central before/after" << centralBefore << window.centralWidget()->size();
            window.resizeDocks({dock}, {initial}, Qt::Horizontal);
            QTest::qWait(30);
            const QPoint boundary(dockTopLeft.x()-5, dockTopLeft.y()+dock->height()/2);
            qInfo() << "Dock resize probe" << dock->objectName() << "area" << window.dockWidgetArea(dock)
                    << "geometry" << dock->geometry() << "mapped top-left" << dockTopLeft
                    << "parent" << (dock->parentWidget() ? dock->parentWidget()->metaObject()->className() : "none")
                    << "initial width" << initial
                    << "hit target" << (window.childAt(boundary) ? window.childAt(boundary)->metaObject()->className() : "QMainWindow separator");
            drag(boundary, QPoint(-70,0));
            const int finalWidth = dock->width();
            qInfo() << "Dock resize result" << dock->objectName() << initial << finalWidth;
            return finalWidth > initial + 10;
        };
        if (!dockGrows(info)) failed << QStringLiteral("properties");
        info->hide();
        window.addDockWidget(Qt::RightDockWidgetArea, thumbs);
        if (!dockGrows(thumbs)) failed << QStringLiteral("right thumbnails");
        thumbs->hide();
        for (const auto& name : {QStringLiteral("IEPGroupsDock"), QStringLiteral("IEPRecognitionDock")}) {
            auto* dock = window.findChild<QDockWidget*>(name);
            QVERIFY(dock);
            dock->show();
            if (!dockGrows(dock)) failed << name;
            dock->hide();
        }
        QVERIFY2(failed.isEmpty(), qPrintable(failed.join(QStringLiteral(", "))));
    }

    void multipageTiffSelectionAndExport() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString source = temp.filePath(QStringLiteral("Чертёж.tif"));
        QVERIFY(QFile::copy(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tests/fixtures/two-pages.tif")), source));
        iep::app::MainWindow window(std::filesystem::path(temp.filePath(QStringLiteral("pages.db")).toStdWString()));
        window.show();
        const bool oldPolicy = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        auto* open = window.findChild<QAction*>(QStringLiteral("IEPOpenImage"));
        auto* choose = window.findChild<QAction*>(QStringLiteral("IEPChoosePage"));
        auto* exportAll = window.findChild<QAction*>(QStringLiteral("IEPExportPages"));
        auto* info = window.findChild<QLabel*>(QStringLiteral("IEPPreviewInfo"));
        QVERIFY(open && choose && exportAll && info);
        QTimer::singleShot(0, &window, [&] {
            if (auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                dlg->selectFile(source);
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            }
        });
        open->trigger();
        QTRY_VERIFY(info->text().contains(QStringLiteral("32 × 16")));
        for (const int page : {2,1,2}) {
            QTimer::singleShot(0, &window, [page] {
                if (auto* dlg = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
                    dlg->setIntValue(page);
                    dlg->accept();
                }
            });
            choose->trigger();
            QTRY_VERIFY(info->text().contains(page == 2 ? QStringLiteral("11 × 23") : QStringLiteral("32 × 16")));
        }
        QTimer::singleShot(0, &window, [&] {
            if (auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                dlg->setDirectory(temp.path());
                QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
            }
        });
        exportAll->trigger();
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, oldPolicy);
        const auto a = temp.filePath(QStringLiteral("Чертёж-p0001.png"));
        const auto b = temp.filePath(QStringLiteral("Чертёж-p0002.png"));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(a) && QFile::exists(b), 5000);
        QCOMPARE(QImage(a).pixelColor(0,0), QColor(Qt::red));
        QCOMPARE(QImage(b).pixelColor(0,0), QColor(Qt::blue));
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

        // Exercise the user-facing brightness dialog, cancellation and reset.
        // The shot has a solid centre, so offscreen rendering is deterministic.
        auto* canvas = window.findChild<QWidget*>(QStringLiteral("IEPPreviewCanvas"));
        auto* brightness = window.findChild<QToolButton*>(QStringLiteral("IEPQuickBrightness"));
        auto* reset = window.findChild<QToolButton*>(QStringLiteral("IEPQuickReset"));
        QVERIFY(canvas && brightness && reset);
        const auto centreColor = [canvas]() {
            const QImage capture = canvas->grab().toImage();
            return capture.pixelColor(capture.width() / 2, capture.height() / 2);
        };
        auto* editor = window.findChild<QAction*>(QStringLiteral("IEPLevelsAction"));
        auto* histogram = window.findChild<QAction*>(QStringLiteral("IEPHistogramAction"));
        auto* exportCopy = window.findChild<QAction*>(QStringLiteral("IEPExportPreviewAction"));
        QVERIFY(editor && histogram && exportCopy);
        bool changed = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            if (auto* black = dlg->findChild<QSpinBox*>(QStringLiteral("IEPBlackPoint"))) {
                black->setValue(35);
                changed = true;
            }
            dlg->accept();
        });
        editor->trigger();
        QVERIFY(changed);
        QCOMPARE(centreColor().red(), 0);
        auto* undo = window.findChild<QAction*>(QStringLiteral("IEPUndoEdit"));
        auto* redo = window.findChild<QAction*>(QStringLiteral("IEPRedoEdit"));
        QVERIFY(undo && redo && undo->isEnabled() && !redo->isEnabled());
        undo->trigger();
        QCOMPARE(centreColor().red(), 35);
        QVERIFY(!undo->isEnabled() && redo->isEnabled());
        redo->trigger();
        QCOMPARE(centreColor().red(), 0);
        bool channelsOk = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* channel = dlg->findChild<QComboBox*>();
            channelsOk = channel && channel->count() == 4;
            if (channelsOk) channel->setCurrentIndex(1);
            dlg->reject();
        });
        histogram->trigger();
        QVERIFY(channelsOk);
        const bool nativeDisabled = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        for (const bool jpeg : {false, true}) {
            const QString copyPath = temporary.filePath(jpeg ? QStringLiteral("копия.jpg") : QStringLiteral("копия.png"));
            QTimer::singleShot(0, &window, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* edge = dlg->findChild<QSpinBox*>(QStringLiteral("IEPExportEdge"));
                auto* box = dlg->findChild<QDialogButtonBox*>();
                if (!edge || !box) { dlg->reject(); return; }
                if (auto* fmt = dlg->findChild<QComboBox*>()) fmt->setCurrentIndex(jpeg ? 1 : 0);
                edge->setValue(160);
                QTimer::singleShot(0, dlg, [&] {
                    auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    if (!picker) return;
                    picker->selectFile(copyPath);
                    QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
                });
                box->button(QDialogButtonBox::Save)->click();
            });
            exportCopy->trigger();
            const QImage exported(copyPath);
            QCOMPARE(exported.size(), QSize(160, 90));
            QVERIFY(exported.pixelColor(80, 45).red() <= (jpeg ? 3 : 0));
        }
        const auto runFileAction = [&](const QString& id, const QString& path) {
            auto* action = window.findChild<QAction*>(id);
            if (!action) return false;
            bool chosen = false;
            QTimer::singleShot(0, &window, [&] {
                if (auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                    picker->selectFile(path);
                    chosen = true;
                    QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
                }
            });
            action->trigger();
            return chosen;
        };
        const QString project = temporary.filePath(QStringLiteral("тест.iepedit"));
        QVERIFY(runFileAction(QStringLiteral("IEPSaveProject"), project));
        QVERIFY(QFile::exists(project));
        reset->click();
        QCOMPARE(centreColor().red(), 35);
        QVERIFY(runFileAction(QStringLiteral("IEPOpenProject"), project));
        QTRY_COMPARE(centreColor().red(), 0);
        const QString full = temporary.filePath(QStringLiteral("исходный-размер.png"));
        QVERIFY(runFileAction(QStringLiteral("IEPFullExport"), full));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(full), 5000);
        QCOMPARE(QImage(full).size(), source.size());
        QCOMPARE(QImage(full).pixelColor(10,10).red(), 0);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, nativeDisabled);
        QCOMPARE(QImage(imagePath).pixelColor(0, 0), QColor(35,110,185));
        reset->click();
        const QColor before = centreColor();
        bool sliderFound = false;
        QColor adjusted;
        QTimer::singleShot(0, &window, [&]() {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* slider = dialog->findChild<QSlider*>();
            if (slider) {
                sliderFound = true;
                slider->setValue(50);
                adjusted = centreColor();
            }
            dialog->reject();
        });
        brightness->click();
        QVERIFY(sliderFound);
        QVERIFY(adjusted.blue() < before.blue());
        QCOMPARE(centreColor(), before);
        reset->click();
        QCOMPARE(centreColor(), before);

        auto* fullscreenAction = window.findChild<QAction*>(QStringLiteral("IEPFullscreenAction"));
        auto* fullscreenButton = window.findChild<QToolButton*>(QStringLiteral("IEPFullscreenButton"));
        QVERIFY(fullscreenAction);
        QVERIFY(fullscreenButton);
        QCOMPARE(fullscreenAction->shortcut().toString(), QStringLiteral("F11"));

        bool modalFound = false;
        bool onlyImageVisible = false;
        bool mainWindowHidden = false;
        bool escapeClosedDialog = false;

        // Poll until the fullscreen dialog is actually visible. A one-shot timer
        // can fire while showFullScreen() is still preparing the offscreen window,
        // before QDialog::exec() enters its nested event loop.
        QTimer modalPoll;
        modalPoll.setInterval(20);
        connect(&modalPoll, &QTimer::timeout, &window, [&]() {
            auto* modal = window.findChild<QDialog*>(QStringLiteral("IEPFullscreenPreview"));
            if (!modal || !modal->isVisible()) return;

            modalFound = true;
            const auto labels = modal->findChildren<QLabel*>();
            onlyImageVisible = modal->windowFlags().testFlag(Qt::FramelessWindowHint) &&
                labels.size() == 1 && !labels.front()->pixmap(Qt::ReturnByValue).isNull() &&
                modal->findChildren<QToolButton*>().isEmpty() &&
                modal->findChildren<QPushButton*>().isEmpty() &&
                modal->findChildren<QMenuBar*>().isEmpty();
            mainWindowHidden = !window.isVisible();

            QTest::keyClick(modal, Qt::Key_Escape);
            QCoreApplication::processEvents();
            escapeClosedDialog = !modal->isVisible();
            modalPoll.stop();
        });

        // Never let a regression in the modal event loop hang the whole CI job.
        QTimer watchdog;
        watchdog.setSingleShot(true);
        connect(&watchdog, &QTimer::timeout, &window, [&]() {
            if (auto* modal = window.findChild<QDialog*>(QStringLiteral("IEPFullscreenPreview")))
                modal->reject();
        });

        modalPoll.start();
        watchdog.start(5000);
        fullscreenAction->trigger();
        modalPoll.stop();
        watchdog.stop();

        QVERIFY(modalFound);
        QVERIFY(onlyImageVisible);
        QVERIFY(mainWindowHidden);
        QVERIFY(escapeClosedDialog);
        QVERIFY(window.isVisible());
    }

};

QTEST_MAIN(NativeUiParityTests)
#include "test_ui.moc"
