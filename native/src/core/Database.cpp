#include "iep/core/Database.h"
#include <sqlite3.h>
#include <QRegularExpression>
#include <QStringList>
#ifdef _WIN32
#include <windows.h>
#endif
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <system_error>

namespace iep::core {
namespace {
std::string pathUtf8(const std::filesystem::path& path) {
#ifdef _WIN32
    const auto wide = path.native();
    const int required = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (required <= 1) return {};
    std::string result(static_cast<std::size_t>(required), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, result.data(), required, nullptr, nullptr);
    result.pop_back();
    return result;
#else
    const auto value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
#endif
}
std::string timestamp() {
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    std::ostringstream stream;
    stream << std::put_time(&local, "%Y%m%d_%H%M%S");
    return stream.str();
}
std::string columnText(sqlite3_stmt* statement, int column) {
    const auto* value = sqlite3_column_text(statement, column);
    return value ? reinterpret_cast<const char*>(value) : "";
}
std::string escapeFtsPhrase(const std::string& query) {
    std::string phrase = "\"";
    phrase.reserve(query.size() + 2);
    for (const char value : query) {
        if (value == '\"') phrase += "\"\"";
        else phrase += value;
    }
    phrase += "\"";
    return phrase;
}
std::string ftsAndExpression(const std::string& query) {
    const QString text = QString::fromUtf8(query.data(), static_cast<qsizetype>(query.size()));
    const QRegularExpression tokenPattern(QStringLiteral("[\\p{L}\\p{N}_]+"));
    auto matches = tokenPattern.globalMatch(text);
    QStringList terms;
    while (matches.hasNext()) {
        const QString token = matches.next().captured();
        if (token.isEmpty()) continue;
        QString escaped = token;
        escaped.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        terms.push_back(QStringLiteral("\"") + escaped + QStringLiteral("\"*"));
    }
    return terms.join(QStringLiteral(" AND ")).toUtf8().toStdString();
}
} // namespace

Database::Database(std::filesystem::path databasePath) : databasePath_(std::move(databasePath)) {}
Database::~Database() { close(); }
void Database::setError(std::string message) { lastError_ = std::move(message); }

bool Database::execute(const char* sql) {
    char* errorMessage = nullptr;
    const int result = sqlite3_exec(db_, sql, nullptr, nullptr, &errorMessage);
    if (result != SQLITE_OK) {
        setError(errorMessage ? errorMessage : sqlite3_errmsg(db_));
        sqlite3_free(errorMessage);
        return false;
    }
    return true;
}

bool Database::open() {
    std::scoped_lock lock(mutex_);
    if (db_ != nullptr) return true;

    std::error_code error;
    if (!databasePath_.parent_path().empty()) {
        std::filesystem::create_directories(databasePath_.parent_path(), error);
        if (error) {
            setError("Cannot create database directory: " + error.message());
            return false;
        }
    }

    const std::string filename = pathUtf8(databasePath_);
    if (filename.empty()) {
        setError("Database path is empty or cannot be converted to UTF-8.");
        return false;
    }
    const int result = sqlite3_open_v2(filename.c_str(), &db_,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
    if (result != SQLITE_OK) {
        setError(db_ ? sqlite3_errmsg(db_) : "SQLite open failed.");
        if (db_ != nullptr) { sqlite3_close(db_); db_ = nullptr; }
        return false;
    }
    const auto failOpen = [this]() {
        if (db_ != nullptr) {
            sqlite3_close_v2(db_);
            db_ = nullptr;
        }
        return false;
    };

    sqlite3_busy_timeout(db_, 10000);
    if (!execute("PRAGMA foreign_keys=ON;") ||
        !execute("PRAGMA journal_mode=WAL;") ||
        !execute("PRAGMA synchronous=NORMAL;")) return failOpen();

    lastError_.clear();
    const int currentVersion = userVersion();
    if (!lastError_.empty()) return failOpen();
    if (currentVersion > 5) { setError("Catalogue schema is newer than this application supports."); return failOpen(); }
    if (!backupBeforeMigration(currentVersion)) return failOpen();
    if (!initializeSchema()) return failOpen();
    return true;
}

void Database::close() noexcept {
    std::scoped_lock lock(mutex_);
    if (db_ != nullptr) {
        sqlite3_close_v2(db_);
        db_ = nullptr;
    }
}
bool Database::isOpen() const noexcept { return db_ != nullptr; }

int Database::userVersion() {
    if (db_ == nullptr) return 0;
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, "PRAGMA user_version;", -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return 0;
    }
    int version = 0;
    const int stepResult = sqlite3_step(statement);
    if (stepResult == SQLITE_ROW) version = sqlite3_column_int(statement, 0);
    else setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return version;
}

bool Database::backupBeforeMigration(int currentVersion) {
    if (currentVersion >= 5) return true;
    std::error_code error;
    const bool databaseExists = std::filesystem::exists(databasePath_, error);
    if (error) {
        setError("Cannot inspect the existing database before migration: " + error.message());
        return false;
    }
    if (!databaseExists) return true;

    const auto size = std::filesystem::file_size(databasePath_, error);
    if (error) {
        setError("Cannot read the existing database size; migration was blocked.");
        return false;
    }
    if (size == 0) return true;

    std::filesystem::path backupPath = databasePath_;
    const std::string backupStamp = timestamp();
    backupPath += ".pre_cpp20_" + backupStamp + ".bak";
    for (unsigned suffix = 1; std::filesystem::exists(backupPath, error) && !error; ++suffix) {
        backupPath = databasePath_;
        backupPath += ".pre_cpp20_" + backupStamp + "_" + std::to_string(suffix) + ".bak";
    }
    if (error) {
        setError("Cannot check whether the pre-migration backup path already exists.");
        return false;
    }
    sqlite3* destination = nullptr;
    const std::string backupName = pathUtf8(backupPath);
    if (sqlite3_open_v2(backupName.c_str(), &destination,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
        setError(destination ? sqlite3_errmsg(destination) : "Cannot create pre-migration backup.");
        if (destination) sqlite3_close(destination);
        return false;
    }

    sqlite3_backup* backup = sqlite3_backup_init(destination, "main", db_, "main");
    if (backup == nullptr) {
        setError(sqlite3_errmsg(destination));
        sqlite3_close(destination);
        return false;
    }

    int result = SQLITE_OK;
    int retries = 0;
    while (true) {
        result = sqlite3_backup_step(backup, 256);
        if (result == SQLITE_DONE) break;
        if (result == SQLITE_OK) continue;
        if ((result == SQLITE_BUSY || result == SQLITE_LOCKED) && retries++ < 500) {
            sqlite3_sleep(10);
            continue;
        }
        break;
    }
    const int finishResult = sqlite3_backup_finish(backup);
    const int closeResult = sqlite3_close(destination);
    if (result != SQLITE_DONE || finishResult != SQLITE_OK || closeResult != SQLITE_OK) {
        std::filesystem::remove(backupPath, error);
        setError("Pre-migration SQLite backup failed; migration was blocked.");
        return false;
    }
    return true;
}

bool Database::ensureColumn(const char* table, const char* column, const char* declaration) {
    const std::string pragma = std::string("PRAGMA table_info(") + table + ");";
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, pragma.c_str(), -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return false;
    }
    bool found = false;
    while (sqlite3_step(statement) == SQLITE_ROW) {
        if (columnText(statement, 1) == column) { found = true; break; }
    }
    sqlite3_finalize(statement);
    if (found) return true;
    const std::string alter = std::string("ALTER TABLE ") + table + " ADD COLUMN " +
                              column + " " + declaration + ";";
    return execute(alter.c_str());
}

bool Database::initializeSchema() {
    bool recognitionFtsExists = false;
    bool assetCatalogFtsExists = false;
    bool annotationFtsExists = false;
    sqlite3_stmt* ftsCheck = nullptr;
    const char* ftsCheckSql =
        "SELECT name FROM sqlite_master WHERE type='table' "
        "AND name IN ('recognition_fts','asset_catalog_fts','annotation_fts');";
    if (sqlite3_prepare_v2(db_, ftsCheckSql, -1, &ftsCheck, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return false;
    }
    int ftsStep = SQLITE_OK;
    while ((ftsStep = sqlite3_step(ftsCheck)) == SQLITE_ROW) {
        const std::string name = columnText(ftsCheck, 0);
        if (name == "recognition_fts") recognitionFtsExists = true;
        else if (name == "asset_catalog_fts") assetCatalogFtsExists = true;
        else if (name == "annotation_fts") annotationFtsExists = true;
    }
    if (ftsStep != SQLITE_DONE) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(ftsCheck);
    if (!lastError_.empty()) return false;

    if (!execute("BEGIN IMMEDIATE;")) return false;
    const char* schema = R"SQL(
        CREATE TABLE IF NOT EXISTS assets (
            id INTEGER PRIMARY KEY AUTOINCREMENT, path TEXT NOT NULL,
            root TEXT NOT NULL DEFAULT '', name TEXT NOT NULL DEFAULT '',
            extension TEXT NOT NULL DEFAULT '', size INTEGER NOT NULL DEFAULT 0,
            mtime_ns INTEGER NOT NULL DEFAULT 0, width INTEGER NOT NULL DEFAULT 0,
            height INTEGER NOT NULL DEFAULT 0, format TEXT NOT NULL DEFAULT '',
            mode TEXT NOT NULL DEFAULT '', frames INTEGER NOT NULL DEFAULT 1,
            bit_depth INTEGER NOT NULL DEFAULT 0, sha256 TEXT, phash TEXT, dhash TEXT,
            metadata_json TEXT NOT NULL DEFAULT '{}', status TEXT NOT NULL DEFAULT 'ok', error TEXT
        );
        CREATE TABLE IF NOT EXISTS app_settings (key TEXT PRIMARY KEY, value TEXT NOT NULL);
        CREATE TABLE IF NOT EXISTS scan_runs (
            id INTEGER PRIMARY KEY AUTOINCREMENT, root TEXT NOT NULL,
            started_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, completed_at TEXT,
            files_seen INTEGER NOT NULL DEFAULT 0, files_indexed INTEGER NOT NULL DEFAULT 0,
            errors INTEGER NOT NULL DEFAULT 0, status TEXT NOT NULL DEFAULT 'running'
        );
        CREATE TABLE IF NOT EXISTS recognition_results (
            id INTEGER PRIMARY KEY AUTOINCREMENT, asset_id INTEGER NOT NULL,
            source_mtime_ns INTEGER NOT NULL DEFAULT 0, engine TEXT NOT NULL DEFAULT 'Tesseract',
            language TEXT NOT NULL DEFAULT '', options_json TEXT NOT NULL DEFAULT '{}',
            text TEXT NOT NULL DEFAULT '', metrics_json TEXT NOT NULL DEFAULT '{}',
            created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
            FOREIGN KEY(asset_id) REFERENCES assets(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS recognition_regions (
            id INTEGER PRIMARY KEY AUTOINCREMENT, result_id INTEGER NOT NULL,
            ordinal INTEGER NOT NULL DEFAULT 0, text TEXT NOT NULL DEFAULT '',
            confidence REAL NOT NULL DEFAULT 0, left_px INTEGER NOT NULL DEFAULT 0,
            top_px INTEGER NOT NULL DEFAULT 0, width_px INTEGER NOT NULL DEFAULT 0,
            height_px INTEGER NOT NULL DEFAULT 0, block_num INTEGER NOT NULL DEFAULT 0,
            par_num INTEGER NOT NULL DEFAULT 0, line_num INTEGER NOT NULL DEFAULT 0,
            word_num INTEGER NOT NULL DEFAULT 0,
            FOREIGN KEY(result_id) REFERENCES recognition_results(id) ON DELETE CASCADE
        );
        CREATE TABLE IF NOT EXISTS asset_annotations (
            asset_id INTEGER PRIMARY KEY, favorite INTEGER NOT NULL DEFAULT 0,
            rating INTEGER, color_label TEXT NOT NULL DEFAULT '',
            tags_json TEXT NOT NULL DEFAULT '[]', albums_json TEXT NOT NULL DEFAULT '[]',
            updated_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
            FOREIGN KEY(asset_id) REFERENCES assets(id) ON DELETE CASCADE
        );
        CREATE VIRTUAL TABLE IF NOT EXISTS recognition_fts USING fts5(
            text, content='recognition_results', content_rowid='id', tokenize='unicode61'
        );
        CREATE TRIGGER IF NOT EXISTS recognition_results_ai AFTER INSERT ON recognition_results BEGIN
            INSERT INTO recognition_fts(rowid, text) VALUES (new.id, new.text);
        END;
        CREATE TRIGGER IF NOT EXISTS recognition_results_ad AFTER DELETE ON recognition_results BEGIN
            INSERT INTO recognition_fts(recognition_fts, rowid, text)
            VALUES ('delete', old.id, old.text);
        END;
        CREATE TRIGGER IF NOT EXISTS recognition_results_au AFTER UPDATE ON recognition_results BEGIN
            INSERT INTO recognition_fts(recognition_fts, rowid, text)
            VALUES ('delete', old.id, old.text);
            INSERT INTO recognition_fts(rowid, text) VALUES (new.id, new.text);
        END;
    )SQL";
    if (!execute(schema)) { (void)execute("ROLLBACK;"); return false; }

    const struct { const char* name; const char* declaration; } columns[] = {
        {"root", "TEXT NOT NULL DEFAULT ''"}, {"name", "TEXT NOT NULL DEFAULT ''"},
        {"extension", "TEXT NOT NULL DEFAULT ''"}, {"size", "INTEGER NOT NULL DEFAULT 0"},
        {"mtime_ns", "INTEGER NOT NULL DEFAULT 0"}, {"width", "INTEGER NOT NULL DEFAULT 0"},
        {"height", "INTEGER NOT NULL DEFAULT 0"}, {"format", "TEXT NOT NULL DEFAULT ''"},
        {"mode", "TEXT NOT NULL DEFAULT ''"}, {"frames", "INTEGER NOT NULL DEFAULT 1"},
        {"bit_depth", "INTEGER NOT NULL DEFAULT 0"}, {"sha256", "TEXT"},
        {"phash", "TEXT"}, {"dhash", "TEXT"}, {"metadata_json", "TEXT NOT NULL DEFAULT '{}'"},
        {"status", "TEXT NOT NULL DEFAULT 'ok'"}, {"error", "TEXT"}
    };
    for (const auto& column : columns) {
        if (!ensureColumn("assets", column.name, column.declaration)) {
            (void)execute("ROLLBACK;");
            return false;
        }
    }

    if (!ensureColumn("recognition_results", "page_index", "INTEGER NOT NULL DEFAULT 0")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!execute("CREATE TRIGGER IF NOT EXISTS assets_ocr_size_changed AFTER UPDATE OF size ON assets "
                 "WHEN old.size<>new.size BEGIN DELETE FROM recognition_results WHERE asset_id=new.id; END;")) {
        (void)execute("ROLLBACK;"); return false;
    }
    if (!execute("CREATE TRIGGER IF NOT EXISTS assets_ocr_hash_changed AFTER UPDATE OF sha256 ON assets "
                 "WHEN old.sha256 IS NOT NULL AND length(old.sha256)=64 AND new.sha256 IS NOT NULL "
                 "AND lower(old.sha256)<>lower(new.sha256) "
                 "BEGIN DELETE FROM recognition_results WHERE asset_id=new.id; END;")) {
        (void)execute("ROLLBACK;"); return false;
    }
    const char* catalogFtsSchema = R"SQL(
        CREATE VIRTUAL TABLE IF NOT EXISTS asset_catalog_fts USING fts5(
            name, path, content='assets', content_rowid='id', tokenize='unicode61'
        );
        CREATE VIRTUAL TABLE IF NOT EXISTS annotation_fts USING fts5(
            tags_json, content='asset_annotations', content_rowid='asset_id', tokenize='unicode61'
        );
        CREATE TRIGGER IF NOT EXISTS assets_catalog_ai AFTER INSERT ON assets BEGIN
            INSERT INTO asset_catalog_fts(rowid,name,path) VALUES (new.id,new.name,new.path);
        END;
        CREATE TRIGGER IF NOT EXISTS assets_catalog_ad AFTER DELETE ON assets BEGIN
            INSERT INTO asset_catalog_fts(asset_catalog_fts,rowid,name,path)
            VALUES ('delete',old.id,old.name,old.path);
        END;
        CREATE TRIGGER IF NOT EXISTS assets_catalog_au AFTER UPDATE OF name,path ON assets BEGIN
            INSERT INTO asset_catalog_fts(asset_catalog_fts,rowid,name,path)
            VALUES ('delete',old.id,old.name,old.path);
            INSERT INTO asset_catalog_fts(rowid,name,path) VALUES (new.id,new.name,new.path);
        END;
        CREATE TRIGGER IF NOT EXISTS annotations_fts_ai AFTER INSERT ON asset_annotations BEGIN
            INSERT INTO annotation_fts(rowid,tags_json) VALUES (new.asset_id,new.tags_json);
        END;
        CREATE TRIGGER IF NOT EXISTS annotations_fts_ad AFTER DELETE ON asset_annotations BEGIN
            INSERT INTO annotation_fts(annotation_fts,rowid,tags_json)
            VALUES ('delete',old.asset_id,old.tags_json);
        END;
        CREATE TRIGGER IF NOT EXISTS annotations_fts_au AFTER UPDATE OF tags_json ON asset_annotations BEGIN
            INSERT INTO annotation_fts(annotation_fts,rowid,tags_json)
            VALUES ('delete',old.asset_id,old.tags_json);
            INSERT INTO annotation_fts(rowid,tags_json) VALUES (new.asset_id,new.tags_json);
        END;
    )SQL";
    if (!execute(catalogFtsSchema)) {
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!recognitionFtsExists &&
        !execute("INSERT INTO recognition_fts(recognition_fts) VALUES('rebuild');")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!assetCatalogFtsExists &&
        !execute("INSERT INTO asset_catalog_fts(asset_catalog_fts) VALUES('rebuild');")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!annotationFtsExists &&
        !execute("INSERT INTO annotation_fts(annotation_fts) VALUES('rebuild');")) {
        (void)execute("ROLLBACK;");
        return false;
    }

    const char* indexes = R"SQL(
        CREATE UNIQUE INDEX IF NOT EXISTS idx_assets_path_unique ON assets(path);
        CREATE INDEX IF NOT EXISTS idx_assets_sha256 ON assets(sha256);
        CREATE INDEX IF NOT EXISTS idx_assets_mtime ON assets(mtime_ns);
        CREATE INDEX IF NOT EXISTS idx_assets_status_id ON assets(status,id);
        CREATE INDEX IF NOT EXISTS idx_assets_root_id ON assets(root,id);
        CREATE INDEX IF NOT EXISTS idx_asset_annotations_rating_favorite
            ON asset_annotations(rating,favorite,asset_id);
        CREATE INDEX IF NOT EXISTS idx_recognition_asset_mtime
            ON recognition_results(asset_id, source_mtime_ns, language);
        CREATE INDEX IF NOT EXISTS idx_recognition_regions_result
            ON recognition_regions(result_id, ordinal);
    )SQL";
    if (!execute(indexes) || !execute("PRAGMA user_version=5;") || !execute("COMMIT;")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    return true;
}

bool Database::upsertAsset(const AssetRecord& asset) {
    const std::vector<AssetRecord> single{asset};
    return upsertAssets(single);
}

bool Database::upsertAssets(const std::vector<AssetRecord>& assets) {
    if (assets.empty()) return true;

    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) { setError("Database is not open."); return false; }
    if (!execute("BEGIN IMMEDIATE;")) return false;

    const char* sql = R"SQL(
        INSERT INTO assets (path,root,name,extension,size,mtime_ns,width,height,format,mode,
                            frames,bit_depth,sha256,phash,dhash,metadata_json,status,error)
        VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)
        ON CONFLICT(path) DO UPDATE SET
            root=excluded.root, name=excluded.name, extension=excluded.extension,
            size=excluded.size, mtime_ns=excluded.mtime_ns, width=excluded.width,
            height=excluded.height, format=excluded.format, mode=excluded.mode,
            frames=excluded.frames, bit_depth=excluded.bit_depth,
            sha256=CASE WHEN (excluded.mtime_ns!=assets.mtime_ns OR excluded.size!=assets.size) THEN excluded.sha256 ELSE COALESCE(excluded.sha256,assets.sha256) END,
            phash=CASE WHEN (excluded.mtime_ns!=assets.mtime_ns OR excluded.size!=assets.size) THEN excluded.phash ELSE COALESCE(excluded.phash,assets.phash) END,
            dhash=CASE WHEN (excluded.mtime_ns!=assets.mtime_ns OR excluded.size!=assets.size) THEN excluded.dhash ELSE COALESCE(excluded.dhash,assets.dhash) END,
            metadata_json=excluded.metadata_json, status=excluded.status, error=excluded.error;
    )SQL";

    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        (void)execute("ROLLBACK;");
        return false;
    }

    const auto bindText = [statement](int index, const std::string& value) {
        return sqlite3_bind_text(statement, index, value.c_str(),
                                 static_cast<int>(value.size()), SQLITE_TRANSIENT);
    };
    const auto bindOptionalText = [statement](int index, const std::string& value) {
        if (value.empty()) return sqlite3_bind_null(statement, index);
        return sqlite3_bind_text(statement, index, value.c_str(),
                                 static_cast<int>(value.size()), SQLITE_TRANSIENT);
    };

    bool ok = true;
    for (const auto& asset : assets) {
        if (sqlite3_reset(statement) != SQLITE_OK ||
            sqlite3_clear_bindings(statement) != SQLITE_OK) {
            setError(sqlite3_errmsg(db_));
            ok = false;
            break;
        }

        ok =
            bindText(1, asset.pathUtf8) == SQLITE_OK && bindText(2, asset.rootUtf8) == SQLITE_OK &&
            bindText(3, asset.nameUtf8) == SQLITE_OK && bindText(4, asset.extension) == SQLITE_OK &&
            sqlite3_bind_int64(statement, 5, asset.size) == SQLITE_OK &&
            sqlite3_bind_int64(statement, 6, asset.mtimeNs) == SQLITE_OK &&
            sqlite3_bind_int(statement, 7, asset.width) == SQLITE_OK &&
            sqlite3_bind_int(statement, 8, asset.height) == SQLITE_OK &&
            bindText(9, asset.format) == SQLITE_OK && bindText(10, asset.mode) == SQLITE_OK &&
            sqlite3_bind_int(statement, 11, asset.frames) == SQLITE_OK &&
            sqlite3_bind_int(statement, 12, asset.bitDepth) == SQLITE_OK &&
            bindOptionalText(13, asset.sha256) == SQLITE_OK &&
            bindOptionalText(14, asset.phash) == SQLITE_OK &&
            bindOptionalText(15, asset.dhash) == SQLITE_OK &&
            bindText(16, asset.metadataJson) == SQLITE_OK &&
            bindText(17, asset.status) == SQLITE_OK && bindText(18, asset.error) == SQLITE_OK;

        if (ok && sqlite3_step(statement) != SQLITE_DONE) ok = false;
        if (!ok) {
            setError(sqlite3_errmsg(db_));
            break;
        }
    }

    sqlite3_finalize(statement);
    if (!ok) {
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!execute("COMMIT;")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    lastError_.clear();
    return true;
}

