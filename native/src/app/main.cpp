#include "iep/app/MainWindow.h"
#include "iep/core/OcrEngine.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QImage>
#include <QTimer>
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
    QApplication::setStyle(QStringLiteral("Fusion"));
    const bool smokeTest = application.arguments().contains(QStringLiteral("--smoke-test"));

    const QString dataDir = dataDirectory();
    if (!QDir().mkpath(dataDir)) {
        if (!smokeTest) {
            QMessageBox::critical(nullptr, QObject::tr("Image Explorer Professional"),
                                  QObject::tr("Не удалось создать каталог данных: %1").arg(dataDir));
        }
        return 2;
    }
    const std::filesystem::path databasePath =
        std::filesystem::path(QDir(dataDir).filePath(QStringLiteral("iep.sqlite3")).toStdWString());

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
        window.show();
        if (smokeTest) {
            QTimer::singleShot(250, &application, [&application]() {
                if (!writeSmokeMarker(QStringLiteral("ok|0.4.6|cpp20-native-qt|no-http-server|ocr=ready"))) {
                    application.exit(3);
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
        if (!smokeTest) QMessageBox::critical(nullptr, QObject::tr("Image Explorer Professional"), message);
        return 4;
    }
}
