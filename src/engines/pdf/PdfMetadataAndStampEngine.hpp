#pragma once

#include "core/Result.hpp"

#include <QColor>
#include <QString>
#include <QVector>

namespace pdfstudio {

struct PdfDocumentInfoData {
    QString title;
    QString author;
    QString subject;
    QString keywords;
    QString creator;
    QString producer;
    int pageCount = 0;
    QString pdfVersion;
    qint64 fileSizeBytes = 0;
};

struct WatermarkOptions {
    QString text = QStringLiteral("CONFIDENTIAL");
    double fontSizePt = 48.0;
    double angleDeg = 45.0;
    double opacity = 0.25; // 0.05..0.95
    QColor color = QColor(180, 40, 40);
    QVector<int> zeroBasedPages; // empty = all pages
};

enum class PageNumberPosition {
    BottomCenter = 0,
    BottomRight = 1,
    BottomLeft = 2,
    TopCenter = 3,
    TopRight = 4,
    TopLeft = 5
};

enum class PageNumberFormat {
    NumberOnly = 0, // 1
    PageN = 1,      // Page 1
    PageNOfTotal = 2 // Page 1 of N
};

struct PageNumberOptions {
    PageNumberFormat format = PageNumberFormat::PageNOfTotal;
    PageNumberPosition position = PageNumberPosition::BottomCenter;
    double fontSizePt = 10.5;
    double marginMm = 12.0;
    int startNumber = 1;
    QColor color = QColor(50, 55, 65);
    QVector<int> zeroBasedPages; // empty = all pages
};

class PdfMetadataAndStampEngine {
public:
    static Result<PdfDocumentInfoData> readMetadata(const QString& inputPath);
    static Result<void> writeMetadata(const QString& inputPath,
                                      const QString& outputPath,
                                      const PdfDocumentInfoData& meta,
                                      bool allowInPlace = false);

    static Result<void> addWatermark(const QString& inputPath,
                                     const QString& outputPath,
                                     const WatermarkOptions& opts,
                                     bool allowInPlace = false);

    static Result<void> addPageNumbers(const QString& inputPath,
                                       const QString& outputPath,
                                       const PageNumberOptions& opts,
                                       bool allowInPlace = false);
};

} // namespace pdfstudio
