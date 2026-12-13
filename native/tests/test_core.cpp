#include "iep/core/Database.h"
#include "iep/app/AssetListModel.h"
#include "iep/core/FileScanner.h"
#include "iep/core/ImageDecoder.h"
#include "iep/core/ImageMetadataReader.h"
#include "iep/core/ImageSimilarity.h"
#include "iep/core/PreviewAdjustments.h"
#include "iep/core/ImageSheet.h"
#include "iep/core/AnimatedGif.h"
#include "iep/core/EditProject.h"
#include "iep/core/PreviewCache.h"
#include "iep/core/OcrEngine.h"
#include "iep/core/SafeFileOps.h"
#include "iep/core/QuarantineReserve.h"
#include "iep/core/SessionJournal.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QColor>
#include <QRegularExpression>
#include <QIcon>
#include <QTemporaryDir>
#include <QtTest>
#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <cstdint>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

using namespace iep::core;

namespace {
bool createFilesystemLink(const QString& linkPath, const QString& targetPath,
                          bool directory, QString& errorMessage) {
#ifdef _WIN32
    const std::wstring link = linkPath.toStdWString();
    const std::wstring target = targetPath.toStdWString();
    const DWORD flags = (directory ? 0x1u : 0u) | 0x2u;
    if (CreateSymbolicLinkW(link.c_str(), target.c_str(), flags) != 0) return true;
    errorMessage = QStringLiteral("CreateSymbolicLinkW error %1").arg(GetLastError());
    return false;
#else
    std::error_code error;
    if (directory)
        std::filesystem::create_directory_symlink(
            std::filesystem::path(targetPath.toStdString()),
            std::filesystem::path(linkPath.toStdString()), error);
    else
        std::filesystem::create_symlink(
            std::filesystem::path(targetPath.toStdString()),
            std::filesystem::path(linkPath.toStdString()), error);
    if (error) errorMessage = QString::fromStdString(error.message());
    return !error;
#endif
}

std::uint32_t pngCrc32(const QByteArray& data) {
    std::uint32_t crc = 0xffffffffu;
    for (const char value : data) {
        crc ^= static_cast<unsigned char>(value);
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc >> 1u) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xffffffffu;
}

QByteArray makeGzipStoredBlock(const QByteArray& payload) {
    if (payload.isEmpty() || payload.size() > 65535) return {};
    QByteArray gzip;
    const unsigned char header[] = {0x1f, 0x8b, 0x08, 0x00, 0x00,
                                    0x00, 0x00, 0x00, 0x00, 0xff};
    for (const unsigned char value : header) gzip.append(static_cast<char>(value));

    // One final DEFLATE stored block (BFINAL=1, BTYPE=00, byte aligned).
    gzip.append(char(0x01));
    const auto length = static_cast<std::uint16_t>(payload.size());
    const auto inverseLength = static_cast<std::uint16_t>(~length);
    gzip.append(static_cast<char>(length & 0xffu));
    gzip.append(static_cast<char>((length >> 8u) & 0xffu));
    gzip.append(static_cast<char>(inverseLength & 0xffu));
    gzip.append(static_cast<char>((inverseLength >> 8u) & 0xffu));
    gzip.append(payload);

    const std::uint32_t crc = pngCrc32(payload);
    for (int shift = 0; shift < 32; shift += 8)
        gzip.append(static_cast<char>((crc >> shift) & 0xffu));
    const auto size = static_cast<std::uint32_t>(payload.size());
    for (int shift = 0; shift < 32; shift += 8)
        gzip.append(static_cast<char>((size >> shift) & 0xffu));
    return gzip;
}

bool writePngHeaderWithDimensions(const QString& path, std::uint32_t width,
                                  std::uint32_t height) {
    QImage seed(1, 1, QImage::Format_RGBA8888);
    seed.fill(Qt::white);
    if (!seed.save(path, "PNG")) return false;
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) return false;
    QByteArray png = input.readAll();
    input.close();
    if (png.size() < 33 || png.left(8) != QByteArray::fromHex("89504e470d0a1a0a"))
        return false;
    const auto writeBigEndian = [&png](int offset, std::uint32_t value) {
        png[offset] = static_cast<char>((value >> 24u) & 0xffu);
        png[offset + 1] = static_cast<char>((value >> 16u) & 0xffu);
        png[offset + 2] = static_cast<char>((value >> 8u) & 0xffu);
        png[offset + 3] = static_cast<char>(value & 0xffu);
    };
    writeBigEndian(16, width);
    writeBigEndian(20, height);
    writeBigEndian(29, pngCrc32(png.mid(12, 17)));
    QFile output(path);
    if (!output.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const bool written = output.write(png) == png.size();
    output.close();
    return written;
}

#ifdef IEP_ENABLE_TEST_HOOKS
struct SafeFileOpsFaultContext {
    SafeFileOpsFaultPoint point;
    int hits{0};
    int failOnHit{1};
    QString probePath;
    bool probeAttempted{false};
    bool probeBlocked{false};
};

bool injectSafeFileOpsFault(SafeFileOpsFaultPoint point, void* opaque) {
    auto* context = static_cast<SafeFileOpsFaultContext*>(opaque);
    if (context == nullptr || point != context->point) return false;
    ++context->hits;
#ifdef _WIN32
    if (!context->probePath.isEmpty() && !context->probeAttempted) {
        context->probeAttempted = true;
        const std::wstring path = context->probePath.toStdWString();
        const HANDLE probe = CreateFileW(
            path.c_str(), GENERIC_WRITE | DELETE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        context->probeBlocked = probe == INVALID_HANDLE_VALUE;
        if (probe != INVALID_HANDLE_VALUE) CloseHandle(probe);
    }
#endif
    return context->hits >= context->failOnHit;
}

class ScopedSafeFileOpsFault final {
public:
    explicit ScopedSafeFileOpsFault(SafeFileOpsFaultContext& context) {
        SafeFileOps::setFaultInjectorForTests(&injectSafeFileOpsFault, &context);
    }
    ~ScopedSafeFileOpsFault() {
        SafeFileOps::setFaultInjectorForTests(nullptr, nullptr);
    }
    ScopedSafeFileOpsFault(const ScopedSafeFileOpsFault&) = delete;
    ScopedSafeFileOpsFault& operator=(const ScopedSafeFileOpsFault&) = delete;
};
#endif

int countSafeFileOpsTemporaryFiles(const QString& directory) {
    const auto entries = QDir(directory).entryList(
        QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot);
    return static_cast<int>(std::count_if(entries.begin(), entries.end(),
        [](const QString& name) {
            // Windows names start with the marker; portable names append it to the destination.
            return name.contains(QStringLiteral(".iep-tmp-")) ||
                   name.contains(QStringLiteral(".iep-write-"));
        }));
}

bool writeTestBytes(const QString& path, const QByteArray& contents) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const bool written = file.write(contents) == contents.size();
    file.close();
    return written;
}
} // namespace

class NativeCoreTests final : public QObject {
    Q_OBJECT
private slots:
    void imageProbeAndPreview();
    void previewEditsPreserveSourceAndAlpha();
    void imageSheetsRespectOrderAndFailures();
    void animatedGifEncodesTransitions();
    void tiffPagesKeepOwnPixelsAndDimensions();
    void fullResolutionAndProjectRoundTrip();
    void decoderRegistryListsInstalledFormats();
    void decoderMatrixDecodesInstalledFormats();
    void decoderRoundTripsEveryInstalledReadWriteCodec();
    void decoderRejectsMalformedPayloadForEveryInstalledFormat();
    void decoderDetectsContentWithMismatchedExtensionAndSvg();
    void decoderReadsReadOnlyTgaAndSvgzFixtures();
    void decoderRejectsOversizedImageHeaders();
    void decoderEnforcesQtAllocationLimit();
    void imageCacheKeyTracksFileChanges();
    void corruptImageIsRejected();
    void scannerFindsNestedImages();
    void scannerSkipsReparsePointDirectories();
    void scannerHonorsCancellation();
    void sqliteFts5FeatureIsAvailable();
    void databaseCreatesAndPersistsAssets();
    void imageMetadataReaderExtractsExifIptcXmp();
    void imageSimilarityHashesExactAndVisualCopies();
    void cachedVisualGroupsAreTransitiveAndSkipInvalidHashes();
    void databaseHashCacheInvalidatesOnMtimeChange();
    void databaseAssetLocationUpdatePreservesMetadataAndSearchIndexes();
    void databaseOpenFailureClosesConnectionAndCanRetry();
    void databaseBatchUpsertIsAtomic();
    void recognitionResultsPersistAndSearch();
    void catalogSearchFiltersNameTagsAndOcr();
    void indexedExifAndCachedDuplicateGroups();
    void quarantineReserveNeverOverwritesOrDeletesOriginal();
    void databaseV3MigrationBuildsCatalogSearchIndexes();
    void migrateRecognitionIndex_data();
    void migrateRecognitionIndex();
    void databaseMigratesLegacyRowsWithoutDroppingData();
    void assetModelLoadsCatalogByKeysetPages();
    void assetModelLoadsThumbnailsAsynchronously();
    void ocrEngineRecognizesEnglishAndRussianText();
    void previewCacheEvictsLeastRecentlyUsedEntry();
    void verifiedCopyPreservesOriginalAndRejectsOverwrite();
    void verifiedRemoveDeletesOnlyMatchingSource();
    void verifiedCopyConcurrentWritersNeverOverwrite();
    void fileOperationsRejectReparsePointPaths();
    void atomicWriteCreatesNewFile();
    void atomicWriteConcurrentWritersNeverOverwrite();
    void verifiedCopyLocksSourceAgainstReplacement();
    void safeFileOpsInjectedFailuresDiscardTemporaryFiles();
    void verifiedMoveRejectsDestinationTamperingAndSourceReplacement();
    void verifiedMoveDeletesOnlyWhenBothHandlesMatch();
    void sessionJournalIsTimestampedBoundedAndVolatile();
};

void NativeCoreTests::fullResolutionAndProjectRoundTrip() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto source = temp.filePath(QStringLiteral("Чертёж.png"));
    QImage pixels(3200, 501, QImage::Format_RGB32);
    pixels.fill(qRgb(10, 20, 30));
    QVERIFY(pixels.save(source));
    EditProject recipe{std::filesystem::path(source.toStdWString()), {}};
    recipe.settings.quarterTurns = 1;
    recipe.settings.brightness = 200;
    recipe.settings.mirror = true;
    const auto project = temp.filePath(QStringLiteral("версия.iepedit"));
    QVERIFY(saveEditProject(project, recipe).isEmpty());
    QVERIFY(!saveEditProject(project, recipe).isEmpty());
    EditProject restored;
    QVERIFY(loadEditProject(project, restored).isEmpty());
    QCOMPARE(restored.settings.quarterTurns, 1);
    QVERIFY(restored.settings.mirror);
    std::atomic_bool cancel{false};
    const auto key = ImageDecoder::cacheKey(recipe.source);
    const auto dest = temp.filePath(QStringLiteral("копия.png"));
    QVERIFY(exportFullPng(restored, dest, key, cancel).isEmpty());
    const QImage output(dest);
    QCOMPARE(output.size(), QSize(501, 3200));
    QCOMPARE(output.pixelColor(10,10), QColor(20,40,60));
    QVERIFY(!exportFullPng(recipe, source, key, cancel).isEmpty());
    QCOMPARE(QImage(source), pixels);
    const auto absent = temp.filePath(QStringLiteral("отмена.png"));
    cancel.store(true);
    QVERIFY(!exportFullPng(recipe, absent, key, cancel).isEmpty());
    QVERIFY(!QFile::exists(absent));
    QVERIFY(QImage(10, 10, QImage::Format_RGB32).save(source));
    QVERIFY(!loadEditProject(project, restored).isEmpty());
    cancel.store(false);
    QVERIFY(!exportFullPng(recipe, absent, key, cancel).isEmpty());
    QVERIFY(!QFile::exists(absent));
}

