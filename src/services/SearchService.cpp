#include "services/SearchService.hpp"

#include <QMetaObject>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

SearchService::SearchService(IPdfRenderEngine* engine, QObject* parent)
    : QObject(parent), m_engine(engine) {}

void SearchService::cancelPending() {
    m_searchToken.fetch_add(1);
}

void SearchService::searchAsync(uint64_t docId, const QString& query, const SearchOptions& options) {
    const uint64_t token = m_searchToken.fetch_add(1) + 1;
    if (!m_engine || query.trimmed().isEmpty()) {
        emit searchCompleted(docId, query, {});
        return;
    }

    (void)QtConcurrent::run([this, docId, query, options, token] {
        auto res = m_engine->searchText(docId, query, options);
        if (m_searchToken.load() != token) {
            return; // Superseded by a newer search.
        }
        if (res.isOk()) {
            auto matches = std::move(res).value();
            QMetaObject::invokeMethod(
                this,
                [this, docId, query, matches = std::move(matches), token]() mutable {
                    if (m_searchToken.load() == token) {
                        emit searchCompleted(docId, query, std::move(matches));
                    }
                },
                Qt::QueuedConnection);
        } else {
            const QString msg = res.error().message;
            QMetaObject::invokeMethod(
                this,
                [this, docId, msg, token]() {
                    if (m_searchToken.load() == token) {
                        emit searchFailed(docId, msg);
                    }
                },
                Qt::QueuedConnection);
        }
    });
}

} // namespace pdfstudio
