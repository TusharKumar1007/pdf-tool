#include "engines/pdf/PdfiumEngine.hpp"
#include "core/FileSafety.hpp"
#include "core/Logger.hpp"

#include <QColor>
#include <QFile>
#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <fpdf_doc.h>
#include <fpdf_text.h>
#include <fpdfview.h>

namespace pdfstudio {

namespace {
std::mutex g_pdfiumInitMutex;
int g_pdfiumInitRefCount = 0;
} // namespace

struct PdfiumEngine::FileStream {
    QFile file;
    FPDF_FILEACCESS access{};

    static int getBlock(void* param, unsigned long position, unsigned char* pBuf, unsigned long size) {
        auto* self = static_cast<FileStream*>(param);
        if (!self || !self->file.isOpen()) return 0;
        if (!self->file.seek(static_cast<qint64>(position))) return 0;
        const qint64 read = self->file.read(reinterpret_cast<char*>(pBuf), static_cast<qint64>(size));
        return (read == static_cast<qint64>(size)) ? 1 : 0;
    }

    bool open(const QString& path) {
        file.setFileName(path);
        if (!file.open(QIODevice::ReadOnly)) return false;
        const qint64 sz = file.size();
        if (sz <= 0) {
            file.close();
            return false;
        }
        access.m_FileLen = static_cast<unsigned long>(sz);
        access.m_GetBlock = &FileStream::getBlock;
        access.m_Param = this;
        return true;
    }
};

PdfiumEngine::PdfiumEngine() {
    std::lock_guard<std::mutex> lock(m_mutex);
    {
        std::lock_guard<std::mutex> libLock(g_pdfiumInitMutex);
        if (g_pdfiumInitRefCount == 0) {
            FPDF_LIBRARY_CONFIG config{};
            config.version = 2;
            FPDF_InitLibraryWithConfig(&config);
        }
        ++g_pdfiumInitRefCount;
    }
    m_initialized = true;
}

PdfiumEngine::~PdfiumEngine() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& [id, doc] : m_docs) {
        if (doc.handle) {
            FPDF_CloseDocument(static_cast<FPDF_DOCUMENT>(doc.handle));
            doc.handle = nullptr;
        }
    }
    m_docs.clear();
    if (m_initialized) {
        m_initialized = false;
        std::lock_guard<std::mutex> libLock(g_pdfiumInitMutex);
        if (g_pdfiumInitRefCount > 0) {
            --g_pdfiumInitRefCount;
            if (g_pdfiumInitRefCount == 0) {
                FPDF_DestroyLibrary();
            }
        }
    }
}

QString PdfiumEngine::describeLastError(unsigned long err) {
    switch (err) {
    case FPDF_ERR_FILE:     return "File not found or could not be opened.";
    case FPDF_ERR_FORMAT:   return "File is not a valid PDF or is corrupted.";
    case FPDF_ERR_PASSWORD: return "Password required or incorrect password.";
    case FPDF_ERR_SECURITY: return "Unsupported security scheme.";
    case FPDF_ERR_PAGE:     return "Page not found or content error.";
    default:                return QString("PDFium error code: %1").arg(err);
    }
}

QString PdfiumEngine::readMetaTextLocked(void* docHandle, const char* tag) const {
    auto doc = static_cast<FPDF_DOCUMENT>(docHandle);
    const unsigned long bytes = FPDF_GetMetaText(doc, tag, nullptr, 0);
    if (bytes <= 2) {
        return {};
    }
    QByteArray buf(static_cast<int>(bytes), '\0');
    FPDF_GetMetaText(doc, tag, buf.data(), bytes);
    const auto* utf16 = reinterpret_cast<const char16_t*>(buf.constData());
    const int chars = static_cast<int>(bytes / 2);
    return QString::fromUtf16(utf16, chars).trimmed().remove(QChar('\0'));
}

