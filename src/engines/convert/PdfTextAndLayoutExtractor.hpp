#pragma once

#include "core/Result.hpp"

#include <QByteArray>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

namespace pdfstudio {

struct ExtractedChunk {
    QString text;
    double xLeft = 0.0;
    double xRight = 0.0;
    double yTop = 0.0;
    double yBottom = 0.0;
    double fontSize = 10.0;
};

struct ExtractedLine {
    QString text;
    double xLeft = 0.0;
    double xRight = 0.0;
    double yTop = 0.0;     // Distance from TOP of page (ascending top-to-bottom)
    double yBottom = 0.0;
    double baselineY = 0.0;
    double fontSize = 10.0;
    QVector<ExtractedChunk> chunks; // Separated horizontal runs (for table column detection)
};

struct ExtractedPage {
    int pageIndex = 0; // 0-based
    double widthPts = 595.0;
    double heightPts = 842.0;
    QVector<ExtractedLine> lines;
    QString rawFullText; // Exact PDFium FPDFText_GetText output (zero dropped chars)

    [[nodiscard]] bool hasSubstantialText() const;
    [[nodiscard]] QString toPlainText() const;
    [[nodiscard]] QVector<QStringList> toTableRows() const;
};

/**
 * Extracts layout-aware text lines (grouped by PDF baseline origin for accurate
 * reading order), font sizes, horizontal column clusters, and rendered JPEG
 * page images for image-only / scanned PDFs using PDFium.
 */
class PdfTextAndLayoutExtractor {
public:
    static Result<QVector<ExtractedPage>> extractPages(const QString& pdfPath,
                                                       const QVector<int>& zeroBasedPages = {},
                                                       const QString& password = {});
    static Result<int> getPageCount(const QString& pdfPath, const QString& password = {});
    static Result<QByteArray> renderPageToJpeg(const QString& pdfPath,
                                               int zeroBasedPage,
                                               const QString& password = {},
                                               int dpi = 150,
                                               int jpegQuality = 84);
};

} // namespace pdfstudio
