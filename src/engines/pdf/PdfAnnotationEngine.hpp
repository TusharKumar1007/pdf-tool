#pragma once

#include "core/Result.hpp"

#include <QColor>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QVector>

namespace pdfstudio {

enum class AnnotationType {
    Highlight,
    Underline,
    Strikethrough,
    StickyNote,
    FreeText,
    Ink,
    Rectangle,
    Ellipse,
    Line
};

/**
 * ISO 32000-1 annotation record in PDF page-space coordinates (points, bottom-left origin).
 */
struct PdfAnnotation {
    QString id;                         // Unique annotation name (/NM)
    int pageIndex = 0;                  // 0-based page index
    AnnotationType type = AnnotationType::Highlight;
    QRectF rect;                        // Bounding box in PDF points (normalized)
    QVector<QRectF> quadRects;          // Multi-line rects for Highlight/Underline/StrikeOut
    QVector<QVector<QPointF>> inkPaths; // Freehand strokes for /Ink
    QPointF lineStart;                  // Start point for /Line
    QPointF lineEnd;                    // End point for /Line
    QColor color = QColor("#FFE066");
    double opacity = 1.0;               // 0.0 - 1.0 (/CA)
    double borderWidth = 1.8;           // Stroke width in PDF points (/BS /W)
    double fontSize = 12.0;             // Point size for /FreeText
    bool bold = false;                  // Bold style for /FreeText
    bool italic = false;                // Italic style for /FreeText
    bool underline = false;             // Underline style for /FreeText
    int textAlign = 0;                  // 0=Left, 1=Center, 2=Right for /FreeText
    QString contents;                   // Comment text / FreeText content (/Contents)
    QString author;                     // Author name (/T)
};

/**
 * Reads and writes standards-compliant ISO 32000-1 /Annots dictionaries (with /AP
 * appearance streams so Chrome, Edge, Adobe Acrobat, and PDFium all render identically)
 * using QPDF. Non-annotation entries like /Link and /Widget are always preserved.
 */
class PdfAnnotationEngine {
public:
    static Result<QVector<PdfAnnotation>> readAnnotations(const QString& pdfPath);

    static Result<void> saveAnnotations(const QString& inputPath,
                                        const QString& outputPath,
                                        const QVector<PdfAnnotation>& annotations,
                                        bool allowOverwriteInPlace = false);

    static QString subtypeName(AnnotationType type);
    static QString displayName(AnnotationType type);
};

} // namespace pdfstudio
