#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "thumb_api.h"

#define WM_THUMB_DONE (WM_APP + 7)
static HWND g_hwnd;
static char g_list[32768], g_outdir[32768], g_report[32768], g_result[2048];
static unsigned g_workers;
static volatile LONG g_rc = 1;
static ULONGLONG g_last_tick = 0, g_max_gap = 0;
static unsigned long long g_ticks = 0;
static HANDLE g_worker_thread = NULL;

static int wide_to_utf8(const wchar_t *src, char *dst, size_t cap) {
    if (!src || !dst || cap == 0 || cap > INT_MAX) return 0;
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, src, -1, dst, (int)cap, NULL, NULL) > 0;
}

static DWORD WINAPI background_work(LPVOID unused) {
    (void)unused;
    int rc = benchmark_thumbnails(g_list, g_outdir, g_workers, g_result, sizeof(g_result));
    InterlockedExchange(&g_rc, rc);
    PostMessageW(g_hwnd, WM_THUMB_DONE, (WPARAM)rc, 0);
    return (DWORD)rc;
}

static void write_report(void) {
    FILE *f = fopen(g_report, "wb");
    if (!f) return;
    fprintf(f,
        "{\n  \"timer_interval_ms\": 100,\n  \"timer_ticks\": %llu,\n  \"max_timer_gap_ms\": %llu,\n  \"responsive_under_500ms\": %s,\n  \"benchmark_exit_code\": %ld,\n  \"benchmark_result\": \"%s\"\n}\n",
        g_ticks, (unsigned long long)g_max_gap, g_max_gap <= 500 ? "true" : "false", (long)g_rc, g_result);
    fclose(f);
}

static LRESULT CALLBACK wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        g_last_tick = GetTickCount64();
        SetTimer(hwnd, 1, 100, NULL);
        SetWindowTextW(hwnd, L"IEP Native Thumbnail Benchmark — background processing");
        g_worker_thread = CreateThread(NULL, 0, background_work, NULL, 0, NULL);
        if (!g_worker_thread) {
            InterlockedExchange(&g_rc, 2);
            strcpy_s(g_result, sizeof(g_result), "status=FAIL;error=worker-thread-create");
            PostMessageW(hwnd, WM_THUMB_DONE, 2, 0);
        }
        return 0;
    case WM_TIMER: {
        ULONGLONG now = GetTickCount64();
        ULONGLONG gap = now - g_last_tick;
        g_last_tick = now;
        if (gap > g_max_gap) g_max_gap = gap;
        ++g_ticks;
        return 0;
    }
    case WM_THUMB_DONE:
        KillTimer(hwnd, 1);
        write_report();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show) {
    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    WNDCLASSEXW wc;
    HWND hwnd;
    MSG msg;
    (void)previous; (void)command_line;
    if (!argv || argc < 5) { if (argv) LocalFree(argv); return 2; }
    if (!wide_to_utf8(argv[1], g_list, sizeof(g_list)) ||
        !wide_to_utf8(argv[2], g_outdir, sizeof(g_outdir)) ||
        !wide_to_utf8(argv[4], g_report, sizeof(g_report))) {
        LocalFree(argv); return 3;
    }
    g_workers = (unsigned)wcstoul(argv[3], NULL, 10);
    LocalFree(argv);
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = wndproc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"IEPThumbHeartbeatWindow";
    if (!RegisterClassExW(&wc)) return 4;
    hwnd = CreateWindowExW(0, wc.lpszClassName, L"IEP Thumbnail Benchmark",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 560, 180,
        NULL, NULL, instance, NULL);
    if (!hwnd) return 5;
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (g_worker_thread) {
        WaitForSingleObject(g_worker_thread, INFINITE);
        CloseHandle(g_worker_thread);
    }
    return (int)g_rc;
}
