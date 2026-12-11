#include <windows.h>
#include <filesystem>
#include <system_error>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include "sqlite3.h"
#include "../common/benchmark_api.h"
#include "../common/platform.h"

namespace fs = std::filesystem;

struct ScanContext {
    sqlite3 *db = nullptr;
    sqlite3_stmt *insert_stmt = nullptr;
    unsigned long long files = 0;
    unsigned long long pixels = 0;
    unsigned long long errors = 0;
};

static void digest_hex(const unsigned char digest[32], char hex[65]) {
    static const char alphabet[] = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        hex[i * 2] = alphabet[digest[i] >> 4];
        hex[i * 2 + 1] = alphabet[digest[i] & 15];
    }
    hex[64] = 0;
}

static void scan_directory(const fs::path &directory, ScanContext &ctx) {
    std::error_code ec;
    fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, ec);
    fs::directory_iterator end;
    if (ec) { ++ctx.errors; return; }

    for (; it != end; it.increment(ec)) {
        if (ec) { ec.clear(); continue; }
        const fs::directory_entry entry = *it;
        std::error_code status_error;
        if (entry.is_directory(status_error)) {
            scan_directory(entry.path(), ctx);
            continue;
        }
        if (status_error || !entry.is_regular_file(status_error)) continue;

        const std::wstring full = entry.path().native();
        if (!iep_is_image_file_w(full.c_str())) continue;
        unsigned width = 0, height = 0;
        unsigned char digest[32];
        char path_utf8[32768], hex[65];
        const auto size = entry.file_size(status_error);
        if (status_error || !iep_image_dimensions_w(full.c_str(), &width, &height) ||
            !iep_sha256_file_w(full.c_str(), digest) ||
            !iep_wide_to_utf8(full.c_str(), path_utf8, sizeof(path_utf8))) {
            ++ctx.errors;
            continue;
        }
        digest_hex(digest, hex);
        sqlite3_bind_text(ctx.insert_stmt, 1, path_utf8, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(ctx.insert_stmt, 2, static_cast<sqlite3_int64>(size));
        sqlite3_bind_int(ctx.insert_stmt, 3, static_cast<int>(width));
        sqlite3_bind_int(ctx.insert_stmt, 4, static_cast<int>(height));
        sqlite3_bind_text(ctx.insert_stmt, 5, hex, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(ctx.insert_stmt) != SQLITE_DONE) ++ctx.errors;
        sqlite3_reset(ctx.insert_stmt);
        sqlite3_clear_bindings(ctx.insert_stmt);
        ++ctx.files;
        ctx.pixels += static_cast<unsigned long long>(width) * height;
    }
}

extern "C" int benchmark_scan(const wchar_t *root, char *out, size_t out_cap) {
    ScanContext ctx;
    sqlite3_stmt *query = nullptr;
    sqlite3_int64 rows = 0, duplicate_groups = 0;
    unsigned long long started = 0, elapsed = 0;
    int result = 1;
    if (!root || !out || out_cap == 0) return 1;
    out[0] = 0;
    if (!iep_platform_start()) {
        std::snprintf(out, out_cap, "language=C++;status=FAIL;error=platform-init");
        return 1;
    }
    if (sqlite3_open(":memory:", &ctx.db) != SQLITE_OK ||
        sqlite3_exec(ctx.db,
          "CREATE TABLE assets(path TEXT PRIMARY KEY,size INTEGER,width INTEGER,height INTEGER,sha256 TEXT NOT NULL);"
          "CREATE INDEX idx_assets_sha256 ON assets(sha256);",
          nullptr, nullptr, nullptr) != SQLITE_OK ||
        sqlite3_prepare_v2(ctx.db,
          "INSERT INTO assets(path,size,width,height,sha256) VALUES(?,?,?,?,?)",
          -1, &ctx.insert_stmt, nullptr) != SQLITE_OK) {
        std::snprintf(out, out_cap, "language=C++;status=FAIL;error=sqlite-init");
        goto cleanup;
    }

    started = iep_now_ms();
    scan_directory(fs::path(root), ctx);
    elapsed = iep_now_ms() - started;

    if (sqlite3_prepare_v2(ctx.db, "SELECT COUNT(*) FROM assets", -1, &query, nullptr) == SQLITE_OK &&
        sqlite3_step(query) == SQLITE_ROW) rows = sqlite3_column_int64(query, 0);
    sqlite3_finalize(query); query = nullptr;
    if (sqlite3_prepare_v2(ctx.db,
        "SELECT COUNT(*) FROM (SELECT sha256 FROM assets GROUP BY sha256 HAVING COUNT(*)>1)",
        -1, &query, nullptr) == SQLITE_OK && sqlite3_step(query) == SQLITE_ROW)
        duplicate_groups = sqlite3_column_int64(query, 0);
    sqlite3_finalize(query); query = nullptr;

    std::snprintf(out, out_cap,
        "language=C++;files=%llu;rows=%lld;duplicate_groups=%lld;source_pixels=%llu;elapsed_ms=%llu;errors=%llu;status=%s",
        ctx.files, static_cast<long long>(rows), static_cast<long long>(duplicate_groups),
        ctx.pixels, elapsed, ctx.errors,
        (ctx.files == 10000 && rows == 10000 && duplicate_groups == 1000 && ctx.pixels == 40960000 && ctx.errors == 0) ? "PASS" : "FAIL");
    result = (ctx.files == 10000 && rows == 10000 && duplicate_groups == 1000 && ctx.pixels == 40960000 && ctx.errors == 0) ? 0 : 1;

cleanup:
    if (query) sqlite3_finalize(query);
    if (ctx.insert_stmt) sqlite3_finalize(ctx.insert_stmt);
    if (ctx.db) sqlite3_close(ctx.db);
    iep_platform_stop();
    return result;
}
