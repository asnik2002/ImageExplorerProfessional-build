#include "iep/core/PreviewCache.h"

#include <utility>

namespace iep::core {

PreviewCache::PreviewCache(std::size_t maxBytes) : maxBytes_(maxBytes) {}

std::optional<QImage> PreviewCache::get(const std::string& key) {
    if (key.empty()) return std::nullopt;

    std::scoped_lock lock(mutex_);
    const auto found = entries_.find(key);
    if (found == entries_.end()) return std::nullopt;

    lru_.splice(lru_.begin(), lru_, found->second.lruPosition);
    found->second.lruPosition = lru_.begin();
    return found->second.image;
}

void PreviewCache::put(std::string key, const QImage& image) {
    if (key.empty() || image.isNull()) return;

    const qsizetype imageSize = image.sizeInBytes();
    if (imageSize <= 0) return;
    const auto bytes = static_cast<std::size_t>(imageSize);
    if (bytes > maxBytes_) return;

    std::scoped_lock lock(mutex_);

    const auto existing = entries_.find(key);
    if (existing != entries_.end()) {
        currentBytes_ -= existing->second.bytes;
        lru_.erase(existing->second.lruPosition);
        entries_.erase(existing);
    }

    while (!lru_.empty() && currentBytes_ > maxBytes_ - bytes) {
        const std::string oldestKey = lru_.back();
        const auto oldest = entries_.find(oldestKey);
        if (oldest != entries_.end()) {
            currentBytes_ -= oldest->second.bytes;
            entries_.erase(oldest);
        }
        lru_.pop_back();
    }

    lru_.push_front(key);
    entries_.emplace(std::move(key), Entry{image, bytes, lru_.begin()});
    currentBytes_ += bytes;
}

void PreviewCache::clear() {
    std::scoped_lock lock(mutex_);
    entries_.clear();
    lru_.clear();
    currentBytes_ = 0;
}

std::size_t PreviewCache::currentBytes() const {
    std::scoped_lock lock(mutex_);
    return currentBytes_;
}

std::size_t PreviewCache::entryCount() const {
    std::scoped_lock lock(mutex_);
    return entries_.size();
}

} // namespace iep::core
