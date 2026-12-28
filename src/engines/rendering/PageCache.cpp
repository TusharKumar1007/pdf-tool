#include "engines/rendering/PageCache.hpp"

namespace pdfstudio {

PageCache::PageCache(size_t maxBytes) : m_maxBytes(maxBytes) {}

void PageCache::setMaxBytes(size_t maxBytes) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_maxBytes = maxBytes;
    trimLocked();
}

size_t PageCache::maxBytes() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_maxBytes;
}

size_t PageCache::usedBytes() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_usedBytes;
}

size_t PageCache::entryCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lru.size();
}

std::optional<QImage> PageCache::get(const PageCacheKey& key) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_index.find(key);
    if (it == m_index.end()) {
        return std::nullopt;
    }
    m_lru.splice(m_lru.begin(), m_lru, it->second);
    return it->second->image;
}

void PageCache::put(const PageCacheKey& key, const QImage& image) {
    if (image.isNull()) {
        return;
    }
    const size_t bytes = static_cast<size_t>(image.sizeInBytes());
    std::lock_guard<std::mutex> lock(m_mutex);

    if (const auto existing = m_index.find(key); existing != m_index.end()) {
        m_usedBytes -= existing->second->bytes;
        existing->second->image = image;
        existing->second->bytes = bytes;
        m_usedBytes += bytes;
        m_lru.splice(m_lru.begin(), m_lru, existing->second);
        trimLocked();
        return;
    }

    m_lru.push_front(Entry{key, image, bytes});
    m_index[key] = m_lru.begin();
    m_usedBytes += bytes;
    trimLocked();
}

void PageCache::evictDocument(uint64_t docId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto it = m_lru.begin(); it != m_lru.end();) {
        if (it->key.docId == docId) {
            m_usedBytes -= it->bytes;
            m_index.erase(it->key);
            it = m_lru.erase(it);
        } else {
            ++it;
        }
    }
}

void PageCache::clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_lru.clear();
    m_index.clear();
    m_usedBytes = 0;
}

void PageCache::trimLocked() {
    while (m_usedBytes > m_maxBytes && !m_lru.empty()) {
        const Entry& tail = m_lru.back();
        m_usedBytes -= tail.bytes;
        m_index.erase(tail.key);
        m_lru.pop_back();
    }
}

} // namespace pdfstudio
