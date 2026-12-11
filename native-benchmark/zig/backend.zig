const std = @import("std");

extern "c" fn iep_platform_start() c_int;
extern "c" fn iep_platform_stop() void;
extern "c" fn iep_is_image_file_utf8(path: [*:0]const u8) c_int;
extern "c" fn iep_sha256_file_utf8(path: [*:0]const u8, digest: [*]u8) c_int;
extern "c" fn iep_image_dimensions_utf8(path: [*:0]const u8, width: *u32, height: *u32) c_int;
extern "c" fn iep_now_ms() u64;

extern "c" fn sqlite3_open(filename: [*:0]const u8, db: *?*anyopaque) c_int;
extern "c" fn sqlite3_exec(db: ?*anyopaque, sql: [*:0]const u8, callback: ?*anyopaque,
    arg: ?*anyopaque, errmsg: ?*?[*:0]u8) c_int;
extern "c" fn sqlite3_prepare_v2(db: ?*anyopaque, sql: [*:0]const u8, n: c_int,
    stmt: *?*anyopaque, tail: ?*?[*:0]const u8) c_int;
extern "c" fn sqlite3_bind_text(stmt: ?*anyopaque, index: c_int, value: [*:0]const u8,
    n: c_int, destructor: ?*anyopaque) c_int;
extern "c" fn sqlite3_bind_int(stmt: ?*anyopaque, index: c_int, value: c_int) c_int;
extern "c" fn sqlite3_bind_int64(stmt: ?*anyopaque, index: c_int, value: i64) c_int;
extern "c" fn sqlite3_step(stmt: ?*anyopaque) c_int;
extern "c" fn sqlite3_reset(stmt: ?*anyopaque) c_int;
extern "c" fn sqlite3_clear_bindings(stmt: ?*anyopaque) c_int;
extern "c" fn sqlite3_column_int64(stmt: ?*anyopaque, column: c_int) i64;
extern "c" fn sqlite3_finalize(stmt: ?*anyopaque) c_int;
extern "c" fn sqlite3_close(db: ?*anyopaque) c_int;

fn fail(out: [*]u8, cap: usize, message: []const u8) c_int {
    if (cap > 0) {
        _ = std.fmt.bufPrintZ(out[0..cap], "language=Zig;status=FAIL;error={s}", .{message}) catch {};
    }
    return 1;
}

fn digestHex(digest: [32]u8, output: *[65]u8) [:0]const u8 {
    const alphabet = "0123456789abcdef";
    for (digest, 0..) |b, i| {
        output[i * 2] = alphabet[b >> 4];
        output[i * 2 + 1] = alphabet[b & 15];
    }
    output[64] = 0;
    return output[0..64 :0];
}

export fn benchmark_scan(root_w: [*:0]const u16, out: [*]u8, cap: usize) callconv(.C) c_int {
    const allocator = std.heap.page_allocator;
    if (cap == 0) return 1;
    out[0] = 0;
    if (iep_platform_start() == 0) return fail(out, cap, "platform-init");
    defer iep_platform_stop();

    const root_utf8 = std.unicode.utf16LeToUtf8Alloc(allocator, std.mem.span(root_w)) catch
        return fail(out, cap, "root-path-conversion");
    defer allocator.free(root_utf8);

    var db: ?*anyopaque = null;
    if (sqlite3_open(":memory:", &db) != 0) return fail(out, cap, "sqlite-open");
    defer _ = sqlite3_close(db);

    if (sqlite3_exec(db,
        "CREATE TABLE assets(path TEXT PRIMARY KEY,size INTEGER,width INTEGER,height INTEGER,sha256 TEXT NOT NULL);CREATE INDEX idx_assets_sha256 ON assets(sha256);",
        null, null, null) != 0) return fail(out, cap, "sqlite-schema");

    var insert: ?*anyopaque = null;
    if (sqlite3_prepare_v2(db, "INSERT INTO assets(path,size,width,height,sha256) VALUES(?,?,?,?,?)", -1, &insert, null) != 0)
        return fail(out, cap, "sqlite-prepare");
    defer _ = sqlite3_finalize(insert);

    var dir = std.fs.openDirAbsolute(root_utf8, .{ .iterate = true }) catch
        return fail(out, cap, "open-root");
    defer dir.close();
    var walker = dir.walk(allocator) catch return fail(out, cap, "walk-init");
    defer walker.deinit();

    var files: u64 = 0;
    var pixels: u64 = 0;
    var errors: u64 = 0;
    const started = iep_now_ms();

    while (true) {
        const maybe_entry = walker.next() catch { errors += 1; break; };
        if (maybe_entry == null) break;
        const entry = maybe_entry.?;
        if (entry.kind != .file) continue;

        const full = std.fs.path.join(allocator, &.{ root_utf8, entry.path }) catch { errors += 1; continue; };
        defer allocator.free(full);
        const full_z = allocator.dupeZ(u8, full) catch { errors += 1; continue; };
        defer allocator.free(full_z);

        if (iep_is_image_file_utf8(full_z.ptr) == 0) continue;
        var width: u32 = 0;
        var height: u32 = 0;
        var digest: [32]u8 = undefined;
        if (iep_image_dimensions_utf8(full_z.ptr, &width, &height) == 0 or
            iep_sha256_file_utf8(full_z.ptr, &digest) == 0) {
            errors += 1;
            continue;
        }

        const stat = std.fs.cwd().statFile(full) catch { errors += 1; continue; };
        var hex_buf: [65]u8 = undefined;
        const hex = digestHex(digest, &hex_buf);

        if (sqlite3_bind_text(insert, 1, full_z.ptr, -1, null) != 0 or
            sqlite3_bind_int64(insert, 2, @intCast(stat.size)) != 0 or
            sqlite3_bind_int(insert, 3, @intCast(width)) != 0 or
            sqlite3_bind_int(insert, 4, @intCast(height)) != 0 or
            sqlite3_bind_text(insert, 5, hex.ptr, 64, null) != 0 or
            sqlite3_step(insert) != 101) {
            errors += 1;
        } else {
            files += 1;
            pixels += @as(u64, width) * @as(u64, height);
        }
        _ = sqlite3_reset(insert);
        _ = sqlite3_clear_bindings(insert);
    }

    const elapsed = iep_now_ms() - started;
    var count_stmt: ?*anyopaque = null;
    var rows: i64 = 0;
    if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM assets", -1, &count_stmt, null) == 0) {
        if (sqlite3_step(count_stmt) == 100) rows = sqlite3_column_int64(count_stmt, 0);
        _ = sqlite3_finalize(count_stmt);
    }

    var duplicate_stmt: ?*anyopaque = null;
    var duplicate_groups: i64 = 0;
    if (sqlite3_prepare_v2(db,
        "SELECT COUNT(*) FROM (SELECT sha256 FROM assets GROUP BY sha256 HAVING COUNT(*)>1)",
        -1, &duplicate_stmt, null) == 0) {
        if (sqlite3_step(duplicate_stmt) == 100) duplicate_groups = sqlite3_column_int64(duplicate_stmt, 0);
        _ = sqlite3_finalize(duplicate_stmt);
    }

    const pass = files == 10000 and rows == 10000 and duplicate_groups == 1000 and pixels == 40960000 and errors == 0;
    const status = if (pass) "PASS" else "FAIL";
    _ = std.fmt.bufPrintZ(out[0..cap],
        "language=Zig;files={d};rows={d};duplicate_groups={d};source_pixels={d};elapsed_ms={d};errors={d};status={s}",
        .{ files, rows, duplicate_groups, pixels, elapsed, errors, status }) catch {};
    return if (pass) 0 else 1;
}
