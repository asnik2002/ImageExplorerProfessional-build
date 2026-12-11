#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include "benchmark_api.h"

int wmain(int argc, wchar_t **argv) {
    char output[2048] = {0};
    int rc;
    if (argc < 2) {
        fwprintf(stderr, L"Usage: IEPBenchmark-<language>.exe <image-folder>\n");
        return 2;
    }
    rc = benchmark_scan(argv[1], output, sizeof(output));
    puts(output[0] ? output : "status=FAIL;error=no-result");
    return rc;
}