Result<DocumentInfo> PdfiumEngine::openDocument(const QString& filePath, const QString& password) {
    const auto check = FileSafety::validateInputPdfPath(filePath);
    if (check.isErr()) {
        return Result<DocumentInfo>::err(check.error());
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    const QByteArray utf8Path = filePath.toUtf8();
    const QByteArray utf8Pass = password.toUtf8();
    auto stream = std::make_unique<FileStream>();
    FPDF_DOCUMENT doc = nullptr;

    if (stream->open(filePath)) {
        doc = FPDF_LoadCustomDocument(&stream->access,
                                      password.isEmpty() ? nullptr : utf8Pass.constData());
    }
    if (!doc) {
        stream.reset();
        doc = FPDF_LoadDocument(utf8Path.constData(),
                                password.isEmpty() ? nullptr : utf8Pass.constData());
    }
    if (!doc) {
        const unsigned long err = FPDF_GetLastError();
        if (err == FPDF_ERR_PASSWORD) {
            return Result<DocumentInfo>::err("PASSWORD_REQUIRED", describeLastError(err));
        }
        return Result<DocumentInfo>::err("OPEN_FAILED", describeLastError(err));
    }

    const int pageCount = FPDF_GetPageCount(doc);
    QVector<QSizeF> pageSizes;
    pageSizes.reserve(std::max(0, pageCount));
    for (int i = 0; i < pageCount; ++i) {
        FS_SIZEF sz{};
        if (FPDF_GetPageSizeByIndexF(doc, i, &sz) && sz.width > 0.0f && sz.height > 0.0f) {
            pageSizes.append(QSizeF(sz.width, sz.height));
        } else {
            pageSizes.append(QSizeF(595.0, 842.0)); // Fallback A4 points
        }
    }

    DocumentInfo info;
    info.docId = m_nextDocId++;
    info.filePath = filePath;
    info.pageCount = pageCount;
    info.pageSizesPts = std::move(pageSizes);
    info.metadata.title = readMetaTextLocked(doc, "Title");
    info.metadata.author = readMetaTextLocked(doc, "Author");
    info.metadata.subject = readMetaTextLocked(doc, "Subject");
    info.metadata.keywords = readMetaTextLocked(doc, "Keywords");
    info.metadata.creator = readMetaTextLocked(doc, "Creator");
    info.metadata.producer = readMetaTextLocked(doc, "Producer");
    info.metadata.pageCount = pageCount;
    int fileVersion = 0;
    if (FPDF_GetFileVersion(doc, &fileVersion)) {
        info.metadata.pdfVersion = fileVersion;
    }
    info.metadata.isEncrypted = (FPDF_GetDocPermissions(doc) != 0xFFFFFFFFUL) && !password.isEmpty();

    m_docs.emplace(info.docId, OpenDoc{doc, filePath, pageCount, std::move(stream)});
    if (auto log = Logger::get()) {
        log->info("Opened PDF (docId={}, pages={}, path='{}')", info.docId, pageCount, utf8Path.constData());
    }
    return Result<DocumentInfo>::ok(std::move(info));
}

void PdfiumEngine::closeDocument(uint64_t docId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_docs.find(docId);
    if (it != m_docs.end()) {
        if (it->second.handle) {
            FPDF_CloseDocument(static_cast<FPDF_DOCUMENT>(it->second.handle));
        }
        m_docs.erase(it);
    }
}

void PdfiumEngine::applyReadingMode(QImage& image, ReadingMode mode) {
    if (mode == ReadingMode::Light || image.isNull()) {
        return;
    }
    if (image.format() != QImage::Format_ARGB32 && image.format() != QImage::Format_RGB32) {
        image = image.convertToFormat(QImage::Format_ARGB32);
    }

    const int h = image.height();
    const int w = image.width();

    if (mode == ReadingMode::Dark) {
        // Non-destructive soft dark mode (avoids harsh pure black/white contrast).
        for (int y = 0; y < h; ++y) {
            auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb px = row[x];
                const int a = qAlpha(px);
                const int r = 230 - static_cast<int>(qRed(px) * 0.82);
                const int g = 232 - static_cast<int>(qGreen(px) * 0.82);
                const int b = 236 - static_cast<int>(qBlue(px) * 0.82);
                row[x] = qRgba(std::clamp(r, 24, 236),
                               std::clamp(g, 26, 238),
                               std::clamp(b, 30, 242),
                               a);
            }
        }
    } else if (mode == ReadingMode::EyeComfort) {
        // Warm paper tint multiply (#F6EBD4).
        for (int y = 0; y < h; ++y) {
            auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const QRgb px = row[x];
                const int a = qAlpha(px);
                const int r = (qRed(px) * 246) / 255;
                const int g = (qGreen(px) * 235) / 255;
                const int b = (qBlue(px) * 212) / 255;
                row[x] = qRgba(r, g, b, a);
            }
        }
    }
}