void NativeCoreTests::tiffPagesKeepOwnPixelsAndDimensions() {
    QTemporaryDir temp;
    const QString file = temp.filePath(QStringLiteral("Комплект.tif"));
    QVERIFY(QFile::copy(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tests/fixtures/two-pages.tif")), file));
    EditProject project{std::filesystem::path(file.toStdWString()), {}, 1};
    const auto key = ImageDecoder::cacheKey(project.source);
    QCOMPARE(ImageDecoder::tiffPageCount(project.source), 2);
    const auto info = ImageDecoder::probe(project.source, 1);
    QVERIFY2(info.ok, qPrintable(info.error));
    QCOMPARE(QSize(info.width, info.height), QSize(11,23));
    const auto first = ImageDecoder::decodePreview(project.source);
    QCOMPARE(first.image.size(), QSize(32,16));
    QCOMPARE(first.image.pixelColor(0,0), QColor(Qt::red));
    QVERIFY(!ImageDecoder::decodePreview(project.source, QSize(100,100), 2).ok());
    QVERIFY(!ImageDecoder::probe(project.source, -1).ok);
    const auto name = temp.filePath(QStringLiteral("Страница.iepedit"));
    QVERIFY(saveEditProject(name, project).isEmpty());
    EditProject loaded;
    QVERIFY(loadEditProject(name, loaded).isEmpty());
    QCOMPARE(loaded.page, 1);
    const auto out = temp.filePath(QStringLiteral("лист.png"));
    std::atomic_bool cancel{false};
    const auto error = exportFullPng(loaded, out, key, cancel);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    const QImage result(out);
    QCOMPARE(result.size(), QSize(11,23));
    QCOMPARE(result.pixelColor(5,5), QColor(Qt::blue));
    QFile original(file), fixture(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("tests/fixtures/two-pages.tif")));
    QVERIFY(original.open(QIODevice::ReadOnly) && fixture.open(QIODevice::ReadOnly));
    QCOMPARE(original.readAll(), fixture.readAll());
}

void NativeCoreTests::animatedGifEncodesTransitions() {
    QTemporaryDir tmp;
    const QStringList paths{tmp.filePath(QStringLiteral("красный.png")), tmp.filePath(QStringLiteral("синий.png"))};
    QImage tile(40,30,QImage::Format_RGB32);
    tile.fill(Qt::red);
    QVERIFY(tile.save(paths[0]));
    tile.fill(Qt::blue);
    QVERIFY(tile.save(paths[1]));
    std::atomic_bool cancel{false};
    for (const auto mode : {GifEffect::Cut, GifEffect::Dissolve, GifEffect::Wipe, GifEffect::Slide}) {
        GifOptions options{tile.size(), 500, mode, mode == GifEffect::Slide};
        const QString path = tmp.filePath(QStringLiteral("результат%1.gif").arg(int(mode)));
        const QString error = writeAnimatedGif(paths, path, options, cancel);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        const auto gifInfo = ImageDecoder::probe(std::filesystem::path(path.toStdWString()));
        QVERIFY2(gifInfo.ok, qPrintable(gifInfo.error));
        QCOMPARE(gifInfo.format, QStringLiteral("gif"));
        const auto gifPreview = ImageDecoder::decodePreview(
            std::filesystem::path(path.toStdWString()), QSize(32, 32));
        QVERIFY2(gifPreview.ok(), qPrintable(gifPreview.error));
        QCOMPARE(gifPreview.image.size(), QSize(32, 24));
        QImageReader reader(path);
        const int count = mode == GifEffect::Cut ? 2 : options.loop ? 12 : 7;
        QCOMPARE(reader.imageCount(), count);
        if (options.loop) QCOMPARE(reader.loopCount(), -1);
        for (int i = 0; i < count; ++i) {
            const QImage frame = reader.read();
            QCOMPARE(frame.size(), tile.size());
            if (i == 0) {
                QCOMPARE(frame.pixelColor(20,15), QColor(Qt::red));
                QCOMPARE(reader.nextImageDelay(), 500);
            } else if (i == (mode == GifEffect::Cut ? 1 : 6))
                QCOMPARE(frame.pixelColor(20,15), QColor(Qt::blue));
            else QCOMPARE(reader.nextImageDelay(), 80);
        }
        QFile original(path);
        QVERIFY(original.open(QIODevice::ReadOnly));
        const QByteArray originalBytes = original.readAll();
        original.close();
        QVERIFY(!writeAnimatedGif(paths, path, options, cancel).isEmpty());
        QFile afterDuplicate(path);
        QVERIFY(afterDuplicate.open(QIODevice::ReadOnly));
        QCOMPARE(afterDuplicate.readAll(), originalBytes);
    }
    const QString incomplete = tmp.filePath(QStringLiteral("incomplete.gif"));
    const QStringList missingSecond{paths[0], tmp.filePath(QStringLiteral("missing.png"))};
    GifOptions validOptions{tile.size(), 500, GifEffect::Dissolve, true};
    QVERIFY(!writeAnimatedGif(missingSecond, incomplete, validOptions, cancel).isEmpty());
    QVERIFY(!QFile::exists(incomplete));

    cancel.store(true);
    const QString absent = tmp.filePath(QStringLiteral("cancel.gif"));
    QVERIFY(!writeAnimatedGif(paths, absent, {}, cancel).isEmpty());
    QVERIFY(!QFile::exists(absent));
}

void NativeCoreTests::imageSheetsRespectOrderAndFailures() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QStringList paths{dir.filePath(QStringLiteral("А.png")), dir.filePath(QStringLiteral("Б.png"))};
    QImage tile(80, 60, QImage::Format_RGB32);
    tile.fill(Qt::red);
    QVERIFY(tile.save(paths[0]));
    tile.fill(Qt::blue);
    QVERIFY(tile.save(paths[1]));
    std::atomic_bool cancel{false};
    const auto collage = iep::core::buildImageSheet(paths, 2, false, cancel);
    QCOMPARE(collage.image.size(), QSize(768, 288));
    QCOMPARE(collage.image.pixelColor(192,144), QColor(Qt::red));
    QCOMPARE(collage.image.pixelColor(576,144), QColor(Qt::blue));
    const auto sheet = iep::core::buildImageSheet(paths, 1, true, cancel);
    QCOMPARE(sheet.image.size(), QSize(256, 432));
    QCOMPARE(sheet.image.pixelColor(128,312), QColor(Qt::blue));
    QVERIFY(!iep::core::buildImageSheet({paths[0], dir.filePath(QStringLiteral("missing.png"))}, 2, false, cancel).ok());
    cancel.store(true);
    QVERIFY(!iep::core::buildImageSheet(paths, 2, false, cancel).ok());
}

void NativeCoreTests::previewEditsPreserveSourceAndAlpha() {
    QImage image(2, 1, QImage::Format_ARGB32);
    image.setPixel(0, 0, qRgba(20, 40, 60, 90));
    image.setPixel(1, 0, qRgba(80, 100, 120, 150));
    const QImage original = image.copy();
    iep::core::PreviewAdjustments edit;
    edit.brightness = 200;
    edit.mirror = true;
    edit.quarterTurns = 1;
    auto rendered = edit.render(image);
    QCOMPARE(rendered.size(), QSize(1, 2));
    QCOMPARE(rendered.pixel(0, 0), qRgba(160, 200, 240, 150));
    QCOMPARE(rendered.pixel(0, 1), qRgba(40, 80, 120, 90));
    edit = {};
    edit.contrast = 0;
    rendered = edit.render(image);
    QCOMPARE(qRed(rendered.pixel(0, 0)), qRed(rendered.pixel(1, 0)));
    QCOMPARE(qAlpha(rendered.pixel(0, 0)), 90);
    edit = {};
    edit.blackPoint = 40;
    edit.whitePoint = 100;
    edit.gammaPercent = 200;
    rendered = edit.render(image);
    QCOMPARE(rendered.pixel(0, 0), qRgba(0, 0, 147, 90));
    QCOMPARE(rendered.pixel(1, 0), qRgba(208, 255, 255, 150));
    QImage histogramSource(2, 1, QImage::Format_ARGB32);
    histogramSource.setPixel(0, 0, qRgba(255, 0, 0, 128));
    histogramSource.setPixel(1, 0, qRgba(0, 255, 0, 0));
    const auto histogram = iep::core::previewHistogram(histogramSource);
    QCOMPARE(histogram[0][54], std::uint64_t{1});
    QCOMPARE(histogram[1][255], std::uint64_t{1});
    QCOMPARE(histogram[2][0], std::uint64_t{1});
    QCOMPARE(histogram[2][255], std::uint64_t{0});
    QCOMPARE(image, original);
    QCOMPARE(iep::core::PreviewAdjustments{}.render(image), original);
}

void NativeCoreTests::imageProbeAndPreview() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString imagePath = temporary.filePath(QStringLiteral("sample.png"));
    QImage source(320, 180, QImage::Format_ARGB32);
    source.fill(Qt::blue);
    QVERIFY(source.save(imagePath, "PNG"));

    const auto info = ImageDecoder::probe(std::filesystem::path(imagePath.toStdWString()));
    QVERIFY2(info.ok, qPrintable(info.error));
    QCOMPARE(info.width, 320);
    QCOMPARE(info.height, 180);
    const auto preview = ImageDecoder::decodePreview(
        std::filesystem::path(imagePath.toStdWString()), QSize(100, 100));
    QVERIFY2(preview.ok(), qPrintable(preview.error));
    QCOMPARE(preview.image.size(), QSize(100, 56));

    // A preview request provides an upper bound, including when the decoder
    // offers native scaling. Small originals must retain their pixel size.
    const auto largeViewport = ImageDecoder::decodePreview(
        std::filesystem::path(imagePath.toStdWString()), QSize(2400, 1600));
    QVERIFY2(largeViewport.ok(), qPrintable(largeViewport.error));
    QCOMPARE(largeViewport.image.size(), source.size());

    const QString jpegPath = temporary.filePath(QStringLiteral("small.jpg"));
    QVERIFY(source.save(jpegPath, "JPEG"));
    const auto jpeg = ImageDecoder::decodePreview(
        std::filesystem::path(jpegPath.toStdWString()), QSize(2400, 1600));
    QVERIFY2(jpeg.ok(), qPrintable(jpeg.error));
    QCOMPARE(jpeg.image.size(), source.size());

    const auto invalidBounds = ImageDecoder::decodePreview(
        std::filesystem::path(imagePath.toStdWString()), QSize(0, 100));
    QVERIFY(!invalidBounds.ok());
    QVERIFY(!invalidBounds.error.isEmpty());
}

void NativeCoreTests::decoderRegistryListsInstalledFormats() {
    const auto rows = ImageDecoder::codecCapabilities(true);
    const auto png = std::find_if(rows.begin(), rows.end(), [](const auto& row) {
        return row.format == QStringLiteral("png");
    });
    QVERIFY(png != rows.end());
    QVERIFY(png->readable && png->writable);
    QCOMPARE(png->sampleResult, QStringLiteral("PASS"));
    const QStringList formats = ImageDecoder::supportedFormats();
    for (const QString& required : {
             QStringLiteral("png"), QStringLiteral("jpeg"),
             QStringLiteral("tiff"), QStringLiteral("webp")}) {
        QVERIFY2(formats.contains(required),
                 qPrintable(QStringLiteral("Required image format plugin is unavailable: %1").arg(required)));
    }
    QCOMPARE(formats, [&formats]() {
        QStringList sorted = formats;
        sorted.sort(Qt::CaseInsensitive);
        return sorted;
    }());
}

void NativeCoreTests::decoderMatrixDecodesInstalledFormats() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    QImage source(96, 64, QImage::Format_RGB32);
    source.fill(QColor(42, 91, 137));
    const QList<QPair<QString, QByteArray>> formats{
        {QStringLiteral("png"), QByteArray("PNG")},
        {QStringLiteral("jpeg"), QByteArray("JPEG")},
        {QStringLiteral("tiff"), QByteArray("TIFF")},
        {QStringLiteral("webp"), QByteArray("WEBP")}
    };
    for (const auto& entry : formats) {
        const QString path = temporary.filePath(QStringLiteral("matrix.%1").arg(entry.first));
        QVERIFY2(source.save(path, entry.second.constData()),
                 qPrintable(QStringLiteral("Image writer failed for %1").arg(entry.first)));
        const auto info = ImageDecoder::probe(std::filesystem::path(path.toStdWString()));
        QVERIFY2(info.ok, qPrintable(QStringLiteral("%1 probe failed: %2").arg(entry.first, info.error)));
        QCOMPARE(info.width, 96);
        QCOMPARE(info.height, 64);
        QCOMPARE(info.format, entry.first);
        const auto preview = ImageDecoder::decodePreview(
            std::filesystem::path(path.toStdWString()), QSize(48, 48));
        QVERIFY2(preview.ok(), qPrintable(QStringLiteral("%1 preview failed: %2").arg(entry.first, preview.error)));
        QCOMPARE(preview.image.size(), QSize(48, 32));
    }
}

void NativeCoreTests::decoderRoundTripsEveryInstalledReadWriteCodec() {
    const auto capabilities = ImageDecoder::codecCapabilities(true);
    int roundTripCount = 0;
    for (const auto& row : capabilities) {
        const QString sample = row.sampleResult.isEmpty()
            ? (row.readable && !row.writable ? QStringLiteral("READ_ONLY")
               : !row.readable && row.writable ? QStringLiteral("WRITE_ONLY")
               : QStringLiteral("NOT_TESTED"))
            : row.sampleResult;
        qInfo().noquote() << QStringLiteral("DECODER_MATRIX format=%1 readable=%2 writable=%3 sample=%4")
            .arg(row.format, row.readable ? QStringLiteral("yes") : QStringLiteral("no"),
                 row.writable ? QStringLiteral("yes") : QStringLiteral("no"), sample);
        if (!row.readable || !row.writable) continue;
        ++roundTripCount;
        QVERIFY2(row.sampleResult == QStringLiteral("PASS"),
                 qPrintable(QStringLiteral("Installed codec round-trip failed for %1: %2")
                                .arg(row.format, row.sampleResult)));
    }
    QVERIFY2(roundTripCount >= 4,
             "The runtime must expose and round-trip at least PNG, JPEG, TIFF and WebP codecs.");
}

void NativeCoreTests::decoderRejectsMalformedPayloadForEveryInstalledFormat() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QStringList formats = ImageDecoder::supportedFormats();
    QVERIFY(!formats.isEmpty());
    const QByteArray malformed(256, char(0xA5));
    for (const QString& format : formats) {
        const QString path = temporary.filePath(QStringLiteral("invalid.%1").arg(format));
        QFile file(path);
        QVERIFY2(file.open(QIODevice::WriteOnly),
                 qPrintable(QStringLiteral("Cannot create malformed fixture for %1").arg(format)));
        QCOMPARE(file.write(malformed), qint64(malformed.size()));
        file.close();

        const auto info = ImageDecoder::probe(std::filesystem::path(path.toStdWString()));
        QVERIFY2(!info.ok,
                 qPrintable(QStringLiteral("Malformed payload was accepted by probe for %1").arg(format)));
        const auto preview = ImageDecoder::decodePreview(
            std::filesystem::path(path.toStdWString()), QSize(64, 64));
        QVERIFY2(!preview.ok(),
                 qPrintable(QStringLiteral("Malformed payload was decoded for %1").arg(format)));
        qInfo().noquote() << QStringLiteral("DECODER_CORRUPT format=%1 rejected=PASS").arg(format);
    }
}

void NativeCoreTests::decoderDetectsContentWithMismatchedExtensionAndSvg() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    QImage source(96, 64, QImage::Format_RGB32);
    source.fill(QColor(42, 91, 137));

    const QString mismatchedPath = temporary.filePath(QStringLiteral("png-disguised-as-jpeg.jpg"));
    QVERIFY(source.save(mismatchedPath, "PNG"));
    const auto mismatchedInfo = ImageDecoder::probe(
        std::filesystem::path(mismatchedPath.toStdWString()));
    QVERIFY2(mismatchedInfo.ok, qPrintable(mismatchedInfo.error));
    QCOMPARE(mismatchedInfo.format, QStringLiteral("png"));
    const auto mismatchedPreview = ImageDecoder::decodePreview(
        std::filesystem::path(mismatchedPath.toStdWString()), QSize(48, 48));
    QVERIFY2(mismatchedPreview.ok(), qPrintable(mismatchedPreview.error));
    QCOMPARE(mismatchedPreview.image.size(), QSize(48, 32));

    const QStringList formats = ImageDecoder::supportedFormats();
    QVERIFY2(formats.contains(QStringLiteral("svg")),
             "The packaged Qt SVG decoder must be visible in the runtime registry.");
    const QString svgPath = temporary.filePath(QStringLiteral("vector.svg"));
    QFile svg(svgPath);
    QVERIFY(svg.open(QIODevice::WriteOnly));
    const QByteArray svgBytes(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"96\" height=\"64\">"
        "<rect width=\"96\" height=\"64\" fill=\"#2a5b89\"/></svg>");
    QCOMPARE(svg.write(svgBytes), qint64(svgBytes.size()));
    svg.close();

    const auto svgInfo = ImageDecoder::probe(std::filesystem::path(svgPath.toStdWString()));
    QVERIFY2(svgInfo.ok, qPrintable(svgInfo.error));
    QCOMPARE(svgInfo.format, QStringLiteral("svg"));
    QCOMPARE(svgInfo.width, 96);
    QCOMPARE(svgInfo.height, 64);
    const auto svgPreview = ImageDecoder::decodePreview(
        std::filesystem::path(svgPath.toStdWString()), QSize(48, 48));
    QVERIFY2(svgPreview.ok(), qPrintable(svgPreview.error));
    QCOMPARE(svgPreview.image.size(), QSize(48, 32));
}

