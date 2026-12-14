#include "iep/core/ImageMetadataReader.h"

#include <algorithm>
#include <string>
#include <utility>

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincodec.h>
#include <propvarutil.h>
#include <wrl/client.h>
#endif

namespace iep::core {
namespace {

#ifdef _WIN32
using Microsoft::WRL::ComPtr;

class ComApartment final {
public:
    ComApartment()
        : result_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)),
          ownsInitialization_(SUCCEEDED(result_)) {}

    ~ComApartment() {
        if (ownsInitialization_) CoUninitialize();
    }

    [[nodiscard]] bool usable() const {
        return SUCCEEDED(result_) || result_ == RPC_E_CHANGED_MODE;
    }

private:
    HRESULT result_{E_FAIL};
    bool ownsInitialization_{false};
};

struct WicThreadContext final {
    ComApartment apartment;
    ComPtr<IWICImagingFactory> factory;

    WicThreadContext() {
        if (apartment.usable()) {
            (void)CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(factory.GetAddressOf()));
        }
    }
};

struct MetadataState final {
    QJsonObject groups;
    int itemCount{0};
    int visitedCount{0};
    int totalCharacters{0};
    bool truncated{false};
};

constexpr int kMaxMetadataItems = 4096;
constexpr int kMaxMetadataCharacters = 1024 * 1024;
constexpr int kMaxMetadataValueCharacters = 8192;
constexpr ULONG kMaxBinaryValueBytes = 64 * 1024;
constexpr int kMaxMetadataDepth = 8;

QString groupForPath(const QString& path) {
    const QString lower = path.toLower();
    if (lower.contains(QStringLiteral("xmp"))) return QStringLiteral("XMP");
    if (lower.contains(QStringLiteral("iptc")) ||
        lower.contains(QStringLiteral("app13")) ||
        lower.contains(QStringLiteral("8bim"))) return QStringLiteral("IPTC");
    if (lower.contains(QStringLiteral("exif")) ||
        lower.contains(QStringLiteral("app1")) ||
        lower.contains(QStringLiteral("ifd")) ||
        lower.contains(QStringLiteral("gps"))) return QStringLiteral("EXIF");
    return QStringLiteral("Other");
}

QString propVariantToText(const PROPVARIANT& value, const QString& path) {
    if ((value.vt & VT_VECTOR) != 0 && (value.vt & VT_TYPEMASK) == VT_UI1 &&
        value.caub.pElems != nullptr) {
        if (value.caub.cElems > kMaxBinaryValueBytes)
            return QStringLiteral("[binary metadata omitted: %1 bytes]").arg(value.caub.cElems);
        const QByteArray bytes(reinterpret_cast<const char*>(value.caub.pElems),
                               static_cast<qsizetype>(value.caub.cElems));
        if (path.contains(QStringLiteral("xmp"), Qt::CaseInsensitive)) {
            const QString xml = QString::fromUtf8(bytes);
            if (xml.contains(QStringLiteral("xmpmeta"), Qt::CaseInsensitive) ||
                xml.contains(QStringLiteral("rdf:RDF"), Qt::CaseInsensitive))
                return xml.left(kMaxMetadataValueCharacters);
        }
        if (path.contains(QStringLiteral("iptc"), Qt::CaseInsensitive) ||
            path.contains(QStringLiteral("app13"), Qt::CaseInsensitive))
            return QString::fromLatin1(bytes).left(kMaxMetadataValueCharacters);
        return QStringLiteral("base64:") + QString::fromLatin1(bytes.toBase64());
    }
    if (value.vt == VT_BLOB && value.blob.pBlobData != nullptr) {
        if (value.blob.cbSize > kMaxBinaryValueBytes)
            return QStringLiteral("[binary metadata omitted: %1 bytes]").arg(value.blob.cbSize);
        const QByteArray bytes(reinterpret_cast<const char*>(value.blob.pBlobData),
                               static_cast<qsizetype>(value.blob.cbSize));
        if (path.contains(QStringLiteral("xmp"), Qt::CaseInsensitive)) {
            const QString xml = QString::fromUtf8(bytes);
            if (xml.contains(QStringLiteral("xmpmeta"), Qt::CaseInsensitive) ||
                xml.contains(QStringLiteral("rdf:RDF"), Qt::CaseInsensitive))
                return xml.left(kMaxMetadataValueCharacters);
        }
        if (path.contains(QStringLiteral("iptc"), Qt::CaseInsensitive) ||
            path.contains(QStringLiteral("app13"), Qt::CaseInsensitive))
            return QString::fromLatin1(bytes).left(kMaxMetadataValueCharacters);
        return QStringLiteral("base64:") + QString::fromLatin1(bytes.toBase64());
    }

    PWSTR allocatedText = nullptr;
    if (SUCCEEDED(PropVariantToStringAlloc(value, &allocatedText)) && allocatedText != nullptr) {
        QString result = QString::fromWCharArray(allocatedText);
        CoTaskMemFree(allocatedText);
        if (result.size() > kMaxMetadataValueCharacters) {
            result.truncate(kMaxMetadataValueCharacters);
            result += QStringLiteral("…");
        }
        return result;
    }
    return {};
}

