#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <wincodec.h>
#include <objbase.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <limits.h>
#include "platform.h"

#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

static BCRYPT_ALG_HANDLE g_sha256 = NULL;
static IWICImagingFactory *g_wic = NULL;
static int g_com_owned = 0;

int iep_platform_start(void) {
    HRESULT hr;
    ULONG object_len = 0, returned = 0;
    if (g_sha256 && g_wic) return 1;

    if (BCryptOpenAlgorithmProvider(&g_sha256, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0)
        return 0;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) g_com_owned = 1;
    else if (hr != RPC_E_CHANGED_MODE) {
        BCryptCloseAlgorithmProvider(g_sha256, 0);
        g_sha256 = NULL;
        return 0;
    }

    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                          &IID_IWICImagingFactory, (void **)&g_wic);
    if (FAILED(hr) || !g_wic) {
        if (g_com_owned) CoUninitialize();
        g_com_owned = 0;
        BCryptCloseAlgorithmProvider(g_sha256, 0);
        g_sha256 = NULL;
        return 0;
    }

    if (BCryptGetProperty(g_sha256, BCRYPT_OBJECT_LENGTH, (PUCHAR)&object_len,
                         sizeof(object_len), &returned, 0) < 0 || object_len == 0) {
        IUnknown_Release((IUnknown *)g_wic);
        g_wic = NULL;
        if (g_com_owned) CoUninitialize();
        g_com_owned = 0;
        BCryptCloseAlgorithmProvider(g_sha256, 0);
        g_sha256 = NULL;
        return 0;
    }
    return 1;
}

void iep_platform_stop(void) {
    if (g_wic) {
        IUnknown_Release((IUnknown *)g_wic);
        g_wic = NULL;
    }
    if (g_sha256) {
        BCryptCloseAlgorithmProvider(g_sha256, 0);
        g_sha256 = NULL;
    }
    if (g_com_owned) {
        CoUninitialize();
        g_com_owned = 0;
    }
}

int iep_is_image_file_w(const wchar_t *path) {
    const wchar_t *ext;
    if (!path) return 0;
    ext = wcsrchr(path, L'.');
    if (!ext) return 0;
    return _wcsicmp(ext, L".bmp") == 0 ||
           _wcsicmp(ext, L".png") == 0 ||
           _wcsicmp(ext, L".jpg") == 0 ||
           _wcsicmp(ext, L".jpeg") == 0 ||
           _wcsicmp(ext, L".gif") == 0 ||
           _wcsicmp(ext, L".tif") == 0 ||
           _wcsicmp(ext, L".tiff") == 0 ||
           _wcsicmp(ext, L".ico") == 0;
}

int iep_wide_to_utf8(const wchar_t *input, char *output, size_t output_cap) {
    int needed;
    if (!input || !output || output_cap == 0 || output_cap > INT_MAX) return 0;
    needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, input, -1,
                                 output, (int)output_cap, NULL, NULL);
    return needed > 0;
}

static int utf8_to_wide(const char *input, wchar_t *output, size_t output_cap) {
    int needed;
    if (!input || !output || output_cap == 0 || output_cap > INT_MAX) return 0;
    needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, input, -1,
                                 output, (int)output_cap);
    return needed > 0;
}

int iep_is_image_file_utf8(const char *path) {
    wchar_t wide[32768];
    return utf8_to_wide(path, wide, 32768) && iep_is_image_file_w(wide);
}

