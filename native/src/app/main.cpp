#include "iep/app/MainWindow.h"
#include "iep/core/OcrEngine.h"
#include "iep/core/ImageMetadataReader.h"
#include <QDataStream>
#include <QDebug>
#include "iep/core/ImageDecoder.h"
#ifdef _WIN32
#include <windows.h>
#endif
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QMessageBox>
#include <QDockWidget>
#include <QSettings>
#include <QStandardPaths>
#include <QImage>
#include <QTimer>
#include <QToolButton>
#include <QSemaphore>
#include <QtConcurrent/QtConcurrentRun>
#include <filesystem>
#include <stdexcept>

namespace {
QString dataDirectory() {
    const QString overridePath = qEnvironmentVariable("IEP_DATA_DIR");
    if (!overridePath.isEmpty()) return overridePath;
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty()) {
        return QDir(localAppData).filePath(QStringLiteral("ImageExplorerProfessional"));
    }
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
}
bool writeSmokeMarker(const QString& message) {
    const QString markerPath = qEnvironmentVariable("IEP_SMOKE_MARKER");
    if (markerPath.isEmpty()) return false;
    QFile marker(markerPath);
    if (!marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString errorPath = qEnvironmentVariable("IEP_SMOKE_ERROR");
        if (!errorPath.isEmpty()) {
            QFile errorFile(errorPath);
            if (errorFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                errorFile.write(marker.errorString().toUtf8());
        }
        return false;
    }
    marker.write(message.toUtf8());
    marker.close();
    return true;
}
} // namespace

