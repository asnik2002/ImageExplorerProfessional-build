#include "iep/core/SessionJournal.h"

#include <QDateTime>

#include <algorithm>
#include <utility>

namespace iep::core {

SessionJournal::SessionJournal(std::size_t capacity)
    : capacity_(std::max<std::size_t>(1, capacity)) {}

QString SessionJournal::levelName(SessionLogLevel level) {
    switch (level) {
    case SessionLogLevel::Info: return QStringLiteral("INFO");
    case SessionLogLevel::Warning: return QStringLiteral("WARN");
    case SessionLogLevel::Error: return QStringLiteral("ERROR");
    }
    return QStringLiteral("INFO");
}

void SessionJournal::log(QString event, QString details, SessionLogLevel level) {
    SessionLogEntry entry;
    entry.level = level;
    entry.event = std::move(event);
    entry.details = std::move(details);

    std::scoped_lock lock(mutex_);
    entry.timestamp = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    if (entries_.size() >= capacity_) entries_.pop_front();
    entries_.push_back(std::move(entry));
}

QStringList SessionJournal::formattedEntries() const {
    std::scoped_lock lock(mutex_);
    QStringList result;
    result.reserve(static_cast<qsizetype>(entries_.size()));
    for (const auto& entry : entries_) {
        QString line = entry.timestamp + QStringLiteral(" [") +
                       levelName(entry.level) + QStringLiteral("] ") + entry.event;
        if (!entry.details.isEmpty()) line += QStringLiteral(" — ") + entry.details;
        result.push_back(std::move(line));
    }
    return result;
}

std::size_t SessionJournal::size() const {
    std::scoped_lock lock(mutex_);
    return entries_.size();
}

void SessionJournal::clear() {
    std::scoped_lock lock(mutex_);
    entries_.clear();
}

} // namespace iep::core
