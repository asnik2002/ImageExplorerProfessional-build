#pragma once

#include <QString>
#include <QStringList>

#include <cstddef>
#include <deque>
#include <mutex>

namespace iep::core {

enum class SessionLogLevel {
    Info,
    Warning,
    Error
};

struct SessionLogEntry {
    QString timestamp;
    SessionLogLevel level{SessionLogLevel::Info};
    QString event;
    QString details;
};

class SessionJournal final {
public:
    explicit SessionJournal(std::size_t capacity = 10000);

    void log(QString event, QString details = {},
             SessionLogLevel level = SessionLogLevel::Info);
    [[nodiscard]] QStringList formattedEntries() const;
    [[nodiscard]] std::size_t size() const;
    void clear();

private:
    static QString levelName(SessionLogLevel level);

    const std::size_t capacity_;
    mutable std::mutex mutex_;
    std::deque<SessionLogEntry> entries_;
};

} // namespace iep::core
