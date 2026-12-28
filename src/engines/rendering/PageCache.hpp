#pragma once

#include "settings/SettingsService.hpp"

#include <QImage>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <mutex>
#include <optional>
#include <unordered_map>

namespace pdfstudio {

struct PageCacheKey {
    uint64_t docId = 0;
    int pageIndex = 0;
    int scaleKey = 100; // e.g., round(scale * 100)
    ReadingMode mode = ReadingMode::Light;
    bool isThumbnail = false;

    bool operator==(const PageCacheKey& other) const noexcept {
        return docId == other.docId &&
               pageIndex == other.pageIndex &&
               scaleKey == other.scaleKey &&
               mode == other.mode &&
               isThumbnail == other.isThumbnail;
    }
};

struct PageCacheKeyHash {
    size_t operator()(const PageCacheKey& k) const noexcept {
        size_t h = std::hash<uint64_t>{}(k.docId);
        h ^= std::hash<int>{}(k.pageIndex) + 0x9e3779b9 + (h << 6) + (h >> 2);
        h ^= std::hash<int>{}(k.scaleKey) + 0x9e3779b9 + (h << 6) + (h >> 2);
        h ^= std::hash<int>{}(static_cast<int>(k.mode)) + 0x9e3779b9 + (h << 6) + (h >> 2);
        h ^= std::hash<bool>{}(k.isThumbnail) + 0x9e3779b9 + (h << 6) + (h >> 2);
        return h;
    }
};

/**
 * Thread-safe, byte-budgeted LRU cache for rendered PDF pages and thumbnails.
 */
class PageCache {
public:
    explicit PageCache(size_t maxBytes = 256ULL * 1024ULL * 1024ULL);

    void setMaxBytes(size_t maxBytes);
    [[nodiscard]] size_t maxBytes() const;
    [[nodiscard]] size_t usedBytes() const;
    [[nodiscard]] size_t entryCount() const;

    std::optional<QImage> get(const PageCacheKey& key);
    void put(const PageCacheKey& key, const QImage& image);
    void evictDocument(uint64_t docId);
    void clear();

private:
    struct Entry {
        PageCacheKey key;
        QImage image;
        size_t bytes = 0;
    };

    void trimLocked();

    mutable std::mutex m_mutex;
    size_t m_maxBytes;
    size_t m_usedBytes = 0;
    std::list<Entry> m_lru;
    std::unordered_map<PageCacheKey, std::list<Entry>::iterator, PageCacheKeyHash> m_index;
};

} // namespace pdfstudio