bool Database::saveRecognition(
    std::int64_t assetId,
    std::int64_t sourceMtimeNs,
    const std::string& engine,
    const std::string& language,
    const std::string& optionsJson,
    const std::string& text,
    const std::string& metricsJson,
    const std::vector<RecognitionRegionRecord>& regions, int page
) {
    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) { setError("Database is not open."); return false; }
    if (page < 0 || assetId <= 0 || sourceMtimeNs < 0 || engine.empty() || language.empty()) {
        setError("Recognition result requires a valid asset, source timestamp, engine and language.");
        return false;
    }
    if (text.size() > 8u * 1024u * 1024u || optionsJson.size() > 65536u ||
        metricsJson.size() > 65536u || regions.size() > 200000u) {
        setError("Recognition payload exceeds the configured storage limits.");
        return false;
    }
    for (const auto& region : regions) {
        if (region.ordinal < 0 || !std::isfinite(region.confidence) ||
            region.confidence < 0.0 || region.confidence > 100.0 ||
            region.leftPx < 0 || region.topPx < 0 ||
            region.widthPx < 0 || region.heightPx < 0) {
            setError("Recognition payload contains an invalid word region.");
            return false;
        }
    }
    if (!execute("BEGIN IMMEDIATE;")) return false;

    sqlite3_stmt* assetStatement = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT mtime_ns FROM assets WHERE id=?;", -1,
                           &assetStatement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        (void)execute("ROLLBACK;");
        return false;
    }
    const bool assetBound = sqlite3_bind_int64(assetStatement, 1, assetId) == SQLITE_OK;
    const int assetStep = assetBound ? sqlite3_step(assetStatement) : SQLITE_ERROR;
    const bool assetMatches = assetStep == SQLITE_ROW &&
        sqlite3_column_int64(assetStatement, 0) == sourceMtimeNs;
    if (!assetMatches) {
        setError(assetStep == SQLITE_ROW
            ? "The image changed since it was indexed; refresh the library before saving OCR."
            : "The indexed image no longer exists.");
        sqlite3_finalize(assetStatement);
        (void)execute("ROLLBACK;");
        return false;
    }
    sqlite3_finalize(assetStatement);

    sqlite3_stmt* statement = nullptr;
    const char* deleteSql =
        "DELETE FROM recognition_results WHERE asset_id=? AND language=? AND (page_index=? OR source_mtime_ns<>?);";
    if (sqlite3_prepare_v2(db_, deleteSql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        (void)execute("ROLLBACK;");
        return false;
    }
    bool ok =
        sqlite3_bind_int64(statement, 1, assetId) == SQLITE_OK &&
        sqlite3_bind_text(statement, 2, language.c_str(), static_cast<int>(language.size()),
                          SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_int(statement, 3, page) == SQLITE_OK &&
        sqlite3_bind_int64(statement, 4, sourceMtimeNs) == SQLITE_OK;
    if (ok && sqlite3_step(statement) != SQLITE_DONE) ok = false;
    if (!ok) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    if (!ok) {
        (void)execute("ROLLBACK;");
        return false;
    }

    const char* insertSql =
        "INSERT INTO recognition_results(asset_id,source_mtime_ns,engine,language,options_json,text,metrics_json,page_index) "
        "VALUES(?,?,?,?,?,?,?,?);";
    statement = nullptr;
    if (sqlite3_prepare_v2(db_, insertSql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        (void)execute("ROLLBACK;");
        return false;
    }
    ok =
        sqlite3_bind_int64(statement, 1, assetId) == SQLITE_OK &&
        sqlite3_bind_int64(statement, 2, sourceMtimeNs) == SQLITE_OK &&
        sqlite3_bind_text(statement, 3, engine.c_str(), static_cast<int>(engine.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 4, language.c_str(), static_cast<int>(language.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 5, optionsJson.c_str(), static_cast<int>(optionsJson.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 6, text.c_str(), static_cast<int>(text.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 7, metricsJson.c_str(), static_cast<int>(metricsJson.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_int(statement, 8, page) == SQLITE_OK;
    if (ok && sqlite3_step(statement) != SQLITE_DONE) ok = false;
    if (!ok) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    if (!ok) {
        (void)execute("ROLLBACK;");
        return false;
    }

    const std::int64_t resultId = sqlite3_last_insert_rowid(db_);
    const char* regionSql =
        "INSERT INTO recognition_regions(result_id,ordinal,text,confidence,left_px,top_px,width_px,height_px,"
        "block_num,par_num,line_num,word_num) VALUES(?,?,?,?,?,?,?,?,?,?,?,?);";
    statement = nullptr;
    if (!regions.empty() &&
        sqlite3_prepare_v2(db_, regionSql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        (void)execute("ROLLBACK;");
        return false;
    }

    for (const auto& region : regions) {
        if (sqlite3_reset(statement) != SQLITE_OK || sqlite3_clear_bindings(statement) != SQLITE_OK) {
            setError(sqlite3_errmsg(db_));
            ok = false;
            break;
        }
        ok =
            sqlite3_bind_int64(statement, 1, resultId) == SQLITE_OK &&
            sqlite3_bind_int(statement, 2, region.ordinal) == SQLITE_OK &&
            sqlite3_bind_text(statement, 3, region.text.c_str(), static_cast<int>(region.text.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
            sqlite3_bind_double(statement, 4, region.confidence) == SQLITE_OK &&
            sqlite3_bind_int(statement, 5, region.leftPx) == SQLITE_OK &&
            sqlite3_bind_int(statement, 6, region.topPx) == SQLITE_OK &&
            sqlite3_bind_int(statement, 7, region.widthPx) == SQLITE_OK &&
            sqlite3_bind_int(statement, 8, region.heightPx) == SQLITE_OK &&
            sqlite3_bind_int(statement, 9, region.blockNum) == SQLITE_OK &&
            sqlite3_bind_int(statement, 10, region.parNum) == SQLITE_OK &&
            sqlite3_bind_int(statement, 11, region.lineNum) == SQLITE_OK &&
            sqlite3_bind_int(statement, 12, region.wordNum) == SQLITE_OK;
        if (ok && sqlite3_step(statement) != SQLITE_DONE) ok = false;
        if (!ok) {
            setError(sqlite3_errmsg(db_));
            break;
        }
    }
    if (statement != nullptr) sqlite3_finalize(statement);
    if (!ok) {
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!execute("COMMIT;")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    lastError_.clear();
    return true;
}

std::vector<RecognitionSearchResult> Database::searchRecognition(
    const std::string& query, int limit
) {
    std::scoped_lock lock(mutex_);
    std::vector<RecognitionSearchResult> results;
    if (db_ == nullptr) { setError("Database is not open."); return results; }
    lastError_.clear();
    if (query.empty()) return results;
    if (query.find('\0') != std::string::npos) {
        setError("OCR search query contains a null character.");
        return results;
    }
    if (query.size() > 4096) {
        setError("OCR search query exceeds the 4096-byte limit.");
        return results;
    }

    const std::string phrase = escapeFtsPhrase(query);
    sqlite3_stmt* statement = nullptr;
    const char* sql = R"SQL(
        SELECT rr.id, rr.asset_id, rr.source_mtime_ns, a.path, a.name,
               snippet(recognition_fts, 0, '[', ']', ' … ', 12), bm25(recognition_fts), rr.page_index
        FROM recognition_fts
        JOIN recognition_results rr ON rr.id=recognition_fts.rowid
        JOIN assets a ON a.id=rr.asset_id
        WHERE recognition_fts MATCH ?
          AND rr.source_mtime_ns=a.mtime_ns
        ORDER BY bm25(recognition_fts) ASC
        LIMIT ?;
    )SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return results;
    }
    const int bindQuery = sqlite3_bind_text(statement, 1, phrase.c_str(),
                                             static_cast<int>(phrase.size()), SQLITE_TRANSIENT);
    const int bindLimit = sqlite3_bind_int(statement, 2, std::clamp(limit, 1, 500));
    if (bindQuery != SQLITE_OK || bindLimit != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        sqlite3_finalize(statement);
        return results;
    }

    int stepResult = SQLITE_OK;
    while ((stepResult = sqlite3_step(statement)) == SQLITE_ROW) {
        RecognitionSearchResult result;
        result.resultId = sqlite3_column_int64(statement, 0);
        result.assetId = sqlite3_column_int64(statement, 1);
        result.sourceMtimeNs = sqlite3_column_int64(statement, 2);
        result.pathUtf8 = columnText(statement, 3);
        result.nameUtf8 = columnText(statement, 4);
        result.snippet = columnText(statement, 5);
        result.rank = sqlite3_column_double(statement, 6);
        result.page = sqlite3_column_int(statement, 7);
        results.push_back(std::move(result));
    }
    if (stepResult != SQLITE_DONE) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return results;
}

bool Database::upsertAnnotation(const AssetAnnotationRecord& annotation) {
    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) { setError("Database is not open."); return false; }
    if (annotation.assetId <= 0 || annotation.rating < 0 || annotation.rating > 5 ||
        annotation.colorLabel.size() > 256 || annotation.tagsJson.size() > 65536 ||
        annotation.albumsJson.size() > 65536 ||
        annotation.colorLabel.find('\0') != std::string::npos ||
        annotation.tagsJson.find('\0') != std::string::npos ||
        annotation.albumsJson.find('\0') != std::string::npos) {
        setError("Annotation contains an invalid asset id, rating or oversized text field.");
        return false;
    }
    if (!execute("BEGIN IMMEDIATE;")) return false;

    sqlite3_stmt* statement = nullptr;
    const char* sql = R"SQL(
        INSERT INTO asset_annotations(asset_id,favorite,rating,color_label,tags_json,albums_json,updated_at)
        VALUES(?,?,?,?,?,?,CURRENT_TIMESTAMP)
        ON CONFLICT(asset_id) DO UPDATE SET
            favorite=excluded.favorite,
            rating=excluded.rating,
            color_label=excluded.color_label,
            tags_json=excluded.tags_json,
            albums_json=excluded.albums_json,
            updated_at=CURRENT_TIMESTAMP;
    )SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        (void)execute("ROLLBACK;");
        return false;
    }
    bool ok =
        sqlite3_bind_int64(statement, 1, annotation.assetId) == SQLITE_OK &&
        sqlite3_bind_int(statement, 2, annotation.favorite ? 1 : 0) == SQLITE_OK;
    if (ok) {
        ok = annotation.rating == 0
            ? sqlite3_bind_null(statement, 3) == SQLITE_OK
            : sqlite3_bind_int(statement, 3, annotation.rating) == SQLITE_OK;
    }
    ok = ok &&
        sqlite3_bind_text(statement, 4, annotation.colorLabel.c_str(),
                          static_cast<int>(annotation.colorLabel.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 5, annotation.tagsJson.c_str(),
                          static_cast<int>(annotation.tagsJson.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 6, annotation.albumsJson.c_str(),
                          static_cast<int>(annotation.albumsJson.size()), SQLITE_TRANSIENT) == SQLITE_OK;
    if (ok && sqlite3_step(statement) != SQLITE_DONE) ok = false;
    if (!ok) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    if (!ok) {
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!execute("COMMIT;")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    lastError_.clear();
    return true;
}

std::optional<AssetAnnotationRecord> Database::annotationForAsset(std::int64_t assetId) {
    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) { setError("Database is not open."); return std::nullopt; }
    lastError_.clear();
    if (assetId <= 0) {
        setError("Annotation lookup requires a positive asset id.");
        return std::nullopt;
    }
    sqlite3_stmt* statement = nullptr;
    const char* sql = R"SQL(
        SELECT asset_id,COALESCE(favorite,0),COALESCE(rating,0),
               COALESCE(color_label,''),COALESCE(tags_json,'[]'),COALESCE(albums_json,'[]')
        FROM asset_annotations WHERE asset_id=?;
    )SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return std::nullopt;
    }
    if (sqlite3_bind_int64(statement, 1, assetId) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        sqlite3_finalize(statement);
        return std::nullopt;
    }
    const int stepResult = sqlite3_step(statement);
    if (stepResult == SQLITE_ROW) {
        AssetAnnotationRecord annotation;
        annotation.assetId = sqlite3_column_int64(statement, 0);
        annotation.favorite = sqlite3_column_int(statement, 1) != 0;
        annotation.rating = sqlite3_column_int(statement, 2);
        annotation.colorLabel = columnText(statement, 3);
        annotation.tagsJson = columnText(statement, 4);
        annotation.albumsJson = columnText(statement, 5);
        sqlite3_finalize(statement);
        return annotation;
    }
    if (stepResult != SQLITE_DONE) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return std::nullopt;
}

std::vector<AssetRecord> Database::searchAssets(const AssetSearchQuery& query) {
    std::scoped_lock lock(mutex_);
    std::vector<AssetRecord> assets;
    if (db_ == nullptr) { setError("Database is not open."); return assets; }
    lastError_.clear();

    if (query.text.size() > 4096 || query.text.find('\0') != std::string::npos ||
        query.ocrText.size() > 4096 || query.ocrText.find('\0') != std::string::npos ||
        query.exifKey.size() > 256 || query.exifKey.find('\0') != std::string::npos ||
        query.exifText.size() > 512 || query.exifText.find('\0') != std::string::npos ||
        query.rootUtf8.size() > 32768 || query.rootUtf8.find('\0') != std::string::npos ||
        query.categoryTag.size() > 256 || query.categoryTag.find('\0') != std::string::npos ||
        query.minRating < 0 || query.minRating > 5 ||
        query.minSizeBytes < 0 || query.maxSizeBytes < 0 ||
        ((query.hasMaxSize || query.maxSizeBytes > 0) && query.minSizeBytes > query.maxSizeBytes) ||
        (query.favoritesOnly && query.excludeFavorites) ||
        query.modifiedAfterNs < 0 || query.modifiedBeforeNs < 0 ||
        (query.modifiedAfterNs > 0 && query.modifiedBeforeNs > 0 &&
         query.modifiedAfterNs > query.modifiedBeforeNs)) {
        setError("Catalog search filters contain invalid or out-of-range values.");
        return assets;
    }

    if (query.exifFields.size() > 8 ||
        std::any_of(query.exifFields.begin(), query.exifFields.end(), [](const auto& field) {
            return field.key.empty() || field.key.size() > 256 || field.value.empty() ||
                field.value.size() > 512 || field.key.find('\0') != std::string::npos ||
                field.value.find('\0') != std::string::npos;
        })) {
        setError("Invalid EXIF field filters.");
        return assets;
    }
    std::string extension = query.extension;
    if (!extension.empty() && extension.front() == '.') extension.erase(extension.begin());
    if (extension.size() > 32 ||
        std::any_of(extension.begin(), extension.end(), [](unsigned char ch) {
            return !std::isalnum(ch);
        })) {
        setError("Catalog search extension must contain only letters and digits.");
        return assets;
    }
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    if (!extension.empty()) extension.insert(extension.begin(), '.');

    const std::string textExpression = query.text.empty() ? std::string{} : ftsAndExpression(query.text);
    if (!query.text.empty() && textExpression.empty()) {
        setError("Catalog search text contains no searchable letters or digits.");
        return assets;
    }

    const std::string ocrExpression = query.ocrText.empty() ? std::string{} : ftsAndExpression(query.ocrText);
    if (!query.ocrText.empty() && ocrExpression.empty()) {
        setError("OCR filter contains no searchable letters or digits.");
        return assets;
    }

    std::string sql = R"SQL(
        SELECT a.id,a.path,a.root,a.name,a.extension,a.size,a.mtime_ns,a.width,a.height,
               a.format,a.mode,a.frames,a.bit_depth,COALESCE(a.sha256,''),COALESCE(a.phash,''),COALESCE(a.dhash,''),
               a.metadata_json,a.status,COALESCE(a.error,'')
        FROM assets a
        LEFT JOIN asset_annotations an ON an.asset_id=a.id
        WHERE a.status='ok'
    )SQL";
    if (!extension.empty()) sql += " AND lower(a.extension)=?";
    if (!query.rootUtf8.empty()) sql += " AND a.root=?";
    if (!query.categoryTag.empty())
        sql += " AND instr(COALESCE(an.tags_json,'[]'),json_quote(?))>0";
    if (query.minRating > 0) sql += " AND COALESCE(an.rating,0)>=?";
    if (query.favoritesOnly) sql += " AND COALESCE(an.favorite,0)=1";
    if (query.excludeFavorites) sql += " AND COALESCE(an.favorite,0)=0";
    if (query.minSizeBytes > 0) sql += " AND a.size>=?";
    if (query.hasMaxSize || query.maxSizeBytes > 0) sql += " AND a.size<=?";
    if (query.modifiedAfterNs > 0) sql += " AND a.mtime_ns>=?";
    if (query.modifiedBeforeNs > 0) sql += " AND a.mtime_ns<=?";
    if (!textExpression.empty()) {
        sql += R"SQL(
            AND (
                EXISTS (
                    SELECT 1 FROM asset_catalog_fts
                    WHERE asset_catalog_fts MATCH ? AND rowid=a.id
                )
                OR EXISTS (
                    SELECT 1 FROM annotation_fts
                    WHERE annotation_fts MATCH ? AND rowid=a.id
                )
        )SQL";
        if (query.includeOcr) {
            sql += R"SQL(
                OR EXISTS (
                    SELECT 1
                    FROM recognition_fts
                    JOIN recognition_results rr ON rr.id=recognition_fts.rowid
                    WHERE recognition_fts MATCH ?
                      AND rr.asset_id=a.id
                      AND rr.source_mtime_ns=a.mtime_ns
                )
            )SQL";
        }
        sql += ")";
    }
    if (!ocrExpression.empty()) {
        sql += R"SQL(
            AND EXISTS (
                SELECT 1 FROM recognition_fts
                JOIN recognition_results rr ON rr.id=recognition_fts.rowid
                WHERE recognition_fts MATCH ? AND rr.asset_id=a.id
                  AND rr.source_mtime_ns=a.mtime_ns
            )
        )SQL";
    }
    const auto appendExifFilter = [&sql]() {
        sql += R"SQL(
            AND EXISTS (
                SELECT 1 FROM json_each(CASE WHEN json_valid(a.metadata_json)
                    THEN a.metadata_json ELSE '{}' END, '$.groups.EXIF') AS exif
                WHERE exif.type='text' AND (?='' OR instr(lower(exif.key),lower(?))>0
                    OR CASE lower(?) 
                       WHEN 'make' THEN lower(exif.key) LIKE '%/{ushort=271}'
                       WHEN 'model' THEN lower(exif.key) LIKE '%/{ushort=272}'
                       WHEN 'iso' THEN lower(exif.key) LIKE '%/{ushort=34855}'
                       WHEN 'lens' THEN lower(exif.key) LIKE '%/{ushort=42036}'
                       WHEN 'focal' THEN lower(exif.key) LIKE '%/{ushort=37386}'
                       WHEN 'exposure' THEN lower(exif.key) LIKE '%/{ushort=33434}'
                       WHEN 'aperture' THEN lower(exif.key) LIKE '%/{ushort=33437}'
                       WHEN 'taken' THEN lower(exif.key) LIKE '%/{ushort=36867}'
                       WHEN 'orientation' THEN lower(exif.key) LIKE '%/{ushort=274}'
                       WHEN 'software' THEN lower(exif.key) LIKE '%/{ushort=305}'
                       ELSE 0 END)
                    AND (?='' OR instr(lower(exif.value),lower(?))>0)
            )
        )SQL";
    };
    if (!query.exifText.empty() || !query.exifKey.empty()) appendExifFilter();
    for (std::size_t i = 0; i < query.exifFields.size(); ++i) appendExifFilter();
    sql += " ORDER BY a.name COLLATE NOCASE,a.path,a.id LIMIT ? OFFSET ?;";

    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return assets;
    }

    int bindIndex = 1;
    bool bound = true;
    const auto bindText = [&](const std::string& value) {
        const int result = sqlite3_bind_text(statement, bindIndex++, value.c_str(),
                                             static_cast<int>(value.size()), SQLITE_TRANSIENT);
        return result == SQLITE_OK;
    };
    const auto bindInt = [&](int value) {
        return sqlite3_bind_int(statement, bindIndex++, value) == SQLITE_OK;
    };
    const auto bindInt64 = [&](std::int64_t value) {
        return sqlite3_bind_int64(statement, bindIndex++, value) == SQLITE_OK;
    };

    if (!extension.empty()) bound = bindText(extension);
    if (bound && !query.rootUtf8.empty()) bound = bindText(query.rootUtf8);
    if (bound && !query.categoryTag.empty()) bound = bindText(query.categoryTag);
    if (bound && query.minRating > 0) bound = bindInt(query.minRating);
    if (bound && query.minSizeBytes > 0) bound = bindInt64(query.minSizeBytes);
    if (bound && (query.hasMaxSize || query.maxSizeBytes > 0)) bound = bindInt64(query.maxSizeBytes);
    if (bound && query.modifiedAfterNs > 0) bound = bindInt64(query.modifiedAfterNs);
    if (bound && query.modifiedBeforeNs > 0) bound = bindInt64(query.modifiedBeforeNs);
    if (bound && !textExpression.empty()) {
        bound = bindText(textExpression) && bindText(textExpression);
        if (bound && query.includeOcr) bound = bindText(textExpression);
    }
    if (bound && !ocrExpression.empty()) bound = bindText(ocrExpression);
    const auto bindExif = [&](const std::string& key, const std::string& value) {
        return bindText(key) && bindText(key) && bindText(key) && bindText(value) && bindText(value);
    };
    if (bound && (!query.exifText.empty() || !query.exifKey.empty()))
        bound = bindExif(query.exifKey, query.exifText);
    for (const auto& field : query.exifFields)
        if (bound) bound = bindExif(field.key, field.value);
    if (bound) bound = bindInt(std::clamp(query.limit, 1, 500));
    if (bound) bound = bindInt(std::clamp(query.offset, 0, 100000000));
    if (!bound) {
        setError(sqlite3_errmsg(db_));
        sqlite3_finalize(statement);
        return assets;
    }

    int stepResult = SQLITE_OK;
    while ((stepResult = sqlite3_step(statement)) == SQLITE_ROW) {
        AssetRecord record;
        record.id = sqlite3_column_int64(statement, 0);
        record.pathUtf8 = columnText(statement, 1);
        record.rootUtf8 = columnText(statement, 2);
        record.nameUtf8 = columnText(statement, 3);
        record.extension = columnText(statement, 4);
        record.size = sqlite3_column_int64(statement, 5);
        record.mtimeNs = sqlite3_column_int64(statement, 6);
        record.width = sqlite3_column_int(statement, 7);
        record.height = sqlite3_column_int(statement, 8);
        record.format = columnText(statement, 9);
        record.mode = columnText(statement, 10);
        record.frames = sqlite3_column_int(statement, 11);
        record.bitDepth = sqlite3_column_int(statement, 12);
        record.sha256 = columnText(statement, 13);
        record.phash = columnText(statement, 14);
        record.dhash = columnText(statement, 15);
        record.metadataJson = columnText(statement, 16);
        record.status = columnText(statement, 17);
        record.error = columnText(statement, 18);
        assets.push_back(std::move(record));
    }
    if (stepResult != SQLITE_DONE) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return assets;
}

bool Database::updateAssetMetadata(std::int64_t assetId,
                                   std::int64_t expectedMtimeNs,
                                   const std::string& metadataJson) {
    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) { setError("Database is not open."); return false; }
    lastError_.clear();
    if (assetId <= 0 || metadataJson.empty() || metadataJson.size() > 1024 * 1024 ||
        metadataJson.find('\0') != std::string::npos) {
        setError("Metadata update contains an invalid asset id or payload size.");
        return false;
    }
    sqlite3_stmt* statement = nullptr;
    const char* sql = "UPDATE assets SET metadata_json=? WHERE id=? AND mtime_ns=? AND status='ok';";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return false;
    }
    const bool bound =
        sqlite3_bind_text(statement, 1, metadataJson.c_str(),
                          static_cast<int>(metadataJson.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_int64(statement, 2, assetId) == SQLITE_OK &&
        sqlite3_bind_int64(statement, 3, expectedMtimeNs) == SQLITE_OK;
    const bool stepped = bound && sqlite3_step(statement) == SQLITE_DONE;
    if (!stepped) setError(sqlite3_errmsg(db_));
    const int changedRows = stepped ? sqlite3_changes(db_) : 0;
    sqlite3_finalize(statement);
    if (!stepped || changedRows != 1) {
        if (stepped) setError("Asset changed or disappeared before metadata could be stored.");
        return false;
    }
    lastError_.clear();
    return true;
}

std::vector<AssetRecord> Database::listAssetsAfterIdForHashing(std::int64_t lastId,
                                                                            int limit) {
    std::scoped_lock lock(mutex_);
    std::vector<AssetRecord> result;
    if (db_ == nullptr) { setError("Database is not open."); return result; }
    lastError_.clear();
    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "SELECT id,path,name,mtime_ns,COALESCE(sha256,''),COALESCE(phash,''),COALESCE(dhash,''),size "
        "FROM assets WHERE status='ok' AND id>? ORDER BY id LIMIT ?;";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return result;
    }
    sqlite3_bind_int64(statement, 1, lastId);
    sqlite3_bind_int(statement, 2, limit);
    int stepResult = SQLITE_OK;
    while ((stepResult = sqlite3_step(statement)) == SQLITE_ROW) {
        AssetRecord record;
        record.id = sqlite3_column_int64(statement, 0);
        record.pathUtf8 = columnText(statement, 1);
        record.nameUtf8 = columnText(statement, 2);
        record.mtimeNs = sqlite3_column_int64(statement, 3);
        record.sha256 = columnText(statement, 4);
        record.phash = columnText(statement, 5);
        record.dhash = columnText(statement, 6);
        record.size = sqlite3_column_int64(statement, 7);
        record.status = "ok";
        result.push_back(std::move(record));
    }
    if (stepResult != SQLITE_DONE) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return result;
}

std::optional<AssetRecord> Database::assetById(std::int64_t assetId) {
    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) { setError("Database is not open."); return std::nullopt; }
    lastError_.clear();
    if (assetId <= 0) { setError("Asset lookup requires a positive asset id."); return std::nullopt; }

    sqlite3_stmt* statement = nullptr;
    const char* sql = R"SQL(
        SELECT id,path,root,name,extension,size,mtime_ns,width,height,format,mode,frames,bit_depth,
               COALESCE(sha256,''),COALESCE(phash,''),COALESCE(dhash,''),metadata_json,status,COALESCE(error,'')
        FROM assets WHERE id=? AND status='ok';
    )SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return std::nullopt;
    }
    if (sqlite3_bind_int64(statement, 1, assetId) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        sqlite3_finalize(statement);
        return std::nullopt;
    }
    std::optional<AssetRecord> result;
    const int stepResult = sqlite3_step(statement);
    if (stepResult == SQLITE_ROW) {
        AssetRecord record;
        record.id = sqlite3_column_int64(statement, 0);
        record.pathUtf8 = columnText(statement, 1);
        record.rootUtf8 = columnText(statement, 2);
        record.nameUtf8 = columnText(statement, 3);
        record.extension = columnText(statement, 4);
        record.size = sqlite3_column_int64(statement, 5);
        record.mtimeNs = sqlite3_column_int64(statement, 6);
        record.width = sqlite3_column_int(statement, 7);
        record.height = sqlite3_column_int(statement, 8);
        record.format = columnText(statement, 9);
        record.mode = columnText(statement, 10);
        record.frames = sqlite3_column_int(statement, 11);
        record.bitDepth = sqlite3_column_int(statement, 12);
        record.sha256 = columnText(statement, 13);
        record.phash = columnText(statement, 14);
        record.dhash = columnText(statement, 15);
        record.metadataJson = columnText(statement, 16);
        record.status = columnText(statement, 17);
        record.error = columnText(statement, 18);
        result = std::move(record);
    } else if (stepResult != SQLITE_DONE) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return result;
}

