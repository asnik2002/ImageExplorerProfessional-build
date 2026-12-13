#include "iep/core/Database.h"
#include "iep/app/AssetListModel.h"

#include <QDir>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdint>
#include <filesystem>
#include <utility>
#include <vector>

class CatalogBenchmarkTests final : public QObject {
    Q_OBJECT
private slots:
    void catalogPagesOneHundredThousandRows();
};

void CatalogBenchmarkTests::catalogPagesOneHundredThousandRows() {
    constexpr int rowCount = 100'000;
    constexpr int batchSize = 1'000;
    constexpr int pageSize = 1'000;

    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databaseFile = QDir(temporary.path()).filePath(QStringLiteral("catalog-100k.sqlite3"));
    const std::filesystem::path databasePath(databaseFile.toStdWString());

    iep::core::Database database(databasePath);
    QVERIFY2(database.open(), database.lastError().c_str());

    QElapsedTimer insertTimer;
    insertTimer.start();
    std::vector<iep::core::AssetRecord> batch;
    batch.reserve(batchSize);
    for (int i = 0; i < rowCount; ++i) {
        const QString name = QStringLiteral("%1.png").arg(i, 6, 10, QChar(u'0'));
        const std::string nameUtf8 = name.toStdString();

        iep::core::AssetRecord asset;
        asset.pathUtf8 = "C:/IEP-Benchmark/" + nameUtf8;
        asset.rootUtf8 = "C:/IEP-Benchmark";
        asset.nameUtf8 = nameUtf8;
        asset.extension = ".png";
        asset.size = 4096;
        asset.mtimeNs = i;
        asset.width = 128;
        asset.height = 128;
        asset.format = "png";
        batch.push_back(std::move(asset));

        if (static_cast<int>(batch.size()) >= batchSize) {
            QVERIFY2(database.upsertAssets(batch), database.lastError().c_str());
            batch.clear();
        }
    }
    if (!batch.empty()) {
        QVERIFY2(database.upsertAssets(batch), database.lastError().c_str());
    }
    const qint64 insertMs = insertTimer.elapsed();

    QCOMPARE(database.assetCount(), std::int64_t(rowCount));

    // The view's first request must remain bounded; it must not materialize all rows at startup.
    iep::app::AssetListModel model(&database, 500);
    model.reload();
    QCOMPARE(model.rowCount(), 500);
    QVERIFY(model.canFetchMore(QModelIndex()));

    QElapsedTimer queryTimer;
    queryTimer.start();
    std::int64_t lastId = 0;
    std::uint64_t visited = 0;
    std::uint64_t pages = 0;
    while (true) {
        const auto page = database.listAssetsAfterId(lastId, pageSize);
        if (page.empty()) break;
        lastId = page.back().id;
        visited += static_cast<std::uint64_t>(page.size());
        ++pages;
        QVERIFY(page.size() <= static_cast<std::size_t>(pageSize));
    }
    const qint64 queryMs = queryTimer.elapsed();

    QCOMPARE(visited, std::uint64_t(rowCount));
    QCOMPARE(pages, std::uint64_t(rowCount / pageSize));
    qInfo().noquote() << QStringLiteral(
        "IEP_CATALOG_BENCHMARK rows=%1 batch_size=%2 page_size=%3 pages=%4 insert_ms=%5 query_ms=%6 initial_model_rows=%7")
        .arg(rowCount).arg(batchSize).arg(pageSize).arg(pages).arg(insertMs).arg(queryMs).arg(model.rowCount());
}

QTEST_GUILESS_MAIN(CatalogBenchmarkTests)
#include "test_catalog_benchmark.moc"
