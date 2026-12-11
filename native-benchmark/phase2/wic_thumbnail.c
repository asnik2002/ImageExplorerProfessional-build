#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincodec.h>
#include <objbase.h>
#include <psapi.h>
#include <strsafe.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "thumb_api.h"

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "psapi.lib")

static __declspec(thread) IWICImagingFactory *g_thread_factory = NULL;
static __declspec(thread) int g_thread_com_owned = 0;

static int utf8_to_wide(const char *src, wchar_t *dst, size_t cap) {
    int n;
    if (!src || !dst || cap == 0 || cap > INT_MAX) return 0;
    n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, src, -1, dst, (int)cap);
    return n > 0;
}

int iep_thumb_worker_start(void) {
    HRESULT hr;
    if (g_thread_factory) return 1;
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) g_thread_com_owned = 1;
    else if (hr != RPC_E_CHANGED_MODE) return 0;
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IWICImagingFactory, (void **)&g_thread_factory);
    if (FAILED(hr) || !g_thread_factory) {
        if (g_thread_com_owned) CoUninitialize();
        g_thread_com_owned = 0;
        g_thread_factory = NULL;
        return 0;
    }
    return 1;
}

void iep_thumb_worker_stop(void) {
    if (g_thread_factory) {
        IUnknown_Release((IUnknown *)g_thread_factory);
        g_thread_factory = NULL;
    }
    if (g_thread_com_owned) {
        CoUninitialize();
        g_thread_com_owned = 0;
    }
}

static int magick_fallback(const wchar_t *input, const wchar_t *output, unsigned max_side) {
    wchar_t magick[MAX_PATH * 4], command[MAX_PATH * 12];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD n = GetEnvironmentVariableW(L"IEP_MAGICK_EXE", magick, (DWORD)(sizeof(magick)/sizeof(magick[0])));
    DWORD wait_result, exit_code = 1;
    if (n == 0 || n >= (DWORD)(sizeof(magick)/sizeof(magick[0]))) {
        wcscpy_s(magick, sizeof(magick)/sizeof(magick[0]), L"magick.exe");
    }
    if (FAILED(StringCchPrintfW(command, sizeof(command)/sizeof(command[0]),
        L"\"%ls\" -limit memory 256MiB -limit map 512MiB -limit area 200000000 -limit time 90 \"%ls\" -flatten -auto-orient -thumbnail %ux%u> \"jpeg:%ls\"",
        magick, input, max_side, max_side, output))) return 0;
    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    ZeroMemory(&pi, sizeof(pi));
    if (!CreateProcessW(magick, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return 0;
    wait_result = WaitForSingleObject(pi.hProcess, 120000);
    if (wait_result == WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code == 0) {
        DWORD attrs = GetFileAttributesW(output);
        if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
            LARGE_INTEGER size; WIN32_FILE_ATTRIBUTE_DATA data;
            if (GetFileAttributesExW(output, GetFileExInfoStandard, &data)) {
                size.HighPart = data.nFileSizeHigh; size.LowPart = data.nFileSizeLow;
                if (size.QuadPart > 0) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); return 1; }
            }
        }
    }
    if (wait_result == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    DeleteFileW(output);
    return 0;
}