Result<QImage> PdfiumEngine::renderPage(uint64_t docId, int pageIndex, double scale, ReadingMode mode) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_docs.find(docId);
    if (it == m_docs.end() || !it->second.handle) {
        return Result<QImage>::err("DOC_CLOSED", "Document is no longer open.");
    }
    if (pageIndex < 0 || pageIndex >= it->second.pageCount) {
        return Result<QImage>::err("BAD_PAGE", "Page index out of range.");
    }

    auto doc = static_cast<FPDF_DOCUMENT>(it->second.handle);
    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) {
        return Result<QImage>::err("LOAD_PAGE_FAILED", QString("Failed to load page %1.").arg(pageIndex + 1));
    }

    const double clampedScale = std::clamp(scale, 0.05, 6.0);
    const int width = std::max(1, static_cast<int>(std::lround(FPDF_GetPageWidthF(page) * clampedScale)));
    const int height = std::max(1, static_cast<int>(std::lround(FPDF_GetPageHeightF(page) * clampedScale)));

    // Guard against absurd bitmap allocations (> 120 MB for a single page).
    constexpr int64_t kMaxBitmapBytes = 120LL * 1024LL * 1024LL;
    if (static_cast<int64_t>(width) * height * 4 > kMaxBitmapBytes) {
        FPDF_ClosePage(page);
        return Result<QImage>::err("PAGE_TOO_LARGE", "Rendered page dimensions exceed safe memory limit.");
    }

    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(Qt::white);

    FPDF_BITMAP bitmap = FPDFBitmap_CreateEx(
        width, height, FPDFBitmap_BGRA, image.bits(), static_cast<int>(image.bytesPerLine()));
    if (!bitmap) {
        FPDF_ClosePage(page);
        return Result<QImage>::err("BITMAP_FAILED", "Could not allocate PDFium bitmap.");
    }

    FPDF_RenderPageBitmap(bitmap, page, 0, 0, width, height, 0, FPDF_ANNOT);
    FPDFBitmap_Destroy(bitmap);
    FPDF_ClosePage(page);

    applyReadingMode(image, mode);
    return Result<QImage>::ok(std::move(image));
}

Result<QString> PdfiumEngine::extractPageText(uint64_t docId, int pageIndex) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_docs.find(docId);
    if (it == m_docs.end() || !it->second.handle) {
        return Result<QString>::err("DOC_CLOSED", "Document is no longer open.");
    }
    if (pageIndex < 0 || pageIndex >= it->second.pageCount) {
        return Result<QString>::err("BAD_PAGE", "Page index out of range.");
    }

    auto doc = static_cast<FPDF_DOCUMENT>(it->second.handle);
    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) {
        return Result<QString>::err("LOAD_PAGE_FAILED", "Could not load page.");
    }
    FPDF_TEXTPAGE textPage = FPDFText_LoadPage(page);
    if (!textPage) {
        FPDF_ClosePage(page);
        return Result<QString>::ok({});
    }
    const int charCount = FPDFText_CountChars(textPage);
    QString result;
    if (charCount > 0) {
        std::vector<unsigned short> buf(static_cast<size_t>(charCount) + 1, 0);
        const int copied = FPDFText_GetText(textPage, 0, charCount, buf.data());
        if (copied > 0) {
            result = QString::fromUtf16(reinterpret_cast<const char16_t*>(buf.data()), copied - 1);
        }
    }
    FPDFText_ClosePage(textPage);
    FPDF_ClosePage(page);
    return Result<QString>::ok(std::move(result));
}

namespace {
QVector<QRectF> mergeSameLineRects(const QVector<QRectF>& rawRects) {
    if (rawRects.size() <= 1) {
        return rawRects;
    }
    // Normalize each PDF-space rect so left <= right and top <= bottom numerically
    QVector<QRectF> sorted;
    sorted.reserve(rawRects.size());
    for (const QRectF& r : rawRects) {
        const double l = std::min(r.left(), r.right());
        const double ri = std::max(r.left(), r.right());
        const double b = std::min(r.top(), r.bottom());
        const double t = std::max(r.top(), r.bottom());
        if ((ri - l) > 0.01 && (t - b) > 0.01) {
            sorted.append(QRectF(QPointF(l, b), QPointF(ri, t)));
        }
    }
    if (sorted.size() <= 1) {
        return sorted;
    }

    QVector<QRectF> merged;
    merged.reserve(sorted.size());
    merged.append(sorted.first());
    for (int i = 1; i < sorted.size(); ++i) {
        QRectF& cur = merged.last();
        const QRectF& next = sorted[i];
        const double minH = std::max(1.0, std::min(std::abs(cur.height()), std::abs(next.height())));
        const double curMidY = (cur.top() + cur.bottom()) * 0.5;
        const double nextMidY = (next.top() + next.bottom()) * 0.5;
        const bool sameLine = std::abs(curMidY - nextMidY) <= (minH * 0.65);
        const double hGap = next.left() - cur.right();
        if (sameLine && hGap <= (minH * 0.9) && (cur.left() - next.right()) <= (minH * 0.9)) {
            cur = QRectF(
                QPointF(std::min(cur.left(), next.left()), std::min(cur.top(), next.top())),
                QPointF(std::max(cur.right(), next.right()), std::max(cur.bottom(), next.bottom())));
        } else {
            merged.append(next);
        }
    }
    return merged;
}
} // namespace