void NativeCoreTests::decoderReadsReadOnlyTgaAndSvgzFixtures() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    // Minimal uncompressed 2x2 true-colour TrueVision TGA 2.0:
    // 18-byte header + four BGR pixels + the mandatory 26-byte footer.
    QByteArray tgaHeader(18, char(0));
    tgaHeader[2] = char(2);      // Uncompressed true-colour image.
    tgaHeader[12] = char(2);     // Width = 2.
    tgaHeader[14] = char(2);     // Height = 2.
    tgaHeader[16] = char(24);    // 24-bit BGR.
    tgaHeader[17] = char(0x20);  // Top-left origin.
    QByteArray tgaPixels;
    const unsigned char pixels[] = {
        0, 0, 255,       0, 255, 0,
        255, 0, 0,       255, 255, 255
    };
    for (const unsigned char value : pixels)
        tgaPixels.append(static_cast<char>(value));
    QByteArray tgaFooter(8, char(0)); // No extension area or developer directory.
    tgaFooter.append(QByteArrayLiteral("TRUEVISION-XFILE."));
    tgaFooter.append(char(0));
    const QByteArray tgaBytes = tgaHeader + tgaPixels + tgaFooter;
    const QString tgaPath = temporary.filePath(QStringLiteral("read-only.tga"));
    QFile tgaFile(tgaPath);
    QVERIFY(tgaFile.open(QIODevice::WriteOnly));
    QCOMPARE(tgaFile.write(tgaBytes), qint64(tgaBytes.size()));
    tgaFile.close();

    const auto tgaInfo = ImageDecoder::probe(std::filesystem::path(tgaPath.toStdWString()));
    QVERIFY2(tgaInfo.ok, qPrintable(tgaInfo.error));
    QCOMPARE(tgaInfo.format, QStringLiteral("tga"));
    QCOMPARE(tgaInfo.width, 2);
    QCOMPARE(tgaInfo.height, 2);
    const auto tgaPreview = ImageDecoder::decodePreview(
        std::filesystem::path(tgaPath.toStdWString()), QSize(2, 2));
    QVERIFY2(tgaPreview.ok(), qPrintable(tgaPreview.error));
    QCOMPARE(tgaPreview.image.size(), QSize(2, 2));
    QCOMPARE(tgaPreview.image.pixelColor(0, 0), QColor(Qt::red));

    // A .tga suffix alone must not force the TGA plugin for an invalid header.
    const QString invalidTgaPath = temporary.filePath(QStringLiteral("invalid.tga"));
    QFile invalidTga(invalidTgaPath);
    QVERIFY(invalidTga.open(QIODevice::WriteOnly));
    QCOMPARE(invalidTga.write(QByteArray(18, char(0))), qint64(18));
    invalidTga.close();
    const auto invalidTgaInfo =
        ImageDecoder::probe(std::filesystem::path(invalidTgaPath.toStdWString()));
    QVERIFY(!invalidTgaInfo.ok);
    QVERIFY(!ImageDecoder::decodePreview(
        std::filesystem::path(invalidTgaPath.toStdWString()), QSize(16, 16)).ok());

    // SVGZ is a gzip-wrapped SVG. The helper emits a standards-compliant stored DEFLATE block.
    const QByteArray svgBytes(
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"96\" height=\"64\">"
        "<rect width=\"96\" height=\"64\" fill=\"#2a5b89\"/></svg>");
    const QByteArray svgzBytes = makeGzipStoredBlock(svgBytes);
    QVERIFY(!svgzBytes.isEmpty());
    const QString svgzPath = temporary.filePath(QStringLiteral("vector.svgz"));
    QFile svgzFile(svgzPath);
    QVERIFY(svgzFile.open(QIODevice::WriteOnly));
    QCOMPARE(svgzFile.write(svgzBytes), qint64(svgzBytes.size()));
    svgzFile.close();

    const auto svgzInfo = ImageDecoder::probe(std::filesystem::path(svgzPath.toStdWString()));
    QVERIFY2(svgzInfo.ok, qPrintable(svgzInfo.error));
    QVERIFY2(svgzInfo.format == QStringLiteral("svg") ||
             svgzInfo.format == QStringLiteral("svgz"),
             qPrintable(QStringLiteral("Unexpected SVGZ format name: %1").arg(svgzInfo.format)));
    QCOMPARE(svgzInfo.width, 96);
    QCOMPARE(svgzInfo.height, 64);
    const auto svgzPreview = ImageDecoder::decodePreview(
        std::filesystem::path(svgzPath.toStdWString()), QSize(48, 48));
    QVERIFY2(svgzPreview.ok(), qPrintable(svgzPreview.error));
    QCOMPARE(svgzPreview.image.size(), QSize(48, 32));
}

void NativeCoreTests::decoderRejectsOversizedImageHeaders() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString pixelLimitPath = temporary.filePath(QStringLiteral("over-pixel-limit.png"));
    QVERIFY(writePngHeaderWithDimensions(pixelLimitPath, 50000u, 5001u));
    const auto pixelInfo = ImageDecoder::probe(std::filesystem::path(pixelLimitPath.toStdWString()));
    QVERIFY(!pixelInfo.ok);
    QVERIFY(pixelInfo.error.contains(QStringLiteral("safe decode limit")));
    const auto pixelPreview = ImageDecoder::decodePreview(
        std::filesystem::path(pixelLimitPath.toStdWString()), QSize(64, 64));
    QVERIFY(!pixelPreview.ok());

    const QString dimensionLimitPath = temporary.filePath(QStringLiteral("over-dimension-limit.png"));
    QVERIFY(writePngHeaderWithDimensions(dimensionLimitPath, 100001u, 1u));
    const auto dimensionInfo = ImageDecoder::probe(std::filesystem::path(dimensionLimitPath.toStdWString()));
    QVERIFY(!dimensionInfo.ok);
    QVERIFY(dimensionInfo.error.contains(QStringLiteral("safe decode limit")));
}

void NativeCoreTests::decoderEnforcesQtAllocationLimit() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString path = temporary.filePath(QStringLiteral("allocation-limit.png"));
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::magenta);
    QVERIFY(image.save(path, "PNG"));

    const auto preview = ImageDecoder::decodePreview(
        std::filesystem::path(path.toStdWString()), QSize(16, 16));
    QVERIFY2(preview.ok(), qPrintable(preview.error));
    QCOMPARE(QImageReader::allocationLimit(),
             static_cast<int>(ImageDecoder::MaxUnscaledDecodeBytes / (1024ll * 1024ll)));
}

void NativeCoreTests::imageCacheKeyTracksFileChanges() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString imagePath = temporary.filePath(QStringLiteral("cache-key.bin"));
    QFile file(imagePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(QByteArray("first")), qint64(5));
    file.close();

    const std::string firstKey = ImageDecoder::cacheKey(std::filesystem::path(imagePath.toStdWString()));
    QVERIFY(!firstKey.empty());

    QVERIFY(file.open(QIODevice::Append));
    QCOMPARE(file.write(QByteArray("-second")), qint64(7));
    file.close();
    const std::string secondKey = ImageDecoder::cacheKey(std::filesystem::path(imagePath.toStdWString()));
    QVERIFY(!secondKey.empty());
    QVERIFY(firstKey != secondKey);
}

void NativeCoreTests::corruptImageIsRejected() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString imagePath = temporary.filePath(QStringLiteral("corrupt.png"));
    QFile file(imagePath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArray("not an image"));
    file.close();
    const auto info = ImageDecoder::probe(std::filesystem::path(imagePath.toStdWString()));
    QVERIFY(!info.ok);
    const auto preview = ImageDecoder::decodePreview(std::filesystem::path(imagePath.toStdWString()));
    QVERIFY(!preview.ok());

    // A file with a valid PNG header but a truncated data/end chunk must not
    // be mistaken for a readable image merely because its dimensions are known.
    const QString truncatedPath = temporary.filePath(QStringLiteral("truncated.png"));
    QImage validImage(128, 96, QImage::Format_RGB32);
    validImage.fill(Qt::darkGreen);
    QVERIFY(validImage.save(truncatedPath, "PNG"));
    QFile truncated(truncatedPath);
    QVERIFY(truncated.open(QIODevice::ReadWrite));
    const qint64 originalSize = truncated.size();
    QVERIFY(originalSize > 32);
    QVERIFY(truncated.resize(originalSize - 16));
    truncated.close();

    const auto truncatedPreview = ImageDecoder::decodePreview(
        std::filesystem::path(truncatedPath.toStdWString()));
    QVERIFY(!truncatedPreview.ok());
    QVERIFY(truncatedPreview.image.isNull());
}

void NativeCoreTests::scannerFindsNestedImages() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString root = temporary.path();
    QVERIFY(QDir().mkpath(QDir(root).filePath(QStringLiteral("nested"))));
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(QDir(root).filePath(QStringLiteral("one.png")), "PNG"));
    QVERIFY(image.save(QDir(root).filePath(QStringLiteral("nested/two.png")), "PNG"));
    QVERIFY(image.save(QDir(root).filePath(QStringLiteral("three.jpg")), "JPEG"));
    QFile corruptFile(QDir(root).filePath(QStringLiteral("corrupt.png")));
    QVERIFY(corruptFile.open(QIODevice::WriteOnly));
    corruptFile.write(QByteArray("truncated image"));
    corruptFile.close();
    QFile textFile(QDir(root).filePath(QStringLiteral("readme.txt")));
    QVERIFY(textFile.open(QIODevice::WriteOnly));
    textFile.write(QByteArray("not an image"));
    textFile.close();

    FileScanner scanner;
    std::uint64_t handled = 0;
    const auto summary = scanner.scan(std::filesystem::path(root.toStdWString()),
        [&handled](const std::filesystem::path& path) {
            ++handled;
            return ImageDecoder::probe(path).ok;
        });
    QCOMPARE(summary.candidateImages, std::uint64_t(4));
    QCOMPARE(summary.indexedImages, std::uint64_t(3));
    QCOMPARE(handled, std::uint64_t(4));
    QCOMPARE(summary.errors, std::uint64_t(1));
}

void NativeCoreTests::scannerSkipsReparsePointDirectories() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString root = temporary.filePath(QStringLiteral("scan-root"));
    const QString external = temporary.filePath(QStringLiteral("external"));
    QVERIFY(QDir().mkpath(root));
    QVERIFY(QDir().mkpath(external));
    QImage image(20, 20, QImage::Format_RGB32);
    image.fill(Qt::cyan);
    QVERIFY(image.save(QDir(root).filePath(QStringLiteral("inside.png")), "PNG"));
    QVERIFY(image.save(QDir(external).filePath(QStringLiteral("outside.png")), "PNG"));

    const QString link = QDir(root).filePath(QStringLiteral("external-link"));
    QString linkError;
    QVERIFY2(createFilesystemLink(link, external, true, linkError), qPrintable(linkError));
    FileScanner scanner;
    std::uint64_t handled = 0;
    const auto summary = scanner.scan(std::filesystem::path(root.toStdWString()),
        [&handled](const std::filesystem::path& path) {
            ++handled;
            return ImageDecoder::probe(path).ok;
        });
    QCOMPARE(summary.candidateImages, std::uint64_t(1));
    QCOMPARE(summary.indexedImages, std::uint64_t(1));
    QCOMPARE(handled, std::uint64_t(1));

    const QString rootLink = temporary.filePath(QStringLiteral("root-link"));
    QVERIFY2(createFilesystemLink(rootLink, root, true, linkError), qPrintable(linkError));
    const auto rejectedRoot = scanner.scan(std::filesystem::path(rootLink.toStdWString()),
        [](const std::filesystem::path&) { return true; });
    QVERIFY(!rejectedRoot.fatalError.empty());
    QCOMPARE(rejectedRoot.candidateImages, std::uint64_t(0));
}

void NativeCoreTests::scannerHonorsCancellation() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    // Cancellation must be observed before iterator traversal, including an empty folder.
    std::atomic_bool cancel{true};
    FileScanner scanner;
    std::uint64_t handled = 0;
    const auto summary = scanner.scan(std::filesystem::path(temporary.path().toStdWString()),
        [&handled](const std::filesystem::path&) { ++handled; return true; }, &cancel);
    QVERIFY(summary.cancelled);
    QCOMPARE(summary.candidateImages, std::uint64_t(0));
    QCOMPARE(handled, std::uint64_t(0));
}

void NativeCoreTests::sqliteFts5FeatureIsAvailable() {
    sqlite3* database = nullptr;
    QCOMPARE(sqlite3_open(":memory:", &database), SQLITE_OK);
    char* error = nullptr;
    const int result = sqlite3_exec(database,
        "CREATE VIRTUAL TABLE fts_probe USING fts5(text);", nullptr, nullptr, &error);
    if (result != SQLITE_OK && error != nullptr) qWarning("%s", error);
    sqlite3_free(error);
    sqlite3_close(database);
    QCOMPARE(result, SQLITE_OK);
}

void NativeCoreTests::databaseOpenFailureClosesConnectionAndCanRetry() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databaseFile = QDir(temporary.path()).filePath(QStringLiteral("invalid.sqlite3"));
    {
        QFile invalid(databaseFile);
        QVERIFY(invalid.open(QIODevice::WriteOnly));
        const QByteArray invalidContent("not a SQLite database");
        QCOMPARE(invalid.write(invalidContent), qint64(invalidContent.size()));
    }

    Database database(std::filesystem::path(databaseFile.toStdWString()));
    QVERIFY(!database.open());
    QVERIFY(!database.isOpen());

    QVERIFY(QFile::remove(databaseFile));
    QVERIFY2(database.open(), database.lastError().c_str());
    QVERIFY(database.isOpen());
    QCOMPARE(database.userVersion(), 5);
}

void NativeCoreTests::databaseCreatesAndPersistsAssets() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto dbPath = std::filesystem::path(
        QDir(temporary.path()).filePath(QStringLiteral("catalog.sqlite3")).toStdWString());
    Database database(dbPath);
    QVERIFY2(database.open(), database.lastError().c_str());
    QCOMPARE(database.userVersion(), 5);

    AssetRecord asset;
    asset.pathUtf8 = "C:/Images/пример.png";
    asset.rootUtf8 = "C:/Images";
    asset.nameUtf8 = "пример.png";
    asset.extension = ".png";
    asset.format = "png";
    asset.size = 1234;
    asset.mtimeNs = 5678;
    asset.width = 320;
    asset.height = 180;
    QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
    QCOMPARE(database.assetCount(), std::int64_t(1));
    const auto rows = database.listAssets();
    QCOMPARE(rows.size(), std::size_t(1));
    QCOMPARE(QString::fromStdString(rows.front().nameUtf8), QStringLiteral("пример.png"));
}