bool Database::updateAssetHashes(const std::vector<AssetHashUpdate>& updates) {
    if (updates.empty()) return true;
    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) { setError("Database is not open."); return false; }
    lastError_.clear();

    const auto isHex = [](const std::string& value) {
        return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
            return std::isxdigit(ch) != 0;
        });
    };
    if (!execute("BEGIN IMMEDIATE;")) return false;

    sqlite3_stmt* statement = nullptr;
    const char* sql =
        "UPDATE assets SET sha256=?1,"
        "phash=CASE WHEN sha256 IS NOT ?1 THEN ?2 ELSE COALESCE(?2,phash) END,"
        "dhash=CASE WHEN sha256 IS NOT ?1 THEN ?3 ELSE COALESCE(?3,dhash) END "
        "WHERE id=?4 AND mtime_ns=?5 AND status='ok' AND (?6<0 OR size=?7) AND (?8='' OR path=?9);";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        (void)execute("ROLLBACK;");
        return false;
    }

    bool ok = true;
    for (const auto& update : updates) {
        if (update.assetId <= 0 || update.mtimeNs < 0 ||
            update.sha256.size() != 64 || !isHex(update.sha256) ||
            (!update.phash.empty() && (update.phash.size() != 16 || !isHex(update.phash))) ||
            (!update.dhash.empty() && (update.dhash.size() != 16 || !isHex(update.dhash)))) {
            setError("Image hash update contains an invalid id, timestamp or hexadecimal hash.");
            ok = false;
            break;
        }
        if (sqlite3_reset(statement) != SQLITE_OK ||
            sqlite3_clear_bindings(statement) != SQLITE_OK) {
            setError(sqlite3_errmsg(db_));
            ok = false;
            break;
        }
        const auto bindOptional = [statement](int index, const std::string& value) {
            if (value.empty()) return sqlite3_bind_null(statement, index);
            return sqlite3_bind_text(statement, index, value.c_str(),
                                     static_cast<int>(value.size()), SQLITE_TRANSIENT);
        };
        ok = bindOptional(1, update.sha256) == SQLITE_OK &&
             bindOptional(2, update.phash) == SQLITE_OK &&
             bindOptional(3, update.dhash) == SQLITE_OK &&
             sqlite3_bind_int64(statement, 4, update.assetId) == SQLITE_OK &&
             sqlite3_bind_int64(statement, 5, update.mtimeNs) == SQLITE_OK &&
             sqlite3_bind_int64(statement, 6, update.expectedSize) == SQLITE_OK &&
             sqlite3_bind_int64(statement, 7, update.expectedSize) == SQLITE_OK &&
             sqlite3_bind_text(statement, 8, update.expectedPath.c_str(), -1, SQLITE_TRANSIENT) == SQLITE_OK &&
             sqlite3_bind_text(statement, 9, update.expectedPath.c_str(), -1, SQLITE_TRANSIENT) == SQLITE_OK;
        if (ok && sqlite3_step(statement) != SQLITE_DONE) ok = false;
        if (!ok) {
            setError(sqlite3_errmsg(db_));
            break;
        }
        // Strict callers need positive evidence that the guarded row still exists.
        if ((!update.expectedPath.empty() || update.expectedSize >= 0) && sqlite3_changes(db_) != 1) {
            setError("The asset changed before its verified hash could be committed.");
            ok = false;
            break;
        }
        // Legacy callers without a size/path guard retain the previous stale-row behavior.
    }

    sqlite3_finalize(statement);
    if (!ok) {
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!execute("COMMIT;")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    lastError_.clear();
    return true;
}

