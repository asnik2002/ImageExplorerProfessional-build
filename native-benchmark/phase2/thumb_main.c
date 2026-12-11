#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "thumb_api.h"
static int wide_to_utf8(const wchar_t *src, char *dst, size_t cap) {
    if (!src || !dst || cap == 0 || cap > INT_MAX) return 0;
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, src, -1, dst, (int)cap, NULL, NULL) > 0;
}
int wmain(int argc, wchar_t **argv) {
    char list[32768], output[32768], result[2048] = {0};
    unsigned workers; int rc;
    if (argc < 4) { fwprintf(stderr, L"Usage: IEPThumb-<lang>.exe <files.txt> <output-dir> <workers>\n"); return 2; }
    if (!wide_to_utf8(argv[1], list, sizeof(list)) || !wide_to_utf8(argv[2], output, sizeof(output))) return 3;
    workers = (unsigned)wcstoul(argv[3], NULL, 10);
    rc = benchmark_thumbnails(list, output, workers, result, sizeof(result));
    puts(result[0] ? result : "status=FAIL;error=no-result");
    return rc;
}
