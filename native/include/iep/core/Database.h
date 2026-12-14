#pragma once
#include "iep/core/AssetRecord.h"
#include <filesystem>
#include <mutex>
#include <optional>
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
    int page{0};
};

struct AssetAnnotationRecord {
    std::int64_t assetId{0};
    bool favorite{false};
    int rating{0}; // 0 = unrated; 1..5 = user rating.
    std::string colorLabel;
    std::string tagsJson{"[]"};
    std::string albumsJson{"[]"};
};

struct AssetHashUpdate {
    std::int64_t assetId{0};
    std::int64_t mtimeNs{0};
    std::string sha256;
    std::string phash;
    std::string dhash;
    std::int64_t expectedSize{-1};
    std::string expectedPath;
};

struct CachedDuplicateGroup {
    std::string sha256;
    std::int64_t size{0};
    std::int64_t count{0};
};
struct ExifFieldFilter {
    std::string key;
    std::string value;
};
struct AssetSearchQuery {
    std::string text;          // Searches filename, path, tags and (optionally) current OCR text.
    std::string exifKey;       // Optional literal substring of EXIF query path.
    std::string exifText;      // Literal substring of indexed EXIF values; ASCII case-insensitive.
    std::vector<ExifFieldFilter> exifFields; // AND across separate EXIF fields, at most 8.
    std::string ocrText;       // Explicit OCR-only filter, ANDed with other filters.
    std::string extension;     // Optional extension, with or without a leading dot.
    std::string rootUtf8;      // Optional exact library root.
    std::string categoryTag;   // Exact category tag stored as category:<label>.
    int minRating{0};          // 0 = any; 1..5 = minimum rating.
    bool favoritesOnly{false};
    bool excludeFavorites{false};      // Exclude assets marked as favorites.
    bool includeOcr{true};
    std::int64_t minSizeBytes{0};
    std::int64_t maxSizeBytes{0};       // Inclusive upper bound when hasMaxSize is true; zero is valid.
    bool hasMaxSize{false};             // Distinguishes a zero-byte upper bound from no upper bound.
    std::int64_t modifiedAfterNs{0};    // 0 = no lower bound.
    std::int64_t modifiedBeforeNs{0};   // 0 = no upper bound.
    int limit{200};
    int offset{0};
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
    [[nodiscard]] std::optional<AssetRecord> assetById(std::int64_t assetId);
    [[nodiscard]] bool updateAssetMetadata(std::int64_t assetId,
                                           std::int64_t expectedMtimeNs,
                                           const std::string& metadataJson);
    [[nodiscard]] bool updateAssetHashes(const std::vector<AssetHashUpdate>& updates);
    [[nodiscard]] bool updateAssetLocation(std::int64_t assetId,
                                           const std::string& expectedOldPathUtf8,
                                           const std::string& newPathUtf8,
                                           const std::string& newNameUtf8,
                                           const std::string& newExtension,
                                           std::int64_t newSize,
                                           std::int64_t newMtimeNs);
    [[nodiscard]] bool saveRecognition(std::int64_t assetId,
                                       std::int64_t sourceMtimeNs,
                                       const std::string& engine,
                                       const std::string& language,
                                       const std::string& optionsJson,
                                       const std::string& text,
                                       const std::string& metricsJson,
                                       const std::vector<RecognitionRegionRecord>& regions, int page = 0);
    [[nodiscard]] std::vector<RecognitionSearchResult> searchRecognition(
        const std::string& query, int limit = 100);
    [[nodiscard]] bool upsertAnnotation(const AssetAnnotationRecord& annotation);
    [[nodiscard]] std::optional<AssetAnnotationRecord> annotationForAsset(std::int64_t assetId);
    [[nodiscard]] std::vector<AssetRecord> searchAssets(const AssetSearchQuery& query);
    [[nodiscard]] std::vector<AssetRecord> listAssets(int offset = 0, int limit = 5000);
    [[nodiscard]] std::vector<AssetRecord> listAssetsAfterId(std::int64_t lastId, int limit = 500);
    [[nodiscard]] std::vector<AssetRecord> listAssetsAfterIdForHashing(std::int64_t lastId,
                                                                       int limit = 500);
    [[nodiscard]] std::vector<CachedDuplicateGroup> cachedDuplicateGroups(int limit = 200);
    // Bounded snapshot of catalogue IDs, in stable ID order.
    [[nodiscard]] std::vector<std::int64_t> slideshowIds(const std::string& rootUtf8, int limit);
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