int main(int argc, char* argv[]) {
    QApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("IEP"));
    QCoreApplication::setApplicationName(QStringLiteral("ImageExplorerProfessional"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.4.6"));
    // Worker exits before opening the catalogue or persistent settings.
    const auto workerArgs = application.arguments();
    const QString mode = workerArgs.size()>1 ? workerArgs.at(1) : QString();
    const bool managedQt = mode==QStringLiteral("--managed-qt-preview-worker");
    const bool managedWic = mode==QStringLiteral("--managed-wic-preview-worker");
    const bool controllerQt = mode==QStringLiteral("--qt-preview-worker");
    const bool controllerWic = mode==QStringLiteral("--wic-preview-worker");
    if (managedQt || managedWic || controllerQt || controllerWic) {
        int width=2048,height=2048,page=0;
        QImage image;
        if (managedQt || managedWic) {
            if (workerArgs.size()!=7) return 20;
            bool w=false,h=false,p=false;
            width=workerArgs.at(4).toInt(&w); height=workerArgs.at(5).toInt(&h); page=workerArgs.at(6).toInt(&p);
            if (!w || !h || !p || width<1 || height<1 || width>2400 || height>2400 || page<0 || page>10000) return 20;
            if (managedWic && (page!=0 || width!=2048 || height!=2048)) return 20;
#ifdef _WIN32
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
            BOOL inJob=FALSE;
            if (!IsProcessInJob(GetCurrentProcess(),nullptr,&inJob) || !inJob)
                return 24;
            if (!QueryInformationJobObject(nullptr,JobObjectExtendedLimitInformation,&limits,sizeof(limits),nullptr))
                return 27;
            const DWORD required=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
                JOB_OBJECT_LIMIT_PROCESS_MEMORY | JOB_OBJECT_LIMIT_JOB_MEMORY;
            if ((limits.BasicLimitInformation.LimitFlags & required)!=required ||
                limits.BasicLimitInformation.ActiveProcessLimit!=1)
                return 28;
            if (limits.ProcessMemoryLimit==0 || limits.JobMemoryLimit==0 ||
                limits.ProcessMemoryLimit>512ull*1024*1024 || limits.JobMemoryLimit>512ull*1024*1024)
                return 29;
#else
            return 24;
#endif
            const auto path=std::filesystem::path(workerArgs.at(2).toStdWString());
            image=managedWic ? iep::core::ImageMetadataReader::decodeWicPreview(path)
                : iep::core::ImageDecoder::decodePreview(path,QSize(width,height),page).image;
        } else {
            // The public worker entry point is a controller, not a self-owned job.
            // It never decodes compressed image data in its own process.
            if (workerArgs.size()!=4) return 20;
            if (QFileInfo::exists(workerArgs.at(3))) return 22;
            const auto result=iep::core::ImageDecoder::decodeIsolatedPreview(
                std::filesystem::path(workerArgs.at(2).toStdWString()),QSize(width,height),0,nullptr,controllerWic);
            if (!result.ok()) {
                qWarning().noquote()<<result.error;
#ifdef _WIN32
                // GUI-subsystem EXEs do not reliably expose Qt logging on stderr.
                const QByteArray diagnostic = result.error.toUtf8() + '\n';
                const HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
                DWORD written = 0;
                if (err && err != INVALID_HANDLE_VALUE)
                    WriteFile(err, diagnostic.constData(), static_cast<DWORD>(diagnostic.size()), &written, nullptr);
#endif
                return 26;
            }
            image=result.image;
        }
        image=image.convertToFormat(QImage::Format_RGBA8888);
        if (image.isNull() || image.width()>width || image.height()>height) return 21;
        QFile output(workerArgs.at(3));
        if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) return 22;
        QDataStream stream(&output);
        stream.setByteOrder(QDataStream::LittleEndian);
        stream<<quint32(0x31504549)<<quint32(image.width())<<quint32(image.height());
        const auto bytes=static_cast<qint64>(image.sizeInBytes());
        if (output.write(reinterpret_cast<const char*>(image.constBits()),bytes)!=bytes ||
            stream.status()!=QDataStream::Ok || !output.flush()) return 23;
        return 0;
    }
    // Keep the platform-native Qt style, as used by the PySide6 0.4.5 UI.
    const bool smokeTest = application.arguments().contains(QStringLiteral("--smoke-test"));
    const bool startupBenchmark = application.arguments().contains(QStringLiteral("--startup-benchmark"));
    const bool uiSnapshot = application.arguments().contains(QStringLiteral("--ui-snapshot"));
    const bool shutdownProbe = application.arguments().contains(QStringLiteral("--shutdown-probe"));
    const bool headlessTest = smokeTest || startupBenchmark || uiSnapshot || shutdownProbe;
    if ((smokeTest && uiSnapshot) || (startupBenchmark && (smokeTest || uiSnapshot))) return 2;
    if (uiSnapshot) {
        const QStringList candidates{
            QStringLiteral("C:/Windows/Fonts/segoeui.ttf"),
            QStringLiteral("C:/Windows/Fonts/seguisym.ttf"),
            QStringLiteral("C:/Windows/Fonts/segmdl2.ttf"),
            QStringLiteral("C:/Windows/Fonts/seguiemj.ttf"),
            QStringLiteral("C:/Windows/Fonts/arial.ttf")
        };
        QString registeredFamily;
        for (const QString& fontPath : candidates) {
            if (!QFile::exists(fontPath)) continue;
            const int fontId = QFontDatabase::addApplicationFont(fontPath);
            const QStringList families = fontId >= 0
                ? QFontDatabase::applicationFontFamilies(fontId) : QStringList{};
            if (registeredFamily.isEmpty() && !families.isEmpty())
                registeredFamily = families.first();
        }
        if (registeredFamily.isEmpty()) {
            const QString errorPath = qEnvironmentVariable("IEP_SMOKE_ERROR");
            if (!errorPath.isEmpty()) {
                QFile errorFile(errorPath);
                if (errorFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    errorFile.write("Unable to register Segoe UI or Arial for the comparison screenshot.");
            }
            return 9;
        }
        application.setFont(QFont(registeredFamily, 9));
    }

    const QString dataDir = dataDirectory();
    if (!QDir().mkpath(dataDir)) {
        if (!headlessTest) {
            QMessageBox::critical(nullptr, QObject::tr("Image Explorer Professional"),
                                  QObject::tr("Не удалось создать каталог данных: %1").arg(dataDir));
        }
        return 2;
    }
    if (shutdownProbe) {
        // Keep process-level regression runs isolated from the user's registry.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dataDir);
    }
    const std::filesystem::path databasePath =
        std::filesystem::path(QDir(dataDir).filePath(QStringLiteral("iep.sqlite3")).toStdWString());

    if (uiSnapshot) {
        // The comparison screenshot must be independent of stale per-user
        // library roots, dock layouts, theme and other persisted preferences.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dataDir);
        QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, dataDir);
        QSettings snapshotSettings;
        snapshotSettings.clear();
        snapshotSettings.sync();
    }

    try {
        auto ocrEngine = std::make_shared<iep::core::OcrEngine>();
        if (smokeTest) {
            const std::filesystem::path tessdataPath =
                std::filesystem::path(QCoreApplication::applicationDirPath().toStdWString()) /
                "tessdata";
            if (!ocrEngine->initialize(tessdataPath, "eng+rus")) {
                const QString message = QString::fromStdString(ocrEngine->lastError());
                const QString errorPath = qEnvironmentVariable("IEP_SMOKE_ERROR");
                if (!errorPath.isEmpty()) {
                    QFile errorFile(errorPath);
                    if (errorFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        errorFile.write(message.toUtf8());
                }
                return 5;
            }

            const QString fixturePath = QDir(QCoreApplication::applicationDirPath())
                .filePath(QStringLiteral("ocr-smoke/ocr_en.png"));
            QImage sample(fixturePath);
            if (sample.isNull()) {
                const QString message = QStringLiteral("OCR smoke fixture is missing: %1").arg(fixturePath);
                const QString errorPath = qEnvironmentVariable("IEP_SMOKE_ERROR");
                if (!errorPath.isEmpty()) {
                    QFile errorFile(errorPath);
                    if (errorFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        errorFile.write(message.toUtf8());
                }
                return 6;
            }
            iep::core::OcrOptions options;
            options.pageSegMode = 7;
            const auto recognized = ocrEngine->recognize(sample, options);
            const QString recognizedText = QString::fromUtf8(
                recognized.text.data(), static_cast<qsizetype>(recognized.text.size()));
            if (!recognized.ok || !recognizedText.contains(QStringLiteral("IMAGE"))) {
                const QString message = recognized.ok
                    ? QStringLiteral("OCR smoke image text was not recognized: %1").arg(recognizedText)
                    : QString::fromStdString(recognized.error);
                const QString errorPath = qEnvironmentVariable("IEP_SMOKE_ERROR");
                if (!errorPath.isEmpty()) {
                    QFile errorFile(errorPath);
                    if (errorFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        errorFile.write(message.toUtf8());
                }
                return 6;
            }
        }
        iep::app::MainWindow window(databasePath, nullptr, ocrEngine);
        if (uiSnapshot) {
            // Capture at the common hosted-runner viewport used by both implementations.
            window.resize(1280, 800);
        }
        window.show();
        const auto arguments = application.arguments();
        const auto scanIndex = arguments.indexOf(QStringLiteral("--scan-folder"));
        if (scanIndex >= 0) {
            if (headlessTest || scanIndex + 1 >= arguments.size()) return 2;
            const QFileInfo folder(arguments.at(scanIndex + 1));
            if (!folder.isDir()) return 2;
            QTimer::singleShot(0, &window, [&window, path = folder.absoluteFilePath()] {
                window.scanFolder(path);
            });
        }
        if (uiSnapshot) {
            // QMainWindow may defer dock layout until after show(); apply the
            // reference geometry only after the dock layout is active.
            QTimer::singleShot(80, &application, [&window]() {
                if (auto* thumbnails = window.findChild<QDockWidget*>(QStringLiteral("IEPThumbDock"))) {
                    thumbnails->setMinimumHeight(220);
                    window.resizeDocks({thumbnails}, {220}, Qt::Vertical);
                    qInfo() << "UI snapshot thumbnail dock geometry:" << thumbnails->geometry();
                }
                if (auto* properties = window.findChild<QDockWidget*>(QStringLiteral("IEPInfoDock"))) {
                    window.resizeDocks({properties}, {120}, Qt::Horizontal);
                    qInfo() << "UI snapshot properties dock geometry:" << properties->geometry();
                }
            });
        }
        if (shutdownProbe) {
            // Hold a pool task until after an ordinary close request. This exercises
            // the draining window and lets an external test observe actual PID exit.
            auto release = std::make_shared<QSemaphore>();
            auto started = std::make_shared<QSemaphore>();
            auto worker = QtConcurrent::run([release, started] {
                started->release();
                release->tryAcquire(1, 30000);
            });
            if (!started->tryAcquire(1, 5000)) return 10;
            QTimer::singleShot(0, &window, [&window, &application, release] {
                if (!writeSmokeMarker(QStringLiteral("ready"))) { application.exit(11); return; }
                auto* trigger = new QTimer(&window);
                trigger->setInterval(20);
                QObject::connect(trigger, &QTimer::timeout, &window, [&window, &application, release, trigger] {
                    if (!QFileInfo::exists(qEnvironmentVariable("IEP_CLOSE_TRIGGER"))) return;
                    trigger->stop();
                    if (window.close() || !window.isVisible()) { application.exit(12); return; }
                    if (qEnvironmentVariable("IEP_CLOSE_MODE") == QStringLiteral("emergency")) {
                        auto* button = window.findChild<QToolButton*>(QStringLiteral("IEPEmergencyExit"));
                        if (!button || !button->isVisible() || !button->isEnabled()) { application.exit(13); return; }
                        button->click();
                    } else {
                        QTimer::singleShot(100, &window, [release] { release->release(); });
                    }
                });
                trigger->start();
            });
        } else if (startupBenchmark) {
            // Normal startup deliberately leaves OCR uninitialized. The marker is
            // written after the main window has been shown and the event loop starts.
            QTimer::singleShot(50, &application, [&application]() {
                if (!writeSmokeMarker(QStringLiteral("ok|0.4.6|cpp20-native-qt|startup-ready|ocr=lazy"))) {
                    application.exit(3);
                    return;
                }
                application.exit(0);
            });
        } else if (smokeTest) {
            QTimer::singleShot(250, &application, [&application]() {
                if (!writeSmokeMarker(QStringLiteral("ok|0.4.6|cpp20-native-qt|no-http-server|ocr=ready"))) {
                    application.exit(3);
                    return;
                }
                application.exit(0);
            });
        } else if (uiSnapshot) {
            QString snapshotPath = qEnvironmentVariable("IEP_UI_SNAPSHOT");
            if (snapshotPath.isEmpty())
                snapshotPath = QDir(dataDir).filePath(QStringLiteral("ui-comparison-cpp20.png"));
            QTimer::singleShot(650, &application, [&application, &window, snapshotPath]() {
                QDir().mkpath(QFileInfo(snapshotPath).absolutePath());
                const QImage screenshot = window.grab().toImage();
                if (screenshot.isNull() || !screenshot.save(snapshotPath)) {
                    const QString errorPath = qEnvironmentVariable("IEP_SMOKE_ERROR");
                    if (!errorPath.isEmpty()) {
                        QFile errorFile(errorPath);
                        if (errorFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                            errorFile.write(QStringLiteral("Unable to capture native UI screenshot: %1").arg(snapshotPath).toUtf8());
                    }
                    application.exit(7);
                    return;
                }
                if (!writeSmokeMarker(QStringLiteral("ok|0.4.6|cpp20-native-qt|ui-snapshot|reference=0.4.5"))) {
                    application.exit(8);
                    return;
                }
                application.exit(0);
            });
        }
        return application.exec();
    } catch (const std::exception& error) {
        const QString message = QString::fromUtf8(error.what());
        const QString errorPath = qEnvironmentVariable("IEP_SMOKE_ERROR");
        if (!errorPath.isEmpty()) {
            QFile errorFile(errorPath);
            if (errorFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                errorFile.write(message.toUtf8());
        }
        if (!headlessTest) QMessageBox::critical(nullptr, QObject::tr("Image Explorer Professional"), message);
        return 4;
    }
}