Result<QVector<SearchMatch>> PdfiumEngine::searchText(uint64_t docId,
                                                      const QString& query,
                                                      const SearchOptions& options) {
    if (query.isEmpty()) {
        return Result<QVector<SearchMatch>>::ok({});
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_docs.find(docId);
    if (it == m_docs.end() || !it->second.handle) {
        return Result<QVector<SearchMatch>>::err("DOC_CLOSED", "Document is no longer open.");
    }

    auto doc = static_cast<FPDF_DOCUMENT>(it->second.handle);
    const int pageCount = it->second.pageCount;

    unsigned long flags = 0;
    if (options.caseSensitive) {
        flags |= FPDF_MATCHCASE;
    }
    if (options.wholeWord) {
        flags |= FPDF_MATCHWHOLEWORD;
    }

    std::vector<unsigned short> queryUtf16(static_cast<size_t>(query.size()) + 1, 0);
    for (int i = 0; i < query.size(); ++i) {
        queryUtf16[static_cast<size_t>(i)] = query[i].unicode();
    }

    QVector<SearchMatch> matches;
    for (int p = 0; p < pageCount; ++p) {
        FPDF_PAGE page = FPDF_LoadPage(doc, p);
        if (!page) {
            continue;
        }
        FPDF_TEXTPAGE textPage = FPDFText_LoadPage(page);
        if (!textPage) {
            FPDF_ClosePage(page);
            continue;
        }

        FPDF_SCHHANDLE search = FPDFText_FindStart(textPage, queryUtf16.data(), flags, 0);
        if (search) {
            while (FPDFText_FindNext(search)) {
                const int idx = FPDFText_GetSchResultIndex(search);
                const int count = FPDFText_GetSchCount(search);
                SearchMatch match;
                match.pageIndex = p;
                match.startCharIndex = idx;
                match.charCount = count;

                const int rectCount = FPDFText_CountRects(textPage, idx, count);
                QVector<QRectF> rawRects;
                rawRects.reserve(std::max(0, rectCount));
                for (int r = 0; r < rectCount; ++r) {
                    double left = 0, top = 0, right = 0, bottom = 0;
                    if (FPDFText_GetRect(textPage, r, &left, &top, &right, &bottom)) {
                        rawRects.append(QRectF(QPointF(left, bottom), QPointF(right, top)));
                    }
                }
                match.pageRects = mergeSameLineRects(rawRects);

                // Short snippet around match
                const int snipStart = std::max(0, idx - 24);
                const int totalChars = FPDFText_CountChars(textPage);
                const int snipLen = std::min(totalChars - snipStart, count + 48);
                if (snipLen > 0) {
                    std::vector<unsigned short> sbuf(static_cast<size_t>(snipLen) + 1, 0);
                    const int copied = FPDFText_GetText(textPage, snipStart, snipLen, sbuf.data());
                    if (copied > 1) {
                        match.snippet = QString::fromUtf16(
                                            reinterpret_cast<const char16_t*>(sbuf.data()), copied - 1)
                                            .simplified();
                    }
                }
                matches.append(std::move(match));
            }
            FPDFText_FindClose(search);
        }

        FPDFText_ClosePage(textPage);
        FPDF_ClosePage(page);
    }

    return Result<QVector<SearchMatch>>::ok(std::move(matches));
}

namespace {
void collectBookmarksRecursive(FPDF_DOCUMENT doc,
                               FPDF_BOOKMARK parent,
                               int depth,
                               std::unordered_set<void*>& visited,
                               QVector<TocItem>& out) {
    constexpr int kMaxTocDepth = 16;
    if (depth >= kMaxTocDepth) {
        return;
    }

    FPDF_BOOKMARK bm = FPDFBookmark_GetFirstChild(doc, parent);
    while (bm) {
        void* raw = static_cast<void*>(bm);
        if (visited.count(raw) > 0) {
            break; // Guard against malformed circular bookmark references
        }
        visited.insert(raw);

        TocItem item;
        const unsigned long titleBytes = FPDFBookmark_GetTitle(bm, nullptr, 0);
        if (titleBytes > 2) {
            QByteArray buf(static_cast<int>(titleBytes), '\0');
            FPDFBookmark_GetTitle(bm, buf.data(), titleBytes);
            const auto* utf16 = reinterpret_cast<const char16_t*>(buf.constData());
            item.title = QString::fromUtf16(utf16, static_cast<int>(titleBytes / 2))
                             .trimmed()
                             .remove(QChar('\0'));
        }
        if (item.title.isEmpty()) {
            item.title = QStringLiteral("Untitled");
        }

        FPDF_DEST dest = FPDFBookmark_GetDest(doc, bm);
        if (!dest) {
            FPDF_ACTION action = FPDFBookmark_GetAction(bm);
            if (action && FPDFAction_GetType(action) == PDFACTION_GOTO) {
                dest = FPDFAction_GetDest(doc, action);
            }
        }
        if (dest) {
            item.pageIndex = FPDFDest_GetDestPageIndex(doc, dest);
        }

        collectBookmarksRecursive(doc, bm, depth + 1, visited, item.children);
        out.append(std::move(item));

        bm = FPDFBookmark_GetNextSibling(doc, bm);
    }
}
} // namespace

Result<QVector<TocItem>> PdfiumEngine::getTableOfContents(uint64_t docId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_docs.find(docId);
    if (it == m_docs.end() || !it->second.handle) {
        return Result<QVector<TocItem>>::err("DOC_CLOSED", "Document is no longer open.");
    }

    auto doc = static_cast<FPDF_DOCUMENT>(it->second.handle);
    QVector<TocItem> items;
    std::unordered_set<void*> visited;
    collectBookmarksRecursive(doc, nullptr, 0, visited, items);
    return Result<QVector<TocItem>>::ok(std::move(items));
}

int PdfiumEngine::charIndexAtPos(uint64_t docId, int pageIndex, QPointF pdfPos, double tolerance) {
    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_docs.find(docId);
    if (it == m_docs.end() || !it->second.handle ||
        pageIndex < 0 || pageIndex >= it->second.pageCount) {
        return -1;
    }

    auto doc = static_cast<FPDF_DOCUMENT>(it->second.handle);
    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) return -1;
    FPDF_TEXTPAGE textPage = FPDFText_LoadPage(page);
    int idx = -1;
    if (textPage) {
        idx = FPDFText_GetCharIndexAtPos(textPage, pdfPos.x(), pdfPos.y(), tolerance, tolerance);
        FPDFText_ClosePage(textPage);
    }
    FPDF_ClosePage(page);
    return idx >= 0 ? idx : -1;
}

