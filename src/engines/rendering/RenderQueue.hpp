#pragma once

#include "engines/rendering/PageCache.hpp"
#include "settings/SettingsService.hpp"

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <queue>
#include <unordered_set>

namespace pdfstudio {

enum class RenderPriority : int {
    Visible = 0,
    Prefetch = 1,
    Thumbnail = 2
};

struct RenderJob {
    uint64_t docId = 0;
    int pageIndex = 0;
    double scale = 1.0;
    int scaleKey = 100;
    ReadingMode mode = ReadingMode::Light;
    bool isThumbnail = false;
    RenderPriority priority = RenderPriority::Visible;
    uint64_t generation = 0;
    uint64_t sequence = 0;

    PageCacheKey cacheKey() const noexcept {
        return PageCacheKey{docId, pageIndex, scaleKey, mode, isThumbnail};
    }
};

struct RenderJobCompare {
    bool operator()(const RenderJob& a, const RenderJob& b) const noexcept {
        if (a.priority != b.priority) {
            return static_cast<int>(a.priority) > static_cast<int>(b.priority);
        }
        return a.sequence > b.sequence;
    }
};

/**
 * Thread-safe priority queue with deduplication and generation-based cancellation.
 */
class RenderQueue {
public:
    void enqueue(RenderJob job);
    std::optional<RenderJob> popWait();
    void cancelDocument(uint64_t docId);
    void setActiveGeneration(uint64_t docId, uint64_t generation, bool thumbnails);
    void shutdown();

    [[nodiscard]] size_t pendingCount() const;

private:
    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    std::priority_queue<RenderJob, std::vector<RenderJob>, RenderJobCompare> m_queue;
    std::unordered_set<PageCacheKey, PageCacheKeyHash> m_inFlightKeys;
    std::unordered_map<uint64_t, uint64_t> m_pageGen;
    std::unordered_map<uint64_t, uint64_t> m_thumbGen;
    uint64_t m_seq = 0;
    bool m_stopped = false;
};

} // namespace pdfstudio
