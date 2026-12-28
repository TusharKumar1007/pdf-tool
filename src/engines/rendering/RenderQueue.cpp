#include "engines/rendering/RenderQueue.hpp"

#include <unordered_map>

namespace pdfstudio {

void RenderQueue::enqueue(RenderJob job) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_stopped) {
        return;
    }
    const PageCacheKey key = job.cacheKey();
    if (m_inFlightKeys.contains(key)) {
        return;
    }
    job.sequence = ++m_seq;
    m_inFlightKeys.insert(key);
    m_queue.push(std::move(job));
    m_cv.notify_one();
}

std::optional<RenderJob> RenderQueue::popWait() {
    std::unique_lock<std::mutex> lock(m_mutex);
    while (true) {
        m_cv.wait(lock, [this] { return m_stopped || !m_queue.empty(); });
        if (m_stopped) {
            return std::nullopt;
        }
        RenderJob job = m_queue.top();
        m_queue.pop();
        m_inFlightKeys.erase(job.cacheKey());

        // Drop stale jobs from older scroll/zoom generations.
        const auto& genMap = job.isThumbnail ? m_thumbGen : m_pageGen;
        if (const auto it = genMap.find(job.docId); it != genMap.end()) {
            if (job.generation < it->second) {
                continue;
            }
        }
        return job;
    }
}

void RenderQueue::cancelDocument(uint64_t docId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pageGen.erase(docId);
    m_thumbGen.erase(docId);
    std::priority_queue<RenderJob, std::vector<RenderJob>, RenderJobCompare> kept;
    while (!m_queue.empty()) {
        RenderJob j = m_queue.top();
        m_queue.pop();
        if (j.docId == docId) {
            m_inFlightKeys.erase(j.cacheKey());
        } else {
            kept.push(std::move(j));
        }
    }
    m_queue = std::move(kept);
}

void RenderQueue::setActiveGeneration(uint64_t docId, uint64_t generation, bool thumbnails) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (thumbnails) {
        m_thumbGen[docId] = generation;
    } else {
        m_pageGen[docId] = generation;
    }
}

void RenderQueue::shutdown() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_stopped = true;
    m_cv.notify_all();
}

size_t RenderQueue::pendingCount() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_queue.size();
}

} // namespace pdfstudio
