#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "../thumb_api.h"

typedef struct {
    char **paths; size_t count; const char *out_dir;
    volatile LONG64 next; volatile LONG64 completed; volatile LONG64 failed;
} Work;

static DWORD WINAPI thumb_worker(LPVOID arg) {
    Work *w = (Work *)arg;
    if (!iep_thumb_worker_start()) { InterlockedIncrement64(&w->failed); return 0; }
    for (;;) {
        LONG64 raw = InterlockedIncrement64(&w->next) - 1;
        size_t index;
        char output[MAX_PATH * 4];
        if (raw < 0 || (unsigned long long)raw >= (unsigned long long)w->count) break;
        index = (size_t)raw;
        if (snprintf(output, sizeof(output), "%s\\thumb_%06llu.jpg", w->out_dir, (unsigned long long)index) <= 0 ||
            !iep_thumb_file_utf8(w->paths[index], output, 128)) InterlockedIncrement64(&w->failed);
        else InterlockedIncrement64(&w->completed);
    }
    iep_thumb_worker_stop();
    return 0;
}

int benchmark_thumbnails(const char *list_file, const char *out_dir, unsigned workers, char *out, size_t cap) {
    FILE *f = NULL; char line[MAX_PATH * 4]; char **paths = NULL; size_t count = 0, alloc = 0;
    HANDLE *threads = NULL; Work work; unsigned i; ULONGLONG started, elapsed; int result = 1;
    if (!list_file || !out_dir || !out || cap == 0) return 1;
    out[0] = 0; if (workers < 1) workers = 1; if (workers > 32) workers = 32;
    f = fopen(list_file, "rb"); if (!f) { snprintf(out,cap,"language=C;status=FAIL;error=list-open"); goto done; }
    while (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line); while (n && (line[n-1]=='\\n' || line[n-1]=='\\r')) line[--n]=0;
        if (!n) continue;
        if (count == alloc) { size_t next = alloc ? alloc * 2 : 4096; char **p = (char **)realloc(paths, next * sizeof(char *)); if (!p) goto done; paths=p; alloc=next; }
        paths[count] = _strdup(line); if (!paths[count]) goto done; count++;
    }
    fclose(f); f = NULL;
    if (!count) { snprintf(out,cap,"language=C;status=FAIL;error=empty-list"); goto done; }
    CreateDirectoryA(out_dir, NULL);
    memset(&work,0,sizeof(work)); work.paths=paths; work.count=count; work.out_dir=out_dir; work.next=-1;
    threads = (HANDLE *)calloc(workers,sizeof(HANDLE)); if (!threads) goto done;
    started = GetTickCount64();
    for (i=0;i<workers;i++) { threads[i]=CreateThread(NULL,0,thumb_worker,&work,0,NULL); if (!threads[i]) { InterlockedIncrement64(&work.failed); break; } }
    for (unsigned j=0;j<i;j++) WaitForSingleObject(threads[j],INFINITE);
    elapsed = GetTickCount64()-started;
    for (unsigned j=0;j<i;j++) CloseHandle(threads[j]);
    {
        uint64_t peak=iep_thumb_peak_working_set_bytes();
        int pass=(i==workers && (size_t)work.completed==count && work.failed==0);
        snprintf(out,cap,"language=C;processed=%lld;failed=%lld;total=%llu;workers=%u;elapsed_ms=%llu;peak_ws_bytes=%llu;status=%s",
            work.completed,work.failed,(unsigned long long)count,workers,(unsigned long long)elapsed,(unsigned long long)peak,pass?"PASS":"FAIL");
        result=pass?0:1;
    }
done:
    if (f) fclose(f);
    if (threads) free(threads);
    for (size_t j=0;j<count;j++) free(paths[j]);
    free(paths);
    if (result && !out[0]) snprintf(out,cap,"language=C;status=FAIL;error=allocation-or-thread");
    return result;
}
