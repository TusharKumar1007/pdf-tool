#include "services/DocumentManager.hpp"

#include <QMetaObject>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

DocumentManager::DocumentManager(size_t cacheBytes, QObject* parent)
    : QObject(parent),
      m_cache(cacheBytes) {
    m_renderThread = std::thread([this] { workerLoop(); });
}

DocumentManager::~DocumentManager() {
    m_shuttingDown = true;
    m_queue.shutdown();
    if (m_renderThread.joinable()) {
        m_renderThread.join();
    }
}

void DocumentManager::setCacheMaxBytes(size_t bytes) {
    m_cache.setMaxBytes(bytes);
}

size_t DocumentManager::cacheUsedBytes() const {
    return m_cache.usedBytes();
}

void DocumentManager::openDocumentAsync(const QString& filePath, const QString& password) {
    (void)QtConcurrent::run([this, filePath, password] {
        auto result = m_engine.openDocument(filePath, password);
        if (result.isOk()) {
            DocumentInfo info = std::move(result).value();
            {
                std::lock_guard<std::mutex> lock(m_infoMutex);
                m_openDocs[info.docId] = info;
            }
            QMetaObject::invokeMethod(
                this,
                [this, info = std::move(info)]() mutable { emit documentOpened(std::move(info)); },
                Qt::QueuedConnection);
        } else {
            const auto err = result.error();
            QMetaObject::invokeMethod(
                this,
                [this, filePath, code = err.code, msg = err.message]() {
                    emit documentOpenFailed(filePath, code, msg);
                },
                Qt::QueuedConnection);
        }
    });
}

void DocumentManager::closeDocument(uint64_t docId) {
    m_queue.cancelDocument(docId);
    m_cache.evictDocument(docId);
    {
        std::lock_guard<std::mutex> lock(m_infoMutex);
        m_openDocs.erase(docId);
    }
    m_engine.closeDocument(docId);
}

std::optional<DocumentInfo> DocumentManager::documentInfo(uint64_t docId) const {
    std::lock_guard<std::mutex> lock(m_infoMutex);
    const auto it = m_openDocs.find(docId);
    if (it == m_openDocs.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::optional<QImage> DocumentManager::cachedPage(const PageCacheKey& key) {
    return m_cache.get(key);
}

void DocumentManager::requestRender(RenderJob job) {
    if (m_cache.get(job.cacheKey()).has_value()) {
        return;
    }
    m_queue.enqueue(std::move(job));
}

void DocumentManager::setActiveGeneration(uint64_t docId, uint64_t generation, bool thumbnails) {
    m_queue.setActiveGeneration(docId, generation, thumbnails);
}

void DocumentManager::extractPageTextAsync(uint64_t docId, int pageIndex) {
    (void)QtConcurrent::run([this, docId, pageIndex] {
        auto res = m_engine.extractPageText(docId, pageIndex);
        if (res.isOk()) {
            QString text = std::move(res).value();
            QMetaObject::invokeMethod(
                this,
                [this, docId, pageIndex, text = std::move(text)]() mutable {
                    emit pageTextExtracted(docId, pageIndex, std::move(text));
                },
                Qt::QueuedConnection);
        }
    });
}

void DocumentManager::getTableOfContentsAsync(uint64_t docId) {
    (void)QtConcurrent::run([this, docId] {
        auto res = m_engine.getTableOfContents(docId);
        QVector<TocItem> items = res.isOk() ? std::move(res).value() : QVector<TocItem>{};
        QMetaObject::invokeMethod(
            this,
            [this, docId, items = std::move(items)]() mutable {
                emit tableOfContentsLoaded(docId, std::move(items));
            },
            Qt::QueuedConnection);
    });
}

void DocumentManager::workerLoop() {
    while (!m_shuttingDown) {
        auto maybeJob = m_queue.popWait();
        if (!maybeJob.has_value()) {
            break;
        }
        const RenderJob job = *maybeJob;
        const PageCacheKey key = job.cacheKey();

        // Skip if rendered while waiting.
        if (m_cache.get(key).has_value()) {
            continue;
        }

        auto res = m_engine.renderPage(job.docId, job.pageIndex, job.scale, job.mode);
        if (res.isOk()) {
            m_cache.put(key, res.value());
            QMetaObject::invokeMethod(
                this,
                [this, job]() {
                    emit pageRendered(job.docId, job.pageIndex, job.scaleKey, job.mode,
                                      job.isThumbnail, job.generation);
                },
                Qt::QueuedConnection);
        } else {
            const QString msg = res.error().message;
            QMetaObject::invokeMethod(
                this,
                [this, docId = job.docId, pageIndex = job.pageIndex, msg]() {
                    emit pageRenderFailed(docId, pageIndex, msg);
                },
                Qt::QueuedConnection);
        }
    }
}

} // namespace pdfstudio
