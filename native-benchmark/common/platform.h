#pragma once
#include <windows.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

int iep_platform_start(void);
void iep_platform_stop(void);
int iep_is_image_file_w(const wchar_t *path);
int iep_is_image_file_utf8(const char *path);
int iep_sha256_file_w(const wchar_t *path, unsigned char digest[32]);
int iep_sha256_file_utf8(const char *path, unsigned char digest[32]);
int iep_image_dimensions_w(const wchar_t *path, unsigned *width, unsigned *height);
int iep_image_dimensions_utf8(const char *path, unsigned *width, unsigned *height);
int iep_wide_to_utf8(const wchar_t *input, char *output, size_t output_cap);
unsigned long long iep_now_ms(void);

#ifdef __cplusplus
}
#endif
