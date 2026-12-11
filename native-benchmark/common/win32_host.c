#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <objbase.h>
#include <stdio.h>
#include <string.h>
#include "benchmark_api.h"

#define ID_PATH 1001
#define ID_BROWSE 1002
#define ID_RUN 1003
#define ID_OUTPUT 1004

static HWND g_path, g_output;

static void set_utf8_text(HWND control, const char *text) {
    int needed = MultiByteToWideChar(CP_UTF8, 0, text ? text : "", -1, NULL, 0);
    if (needed <= 0) { SetWindowTextW(control, L"Не удалось преобразовать результат."); return; }
    wchar_t *wide = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)needed * sizeof(wchar_t));
    if (!wide) return;
    MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, needed);
    SetWindowTextW(control, wide);
    HeapFree(GetProcessHeap(), 0, wide);
}

static void browse_folder(HWND owner) {
    BROWSEINFOW bi;
    LPITEMIDLIST pidl;
    wchar_t path[MAX_PATH];
    ZeroMemory(&bi, sizeof(bi));
    bi.hwndOwner = owner;
    bi.lpszTitle = L"Выберите папку с изображениями";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        if (SHGetPathFromIDListW(pidl, path)) SetWindowTextW(g_path, path);
        CoTaskMemFree(pidl);
    }
    CoUninitialize();
}

static void run_scan(HWND owner) {
    wchar_t path[32768];
    char result[2048] = {0};
    GetWindowTextW(g_path, path, (int)(sizeof(path) / sizeof(path[0])));
    if (!path[0]) {
        MessageBoxW(owner, L"Сначала выберите папку.", L"ImageExplorer benchmark", MB_OK | MB_ICONINFORMATION);
        return;
    }
    EnableWindow(GetDlgItem(owner, ID_RUN), FALSE);
    SetWindowTextW(g_output, L"Выполняется сканирование, декодирование, SHA-256 и запись в SQLite...");
    UpdateWindow(g_output);
    int rc = benchmark_scan(path, result, sizeof(result));
    set_utf8_text(g_output, result);
    EnableWindow(GetDlgItem(owner, ID_RUN), TRUE);
    if (rc != 0) MessageBoxW(owner, L"Измерение завершилось с ошибкой. Подробности показаны ниже.", L"ImageExplorer benchmark", MB_OK | MB_ICONERROR);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        wchar_t default_path[1024] = L"";
        DWORD n = GetEnvironmentVariableW(L"USERPROFILE", default_path, 900);
        if (n > 0 && n < 900) wcscat_s(default_path, 1024, L"\\Pictures");
        CreateWindowW(L"STATIC", L"Папка с изображениями:", WS_CHILD | WS_VISIBLE,
                      18, 18, 260, 24, hwnd, NULL, NULL, NULL);
        g_path = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", default_path,
                      WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                      18, 46, 650, 28, hwnd, (HMENU)ID_PATH, NULL, NULL);
        CreateWindowW(L"BUTTON", L"Обзор...", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                      680, 46, 100, 28, hwnd, (HMENU)ID_BROWSE, NULL, NULL);
        CreateWindowW(L"BUTTON", L"Запустить измерение", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                      18, 88, 190, 34, hwnd, (HMENU)ID_RUN, NULL, NULL);
        g_output = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT",
                      L"Стенд использует Win32, WIC, Windows CNG и одну версию SQLite.\r\nВыберите папку и запустите измерение.",
                      WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL,
                      18, 138, 762, 390, hwnd, (HMENU)ID_OUTPUT, NULL, NULL);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == ID_BROWSE) { browse_folder(hwnd); return 0; }
        if (LOWORD(wp) == ID_RUN) { run_scan(hwnd); return 0; }
        break;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR command_line, int show) {
    const wchar_t *class_name = L"IEPNativeBenchmarkWindow";
    WNDCLASSEXW wc;
    HWND hwnd;
    MSG msg;
    (void)previous; (void)command_line;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = window_proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = class_name;
    if (!RegisterClassExW(&wc)) return 1;
    hwnd = CreateWindowExW(0, class_name, L"ImageExplorerProfessional — Native Language Benchmark",
                           WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 820, 590,
                           NULL, NULL, instance, NULL);
    if (!hwnd) return 1;
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
