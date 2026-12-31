#pragma once

#include "engines/pdf/PdfiumEngine.hpp"
#include "engines/rendering/PageCache.hpp"
#include "engines/rendering/RenderQueue.hpp"

#include <QImage>
#include <QObject>
#include <atomic>
#include <memory>
#include <optional>
#include <thread>
#include <unordered_map>

namespace pdfstudio {

/**
 * Coordinates PDFium document lifecycle, background rendering worker,
 * priority render queue, and byte-budgeted LRU page cache.
 *
 * Ensures the UI thread never blocks on PDFium parsing or rendering.
 */
class DocumentManager : public QObject {
    Q_OBJECT
public:
    explicit DocumentManager(size_t cacheBytes, QObject* parent = nullptr);
    ~DocumentManager() override;

    void setCacheMaxBytes(size_t bytes);
    [[nodiscard]] size_t cacheUsedBytes() const;

    void openDocumentAsync(const QString& filePath, const QString& password = {});
    void closeDocument(uint64_t docId);
    std::optional<DocumentInfo> documentInfo(uint64_t docId) const;

    std::optional<QImage> cachedPage(const PageCacheKey& key);
    void requestRender(RenderJob job);
    void setActiveGeneration(uint64_t docId, uint64_t generation, bool thumbnails);

    void extractPageTextAsync(uint64_t docId, int pageIndex);
    void getTableOfContentsAsync(uint64_t docId);
    PdfiumEngine* renderEngine() { return &m_engine; }

signals:
    void documentOpened(pdfstudio::DocumentInfo info);
    void documentOpenFailed(QString filePath, QString code, QString message);
    void pageRendered(uint64_t docId, int pageIndex, int scaleKey, pdfstudio::ReadingMode mode, bool isThumbnail, uint64_t generation);
    void pageRenderFailed(uint64_t docId, int pageIndex, QString message);
    void pageTextExtracted(uint64_t docId, int pageIndex, QString text);
    void tableOfContentsLoaded(uint64_t docId, QVector<pdfstudio::TocItem> items);

private:
    void workerLoop();

    PdfiumEngine m_engine;
    PageCache m_cache;
    RenderQueue m_queue;
    std::thread m_renderThread;
    std::atomic<bool> m_shuttingDown{false};

    mutable std::mutex m_infoMutex;
    std::unordered_map<uint64_t, DocumentInfo> m_openDocs;
};

} // namespace pdfstudio
