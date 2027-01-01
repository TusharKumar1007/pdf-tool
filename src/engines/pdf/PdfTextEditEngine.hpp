#pragma once

#include "core/Result.hpp"

#include <QColor>
#include <QRectF>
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

enum class TextEditKind {
    Replace = 0,
    Delete = 1,
    Add = 2,
    Move = 3
};

struct PdfTextEditOp {
    TextEditKind kind = TextEditKind::Replace;
    int pageIndex = 0;
    int objectIndex = -1;           // Used for Replace / Delete
    QString newText;                // Used for Replace / Add
    QString stdFont = "Helvetica";  // Standard-14 font name
    double fontSize = 12.0;
    QColor color = Qt::black;
    double originX = 72.0;          // Baseline X in PDF points
    double originY = 720.0;         // Baseline Y in PDF points
    QRectF previewBoundsPdf;        // Used by UI to draw live preview box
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

    // Applies native Replace / Delete / Add text edits using PDFium's page-object APIs
    // and saves atomically to outputPath. Returns the number of edits applied.
    [[nodiscard]] static Result<int> applyEdits(
        const QString& inputPath,
        const QString& outputPath,
        const QVector<PdfTextEditOp>& edits,
        bool allowInPlace = false);
};

} // namespace pdfstudio
