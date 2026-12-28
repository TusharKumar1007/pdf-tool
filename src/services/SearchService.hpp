#pragma once

#include "engines/pdf/IPdfRenderEngine.hpp"

#include <QObject>
#include <atomic>

namespace pdfstudio {

/**
 * Asynchronous PDF text search service.
 * Abstracts search behind an engine call so Stage 5 OCR text providers can plug in cleanly.
 */
class SearchService : public QObject {
    Q_OBJECT
public:
    explicit SearchService(IPdfRenderEngine* engine, QObject* parent = nullptr);

    void searchAsync(uint64_t docId, const QString& query, const SearchOptions& options);
    void cancelPending();

signals:
    void searchCompleted(uint64_t docId, QString query, QVector<pdfstudio::SearchMatch> matches);
    void searchFailed(uint64_t docId, QString message);

private:
    IPdfRenderEngine* m_engine = nullptr;
    std::atomic<uint64_t> m_searchToken{0};
};

} // namespace pdfstudio