void NativeCoreTests::databaseAssetLocationUpdatePreservesMetadataAndSearchIndexes() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    Database database(std::filesystem::path(
        QDir(temporary.path()).filePath(QStringLiteral("asset-location.sqlite3")).toStdWString()));
    QVERIFY2(database.open(), database.lastError().c_str());

    AssetRecord asset;
    asset.pathUtf8 = "C:/library/old-image.png";
    asset.rootUtf8 = "C:/library";
    asset.nameUtf8 = "old-image.png";
    asset.extension = ".png";
    asset.size = 1234;
    asset.mtimeNs = 123456789;
    asset.width = 640;
    asset.height = 480;
    asset.sha256 = "verified-sha";
    asset.metadataJson = "{\"camera\":\"fixture\"}";
    QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
    const auto rows = database.listAssets(0, 10);
    QCOMPARE(rows.size(), std::size_t(1));
    const std::int64_t assetId = rows.front().id;
    QVERIFY(assetId > 0);

    AssetAnnotationRecord annotation;
    annotation.assetId = assetId;
    annotation.favorite = true;
    annotation.rating = 5;
    annotation.colorLabel = "blue";
    annotation.tagsJson = "[\"keep-tag\"]";
    annotation.albumsJson = "[\"keep-album\"]";
    QVERIFY2(database.upsertAnnotation(annotation), database.lastError().c_str());
    QVERIFY2(database.saveRecognition(assetId, asset.mtimeNs, "Tesseract", "eng",
        "{}", "metadata search phrase", "{}", {}),
        database.lastError().c_str());

    const auto before = database.assetById(assetId);
    QVERIFY(before.has_value());
    QCOMPARE(QString::fromStdString(before->pathUtf8), QStringLiteral("C:/library/old-image.png"));
    QVERIFY2(database.updateAssetLocation(assetId, before->pathUtf8,
        "C:/albums/renamed-image.png", "renamed-image.png", ".png",
        before->size, before->mtimeNs), database.lastError().c_str());

    const auto moved = database.assetById(assetId);
    QVERIFY(moved.has_value());
    QCOMPARE(moved->id, assetId);
    QCOMPARE(QString::fromStdString(moved->pathUtf8), QStringLiteral("C:/albums/renamed-image.png"));
    QCOMPARE(QString::fromStdString(moved->rootUtf8), QStringLiteral("C:/library"));
    QCOMPARE(QString::fromStdString(moved->nameUtf8), QStringLiteral("renamed-image.png"));
    QCOMPARE(QString::fromStdString(moved->sha256), QStringLiteral("verified-sha"));
    QCOMPARE(QString::fromStdString(moved->metadataJson), QStringLiteral("{\"camera\":\"fixture\"}"));

    const std::string extractedMetadata =
        R"({"source":"WIC","groups":{"EXIF":{"make":"OpenAI Test Camera"}},"itemCount":1,"truncated":false})";
    QVERIFY2(database.updateAssetMetadata(assetId, moved->mtimeNs, extractedMetadata),
             database.lastError().c_str());
    const auto metadataUpdated = database.assetById(assetId);
    QVERIFY(metadataUpdated.has_value());
    QCOMPARE(QString::fromStdString(metadataUpdated->metadataJson),
             QString::fromStdString(extractedMetadata));
    QVERIFY(!database.updateAssetMetadata(assetId, moved->mtimeNs + 1, "{}"));

    const auto preservedAnnotation = database.annotationForAsset(assetId);
    QVERIFY(preservedAnnotation.has_value());
    QVERIFY(preservedAnnotation->favorite);
    QCOMPARE(preservedAnnotation->rating, 5);
    QCOMPARE(QString::fromStdString(preservedAnnotation->colorLabel), QStringLiteral("blue"));
    QVERIFY(preservedAnnotation->tagsJson.find("keep-tag") != std::string::npos);
    QVERIFY(preservedAnnotation->albumsJson.find("keep-album") != std::string::npos);

    AssetSearchQuery newNameQuery;
    newNameQuery.text = "renamed-image";
    QCOMPARE(database.searchAssets(newNameQuery).size(), std::size_t(1));
    AssetSearchQuery oldNameQuery;
    oldNameQuery.text = "old-image";
    QVERIFY(database.searchAssets(oldNameQuery).empty());
    const auto recognition = database.searchRecognition("metadata", 10);
    QCOMPARE(recognition.size(), std::size_t(1));
    QCOMPARE(recognition.front().assetId, assetId);

    AssetRecord occupied;
    occupied.pathUtf8 = "C:/albums/occupied.png";
    occupied.rootUtf8 = "C:/albums";
    occupied.nameUtf8 = "occupied.png";
    occupied.extension = ".png";
    occupied.size = 10;
    QVERIFY2(database.upsertAsset(occupied), database.lastError().c_str());
    QVERIFY(!database.updateAssetLocation(assetId, moved->pathUtf8,
        occupied.pathUtf8, "occupied.png", ".png", 10, moved->mtimeNs));
    const auto afterConflict = database.assetById(assetId);
    QVERIFY(afterConflict.has_value());
    QCOMPARE(QString::fromStdString(afterConflict->pathUtf8),
             QStringLiteral("C:/albums/renamed-image.png"));
}

void NativeCoreTests::imageMetadataReaderExtractsExifIptcXmp() {
#ifdef _WIN32
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString imagePath = temporary.filePath(QStringLiteral("wic-metadata-fixture.jpg"));
    const QByteArray jpeg = QByteArray::fromBase64(QByteArrayLiteral("/9j/4QINaHR0cDovL25zLmFkb2JlLmNvbS94YXAvMS4wLwA8P3hwYWNrZXQgYmVnaW49Iu+7vyIgaWQ9Ilc1TTBNcENlaGlIenJlU3pOVGN6a2M5ZCI/Pjx4OnhtcG1ldGEgeG1sbnM6eD0iYWRvYmU6bnM6bWV0YS8iPjxyZGY6UkRGIHhtbG5zOnJkZj0iaHR0cDovL3d3dy53My5vcmcvMTk5OS8wMi8yMi1yZGYtc3ludGF4LW5zIyI+PHJkZjpEZXNjcmlwdGlvbiByZGY6YWJvdXQ9IiIgeG1sbnM6ZGM9Imh0dHA6Ly9wdXJsLm9yZy9kYy9lbGVtZW50cy8xLjEvIj48ZGM6dGl0bGU+PHJkZjpBbHQ+PHJkZjpsaSB4bWw6bGFuZz0ieC1kZWZhdWx0Ij5NZXRhZGF0YSBUZXN0IFRpdGxlPC9yZGY6bGk+PC9yZGY6QWx0PjwvZGM6dGl0bGU+PGRjOmRlc2NyaXB0aW9uPjxyZGY6QWx0PjxyZGY6bGkgeG1sOmxhbmc9IngtZGVmYXVsdCI+WE1QIGRlc2NyaXB0aW9uIHRlc3Q8L3JkZjpsaT48L3JkZjpBbHQ+PC9kYzpkZXNjcmlwdGlvbj48L3JkZjpEZXNjcmlwdGlvbj48L3JkZjpSREY+PC94OnhtcG1ldGE+PD94cGFja2V0IGVuZD0idyI/Pv/tAEZQaG90b3Nob3AgMy4wADhCSU0EBAAAAAAAKhwCeAARSVBUQyBDYXB0aW9uIFRlc3QcAhkAD2ZpeHR1cmUta2V5d29yZP/gABBKRklGAAEBAAABAAEAAP/hAI5FeGlmAABNTQAqAAAACAAGAQ8AAgAAABMAAABWARAAAgAAAAgAAABqgpoAAwAAAAIAAQB9gp0AAwAAAAIAHAAKiCcAAwAAAAEAyAAAkAMAAgAAABQAAAByAAAAAE9wZW5BSSBUZXN0IENhbWVyYQAATW9kZWwgWAAyMDI2OjEyOjEyIDEyOjM0OjU2AP/bAEMAAwICAwICAwMDAwQDAwQFCAUFBAQFCgcHBggMCgwMCwoLCw0OEhANDhEOCwsQFhARExQVFRUMDxcYFhQYEhQVFP/bAEMBAwQEBQQFCQUFCRQNCw0UFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFP/AABEIAAgACAMBIgACEQEDEQH/xAAfAAABBQEBAQEBAQAAAAAAAAAAAQIDBAUGBwgJCgv/xAC1EAACAQMDAgQDBQUEBAAAAX0BAgMABBEFEiExQQYTUWEHInEUMoGRoQgjQrHBFVLR8CQzYnKCCQoWFxgZGiUmJygpKjQ1Njc4OTpDREVGR0hJSlNUVVZXWFlaY2RlZmdoaWpzdHV2d3h5eoOEhYaHiImKkpOUlZaXmJmaoqOkpaanqKmqsrO0tba3uLm6wsPExcbHyMnK0tPU1dbX2Nna4eLj5OXm5+jp6vHy8/T19vf4+fr/xAAfAQADAQEBAQEBAQEBAAAAAAAAAQIDBAUGBwgJCgv/xAC1EQACAQIEBAMEBwUEBAABAncAAQIDEQQFITEGEkFRB2FxEyIygQgUQpGhscEJIzNS8BVictEKFiQ04SXxFxgZGiYnKCkqNTY3ODk6Q0RFRkdISUpTVFVWV1hZWmNkZWZnaGlqc3R1dnd4eXqCg4SFhoeIiYqSk5SVlpeYmZqio6Slpqeoqaqys7S1tre4ubrCw8TFxsfIycrS09TV1tfY2dri4+Tl5ufo6ery8/T19vf4+fr/2gAMAwEAAhEDEQA/APFKKKK/Nz++z//Z"));
    QVERIFY(!jpeg.isEmpty());
    QFile image(imagePath);
    QVERIFY(image.open(QIODevice::WriteOnly));
    QCOMPARE(image.write(jpeg), qint64(jpeg.size()));
    image.close();

    const std::string json = ImageMetadataReader::readJson(
        std::filesystem::path(imagePath.toStdWString()));
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray::fromStdString(json));
    QVERIFY2(document.isObject(), qPrintable(QString::fromStdString(json)));
    const QJsonObject root = document.object();
    QCOMPARE(root.value(QStringLiteral("source")).toString(),
             QStringLiteral("Windows Imaging Component"));
    const QJsonObject groups = root.value(QStringLiteral("groups")).toObject();
    const auto containsValue = [](const QJsonObject& group, const QString& needle) {
        for (auto it = group.constBegin(); it != group.constEnd(); ++it) {
            if (it.value().toString().contains(needle, Qt::CaseInsensitive)) return true;
        }
        return false;
    };
    QVERIFY2(containsValue(groups.value(QStringLiteral("EXIF")).toObject(),
                           QStringLiteral("OpenAI Test Camera")), qPrintable(QString::fromStdString(json)));
    QVERIFY2(containsValue(groups.value(QStringLiteral("IPTC")).toObject(),
                           QStringLiteral("IPTC Caption Test")), qPrintable(QString::fromStdString(json)));
    QVERIFY2(containsValue(groups.value(QStringLiteral("XMP")).toObject(),
                           QStringLiteral("Metadata Test Title")), qPrintable(QString::fromStdString(json)));
    QVERIFY(root.value(QStringLiteral("itemCount")).toInt() >= 3);
    QVERIFY(!root.value(QStringLiteral("truncated")).toBool());
#else
    QSKIP("WIC metadata reader is available on Windows only.");
#endif
}

void NativeCoreTests::cachedVisualGroupsAreTransitiveAndSkipInvalidHashes() {
    std::vector<AssetRecord> assets(5);
    assets[0].phash = assets[0].dhash = "0000000000000000";
    assets[1].phash = assets[1].dhash = "00000000000000ff";
    assets[2].phash = assets[2].dhash = "000000000000ffff";
    assets[3].phash = assets[3].dhash = "ffffffffffffffff";
    auto groups = ImageSimilarity::cachedVisualGroups(assets, 85);
    QCOMPARE(groups.skipped, 1);
    QCOMPARE(groups.members.size(), std::size_t(1));
    QCOMPARE(groups.members.front().size(), std::size_t(3));
    QCOMPARE(groups.members.front()[0], std::size_t(0));
    QCOMPARE(groups.members.front()[2], std::size_t(2));
    QVERIFY(ImageSimilarity::cachedVisualGroups(assets, 100).members.empty());
    QVERIFY(ImageSimilarity::cachedVisualGroups(std::vector<AssetRecord>(1001), 85).members.empty());
}

void NativeCoreTests::imageSimilarityHashesExactAndVisualCopies() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    QImage pattern(64, 64, QImage::Format_RGB32);
    for (int y = 0; y < pattern.height(); ++y) {
        for (int x = 0; x < pattern.width(); ++x) {
            const int red = (x * 3 + y) & 0xff;
            const int green = (y * 4 + x / 2) & 0xff;
            const int blue = ((x + y) * 2) & 0xff;
            pattern.setPixel(x, y, qRgb(red, green, blue));
        }
    }

    const QString pngPath = temporary.filePath(QStringLiteral("reference.png"));
    const QString bmpPath = temporary.filePath(QStringLiteral("same-pixels.bmp"));
    const QString exactCopyPath = temporary.filePath(QStringLiteral("exact-copy.png"));
    QVERIFY(pattern.save(pngPath, "PNG"));
    QVERIFY(pattern.save(bmpPath, "BMP"));
    QVERIFY(QFile::copy(pngPath, exactCopyPath));

    const auto pngHash = ImageSimilarity::compute(std::filesystem::path(pngPath.toStdWString()));
    const auto bmpHash = ImageSimilarity::compute(std::filesystem::path(bmpPath.toStdWString()));
    const auto exactHash = ImageSimilarity::compute(std::filesystem::path(exactCopyPath.toStdWString()));
    QVERIFY2(pngHash.sha256Ok && pngHash.perceptualOk, qPrintable(QString::fromStdString(pngHash.error)));
    QVERIFY2(bmpHash.sha256Ok && bmpHash.perceptualOk, qPrintable(QString::fromStdString(bmpHash.error)));
    QVERIFY2(exactHash.sha256Ok && exactHash.perceptualOk, qPrintable(QString::fromStdString(exactHash.error)));

    QVERIFY(pngHash.sha256 != bmpHash.sha256);
    QCOMPARE(pngHash.phash, bmpHash.phash);
    QCOMPARE(pngHash.dhash, bmpHash.dhash);
    QCOMPARE(ImageSimilarity::similarityPercent(pngHash.phash, pngHash.dhash,
                                                bmpHash.phash, bmpHash.dhash), 100);
    QCOMPARE(pngHash.sha256, exactHash.sha256);
    std::atomic_bool stopHashing{true};
    const auto cancelledHash = ImageSimilarity::compute(
        std::filesystem::path(pngPath.toStdWString()), true, &stopHashing);
    QVERIFY(!cancelledHash.sha256Ok && !cancelledHash.perceptualOk);
    QVERIFY(cancelledHash.sha256.empty());
    const auto shaOnly = ImageSimilarity::compute(std::filesystem::path(pngPath.toStdWString()), false);
    QVERIFY(shaOnly.sha256Ok);
    QVERIFY(!shaOnly.perceptualOk);
    QCOMPARE(shaOnly.sha256, pngHash.sha256);
}

