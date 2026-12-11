#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#include "../thumb_api.h"

extern "C" int benchmark_thumbnails(const char *list_file, const char *out_dir, unsigned workers, char *out, size_t cap) {
    if (!list_file || !out_dir || !out || cap == 0) return 1;
    out[0] = 0;
    try {
        if (workers < 1) workers = 1;
        if (workers > 32) workers = 32;
        std::ifstream input(list_file, std::ios::binary);
        if (!input) { std::snprintf(out, cap, "language=C++;status=FAIL;error=list-open"); return 1; }
        std::vector<std::string> paths;
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\\r') line.pop_back();
            if (!line.empty()) paths.emplace_back(std::move(line));
        }
        if (paths.empty()) { std::snprintf(out, cap, "language=C++;status=FAIL;error=empty-list"); return 1; }
        std::filesystem::create_directories(std::filesystem::u8path(out_dir));
        std::atomic_size_t next{0}, completed{0}, failed{0};
        auto started = std::chrono::steady_clock::now();
        std::vector<std::thread> pool;
        pool.reserve(workers);
        for (unsigned w = 0; w < workers; ++w) {
            pool.emplace_back([&]() {
                if (!iep_thumb_worker_start()) { failed.fetch_add(1, std::memory_order_relaxed); return; }
                for (;;) {
                    const size_t index = next.fetch_add(1, std::memory_order_relaxed);
                    if (index >= paths.size()) break;
                    char target[4096];
                    const int n = std::snprintf(target, sizeof(target), "%s\\thumb_%06llu.jpg", out_dir, (unsigned long long)index);
                    if (n <= 0 || (size_t)n >= sizeof(target) || !iep_thumb_file_utf8(paths[index].c_str(), target, 128))
                        failed.fetch_add(1, std::memory_order_relaxed);
                    else completed.fetch_add(1, std::memory_order_relaxed);
                }
                iep_thumb_worker_stop();
            });
        }
        for (auto &thread : pool) thread.join();
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        const uint64_t peak = iep_thumb_peak_working_set_bytes();
        const bool pass = completed.load() == paths.size() && failed.load() == 0 && pool.size() == workers;
        std::snprintf(out, cap, "language=C++;processed=%llu;failed=%llu;total=%llu;workers=%u;elapsed_ms=%lld;peak_ws_bytes=%llu;status=%s",
            (unsigned long long)completed.load(), (unsigned long long)failed.load(), (unsigned long long)paths.size(), workers,
            (long long)elapsed, (unsigned long long)peak, pass ? "PASS" : "FAIL");
        return pass ? 0 : 1;
    } catch (const std::exception &e) {
        std::snprintf(out, cap, "language=C++;status=FAIL;error=exception");
        return 1;
    }
}
