#pragma once

#include "core/Result.hpp"

#include <QImage>
#include <QRectF>
#include <QString>
#include <QVector>
#include <atomic>
#include <functional>

namespace pdfstudio {

struct OcrWord {
    QString text;
    QRectF rectPx;
};

struct OcrLine {
    QString text;
    QRectF rectPx;
};

struct OcrPageResult {
    QString fullText;
    QVector<OcrLine> lines;
    QVector<OcrWord> words;
    int imageWidth = 0;
    int imageHeight = 0;
};

struct OcrLanguage {
    QString tag;
    QString displayName;
};

struct OcrOptions {
    QString languageTag;       // Empty = system user profile language
    QVector<int> pageIndices;  // Empty = all pages (for PDFs)
    double renderDpi = 200.0;  // 150 / 200 / 300 DPI
};

class OcrEngine {
public:
    [[nodiscard]] static bool isAvailable();
    [[nodiscard]] static QVector<OcrLanguage> availableLanguages();

    // Runs offline OCR on a single QImage (must be called off the UI thread for large images).
    [[nodiscard]] static Result<OcrPageResult> recognizeImage(
        const QImage& image,
        const QString& languageTag = {});

    // Adds an invisible selectable/searchable OCR text layer (PDF render mode 3 Tr) to scanned pages.
    // Returns total recognized word count.
    [[nodiscard]] static Result<int> createSearchablePdf(
        const QString& inputPdfPath,
        const QString& outputPdfPath,
        const OcrOptions& options,
        const std::function<void(int done, int total, const QString& status)>& onProgress = {},
        std::atomic_bool* cancelFlag = nullptr,
        bool allowInPlace = false);

    // Extracts recognized text from a scanned PDF or standalone image into memory (and optionally writes UTF-8 .txt).
    [[nodiscard]] static Result<QString> extractText(
        const QString& inputPath,
        const QString& outputTxtPath,
        const OcrOptions& options,
        const std::function<void(int done, int total, const QString& status)>& onProgress = {},
        std::atomic_bool* cancelFlag = nullptr);
};

} // namespace pdfstudio