void NativeCoreTests::databaseHashCacheInvalidatesOnMtimeChange() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    Database database(std::filesystem::path(temporary.filePath(QStringLiteral("hash-cache.db")).toStdWString()));
    QVERIFY2(database.open(), database.lastError().c_str());

    AssetRecord asset;
    asset.pathUtf8 = (temporary.path() + QStringLiteral("/asset.png")).toUtf8().toStdString();
    asset.rootUtf8 = temporary.path().toUtf8().toStdString();
    asset.nameUtf8 = "asset.png";
    asset.extension = ".png";
    asset.size = 123;
    asset.mtimeNs = 1000;
    QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
    const auto stored = database.assetById(1);
    QVERIFY(stored.has_value());

    AssetHashUpdate update;
    update.assetId = stored->id;
    update.mtimeNs = stored->mtimeNs;
    update.sha256 = std::string(64, 'a');
    update.phash = "0123456789abcdef";
    update.dhash = "fedcba9876543210";
    QVERIFY2(database.updateAssetHashes({update}), database.lastError().c_str());
    const auto hashed = database.assetById(stored->id);
    QVERIFY(hashed.has_value());
    QCOMPARE(QString::fromStdString(hashed->sha256), QString(64, QChar(u'a')));
    QCOMPARE(QString::fromStdString(hashed->phash), QStringLiteral("0123456789abcdef"));
    QCOMPARE(QString::fromStdString(hashed->dhash), QStringLiteral("fedcba9876543210"));

    AssetHashUpdate shaOnlyUpdate = update;
    shaOnlyUpdate.phash.clear();
    shaOnlyUpdate.dhash.clear();
    QVERIFY2(database.updateAssetHashes({shaOnlyUpdate}), database.lastError().c_str());
    const auto preserved = database.assetById(stored->id);
    QVERIFY(preserved.has_value());
    QCOMPARE(QString::fromStdString(preserved->phash), QStringLiteral("0123456789abcdef"));
    QCOMPARE(QString::fromStdString(preserved->dhash), QStringLiteral("fedcba9876543210"));

    asset.mtimeNs = 2000;
    asset.size = 124;
    QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
    const auto invalidated = database.assetById(stored->id);
    QVERIFY(invalidated.has_value());
    QVERIFY(invalidated->sha256.empty());
    QVERIFY(invalidated->phash.empty());
    QVERIFY(invalidated->dhash.empty());
}

void NativeCoreTests::databaseBatchUpsertIsAtomic() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString dbPath = QDir(temporary.path()).filePath(QStringLiteral("batch.sqlite3"));
    Database database(std::filesystem::path(dbPath.toStdWString()));
    QVERIFY2(database.open(), database.lastError().c_str());

    const QByteArray dbUtf8 = dbPath.toUtf8();
    sqlite3* triggerDb = nullptr;
    QCOMPARE(sqlite3_open(dbUtf8.constData(), &triggerDb), SQLITE_OK);
    char* error = nullptr;
    const char* triggerSql =
        "CREATE TRIGGER fail_batch BEFORE INSERT ON assets "
        "WHEN NEW.path='C:/Batch/fail.png' "
        "BEGIN SELECT RAISE(ABORT,'forced batch failure'); END;";
    const int triggerResult = sqlite3_exec(triggerDb, triggerSql, nullptr, nullptr, &error);
    if (error != nullptr) sqlite3_free(error);
    QCOMPARE(triggerResult, SQLITE_OK);
    sqlite3_close(triggerDb);

    const auto makeAsset = [](const std::string& path, const std::string& name) {
        AssetRecord asset;
        asset.pathUtf8 = path;
        asset.rootUtf8 = "C:/Batch";
        asset.nameUtf8 = name;
        asset.extension = ".png";
        asset.format = "png";
        return asset;
    };
    const AssetRecord first = makeAsset("C:/Batch/first.png", "first.png");
    const AssetRecord failing = makeAsset("C:/Batch/fail.png", "fail.png");
    QVERIFY(!database.upsertAssets({first, failing}));
    QCOMPARE(database.assetCount(), std::int64_t(0));

    triggerDb = nullptr;
    QCOMPARE(sqlite3_open(dbUtf8.constData(), &triggerDb), SQLITE_OK);
    error = nullptr;
    const int dropResult = sqlite3_exec(triggerDb, "DROP TRIGGER fail_batch;", nullptr, nullptr, &error);
    if (error != nullptr) sqlite3_free(error);
    QCOMPARE(dropResult, SQLITE_OK);
    sqlite3_close(triggerDb);

    const AssetRecord second = makeAsset("C:/Batch/second.png", "second.png");
    QVERIFY2(database.upsertAssets({first, second}), database.lastError().c_str());
    QCOMPARE(database.assetCount(), std::int64_t(2));
}

void NativeCoreTests::recognitionResultsPersistAndSearch() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString dbFile = QDir(temporary.path()).filePath(QStringLiteral("recognition.sqlite3"));
    Database database(std::filesystem::path(dbFile.toStdWString()));
    QVERIFY2(database.open(), database.lastError().c_str());

    AssetRecord asset;
    asset.pathUtf8 = "C:/OCR/recognition.png";
    asset.rootUtf8 = "C:/OCR";
    asset.nameUtf8 = "recognition.png";
    asset.extension = ".png";
    asset.format = "png";
    asset.mtimeNs = 1234;
    QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
    const auto stored = database.listAssetsAfterId(0, 10);
    QCOMPARE(stored.size(), std::size_t(1));

    RecognitionRegionRecord region;
    region.ordinal = 0;
    region.text = "professional";
    region.confidence = 98.5;
    region.leftPx = 10;
    region.topPx = 20;
    region.widthPx = 120;
    region.heightPx = 30;
    QVERIFY2(database.saveRecognition(stored.front().id, 1234, "Tesseract 5.5.5",
        "eng+rus", "{}", "Image Explorer professional search token", "{}", {region}),
        database.lastError().c_str());

    auto results = database.searchRecognition("professional");
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().assetId, stored.front().id);
    QCOMPARE(results.front().sourceMtimeNs, std::int64_t(1234));
    QVERIFY(results.front().snippet.find("[professional]") != std::string::npos);

    region.text = "replacement";
    QVERIFY2(database.saveRecognition(stored.front().id, 1234, "Tesseract 5.5.5",
        "eng+rus", "{}", "Replacement OCR content", "{}", {region}),
        database.lastError().c_str());
    QVERIFY(database.searchRecognition("professional").empty());
    results = database.searchRecognition("replacement");
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().nameUtf8, std::string("recognition.png"));
    QVERIFY(database.searchRecognition("replacement\" OR *").empty());
    QVERIFY(database.saveRecognition(stored.front().id, 1234, "Tesseract 5.5.5", "eng+rus",
        "{}", "drawing-sheet-two", "{}", {}, 1));
    const auto sheetHits = database.searchRecognition("drawing-sheet-two");
    QCOMPARE(sheetHits.size(), std::size_t(1));
    QCOMPARE(sheetHits.front().page, 1);
    QCOMPARE(database.searchRecognition("replacement").size(), std::size_t(1));
    QVERIFY(database.saveRecognition(stored.front().id, 1234, "Tesseract 5.5.5", "eng+rus",
        "{}", "revised-sheet-two", "{}", {}, 1));
    QVERIFY(database.searchRecognition("drawing-sheet-two").empty());
    QCOMPARE(database.searchRecognition("replacement").front().page, 0);
    QVERIFY(database.lastError().empty());

    asset.mtimeNs = 5678;
    QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
    QVERIFY(database.searchRecognition("replacement").empty());
    QVERIFY(!database.saveRecognition(stored.front().id, 1234, "Tesseract 5.5.5",
        "eng+rus", "{}", "Stale OCR result", "{}", {}));
    QVERIFY2(database.saveRecognition(stored.front().id, 5678, "Tesseract 5.5.5",
        "eng+rus", "{}", "Fresh OCR result", "{}", {}), database.lastError().c_str());
    QCOMPARE(database.searchRecognition("fresh").size(), std::size_t(1));
}

void NativeCoreTests::catalogSearchFiltersNameTagsAndOcr() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString dbFile = QDir(temporary.path()).filePath(QStringLiteral("catalog-search.sqlite3"));
    Database database(std::filesystem::path(dbFile.toStdWString()));
    QVERIFY2(database.open(), database.lastError().c_str());
    QCOMPARE(database.userVersion(), 5);

    AssetRecord first;
    first.pathUtf8 = "C:/Проекты/Смета_Северный_объект.png";
    first.rootUtf8 = "C:/Проекты";
    first.nameUtf8 = "Смета_Северный_объект.png";
    first.extension = ".png";
    first.format = "png";
    first.size = 1024;
    first.mtimeNs = 1234;
    first.width = 1600;
    first.height = 900;
    QVERIFY2(database.upsertAsset(first), database.lastError().c_str());

    AssetRecord second;
    second.pathUtf8 = "C:/Проекты/scan_002.jpg";
    second.rootUtf8 = "C:/Проекты";
    second.nameUtf8 = "scan_002.jpg";
    second.extension = ".jpg";
    second.format = "jpeg";
    second.size = 4096;
    second.mtimeNs = 2345;
    second.width = 800;
    second.height = 600;
    QVERIFY2(database.upsertAsset(second), database.lastError().c_str());

    const auto stored = database.listAssetsAfterId(0, 10);
    QCOMPARE(stored.size(), std::size_t(2));

    AssetAnnotationRecord annotation;
    annotation.assetId = stored[0].id;
    annotation.favorite = true;
    annotation.rating = 4;
    annotation.colorLabel = "blue";
    annotation.tagsJson = "[\"Северный объект\",\"Проектная документация\",\"category:Фотографии\"]";
    annotation.albumsJson = "[\"Рабочие проекты\"]";
    QVERIFY2(database.upsertAnnotation(annotation), database.lastError().c_str());

    const auto loadedAnnotation = database.annotationForAsset(stored[0].id);
    QVERIFY(loadedAnnotation.has_value());
    QVERIFY(loadedAnnotation->favorite);
    QCOMPARE(loadedAnnotation->rating, 4);
    QVERIFY(loadedAnnotation->colorLabel == "blue");
    QVERIFY(loadedAnnotation->tagsJson.find("category:Фотографии") != std::string::npos);
    QVERIFY(loadedAnnotation->albumsJson.find("Рабочие проекты") != std::string::npos);
    QVERIFY(!database.annotationForAsset(999999).has_value());
    QVERIFY(database.lastError().empty());

    annotation.assetId = stored[1].id;
    annotation.favorite = false;
    annotation.rating = 2;
    annotation.tagsJson = "[\"Архив\"]";
    annotation.albumsJson = "[]";
    QVERIFY2(database.upsertAnnotation(annotation), database.lastError().c_str());

    RecognitionRegionRecord region;
    region.ordinal = 0;
    region.text = "расчётная ведомость";
    region.confidence = 97.0;
    QVERIFY2(database.saveRecognition(stored[1].id, second.mtimeNs, "Tesseract", "rus",
        "{}", "Смета и расчётная ведомость", "{}", {region}), database.lastError().c_str());

    AssetSearchQuery query;
    query.text = "СЕВЕРНЫЙ";
    query.includeOcr = false;
    auto results = database.searchAssets(query);
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().id, stored[0].id);

    query.text = "документация";
    results = database.searchAssets(query);
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().id, stored[0].id);

    AssetSearchQuery categoryQuery;
    categoryQuery.categoryTag = "category:Фотографии";
    results = database.searchAssets(categoryQuery);
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().id, stored[0].id);
    categoryQuery.categoryTag = "category:Несуществующая";
    QVERIFY(database.searchAssets(categoryQuery).empty());

    annotation.assetId = stored[0].id;
    annotation.favorite = true;
    annotation.rating = 4;
    annotation.colorLabel = "blue";
    annotation.tagsJson = "[\"Архив\",\"Старые материалы\"]";
    annotation.albumsJson = "[\"Рабочие проекты\"]";
    QVERIFY2(database.upsertAnnotation(annotation), database.lastError().c_str());
    results = database.searchAssets(query);
    QVERIFY(results.empty());
    categoryQuery.categoryTag = "category:Фотографии";
    QVERIFY(database.searchAssets(categoryQuery).empty());

    query = AssetSearchQuery{};
    query.text = "расчётная";
    query.includeOcr = true;
    results = database.searchAssets(query);
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().id, stored[1].id);

    query.includeOcr = false;
    QVERIFY(database.searchAssets(query).empty());

    // Explicit OCR terms never match names or annotations; combine with ordinary text.
    AssetSearchQuery ocrOnly;
    ocrOnly.ocrText = "смета";
    results = database.searchAssets(ocrOnly);
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().id, stored[1].id);
    ocrOnly.text = "scan";
    QCOMPARE(database.searchAssets(ocrOnly).size(), std::size_t(1));
    ocrOnly.text = "Северный";
    QVERIFY(database.searchAssets(ocrOnly).empty());
    ocrOnly.text.clear();
    ocrOnly.ocrText = "Северный";
    QVERIFY(database.searchAssets(ocrOnly).empty());
    ocrOnly.ocrText = "!!!";
    QVERIFY(database.searchAssets(ocrOnly).empty());
    QVERIFY(!database.lastError().empty());
    // An OCR result from a different file revision must not appear.
    second.mtimeNs += 1;
    QVERIFY2(database.upsertAsset(second), database.lastError().c_str());
    ocrOnly.ocrText = "смета";
    QVERIFY(database.searchAssets(ocrOnly).empty());

    query = AssetSearchQuery{};
    query.extension = ".PNG";
    query.rootUtf8 = "C:/Проекты";
    query.minRating = 4;
    query.favoritesOnly = true;
    query.minSizeBytes = 512;
    query.maxSizeBytes = 2048;
    query.modifiedAfterNs = 1000;
    query.modifiedBeforeNs = 1500;
    results = database.searchAssets(query);
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().id, stored[0].id);

    query.extension = "../png";
    QVERIFY(database.searchAssets(query).empty());
    QVERIFY(!database.lastError().empty());

    AssetSearchQuery invalidCategoryQuery;
    invalidCategoryQuery.categoryTag = std::string("bad\0tag", 7);
    QVERIFY(database.searchAssets(invalidCategoryQuery).empty());
    QVERIFY(!database.lastError().empty());

    // A zero-byte upper bound is a real filter, not the "no upper bound" sentinel.
    AssetRecord zeroByte;
    zeroByte.pathUtf8 = "C:/Проекты/zero-byte.png";
    zeroByte.rootUtf8 = "C:/Проекты";
    zeroByte.nameUtf8 = "zero-byte.png";
    zeroByte.extension = ".png";
    zeroByte.format = "png";
    zeroByte.size = 0;
    zeroByte.mtimeNs = 3456;
    zeroByte.width = 1;
    zeroByte.height = 1;
    QVERIFY2(database.upsertAsset(zeroByte), database.lastError().c_str());

    AssetSearchQuery zeroSizeQuery;
    zeroSizeQuery.hasMaxSize = true;
    zeroSizeQuery.maxSizeBytes = 0;
    results = database.searchAssets(zeroSizeQuery);
    QCOMPARE(results.size(), std::size_t(1));
    QVERIFY(results.front().nameUtf8 == "zero-byte.png");

    // fav:0 must include non-favorites and unannotated assets, but exclude favorites.
    AssetSearchQuery nonFavoritesQuery;
    nonFavoritesQuery.excludeFavorites = true;
    results = database.searchAssets(nonFavoritesQuery);
    QCOMPARE(results.size(), std::size_t(2));
    QVERIFY(std::none_of(results.begin(), results.end(),
        [&stored](const AssetRecord& item) { return item.id == stored[0].id; }));
    QVERIFY(std::any_of(results.begin(), results.end(),
        [&stored](const AssetRecord& item) { return item.id == stored[1].id; }));

    // Contradictory favorite and size ranges are rejected explicitly.
    nonFavoritesQuery.favoritesOnly = true;
    QVERIFY(database.searchAssets(nonFavoritesQuery).empty());
    QVERIFY(!database.lastError().empty());

    AssetSearchQuery impossibleSizeQuery;
    impossibleSizeQuery.minSizeBytes = 1;
    impossibleSizeQuery.maxSizeBytes = 0;
    impossibleSizeQuery.hasMaxSize = true;
    QVERIFY(database.searchAssets(impossibleSizeQuery).empty());
    QVERIFY(!database.lastError().empty());
}