bool Database::updateAssetLocation(std::int64_t assetId,
                                   const std::string& expectedOldPathUtf8,
                                   const std::string& newPathUtf8,
                                   const std::string& newNameUtf8,
                                   const std::string& newExtension,
                                   std::int64_t newSize,
                                   std::int64_t newMtimeNs) {
    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) { setError("Database is not open."); return false; }
    lastError_.clear();
    if (assetId <= 0 || expectedOldPathUtf8.empty() || newPathUtf8.empty() ||
        expectedOldPathUtf8 == newPathUtf8 || newNameUtf8.empty() ||
        expectedOldPathUtf8.size() > 32768 || newPathUtf8.size() > 32768 ||
        newNameUtf8.size() > 4096 || newExtension.size() > 128 || newSize < 0 ||
        expectedOldPathUtf8.find('\0') != std::string::npos ||
        newPathUtf8.find('\0') != std::string::npos ||
        newNameUtf8.find('\0') != std::string::npos ||
        newExtension.find('\0') != std::string::npos) {
        setError("Asset location update contains an invalid id, path, name, extension or size.");
        return false;
    }
    if (!execute("BEGIN IMMEDIATE;")) return false;
    sqlite3_stmt* statement = nullptr;
    const char* sql = R"SQL(
        UPDATE assets SET path=?, name=?, extension=?, size=?, mtime_ns=?
        WHERE id=? AND path=? AND status='ok';
    )SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        (void)execute("ROLLBACK;");
        return false;
    }
    bool ok =
        sqlite3_bind_text(statement, 1, newPathUtf8.c_str(), static_cast<int>(newPathUtf8.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 2, newNameUtf8.c_str(), static_cast<int>(newNameUtf8.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_text(statement, 3, newExtension.c_str(), static_cast<int>(newExtension.size()), SQLITE_TRANSIENT) == SQLITE_OK &&
        sqlite3_bind_int64(statement, 4, newSize) == SQLITE_OK &&
        sqlite3_bind_int64(statement, 5, newMtimeNs) == SQLITE_OK &&
        sqlite3_bind_int64(statement, 6, assetId) == SQLITE_OK &&
        sqlite3_bind_text(statement, 7, expectedOldPathUtf8.c_str(), static_cast<int>(expectedOldPathUtf8.size()), SQLITE_TRANSIENT) == SQLITE_OK;
    if (ok && sqlite3_step(statement) != SQLITE_DONE) ok = false;
    if (!ok) setError(sqlite3_errmsg(db_));
    const int changedRows = ok ? sqlite3_changes(db_) : 0;
    sqlite3_finalize(statement);
    if (!ok || changedRows != 1) {
        if (ok) setError("Asset location changed concurrently or the destination path is already indexed.");
        (void)execute("ROLLBACK;");
        return false;
    }
    if (!execute("COMMIT;")) {
        (void)execute("ROLLBACK;");
        return false;
    }
    lastError_.clear();
    return true;
}

std::vector<AssetRecord> Database::listAssets(int offset, int limit) {
    std::scoped_lock lock(mutex_);
    std::vector<AssetRecord> assets;
    if (db_ == nullptr) { setError("Database is not open."); return assets; }
    sqlite3_stmt* statement = nullptr;
    const char* sql = R"SQL(
        SELECT id,path,root,name,extension,size,mtime_ns,width,height,format,mode,frames,bit_depth,
               COALESCE(sha256,''),COALESCE(phash,''),COALESCE(dhash,''),metadata_json,status,COALESCE(error,'')
        FROM assets WHERE status='ok' ORDER BY name COLLATE NOCASE,path LIMIT ? OFFSET ?;
    )SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return assets;
    }
    const int bindLimit = sqlite3_bind_int(statement, 1, std::max(1, limit));
    const int bindOffset = sqlite3_bind_int(statement, 2, std::max(0, offset));
    if (bindLimit != SQLITE_OK || bindOffset != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        sqlite3_finalize(statement);
        return assets;
    }
    int stepResult = SQLITE_OK;
    while ((stepResult = sqlite3_step(statement)) == SQLITE_ROW) {
        AssetRecord record;
        record.id = sqlite3_column_int64(statement, 0);
        record.pathUtf8 = columnText(statement, 1);
        record.rootUtf8 = columnText(statement, 2);
        record.nameUtf8 = columnText(statement, 3);
        record.extension = columnText(statement, 4);
        record.size = sqlite3_column_int64(statement, 5);
        record.mtimeNs = sqlite3_column_int64(statement, 6);
        record.width = sqlite3_column_int(statement, 7);
        record.height = sqlite3_column_int(statement, 8);
        record.format = columnText(statement, 9);
        record.mode = columnText(statement, 10);
        record.frames = sqlite3_column_int(statement, 11);
        record.bitDepth = sqlite3_column_int(statement, 12);
        record.sha256 = columnText(statement, 13);
        record.phash = columnText(statement, 14);
        record.dhash = columnText(statement, 15);
        record.metadataJson = columnText(statement, 16);
        record.status = columnText(statement, 17);
        record.error = columnText(statement, 18);
        assets.push_back(std::move(record));
    }
    if (stepResult != SQLITE_DONE) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return assets;
}

