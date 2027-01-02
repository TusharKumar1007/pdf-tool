#pragma once

#include "core/Result.hpp"

#include <QColor>
#include <QImage>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector>

namespace pdfstudio {

struct PdfTextObjectInfo {
    int objectIndex = -1;
    QString text;
    QRectF boundsPdf;      // Bounding box in PDF user-space points (bottom-left origin)
    double fontSize = 12.0;
    QString fontName;      // Base font name (may include subset prefix like ABCDEF+Calibri)
    QString matchedStdFont;// Nearest PDF standard-14 font for clean editing fallback
    QColor color = Qt::black;
    double originX = 0.0;  // Original baseline X (matrix.e)
    double originY = 0.0;  // Original baseline Y (matrix.f)
    bool isSubsetted = false;
};

struct PdfPathObjectInfo {
    int objectIndex = -1;
    QRectF boundsPdf;      // Actual bounding box in PDF points (bottom-left origin)
    QColor strokeColor = Qt::black;
    QColor fillColor = Qt::transparent;
    double strokeWidth = 0.0;
    bool hasStroke = false;
    bool hasFill = false;
    bool isHorizontalLine = false;
    bool isVerticalLine = false;
    QString label;
};

struct ScannedRegionColors {
    QColor background = Qt::white;
    QColor foreground = Qt::black;
    QString suggestedFont = "Helvetica";
};

enum class TextEditKind {
    Replace = 0,
    Delete = 1,
    Add = 2,
    Move = 3,
    PathDelete = 4,
    PathMove = 5,
    ScanReplace = 6
};

struct PdfTextEditOp {
    TextEditKind kind = TextEditKind::Replace;
    int pageIndex = 0;
    int objectIndex = -1;           // Used for Replace / Delete / Move / PathDelete / PathMove
    QString newText;                // Used for Replace / Add / ScanReplace
    QString stdFont = "Helvetica";  // Standard-14 font name
    double fontSize = 12.0;
    QColor color = Qt::black;
    QColor bgColor = Qt::white;     // Used for ScanReplace background cover mask
    double originX = 72.0;          // Baseline X (text) or target left X (path) in PDF points
    double originY = 720.0;         // Baseline Y (text) or target bottom Y (path) in PDF points
    QRectF previewBoundsPdf;        // Used by UI to draw live preview box
    QRectF maskRectPdf;             // Used by ScanReplace to seamlessly mask the original scanned region
    QString linkTarget;             // Optional URL ("https://...") or "page:N" (1-based)
    bool hasLinkOverride = false;   // True when user explicitly edited/cleared the link field
};

class PdfTextEditEngine {
public:
    // Maps an arbitrary PDF font name to the closest PDF Standard-14 font.
    [[nodiscard]] static QString matchStandardFont(const QString& rawFontName);

    // Reads all visible native text objects (FPDF_PAGEOBJ_TEXT) on the given 0-based page.
    [[nodiscard]] static Result<QVector<PdfTextObjectInfo>> readTextObjects(
        const QString& pdfPath,
        int pageIndex);

    // Reads all vector line/shape objects (FPDF_PAGEOBJ_PATH) on the given 0-based page.
    [[nodiscard]] static Result<QVector<PdfPathObjectInfo>> readPathObjects(
        const QString& pdfPath,
        int pageIndex);

    // Samples the surrounding paper background color and interior ink color for a scanned region.
    // If fontSampleRectPdf is provided (e.g., the full OCR line), font family/weight classification
    // analyzes that larger region for much higher accuracy on serif vs sans-serif text.
    [[nodiscard]] static ScannedRegionColors sampleRegionColors(
        const QImage& pageImg,
        const QSizeF& pagePts,
        const QRectF& rectPdf,
        const QRectF& fontSampleRectPdf = {});

    // Applies native Replace / Delete / Add / Move / Path / ScanReplace edits using PDFium's page-object APIs
    // and saves atomically to outputPath. Returns the number of edits applied.
    [[nodiscard]] static Result<int> applyEdits(
        const QString& inputPath,
        const QString& outputPath,
        const QVector<PdfTextEditOp>& edits,
        bool allowInPlace = false);
};

} // namespace pdfstudio
