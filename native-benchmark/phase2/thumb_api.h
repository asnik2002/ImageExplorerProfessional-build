#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int iep_thumb_worker_start(void);
void iep_thumb_worker_stop(void);
int iep_thumb_file_utf8(const char *input_utf8, const char *output_utf8, unsigned max_side);
uint64_t iep_thumb_peak_working_set_bytes(void);
int benchmark_thumbnails(const char *list_file_utf8, const char *output_dir_utf8, unsigned workers, char *out, size_t out_cap);
#ifdef __cplusplus
}
#endif