std::vector<AssetRecord> Database::listAssetsAfterId(std::int64_t lastId, int limit) {
    std::scoped_lock lock(mutex_);
    std::vector<AssetRecord> assets;
    if (db_ == nullptr) { setError("Database is not open."); return assets; }
    sqlite3_stmt* statement = nullptr;
    const char* sql = R"SQL(
        SELECT id,path,name,mtime_ns
        FROM assets WHERE status='ok' AND id>? ORDER BY id LIMIT ?;
    )SQL";
    if (sqlite3_prepare_v2(db_, sql, -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return assets;
    }
    const int bindLastId = sqlite3_bind_int64(statement, 1, std::max<std::int64_t>(0, lastId));
    const int bindLimit = sqlite3_bind_int(statement, 2, std::max(1, limit));
    if (bindLastId != SQLITE_OK || bindLimit != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        sqlite3_finalize(statement);
        return assets;
    }
    int stepResult = SQLITE_OK;
    while ((stepResult = sqlite3_step(statement)) == SQLITE_ROW) {
        AssetRecord record;
        record.id = sqlite3_column_int64(statement, 0);
        record.pathUtf8 = columnText(statement, 1);
        record.nameUtf8 = columnText(statement, 2);
        record.mtimeNs = sqlite3_column_int64(statement, 3);
        record.status = "ok";
        assets.push_back(std::move(record));
    }
    if (stepResult != SQLITE_DONE) setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return assets;
}