void NativeCoreTests::quarantineReserveNeverOverwritesOrDeletesOriginal() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto root = std::filesystem::path(temp.path().toStdWString());
    const auto original = root / "original.bin";
    const auto target = root / "restored.bin";
    QVERIFY(SafeFileOps::writeNewAtomically(original,QByteArrayLiteral("fixture")).ok);
    const auto staged = QuarantineReserve::stage(original,root);
    QVERIFY2(staged.ok,staged.error.c_str());
    QVERIFY(std::filesystem::exists(original));
    QVERIFY(QuarantineReserve::restore(staged.entry,target).ok);
    QVERIFY(!QuarantineReserve::restore(staged.entry,target).ok);
    QVERIFY(std::filesystem::exists(original));
    QVERIFY(std::filesystem::exists(staged.entry/"intent.json"));
    // Simulate interruption after payload copy, before commit.
    QVERIFY(std::filesystem::remove(staged.entry/"manifest.json"));
    QVERIFY(QuarantineReserve::recover(staged.entry,original).ok);
    QVERIFY(!QuarantineReserve::recover(staged.entry,original).ok);
    const auto tampered = staged.entry / "payload.bin";
    QFile file(QString::fromStdWString(tampered.wstring()));
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(file.write("tampered"),qint64(8));
    file.close();
    QVERIFY(!QuarantineReserve::restore(staged.entry,root / "invalid.bin").ok);
    QVERIFY(!std::filesystem::exists(root / "invalid.bin"));
    QVERIFY(std::filesystem::exists(original));
}

void NativeCoreTests::indexedExifAndCachedDuplicateGroups() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    Database db(std::filesystem::path(QDir(temporary.path()).filePath(QStringLiteral("groups.sqlite3")).toStdWString()));
    QVERIFY(db.open());
    AssetRecord a;
    a.pathUtf8 = "C:/fixture/a.jpg"; a.nameUtf8 = "a.jpg"; a.extension = ".jpg";
    a.rootUtf8 = "C:/fixture";
    a.size = 100; a.mtimeNs = 20; a.sha256 = std::string(64, 'a');
    a.metadataJson = R"({"groups":{"EXIF":{"/ifd/{ushort=271}":"Canon","/ifd/{ushort=272}":"EOS 5D"},"XMP":{"description":"Nikon"}}})";
    QVERIFY(db.upsertAsset(a));
    auto b = a; b.pathUtf8 = "C:/fixture/b.jpg"; b.nameUtf8 = "b.jpg";
    b.metadataJson = "{}";
    b.rootUtf8 = "C:/other";
    QVERIFY(db.upsertAsset(b));
    auto c = b; c.pathUtf8 = "C:/fixture/c.jpg"; c.nameUtf8 = "c.jpg";
    c.metadataJson = "invalid json"; c.sha256.clear();
    QVERIFY(db.upsertAsset(c));
    AssetSearchQuery query; query.exifText = "canon";
    QCOMPARE(db.searchAssets(query).size(), std::size_t(1));
    query.exifText = "Nikon"; QVERIFY(db.searchAssets(query).empty());
    query.exifText = "EOS 5D"; QCOMPARE(db.searchAssets(query).size(), std::size_t(1));
    query.exifKey = "make"; QVERIFY(db.searchAssets(query).empty());
    query.exifKey = "model"; QCOMPARE(db.searchAssets(query).size(), std::size_t(1));
    query.exifKey = "make"; query.exifText = "Canon"; QCOMPARE(db.searchAssets(query).size(), std::size_t(1));
    query = {};
    query.exifFields = {{"make","Canon"},{"model","EOS 5D"}};
    QCOMPARE(db.searchAssets(query).size(), std::size_t(1));
    query.exifFields[1].value = "Canon";
    QVERIFY(db.searchAssets(query).empty());
    query.exifFields = {{"model","EOS 5D"},{"make","Canon"}};
    QCOMPARE(db.searchAssets(query).size(), std::size_t(1));
    query.exifFields.resize(9, {"make","Canon"});
    QVERIFY(db.searchAssets(query).empty());
    QVERIFY(!db.lastError().empty());
    QCOMPARE(db.slideshowIds("C:/fixture", 10).size(), std::size_t(1));
    QCOMPARE(db.slideshowIds("C:/other", 10).size(), std::size_t(2));
    QCOMPARE(db.slideshowIds("", 10).size(), std::size_t(3));
    QCOMPARE(db.slideshowIds("", 1).size(), std::size_t(1));
    auto groups = db.cachedDuplicateGroups();
    QCOMPARE(groups.size(), std::size_t(1));
    QCOMPARE(groups.front().count, std::int64_t(2));
    const auto records = db.listAssetsAfterId(0,10);
    QCOMPARE(records.size(), std::size_t(3));
    const auto id=records.front().id;
    QVERIFY(db.saveRecognition(id,a.mtimeNs,"Tesseract","eng","{}","uniqueocr","{}",{}));
    QVERIFY(db.updateAssetHashes({{id,a.mtimeNs,a.sha256,std::string(16,'a'),std::string(16,'b'),a.size,a.pathUtf8}}));
    QVERIFY(!db.updateAssetHashes({{id,a.mtimeNs,std::string(64,'c'),{},{},a.size+1,a.pathUtf8}}));
    QVERIFY(!db.updateAssetHashes({{id,a.mtimeNs,std::string(64,'c'),{},{},a.size,"wrong-path"}}));
    QVERIFY(db.updateAssetHashes({{id,a.mtimeNs,std::string(64,'c'),{},{},a.size,a.pathUtf8}}));
    const auto fresh=db.assetById(id);
    QVERIFY(fresh.has_value() && fresh->phash.empty() && fresh->dhash.empty());
    QVERIFY(db.searchRecognition("uniqueocr").empty());
    QVERIFY(db.cachedDuplicateGroups().empty());
    b.sha256=std::string(64,'c');
    QVERIFY(db.upsertAsset(b));
    QCOMPARE(db.cachedDuplicateGroups().size(),std::size_t(1));
    QVERIFY(db.saveRecognition(records[1].id,b.mtimeNs,"Tesseract","eng","{}","sizechangedocr","{}",{}));
    b.size += 1; b.sha256.clear();
    QVERIFY(db.upsertAsset(b));
    QVERIFY(db.cachedDuplicateGroups().empty());
    QVERIFY(db.searchRecognition("sizechangedocr").empty());
}

void NativeCoreTests::databaseV3MigrationBuildsCatalogSearchIndexes() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString dbFile = QDir(temporary.path()).filePath(QStringLiteral("legacy-v3-search.sqlite3"));
    const std::filesystem::path dbPath(dbFile.toStdWString());

    std::int64_t assetId = 0;
    {
        Database database(dbPath);
        QVERIFY2(database.open(), database.lastError().c_str());
        AssetRecord asset;
        asset.pathUtf8 = "C:/Migration/legacy-catalog-marker.png";
        asset.rootUtf8 = "C:/Migration";
        asset.nameUtf8 = "legacy-catalog-marker.png";
        asset.extension = ".png";
        asset.format = "png";
        asset.mtimeNs = 9876;
        QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
        const auto stored = database.listAssetsAfterId(0, 10);
        QCOMPARE(stored.size(), std::size_t(1));
        assetId = stored.front().id;

        AssetAnnotationRecord annotation;
        annotation.assetId = assetId;
        annotation.tagsJson = "[\"migration-tag-marker\"]";
        QVERIFY2(database.upsertAnnotation(annotation), database.lastError().c_str());
        database.close();
    }

    const QByteArray dbUtf8 = dbFile.toUtf8();
    sqlite3* raw = nullptr;
    QCOMPARE(sqlite3_open(dbUtf8.constData(), &raw), SQLITE_OK);
    char* error = nullptr;
    const char* downgradeSql =
        "DROP TRIGGER IF EXISTS assets_catalog_ai;"
        "DROP TRIGGER IF EXISTS assets_catalog_ad;"
        "DROP TRIGGER IF EXISTS assets_catalog_au;"
        "DROP TRIGGER IF EXISTS annotations_fts_ai;"
        "DROP TRIGGER IF EXISTS annotations_fts_ad;"
        "DROP TRIGGER IF EXISTS annotations_fts_au;"
        "DROP TABLE IF EXISTS asset_catalog_fts;"
        "DROP TABLE IF EXISTS annotation_fts;"
        "PRAGMA user_version=3;";
    const int downgradeResult = sqlite3_exec(raw, downgradeSql, nullptr, nullptr, &error);
    if (error != nullptr) sqlite3_free(error);
    QCOMPARE(downgradeResult, SQLITE_OK);
    sqlite3_close(raw);

    Database migrated(dbPath);
    QVERIFY2(migrated.open(), migrated.lastError().c_str());
    QCOMPARE(migrated.userVersion(), 5);

    AssetSearchQuery query;
    query.text = "legacy-catalog-marker";
    query.includeOcr = false;
    auto results = migrated.searchAssets(query);
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().id, assetId);

    query.text = "migration-tag-marker";
    results = migrated.searchAssets(query);
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().id, assetId);

    const auto backups = QDir(temporary.path()).entryList(
        {QStringLiteral("legacy-v3-search.sqlite3.pre_cpp20_*.bak")}, QDir::Files);
    QVERIFY2(!backups.isEmpty(), "Schema v3 migration must create a backup before catalog FTS rebuild.");
}

void NativeCoreTests::migrateRecognitionIndex_data() {
    QTest::addColumn<int>("version");
    QTest::newRow("v2-rebuild-index") << 2;
    QTest::newRow("v4-preserve-index") << 4;
}
void NativeCoreTests::migrateRecognitionIndex() {
    QFETCH(int, version);
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString dbFile = QDir(temporary.path()).filePath(QStringLiteral("legacy-v2.sqlite3"));
    const std::filesystem::path dbPath(dbFile.toStdWString());

    {
        Database database(dbPath);
        QVERIFY2(database.open(), database.lastError().c_str());
        AssetRecord asset;
        asset.pathUtf8 = "C:/OCR/legacy.png";
        asset.rootUtf8 = "C:/OCR";
        asset.nameUtf8 = "legacy.png";
        asset.extension = ".png";
        asset.format = "png";
        asset.mtimeNs = 4567;
        QVERIFY(database.upsertAsset(asset));
        const auto stored = database.listAssetsAfterId(0, 10);
        QCOMPARE(stored.size(), std::size_t(1));
        QVERIFY(database.saveRecognition(stored.front().id, 4567, "Tesseract", "eng",
            "{}", "legacy migration sentinel phrase", "{}", {}));
        database.close();
    }

    const QByteArray dbUtf8 = dbFile.toUtf8();
    sqlite3* raw = nullptr;
    QCOMPARE(sqlite3_open(dbUtf8.constData(), &raw), SQLITE_OK);
    char* error = nullptr;
    const char* downgradeSql =
        "DROP TRIGGER IF EXISTS recognition_results_ai;"
        "DROP TRIGGER IF EXISTS recognition_results_ad;"
        "DROP TRIGGER IF EXISTS recognition_results_au;"
        "DROP TABLE IF EXISTS recognition_fts;"
        "PRAGMA user_version=2;";
    const int downgradeResult = sqlite3_exec(raw, version == 2 ? downgradeSql : "ALTER TABLE recognition_results DROP COLUMN page_index; PRAGMA user_version=4;", nullptr, nullptr, &error);
    if (error != nullptr) sqlite3_free(error);
    QCOMPARE(downgradeResult, SQLITE_OK);
    sqlite3_close(raw);

    Database migrated(dbPath);
    QVERIFY2(migrated.open(), migrated.lastError().c_str());
    QCOMPARE(migrated.userVersion(), 5);
    const auto results = migrated.searchRecognition("sentinel");
    QCOMPARE(results.size(), std::size_t(1));
    QCOMPARE(results.front().nameUtf8, std::string("legacy.png"));
    QCOMPARE(results.front().page, 0);
    QVERIFY(migrated.saveRecognition(results.front().assetId, 4567, "Tesseract", "eng",
        "{}", "second sheet", "{}", {}, 1));
    migrated.close();
    QVERIFY(migrated.open());
    QCOMPARE(migrated.searchRecognition("sentinel").size(), std::size_t(1));
    const auto reopened = migrated.searchRecognition("second sheet");
    QCOMPARE(reopened.size(), std::size_t(1));
    QCOMPARE(reopened.front().page, 1);

    const auto backups = QDir(temporary.path()).entryList(
        {QStringLiteral("legacy-v2.sqlite3.pre_cpp20_*.bak")}, QDir::Files);
    QVERIFY2(!backups.isEmpty(), "Schema v2 migration must create a backup before FTS rebuild.");
}


void NativeCoreTests::databaseMigratesLegacyRowsWithoutDroppingData() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString dbPath = QDir(temporary.path()).filePath(QStringLiteral("legacy.sqlite3"));
    sqlite3* legacy = nullptr;
    QCOMPARE(sqlite3_open(dbPath.toUtf8().constData(), &legacy), SQLITE_OK);
    const char* sql =
        "CREATE TABLE assets(id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE, status TEXT NOT NULL DEFAULT 'ok');"
        "CREATE TABLE app_settings(key TEXT PRIMARY KEY, value TEXT NOT NULL);"
        "INSERT INTO assets(id,path,status) VALUES(7,'C:/Legacy/old.png','ok');"
        "INSERT INTO app_settings(key,value) VALUES('theme','dark');"
        "PRAGMA user_version=1;";
    char* error = nullptr;
    QCOMPARE(sqlite3_exec(legacy, sql, nullptr, nullptr, &error), SQLITE_OK);
    sqlite3_free(error);
    sqlite3_close(legacy);

    Database database(std::filesystem::path(dbPath.toStdWString()));
    QVERIFY2(database.open(), database.lastError().c_str());
    QCOMPARE(database.userVersion(), 5);
    QCOMPARE(database.assetCount(), std::int64_t(1));
    const auto rows = database.listAssets();
    QCOMPARE(rows.size(), std::size_t(1));
    QCOMPARE(QString::fromStdString(rows.front().pathUtf8), QStringLiteral("C:/Legacy/old.png"));
    const auto backups = QDir(temporary.path()).entryList(
        {QStringLiteral("legacy.sqlite3.pre_cpp20_*.bak")}, QDir::Files);
    QVERIFY2(!backups.isEmpty(), "Pre-migration backup was not created.");

    const QString backupPath = QDir(temporary.path()).filePath(backups.front());
    const QByteArray backupUtf8 = backupPath.toUtf8();
    sqlite3* backupDb = nullptr;
    QCOMPARE(sqlite3_open_v2(backupUtf8.constData(), &backupDb, SQLITE_OPEN_READONLY, nullptr), SQLITE_OK);
    sqlite3_stmt* integrity = nullptr;
    QCOMPARE(sqlite3_prepare_v2(backupDb, "PRAGMA integrity_check;", -1, &integrity, nullptr), SQLITE_OK);
    QCOMPARE(sqlite3_step(integrity), SQLITE_ROW);
    QCOMPARE(QString::fromUtf8(reinterpret_cast<const char*>(sqlite3_column_text(integrity, 0))),
             QStringLiteral("ok"));
    sqlite3_finalize(integrity);

    sqlite3_stmt* preservedRow = nullptr;
    QCOMPARE(sqlite3_prepare_v2(backupDb, "SELECT COUNT(*) FROM assets WHERE id=7;", -1,
                                &preservedRow, nullptr), SQLITE_OK);
    QCOMPARE(sqlite3_step(preservedRow), SQLITE_ROW);
    QCOMPARE(sqlite3_column_int64(preservedRow, 0), sqlite3_int64(1));
    sqlite3_finalize(preservedRow);
    sqlite3_close(backupDb);
}