int iep_sha256_file_w(const wchar_t *path, unsigned char digest[32]) {
    HANDLE file = INVALID_HANDLE_VALUE;
    BCRYPT_HASH_HANDLE hash = NULL;
    PUCHAR object = NULL;
    ULONG object_len = 0, returned = 0;
    unsigned char buffer[1024 * 128];
    DWORD read_bytes = 0;
    int ok = 0;

    if (!path || !digest || !g_sha256) return 0;
    if (BCryptGetProperty(g_sha256, BCRYPT_OBJECT_LENGTH, (PUCHAR)&object_len,
                          sizeof(object_len), &returned, 0) < 0 || object_len == 0)
        return 0;

    object = (PUCHAR)HeapAlloc(GetProcessHeap(), 0, object_len);
    if (!object) return 0;

    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (file == INVALID_HANDLE_VALUE) goto cleanup;

    if (BCryptCreateHash(g_sha256, &hash, object, object_len, NULL, 0, 0) < 0)
        goto cleanup;

    for (;;) {
        if (!ReadFile(file, buffer, sizeof(buffer), &read_bytes, NULL)) goto cleanup;
        if (read_bytes == 0) break;
        if (BCryptHashData(hash, buffer, read_bytes, 0) < 0) goto cleanup;
    }

    if (BCryptFinishHash(hash, digest, 32, 0) < 0) goto cleanup;
    ok = 1;

cleanup:
    if (hash) BCryptDestroyHash(hash);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    if (object) HeapFree(GetProcessHeap(), 0, object);
    return ok;
}

int iep_sha256_file_utf8(const char *path, unsigned char digest[32]) {
    wchar_t wide[32768];
    return utf8_to_wide(path, wide, 32768) && iep_sha256_file_w(wide, digest);
}

int iep_image_dimensions_w(const wchar_t *path, unsigned *width, unsigned *height) {
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapScaler *scaler = NULL;
    IWICFormatConverter *converter = NULL;
    HRESULT hr;
    UINT source_w = 0, source_h = 0, thumb_w = 0, thumb_h = 0;
    BYTE pixels[64 * 64 * 4];
    UINT stride = 0, buffer_size = 0;
    int ok = 0;
    if (!path || !width || !height || !g_wic) return 0;

    hr = IWICImagingFactory_CreateDecoderFromFilename(
        g_wic, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) goto cleanup;

    hr = IWICBitmapDecoder_GetFrame(decoder, 0, &frame);
    if (FAILED(hr) || !frame) goto cleanup;

    hr = IWICBitmapFrameDecode_GetSize(frame, &source_w, &source_h);
    if (FAILED(hr) || source_w == 0 || source_h == 0) goto cleanup;

    if (source_w >= source_h) {
        thumb_w = source_w > 32 ? 32 : source_w;
        thumb_h = (UINT)(((unsigned long long)source_h * thumb_w + source_w / 2) / source_w);
    } else {
        thumb_h = source_h > 32 ? 32 : source_h;
        thumb_w = (UINT)(((unsigned long long)source_w * thumb_h + source_h / 2) / source_h);
    }
    if (thumb_w == 0) thumb_w = 1;
    if (thumb_h == 0) thumb_h = 1;

    hr = IWICImagingFactory_CreateBitmapScaler(g_wic, &scaler);
    if (FAILED(hr) || !scaler) goto cleanup;
    hr = IWICBitmapScaler_Initialize(scaler, (IWICBitmapSource *)frame,
        thumb_w, thumb_h, WICBitmapInterpolationModeFant);
    if (FAILED(hr)) goto cleanup;

    hr = IWICImagingFactory_CreateFormatConverter(g_wic, &converter);
    if (FAILED(hr) || !converter) goto cleanup;
    hr = IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)scaler,
        &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0,
        WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) goto cleanup;

    stride = thumb_w * 4;
    buffer_size = stride * thumb_h;
    hr = IWICBitmapSource_CopyPixels((IWICBitmapSource *)converter, NULL,
        stride, buffer_size, pixels);
    if (FAILED(hr)) goto cleanup;

    *width = source_w;
    *height = source_h;
    ok = 1;

cleanup:
    if (converter) IUnknown_Release((IUnknown *)converter);
    if (scaler) IUnknown_Release((IUnknown *)scaler);
    if (frame) IUnknown_Release((IUnknown *)frame);
    if (decoder) IUnknown_Release((IUnknown *)decoder);
    return ok;
}

int iep_image_dimensions_utf8(const char *path, unsigned *width, unsigned *height) {
    wchar_t wide[32768];
    return utf8_to_wide(path, wide, 32768) && iep_image_dimensions_w(wide, width, height);
}

unsigned long long iep_now_ms(void) {
    return (unsigned long long)GetTickCount64();
}
