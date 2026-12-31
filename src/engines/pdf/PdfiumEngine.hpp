#pragma once

#include "engines/pdf/IPdfRenderEngine.hpp"

#include <QByteArray>
#include <QFile>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace pdfstudio {

/**
 * Thread-serialized PDFium wrapper.
 * PDFium's C API is not globally thread-safe, so all calls are protected by a mutex.
 * Call renderPage / openDocument / searchText from background workers, never from the UI thread.
 */
class PdfiumEngine : public IPdfRenderEngine {
public:
    PdfiumEngine();
    ~PdfiumEngine() override;

    PdfiumEngine(const PdfiumEngine&) = delete;
    PdfiumEngine& operator=(const PdfiumEngine&) = delete;

    Result<DocumentInfo> openDocument(const QString& filePath, const QString& password = {}) override;
    void closeDocument(uint64_t docId) override;
    Result<QImage> renderPage(uint64_t docId, int pageIndex, double scale, ReadingMode mode) override;
    Result<QString> extractPageText(uint64_t docId, int pageIndex) override;
    Result<QVector<SearchMatch>> searchText(uint64_t docId,
                                            const QString& query,
                                            const SearchOptions& options) override;
    Result<QVector<TocItem>> getTableOfContents(uint64_t docId) override;

    int charIndexAtPos(uint64_t docId, int pageIndex, QPointF pdfPos, double tolerance = 8.0);
    TextSelectionInfo getTextSelection(uint64_t docId, int pageIndex, int charA, int charB);

    static void applyReadingMode(QImage& image, ReadingMode mode);

private:
    struct FileStream;

    struct OpenDoc {
        void* handle = nullptr; // FPDF_DOCUMENT
        QString filePath;
        int pageCount = 0;
        std::unique_ptr<FileStream> stream; // Streaming QFile reader (0 MB file copy, full Unicode/emoji path support)
    };

    QString readMetaTextLocked(void* docHandle, const char* tag) const;
    static QString describeLastError(unsigned long err);

    std::mutex m_mutex;
    std::unordered_map<uint64_t, OpenDoc> m_docs;
    uint64_t m_nextDocId = 1;
    bool m_initialized = false;
};

} // namespace pdfstudio