void NativeCoreTests::assetModelLoadsCatalogByKeysetPages() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const auto dbPath = std::filesystem::path(
        QDir(temporary.path()).filePath(QStringLiteral("paged.sqlite3")).toStdWString());
    Database database(dbPath);
    QVERIFY2(database.open(), database.lastError().c_str());

    for (int i = 0; i < 7; ++i) {
        AssetRecord asset;
        const QString fileName = QStringLiteral("%1.png").arg(i, 3, 10, QChar(u'0'));
        asset.pathUtf8 = "C:/Paged/" + fileName.toStdString();
        asset.rootUtf8 = "C:/Paged";
        asset.nameUtf8 = fileName.toStdString();
        asset.extension = ".png";
        asset.format = "png";
        asset.width = 10;
        asset.height = 10;
        asset.mtimeNs = 1000 + i;
        QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());
    }

    iep::app::AssetListModel model(&database, 3);
    model.reload();
    QCOMPARE(model.rowCount(), 3);
    QVERIFY(model.canFetchMore(QModelIndex()));
    QCOMPARE(model.data(model.index(0, 0), Qt::DisplayRole).toString(), QStringLiteral("000.png"));
    QCOMPARE(model.data(model.index(0, 0), Qt::UserRole + 1).toLongLong(), qlonglong(1));
    QCOMPARE(model.data(model.index(0, 0), Qt::UserRole + 2).toLongLong(), qlonglong(1000));

    model.fetchMore(QModelIndex());
    QCOMPARE(model.rowCount(), 6);
    QVERIFY(model.canFetchMore(QModelIndex()));
    model.fetchMore(QModelIndex());
    QCOMPARE(model.rowCount(), 7);
    QVERIFY(!model.canFetchMore(QModelIndex()));
    QCOMPARE(database.assetCount(), std::int64_t(7));
}

void NativeCoreTests::assetModelLoadsThumbnailsAsynchronously() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString imagePath = temporary.filePath(QStringLiteral("thumbnail.png"));
    QImage source(48, 32, QImage::Format_ARGB32);
    source.fill(Qt::magenta);
    QVERIFY(source.save(imagePath, "PNG"));

    const auto databasePath = std::filesystem::path(
        QDir(temporary.path()).filePath(QStringLiteral("thumbnail.sqlite3")).toStdWString());
    Database database(databasePath);
    QVERIFY2(database.open(), database.lastError().c_str());

    AssetRecord asset;
    const auto path = std::filesystem::path(imagePath.toStdWString());
    asset.pathUtf8 = ImageDecoder::toQString(path).toUtf8().toStdString();
    asset.rootUtf8 = ImageDecoder::toQString(path.parent_path()).toUtf8().toStdString();
    asset.nameUtf8 = "thumbnail.png";
    asset.extension = ".png";
    asset.format = "png";
    asset.size = 100;
    asset.width = 48;
    asset.height = 32;
    QVERIFY2(database.upsertAsset(asset), database.lastError().c_str());

    auto cache = std::make_shared<PreviewCache>(1024u * 1024u);
    iep::app::AssetListModel model(&database, 10, nullptr, cache);
    // A pre-existing full preview in the shared cache must never satisfy a
    // thumbnail request, nor may the thumbnail replace the full preview.
    const std::string fileKey = ImageDecoder::cacheKey(path);
    cache->put(fileKey, source);
    model.reload();
    QCOMPARE(model.rowCount(), 1);
    const QModelIndex item = model.index(0, 0);
    QVERIFY(!model.data(item, Qt::DecorationRole).isValid());
    QTRY_VERIFY_WITH_TIMEOUT(model.data(item, Qt::DecorationRole).canConvert<QIcon>(), 5000);
    QCOMPARE(cache->entryCount(), std::size_t(2));
    const auto fullPreview = cache->get(fileKey);
    QVERIFY(fullPreview.has_value());
    QCOMPARE(*fullPreview, source);
}

void NativeCoreTests::ocrEngineRecognizesEnglishAndRussianText() {
    const QString tessdata = qEnvironmentVariable("IEP_TEST_TESSDATA");
    if (tessdata.isEmpty()) QSKIP("IEP_TEST_TESSDATA is not configured for this local run.");

    OcrEngine engine;
    QVERIFY2(engine.initialize(std::filesystem::path(tessdata.toStdWString()), "eng+rus"),
             engine.lastError().c_str());
    QCOMPARE(engine.languages(), std::string("eng+rus"));

    OcrOptions options;
    options.dpi = 300;
    options.pageSegMode = 7;

    // Fixtures are copied next to the test executable by CMake. This keeps OCR
    // tests deterministic and independent from installed system fonts.
    const QString fixtureDirectory = QDir(QCoreApplication::applicationDirPath())
        .filePath(QStringLiteral("tests/fixtures"));
    const QString englishPath = QDir(fixtureDirectory)
        .filePath(QStringLiteral("ocr_en.png"));
    const QString russianPath = QDir(fixtureDirectory)
        .filePath(QStringLiteral("ocr_ru.png"));

    QVERIFY2(QFile::exists(englishPath),
             qPrintable(QStringLiteral("English OCR fixture is missing: %1").arg(englishPath)));
    QVERIFY2(QFile::exists(russianPath),
             qPrintable(QStringLiteral("Russian OCR fixture is missing: %1").arg(russianPath)));

    std::atomic_bool stopRecognition{true};
    OcrOptions stoppedOptions = options;
    stoppedOptions.cancel = &stopRecognition;
    const auto stopped = engine.recognizeFile(
        std::filesystem::path(englishPath.toStdWString()), stoppedOptions);
    QVERIFY(!stopped.ok && stopped.text.empty() && stopped.regions.empty());
    QCOMPARE(QString::fromStdString(stopped.error), QStringLiteral("OCR cancelled."));
    const auto englishResult = engine.recognizeFile(
        std::filesystem::path(englishPath.toStdWString()), options);
    QVERIFY2(englishResult.ok, englishResult.error.c_str());
    const QString englishText = QString::fromUtf8(englishResult.text.c_str()).toUpper();
    QVERIFY(englishText.contains(QStringLiteral("IMAGE")));
    QVERIFY(englishText.contains(QStringLiteral("12345")));
    QVERIFY(!englishResult.regions.empty());

    const auto russianResult = engine.recognizeFile(
        std::filesystem::path(russianPath.toStdWString()), options);
    QVERIFY2(russianResult.ok, russianResult.error.c_str());
    const QString russianText = QString::fromUtf8(russianResult.text.c_str()).toUpper();
    QVERIFY(russianText.contains(QStringLiteral("ПРИВЕТ")) ||
            russianText.contains(QStringLiteral("МИР")));
    QVERIFY(russianResult.meanConfidence > 40);
    QVERIFY(!russianResult.regions.empty());

    const auto pages = std::filesystem::path(QDir(fixtureDirectory).filePath(QStringLiteral("ocr-pages.tif")).toStdWString());
    const auto secondPage = engine.recognizeFile(pages, options, 1);
    QVERIFY2(secondPage.ok, secondPage.error.c_str());
    QCOMPARE(QString::fromUtf8(secondPage.text.c_str()).trimmed().toUpper(), russianText.trimmed());
    QVERIFY(!engine.recognizeFile(pages, options, 2).ok);
    OcrOptions invalidOptions = options;
    invalidOptions.dpi = 40;
    const auto invalidResult = engine.recognizeFile(
        std::filesystem::path(russianPath.toStdWString()), invalidOptions);
    QVERIFY(!invalidResult.ok);
    QVERIFY(!invalidResult.error.empty());

    invalidOptions = options;
    invalidOptions.maxPixels = 0;
    const auto invalidPixelLimit = engine.recognizeFile(
        std::filesystem::path(englishPath.toStdWString()), invalidOptions);
    QVERIFY(!invalidPixelLimit.ok);
}

void NativeCoreTests::previewCacheEvictsLeastRecentlyUsedEntry() {
    constexpr std::size_t itemBytes = 64u * 64u * 4u;
    PreviewCache cache(itemBytes * 2u);
    QImage first(64, 64, QImage::Format_ARGB32);
    QImage second(64, 64, QImage::Format_ARGB32);
    QImage third(64, 64, QImage::Format_ARGB32);
    first.fill(Qt::red);
    second.fill(Qt::green);
    third.fill(Qt::blue);

    cache.put("first", first);
    cache.put("second", second);
    QCOMPARE(cache.entryCount(), std::size_t(2));
    QCOMPARE(cache.currentBytes(), itemBytes * 2u);
    QVERIFY(cache.get("first").has_value()); // Make "second" the least-recently-used entry.
    cache.put("third", third);

    QVERIFY(cache.get("first").has_value());
    QVERIFY(!cache.get("second").has_value());
    QVERIFY(cache.get("third").has_value());
    QCOMPARE(cache.entryCount(), std::size_t(2));
    QVERIFY(cache.currentBytes() <= itemBytes * 2u);

    QImage oversized(128, 128, QImage::Format_ARGB32);
    oversized.fill(Qt::black);
    cache.put("oversized", oversized);
    QVERIFY(!cache.get("oversized").has_value());
    cache.clear();
    QCOMPARE(cache.entryCount(), std::size_t(0));
    QCOMPARE(cache.currentBytes(), std::size_t(0));
}

void NativeCoreTests::verifiedCopyPreservesOriginalAndRejectsOverwrite() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString sourcePath = temporary.filePath(QStringLiteral("original.bin"));
    const QString destinationPath = temporary.filePath(QStringLiteral("copy.bin"));
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    const QByteArray original("original confidential drawing data");
    QCOMPARE(source.write(original), qint64(original.size()));
    source.close();

    const auto first = SafeFileOps::copyVerified(
        std::filesystem::path(sourcePath.toStdWString()),
        std::filesystem::path(destinationPath.toStdWString()));
    QVERIFY2(first.ok, first.message.c_str());
    QFile originalCheck(sourcePath);
    QVERIFY(originalCheck.open(QIODevice::ReadOnly));
    QCOMPARE(originalCheck.readAll(), original);

    const auto second = SafeFileOps::copyVerified(
        std::filesystem::path(sourcePath.toStdWString()),
        std::filesystem::path(destinationPath.toStdWString()));
    QVERIFY(!second.ok);
    QFile destination(destinationPath);
    QVERIFY(destination.open(QIODevice::ReadOnly));
    QCOMPARE(destination.readAll(), original);
    QCOMPARE(countSafeFileOpsTemporaryFiles(temporary.path()), 0);
}

void NativeCoreTests::verifiedRemoveDeletesOnlyMatchingSource() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString sourcePath = temporary.filePath(QStringLiteral("remove-source.bin"));
    const QString copyPath = temporary.filePath(QStringLiteral("remove-copy.bin"));
    const QByteArray payload("same-size-original");
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(payload), qint64(payload.size()));
    source.close();

    const auto copied = SafeFileOps::copyVerified(
        std::filesystem::path(sourcePath.toStdWString()),
        std::filesystem::path(copyPath.toStdWString()));
    QVERIFY2(copied.ok, copied.message.c_str());
    QCOMPARE(copied.sha256.size(), 32);
    QCOMPARE(copied.sizeBytes, static_cast<std::uintmax_t>(payload.size()));

    QFile changedSource(sourcePath);
    QVERIFY(changedSource.open(QIODevice::WriteOnly | QIODevice::Truncate));
    const QByteArray changedPayload("same-size-modified");
    QCOMPARE(changedPayload.size(), payload.size());
    QCOMPARE(changedSource.write(changedPayload), qint64(changedPayload.size()));
    changedSource.close();
    std::error_code timestampError;
    std::filesystem::last_write_time(
        std::filesystem::path(sourcePath.toStdWString()), copied.lastWriteTime, timestampError);
    QVERIFY(!timestampError);

    const auto rejected = SafeFileOps::removeVerified(
        std::filesystem::path(sourcePath.toStdWString()),
        copied.sha256, copied.sizeBytes, copied.lastWriteTime);
    QVERIFY(!rejected.ok);
    QVERIFY(QFileInfo::exists(sourcePath));

    QFile restoredSource(sourcePath);
    QVERIFY(restoredSource.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QCOMPARE(restoredSource.write(payload), qint64(payload.size()));
    restoredSource.close();
    std::filesystem::last_write_time(
        std::filesystem::path(sourcePath.toStdWString()), copied.lastWriteTime, timestampError);
    QVERIFY(!timestampError);

    const auto removed = SafeFileOps::removeVerified(
        std::filesystem::path(sourcePath.toStdWString()),
        copied.sha256, copied.sizeBytes, copied.lastWriteTime);
    QVERIFY2(removed.ok, removed.message.c_str());
    QVERIFY(!QFileInfo::exists(sourcePath));
    QVERIFY(QFileInfo::exists(copyPath));
}

void NativeCoreTests::verifiedCopyConcurrentWritersNeverOverwrite() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());

    constexpr std::size_t writerCount = 8;
    std::array<QString, writerCount> sourcePaths;
    std::array<QByteArray, writerCount> payloads;
    std::array<FileOperationResult, writerCount> results{};
    std::vector<std::thread> writers;
    writers.reserve(writerCount);

    for (std::size_t i = 0; i < writerCount; ++i) {
        sourcePaths[i] = QDir(temporary.path()).filePath(
            QStringLiteral("source-%1.bin").arg(static_cast<qulonglong>(i)));
        payloads[i] = QByteArray(1024 * 1024, static_cast<char>('A' + i));
        QFile source(sourcePaths[i]);
        QVERIFY(source.open(QIODevice::WriteOnly));
        QCOMPARE(source.write(payloads[i]), qint64(payloads[i].size()));
        source.close();
    }

    const auto destination = std::filesystem::path(
        QDir(temporary.path()).filePath(QStringLiteral("single-copy-winner.bin")).toStdWString());
    for (std::size_t i = 0; i < writerCount; ++i) {
        writers.emplace_back([&, i]() {
            results[i] = SafeFileOps::copyVerified(
                std::filesystem::path(sourcePaths[i].toStdWString()), destination);
        });
    }
    for (auto& writer : writers) writer.join();

    const auto successes = std::count_if(results.begin(), results.end(),
        [](const FileOperationResult& result) { return result.ok; });
    QCOMPARE(successes, 1);

    QFile copied(QString::fromStdWString(destination.wstring()));
    QVERIFY(copied.open(QIODevice::ReadOnly));
    const QByteArray actual = copied.readAll();
    const bool matchesWinner = std::any_of(payloads.begin(), payloads.end(),
        [&actual](const QByteArray& payload) { return payload == actual; });
    QVERIFY(matchesWinner);
}

