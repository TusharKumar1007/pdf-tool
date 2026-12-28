#pragma once

#include "core/Result.hpp"

#include <QString>
#include <QStringList>
#include <QVector>

namespace pdfstudio {

struct PageSpec {
    int zeroBasedIndex = 0;
    int rotationDeltaDegrees = 0; // 0, 90, 180, 270
};

/**
 * Lossless structural PDF manipulation interface (implemented by QPDF).
 * Intentionally separate from PDFium rendering/text extraction.
 */
class IPdfProcessEngine {
public:
    virtual ~IPdfProcessEngine() = default;

    virtual Result<int> getPageCount(const QString& inputPath) = 0;
    virtual Result<void> mergePdfs(const QStringList& inputPaths, const QString& outputPath) = 0;
    virtual Result<void> extractPages(const QString& inputPath,
                                      const QVector<PageSpec>& pages,
                                      const QString& outputPath,
                                      bool allowInPlace = false) = 0;
};

} // namespace pdfstudio
