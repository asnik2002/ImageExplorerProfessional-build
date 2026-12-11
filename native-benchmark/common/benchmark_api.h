#pragma once
#include <stddef.h>
#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

int benchmark_scan(const wchar_t *root, char *out, size_t out_cap);

#ifdef __cplusplus
}
#endif
