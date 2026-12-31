#pragma once

#include "core/Result.hpp"

#include <QString>
#include <QVector>

namespace pdfstudio {

enum class ConvertFormat {
    Txt,
    Docx,
    Xlsx,
    Csv,
    Pptx,
    Html
};

enum class ConvertPageSize {
    A4,
    Letter,
    Legal
};

struct ConvertOptions {
    ConvertFormat format = ConvertFormat::Txt;
    bool fromPdf = true; // true: PDF -> format, false: format -> PDF

    // From-PDF options
    QString pageRangeExpr;         // Empty = all pages; 1-based e.g. "1-3, 5"
    bool includePageMarkers = true; // For PDF -> TXT
    bool separateSheetsPerPage = true; // For PDF -> XLSX
    QString password;              // Optional PDF password

    // To-PDF options
    ConvertPageSize pageSize = ConvertPageSize::A4;
    bool landscape = false;
    double marginMm = 14.0;
    int fontSizePt = 10;
    bool monospaceTxt = true;
};

struct ConvertSummary {
    QString inputPath;
    QString outputPath;
    int unitsProcessed = 0; // Pages, slides, or sheets
    qint64 outputBytes = 0;
};

/**
 * Pure offline, dependency-free document conversion engine supporting:
 *   From PDF: TXT, DOCX, XLSX, CSV
 *   To PDF:   TXT, DOCX, XLSX, CSV, PPTX, HTML
 *
 * Designed behind a clean static/pluggable API so optional external backends
 * (e.g. LibreOffice) can be added later without modifying UI callers.
 */
class PdfDocumentConvertEngine {
public:
    static QString formatDisplayName(ConvertFormat fmt);
    static QString formatExtension(ConvertFormat fmt);
    static QString limitationNotice(bool fromPdf, ConvertFormat fmt);

    static Result<ConvertSummary> convert(const QString& inputPath,
                                          const QString& outputPath,
                                          const ConvertOptions& options);

    // Explicit entry points (also handy for unit tests)
    static Result<ConvertSummary> pdfToTxt(const QString& pdfPath,
                                           const QString& outPath,
                                           const ConvertOptions& options = {});
    static Result<ConvertSummary> pdfToDocx(const QString& pdfPath,
                                            const QString& outPath,
                                            const ConvertOptions& options = {});
    static Result<ConvertSummary> pdfToXlsx(const QString& pdfPath,
                                            const QString& outPath,
                                            const ConvertOptions& options = {});
    static Result<ConvertSummary> pdfToCsv(const QString& pdfPath,
                                           const QString& outPath,
                                           const ConvertOptions& options = {});

    static Result<ConvertSummary> txtToPdf(const QString& txtPath,
                                           const QString& outPdfPath,
                                           const ConvertOptions& options = {});
    static Result<ConvertSummary> docxToPdf(const QString& docxPath,
                                            const QString& outPdfPath,
                                            const ConvertOptions& options = {});
    static Result<ConvertSummary> xlsxToPdf(const QString& xlsxPath,
                                            const QString& outPdfPath,
                                            const ConvertOptions& options = {});
    static Result<ConvertSummary> csvToPdf(const QString& csvPath,
                                           const QString& outPdfPath,
                                           const ConvertOptions& options = {});
    static Result<ConvertSummary> pptxToPdf(const QString& pptxPath,
                                            const QString& outPdfPath,
                                            const ConvertOptions& options = {});
    static Result<ConvertSummary> htmlToPdf(const QString& htmlPath,
                                            const QString& outPdfPath,
                                            const ConvertOptions& options = {});
};

} // namespace pdfstudio