QString joinQueryPath(const QString& prefix, const QString& child) {
    if (prefix.isEmpty()) return child;
    if (child.startsWith(QChar(u'/'))) return prefix + child;
    return prefix + QChar(u'/') + child;
}

void addMetadataValue(const QString& path, QString value, MetadataState& state) {
    if (value.isEmpty()) return;
    if (state.itemCount >= kMaxMetadataItems ||
        state.totalCharacters + path.size() + value.size() > kMaxMetadataCharacters) {
        state.truncated = true;
        return;
    }
    const QString groupName = groupForPath(path);
    QJsonObject group = state.groups.value(groupName).toObject();
    group.insert(path, value);
    state.groups.insert(groupName, group);
    ++state.itemCount;
    state.totalCharacters += path.size() + value.size();
}

void enumerateMetadata(IWICMetadataQueryReader* reader, const QString& prefix,
                       MetadataState& state, int depth) {
    if (reader == nullptr) return;
    if (depth > kMaxMetadataDepth || state.itemCount >= kMaxMetadataItems ||
        state.totalCharacters >= kMaxMetadataCharacters) {
        state.truncated = true;
        return;
    }

    ComPtr<IEnumString> enumerator;
    if (FAILED(reader->GetEnumerator(enumerator.GetAddressOf())) || !enumerator) return;

    while (!state.truncated) {
        if (++state.visitedCount > kMaxMetadataItems * 2) {
            state.truncated = true;
            break;
        }
        LPOLESTR rawName = nullptr;
        ULONG fetched = 0;
        const HRESULT nextResult = enumerator->Next(1, &rawName, &fetched);
        if (nextResult != S_OK || fetched != 1) {
            if (rawName != nullptr) CoTaskMemFree(rawName);
            break;
        }
        const std::wstring queryName(rawName);
        CoTaskMemFree(rawName);
        if (queryName.empty() || queryName.size() > 1024) continue;

        const QString query = QString::fromWCharArray(
            queryName.c_str(), static_cast<qsizetype>(queryName.size()));
        const QString fullPath = joinQueryPath(prefix, query);
        PROPVARIANT value;
        PropVariantInit(&value);
        const HRESULT valueResult = reader->GetMetadataByName(queryName.c_str(), &value);
        if (SUCCEEDED(valueResult)) {
            if (value.vt == VT_UNKNOWN && value.punkVal != nullptr) {
                ComPtr<IWICMetadataQueryReader> nestedReader;
                if (SUCCEEDED(value.punkVal->QueryInterface(IID_PPV_ARGS(nestedReader.GetAddressOf()))) &&
                    nestedReader) {
                    enumerateMetadata(nestedReader.Get(), fullPath, state, depth + 1);
                } else {
                    addMetadataValue(fullPath, propVariantToText(value, fullPath), state);
                }
            } else {
                addMetadataValue(fullPath, propVariantToText(value, fullPath), state);
            }
        }
        PropVariantClear(&value);
    }
}
#endif

} // namespace

