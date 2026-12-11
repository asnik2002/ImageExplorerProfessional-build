#pragma once
#include "iep/core/AssetRecord.h"
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;
namespace iep::core {

struct RecognitionRegionRecord {
    int ordinal{0};
    std::string text;
    double confidence{0.0};
    int leftPx{0};
    int topPx{0};
    int widthPx{0};
    int heightPx{0};
    int blockNum{0};
    int parNum{0};
    int lineNum{0};
    int wordNum{0};
};

struct RecognitionSearchResult {
    std::int64_t resultId{0};
    std::int64_t assetId{0};
    std::int64_t sourceMtimeNs{0};
    std::string pathUtf8;
    std::string nameUtf8;
    std::string snippet;
    double rank{0.0};
};

class Database final {
public:
    explicit Database(std::filesystem::path databasePath);
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;
    [[nodiscard]] bool open();
    void close() noexcept;
    [[nodiscard]] bool isOpen() const noexcept;
    [[nodiscard]] bool upsertAsset(const AssetRecord& asset);
    [[nodiscard]] bool upsertAssets(const std::vector<AssetRecord>& assets);
    [[nodiscard]] bool saveRecognition(std::int64_t assetId,
                                       std::int64_t sourceMtimeNs,
                                       const std::string& engine,
                                       const std::string& language,
                                       const std::string& optionsJson,
                                       const std::string& text,
                                       const std::string& metricsJson,
                                       const std::vector<RecognitionRegionRecord>& regions);
    [[nodiscard]] std::vector<RecognitionSearchResult> searchRecognition(
        const std::string& query, int limit = 100);
    [[nodiscard]] std::vector<AssetRecord> listAssets(int offset = 0, int limit = 5000);
    [[nodiscard]] std::vector<AssetRecord> listAssetsAfterId(std::int64_t lastId, int limit = 500);
    [[nodiscard]] std::int64_t assetCount();
    [[nodiscard]] int userVersion();
    [[nodiscard]] const std::string& lastError() const noexcept { return lastError_; }
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return databasePath_; }
private:
    [[nodiscard]] bool execute(const char* sql);
    [[nodiscard]] bool initializeSchema();
    [[nodiscard]] bool backupBeforeMigration(int currentVersion);
    [[nodiscard]] bool ensureColumn(const char* table, const char* column, const char* declaration);
    void setError(std::string message);
    std::filesystem::path databasePath_;
    sqlite3* db_{nullptr};
    std::string lastError_;
    mutable std::mutex mutex_;
};
} // namespace iep::core
