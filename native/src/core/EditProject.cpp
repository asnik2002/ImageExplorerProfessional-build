#include "iep/core/EditProject.h"
#include "iep/core/ImageDecoder.h"
#include "iep/core/SafeFileOps.h"
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <algorithm>
#include <utility>
#include <limits>

namespace iep::core {
namespace {
QString revision(const std::filesystem::path& source) {
    std::error_code error;
    const auto stamp = std::filesystem::last_write_time(source, error);
    if (error) return {};
    const auto bytes = std::filesystem::file_size(source, error);
    if (error) return {};
    return QStringLiteral("%1/%2").arg(bytes).arg(stamp.time_since_epoch().count());
}
QString writeNew(const QString& file, const QByteArray& data) {
    const auto result = SafeFileOps::writeNewAtomically(std::filesystem::path(file.toStdWString()), data);
    return result.ok ? QString() : QString::fromStdString(result.message);
}
}

QString saveEditProject(const QString& file, const EditProject& project) {
    const QFileInfo image(ImageDecoder::toQString(project.source));
    if (image.absoluteDir().canonicalPath() != QFileInfo(file).absoluteDir().canonicalPath())
        return QStringLiteral("Сохраните проект в папке исходного изображения.");
    const QString stamp = revision(project.source);
    if (stamp.isEmpty()) return QStringLiteral("Исходное изображение недоступно.");
    const auto& s = project.settings;
    const QJsonObject doc{{QStringLiteral("schema"), project.page > 0 ? QStringLiteral("iep.edit/2") : QStringLiteral("iep.edit/1")},
        {QStringLiteral("page"), project.page},
        {QStringLiteral("image"), image.fileName()}, {QStringLiteral("revision"), stamp},
        {QStringLiteral("brightness"), s.brightness}, {QStringLiteral("contrast"), s.contrast},
        {QStringLiteral("turns"), s.quarterTurns}, {QStringLiteral("mirror"), s.mirror},
        {QStringLiteral("black"), s.blackPoint}, {QStringLiteral("white"), s.whitePoint},
        {QStringLiteral("gamma"), s.gammaPercent}};
    return writeNew(file, QJsonDocument(doc).toJson());
}

QString loadEditProject(const QString& file, EditProject& project) {
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly)) return input.errorString();
    const QByteArray bytes = input.read(65537);
    if (bytes.size() > 65536) return QStringLiteral("Слишком большой файл проекта.");
    const auto json = QJsonDocument::fromJson(bytes).object();
    const QString schema = json.value(QStringLiteral("schema")).toString();
    if (schema != QStringLiteral("iep.edit/1") && schema != QStringLiteral("iep.edit/2"))
        return QStringLiteral("Неизвестная версия или повреждённый проект.");
    const auto name = json.value(QStringLiteral("image")).toString();
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..") ||
        name.contains(u'/') || name.contains(u'\\') || name.contains(u':') || name.contains(QChar::Null))
        return QStringLiteral("Недопустимое имя исходного изображения.");
    EditProject parsed;
    parsed.source = std::filesystem::path(QFileInfo(file).absoluteDir().filePath(name).toStdWString());
    const auto stamp = revision(parsed.source);
    if (stamp.isEmpty() || stamp != json.value(QStringLiteral("revision")).toString())
        return QStringLiteral("Исходный файл отсутствует либо изменился после сохранения проекта.");
    const auto integer = [&](const QString& key, int low, int high, int& target) {
        const auto value = json.value(key);
        const double n = value.toDouble();
        if (!value.isDouble() || n < low || n > high || std::floor(n) != n) return false;
        target = static_cast<int>(n);
        return true;
    };
    if (schema == QStringLiteral("iep.edit/2") &&
        (!integer(QStringLiteral("page"), 0, std::numeric_limits<int>::max(), parsed.page) ||
         parsed.page >= ImageDecoder::tiffPageCount(parsed.source)))
        return QStringLiteral("Указанная в проекте страница TIFF недоступна.");
    auto& s = parsed.settings;
    if (!integer(QStringLiteral("brightness"),0,200,s.brightness) ||
        !integer(QStringLiteral("contrast"),0,200,s.contrast) ||
        !integer(QStringLiteral("turns"),0,3,s.quarterTurns) ||
        !integer(QStringLiteral("black"),0,254,s.blackPoint) ||
        !integer(QStringLiteral("white"),s.blackPoint+1,255,s.whitePoint) ||
        !integer(QStringLiteral("gamma"),10,400,s.gammaPercent) ||
        !json.value(QStringLiteral("mirror")).isBool()) return QStringLiteral("Некорректные параметры коррекции.");
    s.mirror = json.value(QStringLiteral("mirror")).toBool();
    project = std::move(parsed);
    return {};
}

QString exportFullPng(const EditProject& project, const QString& output,
                      const std::string& expectedKey, const std::atomic_bool& cancel) {
    const auto cancelled = [] { return QStringLiteral("Отменено."); };
    if (cancel.load()) return cancelled();
    if (QFileInfo::exists(output)) return QStringLiteral("Файл назначения уже существует.");
    if (expectedKey.empty() || ImageDecoder::cacheKey(project.source) != expectedKey)
        return QStringLiteral("Исходный файл изменился или недоступен.");
    const auto info = ImageDecoder::probe(project.source, project.page);
    if (!info.ok) return info.error;
    if (qint64(info.width) * info.height > ImageDecoder::MaxUnscaledDecodeBytes / 4)
        return QStringLiteral("Размер превышает лимит полноразмерного декодирования (128 МиБ при 4 байтах на пиксель).");
    const int edge = std::max(info.width, info.height);
    auto decoded = ImageDecoder::decodePreview(project.source, QSize(edge, edge), project.page);
    if (!decoded.ok()) return decoded.error;
    const QSize encodedSize(info.width, info.height);
    if (decoded.image.size() != encodedSize && decoded.image.size() != encodedSize.transposed())
        return QStringLiteral("Декодер вернул изображение другого разрешения.");
    if (cancel.load()) return cancelled();
    const QImage result = project.settings.render(decoded.image);
    decoded.image = {};
    QBuffer encoded;
    encoded.open(QIODevice::WriteOnly);
    QImageWriter writer(&encoded, "png");
    if (!writer.write(result)) return writer.errorString();
    if (cancel.load()) return cancelled();
    if (ImageDecoder::cacheKey(project.source) != expectedKey)
        return QStringLiteral("Исходный файл изменился во время обработки.");
    return writeNew(output, encoded.data());
}
}
