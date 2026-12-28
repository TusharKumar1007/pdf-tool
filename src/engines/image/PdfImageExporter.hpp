#pragma once

#include "core/Result.hpp"

#include <QString>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>

namespace pdfstudio {

enum class ExportImageFormat {
    Png = 0,
    Jpg = 1
};

struct PdfToImagesOptions {
    QString inputPath;
    QString outputDir;
    QString filenamePrefix;
    QVector<int> zeroBasedPages; // Empty = all pages
    ExportImageFormat format = ExportImageFormat::Png;
    int dpi = 150;
    int jpegQuality = 90;
};

struct PdfImageExportResult {
    QStringList outputFiles;
    int skippedCount = 0;
    bool cancelled = false;
};

class PdfImageExporter {
public:
    /// Renders selected PDF pages to PNG or JPG files using PDFium (independent instance).
    static Result<PdfImageExportResult> exportPagesToImages(
        const PdfToImagesOptions& opts,
        std::atomic<bool>* cancelFlag = nullptr,
        std::function<void(int done, int total)> onProgress = nullptr);

    /// Losslessly extracts embedded raster image XObjects from a PDF using QPDF.
    /// DCTDecode streams are saved directly as .jpg; raw/Flate RGB/Gray/CMYK 8-bit images as .png.
    static Result<PdfImageExportResult> extractEmbeddedImages(
        const QString& inputPath,
        const QString& outputDir,
        const QString& filenamePrefix,
        std::atomic<bool>* cancelFlag = nullptr,
        std::function<void(int done, int total)> onProgress = nullptr);
};

} // namespace pdfstudio