int iep_thumb_file_utf8(const char *input_utf8, const char *output_utf8, unsigned max_side) {
    wchar_t input[MAX_PATH * 4], output[MAX_PATH * 4];
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapScaler *scaler = NULL;
    IWICFormatConverter *converter = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame_encoder = NULL;
    IPropertyBag2 *options = NULL;
    HRESULT hr;
    UINT width = 0, height = 0, target_w = 0, target_h = 0;
    WICPixelFormatGUID pixel_format = GUID_WICPixelFormat24bppBGR;
    int ok = 0;
    if (!g_thread_factory || !input_utf8 || !output_utf8 || max_side == 0 ||
        !utf8_to_wide(input_utf8, input, sizeof(input)/sizeof(input[0])) ||
        !utf8_to_wide(output_utf8, output, sizeof(output)/sizeof(output[0]))) return 0;

    hr = IWICImagingFactory_CreateDecoderFromFilename(g_thread_factory, input, NULL, GENERIC_READ,
        WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) goto cleanup;
    hr = IWICBitmapDecoder_GetFrame(decoder, 0, &frame);
    if (FAILED(hr) || !frame) goto cleanup;
    hr = IWICBitmapFrameDecode_GetSize(frame, &width, &height);
    if (FAILED(hr) || width == 0 || height == 0) goto cleanup;

    if (width >= height) {
        target_w = width > max_side ? max_side : width;
        target_h = (UINT)(((unsigned long long)height * target_w + width / 2) / width);
    } else {
        target_h = height > max_side ? max_side : height;
        target_w = (UINT)(((unsigned long long)width * target_h + height / 2) / height);
    }
    if (target_w == 0) target_w = 1;
    if (target_h == 0) target_h = 1;

    hr = IWICImagingFactory_CreateBitmapScaler(g_thread_factory, &scaler);
    if (FAILED(hr) || !scaler) goto cleanup;
    hr = IWICBitmapScaler_Initialize(scaler, (IWICBitmapSource *)frame, target_w, target_h,
                                     WICBitmapInterpolationModeFant);
    if (FAILED(hr)) goto cleanup;

    hr = IWICImagingFactory_CreateEncoder(g_thread_factory, &GUID_ContainerFormatJpeg, NULL, &encoder);
    if (FAILED(hr) || !encoder) goto cleanup;
    hr = IWICImagingFactory_CreateStream(g_thread_factory, &stream);
    if (FAILED(hr) || !stream) goto cleanup;
    hr = IWICStream_InitializeFromFilename(stream, output, GENERIC_WRITE);
    if (FAILED(hr)) goto cleanup;
    hr = IWICBitmapEncoder_Initialize(encoder, (IStream *)stream, WICBitmapEncoderNoCache);
    if (FAILED(hr)) goto cleanup;
    hr = IWICBitmapEncoder_CreateNewFrame(encoder, &frame_encoder, &options);
    if (FAILED(hr) || !frame_encoder) goto cleanup;
    hr = IWICBitmapFrameEncode_Initialize(frame_encoder, options);
    if (FAILED(hr)) goto cleanup;
    hr = IWICBitmapFrameEncode_SetSize(frame_encoder, target_w, target_h);
    if (FAILED(hr)) goto cleanup;
    hr = IWICBitmapFrameEncode_SetPixelFormat(frame_encoder, &pixel_format);
    if (FAILED(hr)) goto cleanup;

    hr = IWICImagingFactory_CreateFormatConverter(g_thread_factory, &converter);
    if (FAILED(hr) || !converter) goto cleanup;
    hr = IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)scaler,
        &pixel_format, WICBitmapDitherTypeNone, NULL, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) goto cleanup;
    hr = IWICBitmapFrameEncode_WriteSource(frame_encoder, (IWICBitmapSource *)converter, NULL);
    if (FAILED(hr)) goto cleanup;
    hr = IWICBitmapFrameEncode_Commit(frame_encoder);
    if (FAILED(hr)) goto cleanup;
    hr = IWICBitmapEncoder_Commit(encoder);
    if (FAILED(hr)) goto cleanup;
    ok = 1;

cleanup:
    if (options) IUnknown_Release((IUnknown *)options);
    if (frame_encoder) IUnknown_Release((IUnknown *)frame_encoder);
    if (converter) IUnknown_Release((IUnknown *)converter);
    if (encoder) IUnknown_Release((IUnknown *)encoder);
    if (stream) IUnknown_Release((IUnknown *)stream);
    if (scaler) IUnknown_Release((IUnknown *)scaler);
    if (frame) IUnknown_Release((IUnknown *)frame);
    if (decoder) IUnknown_Release((IUnknown *)decoder);
    if (!ok) {
        DeleteFileW(output);
        ok = magick_fallback(input, output, max_side);
    }
    return ok;
}

uint64_t iep_thumb_peak_working_set_bytes(void) {
    PROCESS_MEMORY_COUNTERS_EX pmc;
    memset(&pmc, 0, sizeof(pmc));
    pmc.cb = sizeof(pmc);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pmc, sizeof(pmc))) return 0;
    return (uint64_t)pmc.PeakWorkingSetSize;
}
