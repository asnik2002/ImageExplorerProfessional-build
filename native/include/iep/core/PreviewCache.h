#pragma once

#include <QImage>

#include <cstddef>
#include <list>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace iep::core {

// Thread-safe, byte-bounded LRU cache for decoded previews.
// It never persists image data to disk.
class PreviewCache final {
public:
    explicit PreviewCache(std::size_t maxBytes = 128u * 1024u * 1024u);

    [[nodiscard]] std::optional<QImage> get(const std::string& key);
    void put(std::string key, const QImage& image);
    void clear();

    [[nodiscard]] std::size_t currentBytes() const;
    [[nodiscard]] std::size_t entryCount() const;

private:
    struct Entry {
        QImage image;
        std::size_t bytes{0};
        std::list<std::string>::iterator lruPosition;
    };

    const std::size_t maxBytes_;
    mutable std::mutex mutex_;
    std::list<std::string> lru_;
    std::unordered_map<std::string, Entry> entries_;
    std::size_t currentBytes_{0};
};

} // namespace iep::core
