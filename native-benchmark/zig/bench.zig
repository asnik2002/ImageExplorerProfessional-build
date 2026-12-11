const std = @import("std");
pub fn main() !void {
    const a = std.heap.page_allocator;
    const args = try std.process.argsAlloc(a);
    defer std.process.argsFree(a, args);
    if (args.len < 2) { std.debug.print("usage: bench.exe FILE\\n", .{}); std.process.exit(2); }
    const f = std.fs.cwd().openFile(args[1], .{}) catch { std.process.exit(3); };
    defer f.close();
    var buf: [1024 * 1024]u8 = undefined;
    var h: u64 = 14695981039346656037;
    var n: u64 = 0;
    const timer = try std.time.Timer.start();
    while (true) {
        const k = try f.read(&buf);
        if (k == 0) break;
        for (buf[0..k]) |x| { h ^= x; h *%= 1099511628211; }
        n += k;
    }
    const ms = @as(f64, @floatFromInt(timer.read())) / 1_000_000.0;
    const out = std.io.getStdOut().writer();
    try out.print("bytes={d} hash={x:0>16} elapsed_ms={d:.3}\\n", .{n,h,ms});
}