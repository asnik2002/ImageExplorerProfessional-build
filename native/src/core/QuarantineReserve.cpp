#include "iep/core/QuarantineReserve.h"
#include "iep/core/SafeFileOps.h"
#include "iep/core/ImageDecoder.h"
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUuid>
#include <QCryptographicHash>
#include <system_error>

namespace iep::core {
namespace {
QuarantineReserveResult failure(const std::filesystem::path& entry, std::string reason) {
    return {false,entry,std::move(reason)};
}
}
QuarantineReserveResult QuarantineReserve::stage(const std::filesystem::path& source,
                                                const std::filesystem::path& root) {
    std::error_code ec;
    if (!std::filesystem::is_directory(root,ec) || ec) return failure({}, "Reserve directory is unavailable.");
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    const auto entry = root / ("iep-reserve-" + id);
    if (!std::filesystem::create_directory(entry,ec) || ec) return failure({}, "Cannot create unique reserve entry.");
    const auto copy = SafeFileOps::copyVerified(source,entry/"payload.bin");
    if (!copy.ok) return failure(entry,"Reserve copy failed: "+copy.message);
    QJsonObject manifest;
    manifest.insert(QStringLiteral("schemaVersion"),1);
    manifest.insert(QStringLiteral("state"),QStringLiteral("BACKUP_ONLY"));
    manifest.insert(QStringLiteral("sha256"),QString::fromLatin1(copy.sha256.toHex()));
    manifest.insert(QStringLiteral("sizeBytes"),QString::number(static_cast<qulonglong>(copy.sizeBytes)));
    const auto saved = SafeFileOps::writeNewAtomically(entry/"manifest.json",
        QJsonDocument(manifest).toJson(QJsonDocument::Compact));
    if (!saved.ok) return failure(entry,"Manifest failed; original and reserve payload retained: "+saved.message);
    return {true,entry,{}};
}
QuarantineReserveResult QuarantineReserve::restore(const std::filesystem::path& entry,
                                                  const std::filesystem::path& destination) {
    QFile manifest(ImageDecoder::toQString(entry/"manifest.json"));
    if (!manifest.open(QIODevice::ReadOnly) || manifest.size()>8192 || manifest.size()<=0)
        return failure(entry,"Reserve manifest missing or invalid.");
    const auto doc = QJsonDocument::fromJson(manifest.read(8193));
    const auto obj = doc.object();
    const auto hex = obj.value(QStringLiteral("sha256")).toString();
    bool sizeOk=false;
    const auto size = obj.value(QStringLiteral("sizeBytes")).toString().toULongLong(&sizeOk);
    if (obj.value(QStringLiteral("schemaVersion")).toInt()!=1 ||
        obj.value(QStringLiteral("state")).toString()!=QStringLiteral("BACKUP_ONLY") ||
        !sizeOk || !QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(hex).hasMatch())
        return failure(entry,"Reserve manifest validation failed.");
    const auto expected = QByteArray::fromHex(hex.toLatin1());
    QFile payload(ImageDecoder::toQString(entry/"payload.bin"));
    if (!payload.open(QIODevice::ReadOnly) || payload.size()<0 ||
        static_cast<qulonglong>(payload.size())!=size) return failure(entry,"Reserve payload size mismatch.");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&payload) || hash.result()!=expected)
        return failure(entry,"Reserve payload hash mismatch.");
    payload.close();
    const auto copied = SafeFileOps::copyVerified(entry/"payload.bin",destination);
    if (!copied.ok) return failure(entry,copied.message);
    if (copied.sha256!=expected || copied.sizeBytes!=size) {
        std::error_code ec;
        const auto time=std::filesystem::last_write_time(destination,ec);
        if (!ec) {
            const auto cleanup=SafeFileOps::removeVerified(destination,copied.sha256,copied.sizeBytes,time);
            if (cleanup.ok) return failure(entry,"Payload changed during restore; new invalid copy removed.");
        }
        return failure(entry,"Payload changed during restore; unaccepted new copy retained.");
    }
    return {true,entry,{}};
}
}
