#include "iep/app/MainWindow.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QStatusBar>
#include <QImage>
#include <QLineEdit>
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
        QVERIFY2(leftWorkspace->width() >= 228 && leftWorkspace->width() <= 240,
                 qPrintable(QStringLiteral("0.4.5 library pane width mismatch: %1 px").arg(leftWorkspace->width())));
        QVERIFY2(infoDock && infoDock->width() >= 120 && infoDock->width() <= 145,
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
};

QTEST_MAIN(NativeUiParityTests)
#include "test_ui.moc"
