#pragma once

#include "core/Result.hpp"
#include "settings/SettingsService.hpp"

#include <QImage>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <cstdint>

namespace pdfstudio {

struct DocumentMetadata {
    QString title;
    QString author;
    QString subject;
    QString keywords;
    QString creator;
    QString producer;
    int pageCount = 0;
    int pdfVersion = 0;
    bool isEncrypted = false;
};

struct SearchMatch {
    int pageIndex = -1;
    int startCharIndex = 0;
    int charCount = 0;
    QString snippet;
    QVector<QRectF> pageRects; // PDF page-space rects (bottom-left origin)
};

struct SearchOptions {
    bool caseSensitive = false;
    bool wholeWord = false;
};

struct TocItem {
    QString title;
    int pageIndex = -1; // 0-based page index, or -1 if no destination
    QVector<TocItem> children;
};

struct TextSelectionInfo {
    int pageIndex = -1;
    int startChar = -1;
    int charCount = 0;
    QString text;
    QVector<QRectF> quadRects; // PDF page-space rects (bottom-left origin), merged per line
};

struct DocumentInfo {
    uint64_t docId = 0;
    QString filePath;
    int pageCount = 0;
    QVector<QSizeF> pageSizesPts; // Page sizes in PDF points (1/72 inch)
    DocumentMetadata metadata;
};

class IPdfRenderEngine {
public:
    virtual ~IPdfRenderEngine() = default;

    virtual Result<DocumentInfo> openDocument(const QString& filePath, const QString& password = {}) = 0;
    virtual void closeDocument(uint64_t docId) = 0;
    virtual Result<QImage> renderPage(uint64_t docId, int pageIndex, double scale, ReadingMode mode) = 0;
    virtual Result<QString> extractPageText(uint64_t docId, int pageIndex) = 0;
    virtual Result<QVector<SearchMatch>> searchText(uint64_t docId,
                                                    const QString& query,
                                                    const SearchOptions& options) = 0;
    virtual Result<QVector<TocItem>> getTableOfContents(uint64_t docId) = 0;
};

} // namespace pdfstudio
