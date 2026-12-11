#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sqlite3.h"
#include "../common/benchmark_api.h"
#include "../common/platform.h"

typedef struct {
    sqlite3 *db;
    sqlite3_stmt *insert_stmt;
    unsigned long long files;
    unsigned long long pixels;
    unsigned long long errors;
} ScanContext;

static void digest_hex(const unsigned char digest[32], char hex[65]) {
    static const char alphabet[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 32; ++i) {
        hex[i * 2] = alphabet[digest[i] >> 4];
        hex[i * 2 + 1] = alphabet[digest[i] & 15];
    }
    hex[64] = 0;
}

static void scan_directory(const wchar_t *directory, ScanContext *ctx) {
    wchar_t pattern[32768];
    WIN32_FIND_DATAW data;
    HANDLE find;
    if (swprintf_s(pattern, 32768, L"%ls\\*", directory) < 0) { ctx->errors++; return; }
    find = FindFirstFileW(pattern, &data);
    if (find == INVALID_HANDLE_VALUE) { ctx->errors++; return; }

    do {
        wchar_t full[32768];
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
        if (swprintf_s(full, 32768, L"%ls\\%ls", directory, data.cFileName) < 0) { ctx->errors++; continue; }

        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            scan_directory(full, ctx);
            continue;
        }
        if (!iep_is_image_file_w(full)) continue;

        unsigned width = 0, height = 0;
        unsigned char digest[32];
        char path_utf8[32768], hex[65];
        sqlite3_int64 size = ((sqlite3_int64)data.nFileSizeHigh << 32) | data.nFileSizeLow;

        if (!iep_image_dimensions_w(full, &width, &height) ||
            !iep_sha256_file_w(full, digest) ||
            !iep_wide_to_utf8(full, path_utf8, sizeof(path_utf8))) {
            ctx->errors++;
            continue;
        }
        digest_hex(digest, hex);
        sqlite3_bind_text(ctx->insert_stmt, 1, path_utf8, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(ctx->insert_stmt, 2, size);
        sqlite3_bind_int(ctx->insert_stmt, 3, (int)width);
        sqlite3_bind_int(ctx->insert_stmt, 4, (int)height);
        sqlite3_bind_text(ctx->insert_stmt, 5, hex, -1, SQLITE_TRANSIENT);
        if (sqlite3_step(ctx->insert_stmt) != SQLITE_DONE) ctx->errors++;
        sqlite3_reset(ctx->insert_stmt);
        sqlite3_clear_bindings(ctx->insert_stmt);
        ctx->files++;
        ctx->pixels += (unsigned long long)width * height;
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

int benchmark_scan(const wchar_t *root, char *out, size_t out_cap) {
    ScanContext ctx;
    sqlite3_stmt *query = NULL;
    sqlite3_int64 rows = 0, duplicate_groups = 0;
    unsigned long long started, elapsed;
    int rc = 1;
    memset(&ctx, 0, sizeof(ctx));
    if (!root || !out || out_cap == 0) return 1;
    out[0] = 0;
    if (!iep_platform_start()) {
        snprintf(out, out_cap, "language=C;status=FAIL;error=platform-init");
        return 1;
    }
    if (sqlite3_open(":memory:", &ctx.db) != SQLITE_OK ||
        sqlite3_exec(ctx.db,
          "CREATE TABLE assets(path TEXT PRIMARY KEY,size INTEGER,width INTEGER,height INTEGER,sha256 TEXT NOT NULL);"
          "CREATE INDEX idx_assets_sha256 ON assets(sha256);",
          NULL, NULL, NULL) != SQLITE_OK ||
        sqlite3_prepare_v2(ctx.db,
          "INSERT INTO assets(path,size,width,height,sha256) VALUES(?,?,?,?,?)",
          -1, &ctx.insert_stmt, NULL) != SQLITE_OK) {
        snprintf(out, out_cap, "language=C;status=FAIL;error=sqlite-init");
        goto cleanup;
    }

    started = iep_now_ms();
    scan_directory(root, &ctx);
    elapsed = iep_now_ms() - started;

    if (sqlite3_prepare_v2(ctx.db, "SELECT COUNT(*) FROM assets", -1, &query, NULL) == SQLITE_OK &&
        sqlite3_step(query) == SQLITE_ROW) rows = sqlite3_column_int64(query, 0);
    sqlite3_finalize(query); query = NULL;

    if (sqlite3_prepare_v2(ctx.db,
        "SELECT COUNT(*) FROM (SELECT sha256 FROM assets GROUP BY sha256 HAVING COUNT(*)>1)",
        -1, &query, NULL) == SQLITE_OK && sqlite3_step(query) == SQLITE_ROW)
        duplicate_groups = sqlite3_column_int64(query, 0);
    sqlite3_finalize(query); query = NULL;

    snprintf(out, out_cap,
        "language=C;files=%llu;rows=%lld;duplicate_groups=%lld;source_pixels=%llu;elapsed_ms=%llu;errors=%llu;status=%s",
        ctx.files, (long long)rows, (long long)duplicate_groups, ctx.pixels, elapsed,
        ctx.errors, (ctx.files == 10000 && rows == 10000 && duplicate_groups == 1000 && ctx.pixels == 40960000 && ctx.errors == 0) ? "PASS" : "FAIL");
    rc = (ctx.files == 10000 && rows == 10000 && duplicate_groups == 1000 && ctx.pixels == 40960000 && ctx.errors == 0) ? 0 : 1;

cleanup:
    if (query) sqlite3_finalize(query);
    if (ctx.insert_stmt) sqlite3_finalize(ctx.insert_stmt);
    if (ctx.db) sqlite3_close(ctx.db);
    iep_platform_stop();
    return rc;
}