QImage ImageMetadataReader::decodeWicPreview(const std::filesystem::path& path) {
#ifdef _WIN32
    thread_local WicThreadContext context;
    if (!context.factory || path.empty()) return {};
    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(context.factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
        WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf())) || !decoder) return {};
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.GetAddressOf())) || !frame) return {};
    UINT width = 0, height = 0;
    if (FAILED(frame->GetSize(&width, &height)) || !width || !height ||
        width > 32768 || height > 32768 || static_cast<quint64>(width)*height > 32000000ull) return {};
    QSize target(static_cast<int>(width), static_cast<int>(height));
    if (target.width() > 2048 || target.height() > 2048)
        target.scale(2048, 2048, Qt::KeepAspectRatio);
    target = target.expandedTo(QSize(1,1));
    // Convert to the widely supported WIC BGRA format first. Avoid the scaler
    // entirely when no downsampling is required.
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(context.factory->CreateFormatConverter(converter.GetAddressOf())) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) return {};
    IWICBitmapSource* source=converter.Get();
    ComPtr<IWICBitmapScaler> scaler;
    if (target!=QSize(static_cast<int>(width),static_cast<int>(height))) {
        if (FAILED(context.factory->CreateBitmapScaler(scaler.GetAddressOf())) ||
            FAILED(scaler->Initialize(source,static_cast<UINT>(target.width()),
                static_cast<UINT>(target.height()),WICBitmapInterpolationModeFant))) return {};
        source=scaler.Get();
    }
    // On little-endian Windows ARGB32 is stored in BGRA byte order.
    QImage output(target, QImage::Format_ARGB32);
    if (output.isNull() || output.sizeInBytes() > 2048ll*2048ll*4) return {};
    if (FAILED(source->CopyPixels(nullptr, static_cast<UINT>(output.bytesPerLine()),
        static_cast<UINT>(output.sizeInBytes()), output.bits()))) return {};
    return output.convertToFormat(QImage::Format_RGBA8888);
#else
    (void)path;
    return {};
#endif
}

std::string ImageMetadataReader::readJson(const std::filesystem::path& path) {
#ifdef _WIN32
    thread_local WicThreadContext context;
    MetadataState state;
    if (context.factory && !path.empty()) {
        ComPtr<IWICBitmapDecoder> decoder;
        const HRESULT decoderResult = context.factory->CreateDecoderFromFilename(
            path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
            decoder.GetAddressOf());
        if (SUCCEEDED(decoderResult) && decoder) {
            UINT frameCount = 0;
            if (SUCCEEDED(decoder->GetFrameCount(&frameCount)) && frameCount > 0) {
                ComPtr<IWICBitmapFrameDecode> frame;
                if (SUCCEEDED(decoder->GetFrame(0, frame.GetAddressOf())) && frame) {
                    ComPtr<IWICMetadataQueryReader> reader;
                    if (SUCCEEDED(frame->GetMetadataQueryReader(reader.GetAddressOf())) && reader)
                        enumerateMetadata(reader.Get(), QString(), state, 0);
                }
            }
        }
    }

    QJsonObject root;
    root.insert(QStringLiteral("source"), QStringLiteral("Windows Imaging Component"));
    root.insert(QStringLiteral("groups"), state.groups);
    root.insert(QStringLiteral("itemCount"), state.itemCount);
    root.insert(QStringLiteral("truncated"), state.truncated);
    return QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString();
#else
    (void)path;
    return "{}";
#endif
}

} // namespace iep::core
