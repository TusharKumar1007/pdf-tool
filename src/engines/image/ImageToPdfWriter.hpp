#pragma once

#include "core/Result.hpp"

#include <QColor>
#include <QSize>
#include <QString>
#include <QVector>
#include <atomic>
#include <functional>

namespace pdfstudio {

enum class PageSizePreset {
    A4 = 0,
    A3 = 1,
    Letter = 2,
    Legal = 3,
    Original = 4
};

enum class PageOrientation {
    Auto = 0,
    Portrait = 1,
    Landscape = 2
};

enum class ImageFitMode {
    FitToPage = 0,
    FillPage = 1,
    Stretch = 2
};

struct ImageItemInput {
    QString filePath;
    int rotationDegrees = 0; // 0, 90, 180, 270
};

struct ImageMetadata {
    QString filePath;
    QSize pixelSize;
    qint64 fileSizeBytes = 0;
    QString format;
    bool valid = false;
    QString error;
};

struct ImageToPdfOptions {
    PageSizePreset pageSize = PageSizePreset::A4;
    PageOrientation orientation = PageOrientation::Auto;
    ImageFitMode fitMode = ImageFitMode::FitToPage;
    double marginMm = 10.0;
    int jpegQuality = 88; // 30..100
    QColor backgroundColor = Qt::white;
    bool oneImagePerPage = true;
};

/**
 * High-performance offline Image-to-PDF writer built on Qt ImageIO + QPDF.
 * - Supports JPG, JPEG, PNG, BMP, TIFF, WEBP (respects EXIF auto-transform).
 * - Uses lossless direct JPEG /DCTDecode pass-through when compatible.
 * - Atomic temporary file write prevents partial/corrupted outputs.
 */
class ImageToPdfWriter {
public:
    using ProgressCallback = std::function<void(int current, int total, const QString& fileName)>;

    static ImageMetadata inspectImage(const QString& filePath);
    static QSizeF pageSizePoints(PageSizePreset preset,
                                 PageOrientation orientation,
                                 const QSize& imagePx,
                                 double imageDpi = 96.0);

    static Result<void> convert(const QVector<ImageItemInput>& images,
                                const QString& outputPath,
                                const ImageToPdfOptions& options,
                                ProgressCallback onProgress = {},
                                std::atomic<bool>* cancelFlag = nullptr);
};

} // namespace pdfstudio
