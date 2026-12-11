#pragma once
#include "iep/core/AssetRecord.h"
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

struct sqlite3;
namespace iep::core {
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
