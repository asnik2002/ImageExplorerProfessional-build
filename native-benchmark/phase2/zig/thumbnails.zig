const std = @import("std");
extern "c" fn iep_thumb_worker_start() c_int;
extern "c" fn iep_thumb_worker_stop() void;
extern "c" fn iep_thumb_file_utf8(input: [*:0]const u8, output: [*:0]const u8, max_side: u32) c_int;
extern "c" fn iep_thumb_peak_working_set_bytes() u64;

const Context = struct {
    paths: []const []const u8,
    output_dir: []const u8,
    next: std.atomic.Value(usize),
    completed: std.atomic.Value(usize),
    failed: std.atomic.Value(usize),
};

fn worker(ctx: *Context) void {
    const allocator = std.heap.page_allocator;
    if (iep_thumb_worker_start() == 0) {
        _ = ctx.failed.fetchAdd(1, .monotonic);
        return;
    }
    defer iep_thumb_worker_stop();
    while (true) {
        const index = ctx.next.fetchAdd(1, .monotonic);
        if (index >= ctx.paths.len) break;
        const input = allocator.dupeZ(u8, ctx.paths[index]) catch {
            _ = ctx.failed.fetchAdd(1, .monotonic);
            continue;
        };
        defer allocator.free(input);
        const output_path = std.fmt.allocPrint(allocator, "{s}/thumb_{d}.jpg", .{ ctx.output_dir, index }) catch {
            _ = ctx.failed.fetchAdd(1, .monotonic);
            continue;
        };
        defer allocator.free(output_path);
        const output = allocator.dupeZ(u8, output_path) catch {
            _ = ctx.failed.fetchAdd(1, .monotonic);
            continue;
        };
        defer allocator.free(output);
        if (iep_thumb_file_utf8(input.ptr, output.ptr, 128) != 0) {
            _ = ctx.completed.fetchAdd(1, .monotonic);
        } else {
            _ = ctx.failed.fetchAdd(1, .monotonic);
        }
    }
}

export fn benchmark_thumbnails(list_file: [*:0]const u8, out_dir: [*:0]const u8, requested_workers: c_uint,
    out: [*]u8, out_cap: usize) callconv(.C) c_int {
    const allocator = std.heap.page_allocator;
    if (out_cap == 0) return 1;
    out[0] = 0;
    const list_path = std.mem.span(list_file);
    const output_dir = std.mem.span(out_dir);
    const content = std.fs.cwd().readFileAlloc(allocator, list_path, 64 * 1024 * 1024) catch {
        _ = std.fmt.bufPrintZ(out[0..out_cap], "language=Zig;status=FAIL;error=list-open", .{}) catch {};
        return 1;
    };
    defer allocator.free(content);
    var path_list = std.ArrayList([]const u8).init(allocator);
    defer path_list.deinit();
    var iter = std.mem.splitScalar(u8, content, '\n');
    while (iter.next()) |raw| {
        var line = raw;
        if (line.len > 0 and line[line.len - 1] == '\r') line = line[0 .. line.len - 1];
        if (line.len > 0) path_list.append(line) catch return 1;
    }
    if (path_list.items.len == 0) {
        _ = std.fmt.bufPrintZ(out[0..out_cap], "language=Zig;status=FAIL;error=empty-list", .{}) catch {};
        return 1;
    }
    std.fs.cwd().makePath(output_dir) catch {
        _ = std.fmt.bufPrintZ(out[0..out_cap], "language=Zig;status=FAIL;error=output-dir", .{}) catch {};
        return 1;
    };
    const workers: usize = @intCast(@min(@max(requested_workers, 1), 32));
    var ctx = Context{
        .paths = path_list.items,
        .output_dir = output_dir,
        .next = std.atomic.Value(usize).init(0),
        .completed = std.atomic.Value(usize).init(0),
        .failed = std.atomic.Value(usize).init(0),
    };
    const timer = std.time.Timer.start() catch return 1;
    const threads = allocator.alloc(std.Thread, workers) catch return 1;
    defer allocator.free(threads);
    var spawned: usize = 0;
    while (spawned < workers) : (spawned += 1) {
        threads[spawned] = std.Thread.spawn(.{}, worker, .{&ctx}) catch break;
    }
    for (threads[0..spawned]) |thread| thread.join();
    const elapsed_ms = timer.read() / std.time.ns_per_ms;
    const done = ctx.completed.load(.monotonic);
    const errors = ctx.failed.load(.monotonic);
    const peak = iep_thumb_peak_working_set_bytes();
    const pass = done == path_list.items.len and errors == 0 and spawned == workers;
    _ = std.fmt.bufPrintZ(out[0..out_cap],
        "language=Zig;processed={d};failed={d};total={d};workers={d};elapsed_ms={d};peak_ws_bytes={d};status={s}",
        .{ done, errors, path_list.items.len, workers, elapsed_ms, peak, if (pass) "PASS" else "FAIL" }) catch {};
    return if (pass) 0 else 1;
}