TextSelectionInfo PdfiumEngine::getTextSelection(uint64_t docId, int pageIndex, int charA, int charB) {
    TextSelectionInfo info;
    if (charA < 0 || charB < 0) return info;

    std::lock_guard<std::mutex> lock(m_mutex);
    const auto it = m_docs.find(docId);
    if (it == m_docs.end() || !it->second.handle ||
        pageIndex < 0 || pageIndex >= it->second.pageCount) {
        return info;
    }

    auto doc = static_cast<FPDF_DOCUMENT>(it->second.handle);
    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) return info;
    FPDF_TEXTPAGE textPage = FPDFText_LoadPage(page);
    if (!textPage) {
        FPDF_ClosePage(page);
        return info;
    }

    const int total = FPDFText_CountChars(textPage);
    if (total > 0) {
        const int start = std::clamp(std::min(charA, charB), 0, total - 1);
        const int end = std::clamp(std::max(charA, charB), 0, total - 1);
        const int count = end - start + 1;
        info.pageIndex = pageIndex;
        info.startChar = start;
        info.charCount = count;

        std::vector<unsigned short> buf(static_cast<size_t>(count) + 1, 0);
        const int copied = FPDFText_GetText(textPage, start, count, buf.data());
        if (copied > 1) {
            info.text = QString::fromUtf16(reinterpret_cast<const char16_t*>(buf.data()), copied - 1);
        }

        const int rectCount = FPDFText_CountRects(textPage, start, count);
        QVector<QRectF> rawRects;
        rawRects.reserve(std::max(0, rectCount));
        for (int r = 0; r < rectCount; ++r) {
            double left = 0, top = 0, right = 0, bottom = 0;
            if (FPDFText_GetRect(textPage, r, &left, &top, &right, &bottom)) {
                rawRects.append(QRectF(QPointF(left, bottom), QPointF(right, top)));
            }
        }
        info.quadRects = mergeSameLineRects(rawRects);
    }

    FPDFText_ClosePage(textPage);
    FPDF_ClosePage(page);
    return info;
}

} // namespace pdfstudio
