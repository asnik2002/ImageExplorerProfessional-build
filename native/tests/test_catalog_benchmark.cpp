#include "iep/core/Database.h"
#include "iep/app/AssetListModel.h"

#include <QDir>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QtTest>
#include <sqlite3.h>

#include <cstdint>
#include <filesystem>
#include <string>

class CatalogBenchmarkTests final : public QObject {
    Q_OBJECT
private slots:
    void catalogPagesOneHundredThousandRows();
};

void CatalogBenchmarkTests::catalogPagesOneHundredThousandRows() {
    constexpr int rowCount = 100'000;
    constexpr int pageSize = 1'000;

    QTemporaryDir temporary;
    QVERIFY(temporary.isValid());
    const QString databaseFile = QDir(temporary.path()).filePath(QStringLiteral("catalog-100k.sqlite3"));
    const std::filesystem::path databasePath(databaseFile.toStdWString());

    iep::core::Database database(databasePath);
    QVERIFY2(database.open(), database.lastError().c_str());

    const auto encodedPath = databasePath.u8string();
    const std::string filename(reinterpret_cast<const char*>(encodedPath.data()), encodedPath.size());
    sqlite3* writer = nullptr;
    QCOMPARE(sqlite3_open(filename.c_str(), &writer), SQLITE_OK);
    sqlite3_busy_timeout(writer, 10000);

    char* error = nullptr;
    const int beginResult = sqlite3_exec(writer, "BEGIN IMMEDIATE;", nullptr, nullptr, &error);
    if (error != nullptr) sqlite3_free(error);
    error = nullptr;
    QCOMPARE(beginResult, SQLITE_OK);

    const char* insertSql =
        "INSERT INTO assets(path,root,name,extension,size,mtime_ns,width,height,format,status) "
        "VALUES(?,?,?,?,?,?,?,?,?,'ok');";
    sqlite3_stmt* insert = nullptr;
    QCOMPARE(sqlite3_prepare_v2(writer, insertSql, -1, &insert, nullptr), SQLITE_OK);

    bool insertOk = true;
    for (int i = 0; i < rowCount; ++i) {
        const QString name = QStringLiteral("%1.png").arg(i, 6, 10, QChar(u'0'));
        const QByteArray nameUtf8 = name.toUtf8();
        const QByteArray pathUtf8 = QByteArray("C:/IEP-Benchmark/") + nameUtf8;

        insertOk =
            sqlite3_bind_text(insert, 1, pathUtf8.constData(), static_cast<int>(pathUtf8.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
            sqlite3_bind_text(insert, 2, "C:/IEP-Benchmark", -1, SQLITE_STATIC) == SQLITE_OK &&
            sqlite3_bind_text(insert, 3, nameUtf8.constData(), static_cast<int>(nameUtf8.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
            sqlite3_bind_text(insert, 4, ".png", -1, SQLITE_STATIC) == SQLITE_OK &&
            sqlite3_bind_int64(insert, 5, 4096) == SQLITE_OK &&
            sqlite3_bind_int64(insert, 6, i) == SQLITE_OK &&
            sqlite3_bind_int(insert, 7, 128) == SQLITE_OK &&
            sqlite3_bind_int(insert, 8, 128) == SQLITE_OK &&
            sqlite3_bind_text(insert, 9, "png", -1, SQLITE_STATIC) == SQLITE_OK;
        if (!insertOk || sqlite3_step(insert) != SQLITE_DONE) {
            insertOk = false;
            break;
        }
        sqlite3_reset(insert);
        sqlite3_clear_bindings(insert);
    }
    sqlite3_finalize(insert);
    if (insertOk) {
        const int commitResult = sqlite3_exec(writer, "COMMIT;", nullptr, nullptr, &error);
        if (error != nullptr) sqlite3_free(error);
        error = nullptr;
        insertOk = commitResult == SQLITE_OK;
    } else {
        (void)sqlite3_exec(writer, "ROLLBACK;", nullptr, nullptr, nullptr);
    }
    sqlite3_close(writer);
    QVERIFY2(insertOk, "Bulk insertion of the 100,000-row benchmark dataset failed.");

    QCOMPARE(database.assetCount(), std::int64_t(rowCount));

    // The view's first request must remain bounded; it must not materialize all rows at startup.
    iep::app::AssetListModel model(&database, 500);
    model.reload();
    QCOMPARE(model.rowCount(), 500);
    QVERIFY(model.canFetchMore(QModelIndex()));

    QElapsedTimer timer;
    timer.start();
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
    const qint64 elapsedMs = timer.elapsed();

    QCOMPARE(visited, std::uint64_t(rowCount));
    QCOMPARE(pages, std::uint64_t(rowCount / pageSize));
    qInfo().noquote() << QStringLiteral(
        "IEP_CATALOG_BENCHMARK rows=%1 page_size=%2 pages=%3 query_ms=%4 initial_model_rows=%5")
        .arg(rowCount).arg(pageSize).arg(pages).arg(elapsedMs).arg(model.rowCount());
}

QTEST_GUILESS_MAIN(CatalogBenchmarkTests)
#include "test_catalog_benchmark.moc"
