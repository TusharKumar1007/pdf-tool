#pragma once

#include "core/Result.hpp"

#include <QString>
#include <QVector>
#include <atomic>
#include <functional>

namespace pdfstudio {

enum class CompressionLevel {
    HighQuality = 0, // Lossless stream/object-stream compression only
    Balanced = 1,    // Object streams + recompress large embedded images (~1600px, q=78)
    Smallest = 2     // Object streams + recompress embedded images (~1200px, q=55)
};

struct CompressionResult {
    qint64 originalBytes = 0;
    qint64 outputBytes = 0;
    int imagesCompressed = 0;
    bool cancelled = false;
    bool alreadyCompact = false;
};

struct CropMarginsPt {
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    double left = 0.0;
};

class PdfOptimizeEngine {
public:
    static Result<CompressionResult> compressPdf(
        const QString& inputPath,
        const QString& outputPath,
        CompressionLevel level,
        bool allowInPlace = false,
        std::atomic<bool>* cancelFlag = nullptr,
        std::function<void(int done, int total)> onProgress = nullptr);

    static Result<void> rotatePdf(
        const QString& inputPath,
        const QString& outputPath,
        const QVector<int>& zeroBasedPages, // empty = all pages
        int deltaDegrees,
        bool allowInPlace = false);

    static Result<void> cropPdf(
        const QString& inputPath,
        const QString& outputPath,
        const QVector<int>& zeroBasedPages, // empty = all pages
        const CropMarginsPt& marginsPt,
        bool allowInPlace = false);
};

} // namespace pdfstudio
