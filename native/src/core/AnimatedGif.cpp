#include "iep/core/AnimatedGif.h"
#include "iep/core/ImageDecoder.h"
#include "iep/core/SafeFileOps.h"
#include <gif_lib.h>
#include <QBuffer>
#include <QByteArray>
#include <QIODevice>
#include <QFileInfo>
#include <QPainter>
#include <array>
#include <memory>

namespace iep::core {
namespace {
int writeBytes(GifFileType* gif, const GifByteType* bytes, int n) {
    auto* output = static_cast<QIODevice*>(gif->UserData);
    constexpr qint64 maximumEncodedBytes = 256ll * 1024 * 1024;
    if (output == nullptr || n <= 0) return 0;
    const qint64 position = output->pos();
    if (position < 0 || qint64(n) > maximumEncodedBytes - position) return 0;
    const qint64 written = output->write(reinterpret_cast<const char*>(bytes), qint64(n));
    return written == n ? n : 0;
}

QString loadPhoto(const QString& path, QSize size, QImage& canvas) {
    auto decoded = ImageDecoder::decodePreview(std::filesystem::path(path.toStdWString()), size);
    if (!decoded.ok()) return path + QStringLiteral(" — ") + decoded.error;
    canvas = QImage(size, QImage::Format_RGB32);
    if (canvas.isNull()) return QStringLiteral("Недостаточно памяти для кадра.");
    canvas.fill(Qt::black);
    QRect box(QPoint(), decoded.image.size().scaled(size, Qt::KeepAspectRatio).expandedTo(QSize(1,1)));
    box.moveCenter(canvas.rect().center());
    QPainter p(&canvas);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(box, decoded.image);
    return {};
}

bool writeFrame(GifFileType* gif, const QImage& rgb, int centiseconds, const std::atomic_bool& cancel) {
    QImage indexed = rgb.convertToFormat(QImage::Format_Indexed8, Qt::DiffuseDither);
    if (indexed.isNull()) return false;
    std::array<GifColorType,256> colors{};
    const auto table = indexed.colorTable();
    for (int i = 0; i < table.size(); ++i) {
        const QRgb c = table[i];
        colors[i] = {GifByteType(qRed(c)), GifByteType(qGreen(c)), GifByteType(qBlue(c))};
    }
    std::unique_ptr<ColorMapObject, decltype(&GifFreeMapObject)> map(GifMakeMapObject(256, colors.data()), GifFreeMapObject);
    const GifByteType control[]{4, GifByteType(centiseconds & 255), GifByteType(centiseconds >> 8), 0};
    if (!map || EGifPutExtension(gif, GRAPHICS_EXT_FUNC_CODE, 4, control) == GIF_ERROR ||
        EGifPutImageDesc(gif, 0, 0, rgb.width(), rgb.height(), false, map.get()) == GIF_ERROR) return false;
    for (int y = 0; y < indexed.height(); ++y)
        if (cancel.load() || EGifPutLine(gif, indexed.scanLine(y), indexed.width()) == GIF_ERROR) return false;
    return true;
}
}

QString writeAnimatedGif(const QStringList& sources, const QString& output,
                         const GifOptions& options, const std::atomic_bool& cancel) {
    if (sources.size() < 2 || sources.size() > 100 || options.size.isEmpty() ||
        options.size.width() > 1280 || options.size.height() > 1280 ||
        options.holdMs < 100 || options.holdMs > 10000) return QStringLiteral("Недопустимые параметры GIF.");
    if (QFileInfo::exists(output)) return QStringLiteral("Выберите новое имя: файл уже существует.");
    // Encode into a bounded memory buffer. Reopening a QTemporaryFile through
    // the exclusive Windows SafeFileOps source handle can conflict with the
    // temporary file's own handle lifetime; QBuffer avoids that second handle.
    // The completed bytes are committed once through SafeFileOps' atomic writer.
    QByteArray encoded;
    QBuffer outputBuffer(&encoded);
    if (!outputBuffer.open(QIODevice::WriteOnly))
        return QStringLiteral("Не удалось открыть буфер GIF.");
    int code = 0;
    auto* gif = EGifOpen(&outputBuffer, writeBytes, &code);
    if (!gif) {
        outputBuffer.close();
        return QStringLiteral("Ошибка инициализации GIF.");
    }
    EGifSetGifVersion(gif, true);
    bool ok = EGifPutScreenDesc(gif, options.size.width(), options.size.height(), 8, 0, nullptr) != GIF_ERROR;
    if (ok && options.loop) {
        const GifByteType loop[]{1,0,0};
        ok = EGifPutExtensionLeader(gif, APPLICATION_EXT_FUNC_CODE) != GIF_ERROR &&
             EGifPutExtensionBlock(gif, 11, "NETSCAPE2.0") != GIF_ERROR &&
             EGifPutExtensionBlock(gif, 3, loop) != GIF_ERROR && EGifPutExtensionTrailer(gif) != GIF_ERROR;
    }
    QImage first, current;
    QString error = loadPhoto(sources.first(), options.size, first);
    current = first;
    for (int i = 0; ok && error.isEmpty() && !cancel.load() && i < sources.size(); ++i) {
        ok = writeFrame(gif, current, (options.holdMs + 5) / 10, cancel);
        const bool last = i + 1 == sources.size();
        if (!ok || (last && (!options.loop || options.effect == GifEffect::Cut))) break;
        QImage next;
        if (last) next = first;
        else error = loadPhoto(sources[i + 1], options.size, next);
        if (!error.isEmpty()) break;
        for (int step = 1; options.effect != GifEffect::Cut && step <= 5 && ok && !cancel.load(); ++step) {
            QImage frame = current.copy();
            QPainter p(&frame);
            const int offset = frame.width() * step / 6;
            if (options.effect == GifEffect::Dissolve) p.setOpacity(step / 6.0);
            if (options.effect == GifEffect::Wipe) p.setClipRect(0, 0, offset, frame.height());
            if (options.effect == GifEffect::Slide) p.drawImage(-offset, 0, current);
            p.drawImage(options.effect == GifEffect::Slide ? frame.width() - offset : 0, 0, next);
            p.end();
            ok = writeFrame(gif, frame, 8, cancel);
        }
        current = next;
    }
    if (EGifCloseFile(gif, &code) == GIF_ERROR) ok = false;
    outputBuffer.close();
    if (cancel.load()) return QStringLiteral("Отменено.");
    if (!error.isEmpty()) return error;
    if (!ok || encoded.isEmpty())
        return QStringLiteral("Ошибка записи GIF. Проверьте место на диске и лимит 256 МиБ.");
    const auto saved = SafeFileOps::writeNewAtomically(
        std::filesystem::path(output.toStdWString()), encoded);
    return saved.ok ? QString() : QString::fromStdString(saved.message);
}
}