void NativeCoreTests::sessionJournalIsTimestampedBoundedAndVolatile() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    SessionJournal journal(2);
    journal.log(QStringLiteral("scan.started"), QStringLiteral("folder-A"));
    journal.log(QStringLiteral("image.opened"), QStringLiteral("drawing.png"));
    journal.log(QStringLiteral("preview.failed"), QStringLiteral("decoder error"),
                 SessionLogLevel::Warning);

    const auto entries = journal.formattedEntries();
    QCOMPARE(entries.size(), 2);
    QVERIFY(entries.at(0).contains(QStringLiteral("[INFO]")));
    QVERIFY(entries.at(0).contains(QStringLiteral("image.opened")));
    QVERIFY(entries.at(1).contains(QStringLiteral("[WARN]")));
    QVERIFY(entries.at(1).contains(QStringLiteral("preview.failed")));
    QVERIFY(entries.at(1).contains(QChar(u'T')));
    QCOMPARE(journal.size(), std::size_t(2));
    QCOMPARE(QDir(temporary.path()).entryList(QDir::Files).size(), 0);

    journal.clear();
    QCOMPARE(journal.size(), std::size_t(0));
    QVERIFY(journal.formattedEntries().isEmpty());
}

void NativeCoreTests::fileOperationsRejectReparsePointPaths() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString realDirectory = temporary.filePath(QStringLiteral("real"));
    QVERIFY(QDir().mkpath(realDirectory));
    const QString sourcePath = temporary.filePath(QStringLiteral("source.bin"));
    QFile source(sourcePath);
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(QByteArray("protected source")), qint64(16));
    source.close();

    const QString directoryLink = temporary.filePath(QStringLiteral("directory-link"));
    QString linkError;
    QVERIFY2(createFilesystemLink(directoryLink, realDirectory, true, linkError), qPrintable(linkError));

    const auto linkedWrite = SafeFileOps::writeNewAtomically(
        std::filesystem::path(QDir(directoryLink).filePath(QStringLiteral("new.json")).toStdWString()),
        QByteArray("{\"safe\":true}"));
    QVERIFY(!linkedWrite.ok);
    const auto linkedCopy = SafeFileOps::copyVerified(
        std::filesystem::path(sourcePath.toStdWString()),
        std::filesystem::path(QDir(directoryLink).filePath(QStringLiteral("copy.bin")).toStdWString()));
    QVERIFY(!linkedCopy.ok);

    const QString sourceLink = temporary.filePath(QStringLiteral("source-link.bin"));
    QVERIFY2(createFilesystemLink(sourceLink, sourcePath, false, linkError), qPrintable(linkError));
    const auto symlinkSourceCopy = SafeFileOps::copyVerified(
        std::filesystem::path(sourceLink.toStdWString()),
        std::filesystem::path(temporary.filePath(QStringLiteral("copy-from-link.bin")).toStdWString()));
    QVERIFY(!symlinkSourceCopy.ok);
    std::error_code sourceTimeError;
    const auto sourceTime = std::filesystem::last_write_time(
        std::filesystem::path(sourcePath.toStdWString()), sourceTimeError);
    QVERIFY(!sourceTimeError);
    const auto symlinkRemove = SafeFileOps::removeVerified(
        std::filesystem::path(sourceLink.toStdWString()), QByteArray(32, '0'), 16, sourceTime);
    QVERIFY(!symlinkRemove.ok);
    QVERIFY(QFileInfo::exists(sourcePath));
    QCOMPARE(QDir(realDirectory).entryList(QDir::Files | QDir::NoDotAndDotDot).size(), 0);
}

void NativeCoreTests::atomicWriteCreatesNewFile() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString path = temporary.filePath(QStringLiteral("new-project.json"));
    const QByteArray content("{\"version\":1}");
    const auto result = SafeFileOps::writeNewAtomically(
        std::filesystem::path(path.toStdWString()), content);
    QVERIFY2(result.ok, result.message.c_str());
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), content);
    const auto overwrite = SafeFileOps::writeNewAtomically(
        std::filesystem::path(path.toStdWString()), QByteArray("changed"));
    QVERIFY(!overwrite.ok);
    QFile afterAttempt(path);
    QVERIFY(afterAttempt.open(QIODevice::ReadOnly));
    QCOMPARE(afterAttempt.readAll(), content);
    QCOMPARE(countSafeFileOpsTemporaryFiles(temporary.path()), 0);
}

void NativeCoreTests::atomicWriteConcurrentWritersNeverOverwrite() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString destination = temporary.filePath(QStringLiteral("single-winner.json"));
    const std::filesystem::path destinationPath(destination.toStdWString());

    constexpr std::size_t writerCount = 8;
    std::array<QByteArray, writerCount> payloads;
    std::array<FileOperationResult, writerCount> results{};
    std::vector<std::thread> writers;
    writers.reserve(writerCount);

    for (std::size_t i = 0; i < writerCount; ++i) {
        payloads[i] = QByteArray("writer-") + QByteArray::number(static_cast<qulonglong>(i));
        writers.emplace_back([&, i]() {
            results[i] = SafeFileOps::writeNewAtomically(destinationPath, payloads[i]);
        });
    }
    for (auto& writer : writers) writer.join();

    const auto successes = std::count_if(results.begin(), results.end(),
        [](const FileOperationResult& result) { return result.ok; });
    QCOMPARE(successes, 1);

    QFile file(destination);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray actual = file.readAll();
    const bool matchesWinner = std::any_of(payloads.begin(), payloads.end(),
        [&actual](const QByteArray& payload) { return payload == actual; });
    QVERIFY(matchesWinner);
}

void NativeCoreTests::verifiedCopyLocksSourceAgainstReplacement() {
#ifdef _WIN32
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString sourcePath = temporary.filePath(QStringLiteral("locked-source.bin"));
    const QString destinationPath = temporary.filePath(QStringLiteral("locked-copy.bin"));
    QVERIFY(writeTestBytes(sourcePath, QByteArray("source remains unchanged")));

    SafeFileOpsFaultContext context{
        SafeFileOpsFaultPoint::CopyAfterSourceLocked, 0, 1, sourcePath
    };
    FileOperationResult result;
    {
        ScopedSafeFileOpsFault fault(context);
        result = SafeFileOps::copyVerified(
            std::filesystem::path(sourcePath.toStdWString()),
            std::filesystem::path(destinationPath.toStdWString()));
    }

    QVERIFY(!result.ok);
    QVERIFY(context.probeAttempted);
    QVERIFY(context.probeBlocked);
    QVERIFY(QFileInfo::exists(sourcePath));
    QVERIFY(!QFileInfo::exists(destinationPath));
#else
    QSKIP("Windows handle-sharing semantics are tested on the native Windows runner.");
#endif
}

void NativeCoreTests::safeFileOpsInjectedFailuresDiscardTemporaryFiles() {
#if defined(_WIN32) && defined(IEP_ENABLE_TEST_HOOKS)
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QByteArray payload(2 * 1024 * 1024, 'F');

    const std::array<SafeFileOpsFaultPoint, 3> copyFaults{
        SafeFileOpsFaultPoint::CopyAfterTemporaryCreated,
        SafeFileOpsFaultPoint::CopyDuringWrite,
        SafeFileOpsFaultPoint::CopyBeforeCommit
    };
    int caseNumber = 0;
    for (const auto point : copyFaults) {
        const QString folder = temporary.filePath(QStringLiteral("copy-fault-%1").arg(caseNumber++));
        QVERIFY(QDir().mkpath(folder));
        const QString sourcePath = QDir(folder).filePath(QStringLiteral("source.bin"));
        const QString destinationPath = QDir(folder).filePath(QStringLiteral("destination.bin"));
        QVERIFY(writeTestBytes(sourcePath, payload));

        SafeFileOpsFaultContext context{point};
        FileOperationResult result;
        {
            ScopedSafeFileOpsFault fault(context);
            result = SafeFileOps::copyVerified(
                std::filesystem::path(sourcePath.toStdWString()),
                std::filesystem::path(destinationPath.toStdWString()));
        }
        QVERIFY(!result.ok);
        QVERIFY(QFileInfo::exists(sourcePath));
        QVERIFY(!QFileInfo::exists(destinationPath));
        QCOMPARE(countSafeFileOpsTemporaryFiles(folder), 0);
    }

    const QString writeFolder = temporary.filePath(QStringLiteral("write-fault"));
    QVERIFY(QDir().mkpath(writeFolder));
    const QString writePath = QDir(writeFolder).filePath(QStringLiteral("new.json"));
    SafeFileOpsFaultContext writeContext{SafeFileOpsFaultPoint::WriteBeforeCommit};
    FileOperationResult writeResult;
    {
        ScopedSafeFileOpsFault fault(writeContext);
        writeResult = SafeFileOps::writeNewAtomically(
            std::filesystem::path(writePath.toStdWString()), QByteArray("{\"safe\":true}"));
    }
    QVERIFY(!writeResult.ok);
    QVERIFY(!QFileInfo::exists(writePath));
    QCOMPARE(countSafeFileOpsTemporaryFiles(writeFolder), 0);

    const QString removeFolder = temporary.filePath(QStringLiteral("remove-fault"));
    QVERIFY(QDir().mkpath(removeFolder));
    const QString sourcePath = QDir(removeFolder).filePath(QStringLiteral("source.bin"));
    const QString copyPath = QDir(removeFolder).filePath(QStringLiteral("copy.bin"));
    QVERIFY(writeTestBytes(sourcePath, QByteArray("verified source")));
    const auto copied = SafeFileOps::copyVerified(
        std::filesystem::path(sourcePath.toStdWString()),
        std::filesystem::path(copyPath.toStdWString()));
    QVERIFY2(copied.ok, copied.message.c_str());

    SafeFileOpsFaultContext removeContext{SafeFileOpsFaultPoint::RemoveBeforeDelete};
    FileOperationResult removeResult;
    {
        ScopedSafeFileOpsFault fault(removeContext);
        removeResult = SafeFileOps::removeVerified(
            std::filesystem::path(sourcePath.toStdWString()),
            copied.sha256, copied.sizeBytes, copied.lastWriteTime);
    }
    QVERIFY(!removeResult.ok);
    QVERIFY(QFileInfo::exists(sourcePath));
    QVERIFY(QFileInfo::exists(copyPath));

    const auto destinationTime = std::filesystem::last_write_time(
        std::filesystem::path(copyPath.toStdWString()));
    SafeFileOpsFaultContext moveContext{SafeFileOpsFaultPoint::MoveBeforeSourceDelete};
    FileOperationResult moveResult;
    {
        ScopedSafeFileOpsFault fault(moveContext);
        moveResult = SafeFileOps::removeSourceAfterVerifiedCopy(
            std::filesystem::path(sourcePath.toStdWString()),
            std::filesystem::path(copyPath.toStdWString()),
            copied, destinationTime);
    }
    QVERIFY(!moveResult.ok);
    QVERIFY(QFileInfo::exists(sourcePath));
    QVERIFY(QFileInfo::exists(copyPath));
#else
    QSKIP("Deterministic SafeFileOps fault injection is exercised by the Windows native test target.");
#endif
}

void NativeCoreTests::verifiedMoveRejectsDestinationTamperingAndSourceReplacement() {
#ifdef _WIN32
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString sourcePath = temporary.filePath(QStringLiteral("original.bin"));
    const QString destinationPath = temporary.filePath(QStringLiteral("destination.bin"));
    const QString backupPath = temporary.filePath(QStringLiteral("original-preserved.bin"));
    const QByteArray original("same-size-original");
    QVERIFY(writeTestBytes(sourcePath, original));

    const auto source = std::filesystem::path(sourcePath.toStdWString());
    const auto destination = std::filesystem::path(destinationPath.toStdWString());
    const auto copied = SafeFileOps::copyVerified(source, destination);
    QVERIFY2(copied.ok, copied.message.c_str());
    const auto destinationTime = std::filesystem::last_write_time(destination);

    QVERIFY(writeTestBytes(destinationPath, QByteArray("same-size-tampered")));
    std::error_code error;
    std::filesystem::last_write_time(destination, destinationTime, error);
    QVERIFY(!error);

    const auto tamperedDestination = SafeFileOps::removeSourceAfterVerifiedCopy(
        source, destination, copied, destinationTime);
    QVERIFY(!tamperedDestination.ok);
    QVERIFY(QFileInfo::exists(sourcePath));

    QVERIFY(writeTestBytes(destinationPath, original));
    std::filesystem::last_write_time(destination, destinationTime, error);
    QVERIFY(!error);

    std::filesystem::rename(source, std::filesystem::path(backupPath.toStdWString()), error);
    QVERIFY(!error);
    QVERIFY(writeTestBytes(sourcePath, original));
    std::filesystem::last_write_time(source, copied.lastWriteTime, error);
    QVERIFY(!error);

    const auto replacedSource = SafeFileOps::removeSourceAfterVerifiedCopy(
        source, destination, copied, destinationTime);
    QVERIFY(!replacedSource.ok);
    QVERIFY(QFileInfo::exists(sourcePath));
    QVERIFY(QFileInfo::exists(backupPath));
    QVERIFY(QFileInfo::exists(destinationPath));
#else
    QSKIP("Stable Windows file IDs are validated on the native Windows runner.");
#endif
}

void NativeCoreTests::verifiedMoveDeletesOnlyWhenBothHandlesMatch() {
    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString sourcePath = temporary.filePath(QStringLiteral("move-source.bin"));
    const QString destinationPath = temporary.filePath(QStringLiteral("move-destination.bin"));
    const QByteArray payload("move transaction content");
    QVERIFY(writeTestBytes(sourcePath, payload));

    const auto source = std::filesystem::path(sourcePath.toStdWString());
    const auto destination = std::filesystem::path(destinationPath.toStdWString());
    const auto copied = SafeFileOps::copyVerified(source, destination);
    QVERIFY2(copied.ok, copied.message.c_str());
#ifdef _WIN32
    QVERIFY(copied.hasStableFileIdentity);
#endif

    const auto destinationTime = std::filesystem::last_write_time(destination);
    const auto removed = SafeFileOps::removeSourceAfterVerifiedCopy(
        source, destination, copied, destinationTime);
    QVERIFY2(removed.ok, removed.message.c_str());
    QVERIFY(!QFileInfo::exists(sourcePath));
    QVERIFY(QFileInfo::exists(destinationPath));

    QFile destinationFile(destinationPath);
    QVERIFY(destinationFile.open(QIODevice::ReadOnly));
    QCOMPARE(destinationFile.readAll(), payload);
}

QTEST_MAIN(NativeCoreTests)
#include "test_core.moc"