std::vector<std::int64_t> Database::slideshowIds(const std::string& rootUtf8, int limit) {
    std::scoped_lock lock(mutex_);
    std::vector<std::int64_t> ids;
    lastError_.clear();
    if (!db_) { setError("Database is not open."); return ids; }
    if (limit < 1 || limit > 100001 || rootUtf8.find('\0') != std::string::npos) {
        setError("Invalid slideshow snapshot bounds."); return ids;
    }
    sqlite3_stmt* stmt = nullptr;
    const char* sql = rootUtf8.empty()
        ? "SELECT id FROM assets WHERE status='ok' ORDER BY id LIMIT ?;"
        : "SELECT id FROM assets WHERE status='ok' AND root=? ORDER BY id LIMIT ?;";
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_)); return ids;
    }
    const int bindRoot = rootUtf8.empty() ? SQLITE_OK :
        sqlite3_bind_text(stmt, 1, rootUtf8.c_str(), -1, SQLITE_TRANSIENT);
    if (bindRoot != SQLITE_OK || sqlite3_bind_int(stmt, rootUtf8.empty() ? 1 : 2, limit) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_)); sqlite3_finalize(stmt); return ids;
    }
    int rc = SQLITE_OK;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) ids.push_back(sqlite3_column_int64(stmt, 0));
    if (rc != SQLITE_DONE) { setError(sqlite3_errmsg(db_)); ids.clear(); }
    sqlite3_finalize(stmt);
    return ids;
}

std::vector<CachedDuplicateGroup> Database::cachedDuplicateGroups(int limit) {
    std::scoped_lock lock(mutex_);
    std::vector<CachedDuplicateGroup> rows;
    if (!db_) { setError("Database is not open."); return rows; }
    lastError_.clear();
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "SELECT lower(sha256),size,count(*) FROM assets "
        "WHERE status='ok' AND length(sha256)=64 AND lower(sha256) NOT GLOB '*[^0-9a-f]*' "
        "GROUP BY lower(sha256),size HAVING count(*)>1 "
        "ORDER BY count(*) DESC,lower(sha256),size LIMIT ?;";
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_)); return rows;
    }
    if (sqlite3_bind_int(stmt, 1, std::clamp(limit, 1, 500)) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_)); sqlite3_finalize(stmt); return rows;
    }
    int rc;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW)
        rows.push_back({columnText(stmt,0), sqlite3_column_int64(stmt,1), sqlite3_column_int64(stmt,2)});
    if (rc != SQLITE_DONE) { setError(sqlite3_errmsg(db_)); rows.clear(); }
    sqlite3_finalize(stmt);
    return rows;
}

std::int64_t Database::assetCount() {
    std::scoped_lock lock(mutex_);
    if (db_ == nullptr) return 0;
    sqlite3_stmt* statement = nullptr;
    if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM assets WHERE status='ok';",
                           -1, &statement, nullptr) != SQLITE_OK) {
        setError(sqlite3_errmsg(db_));
        return 0;
    }
    std::int64_t count = 0;
    const int stepResult = sqlite3_step(statement);
    if (stepResult == SQLITE_ROW) count = sqlite3_column_int64(statement, 0);
    else setError(sqlite3_errmsg(db_));
    sqlite3_finalize(statement);
    return count;
}
} // namespace iep::core
