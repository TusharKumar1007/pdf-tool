#pragma once

#include "engines/pdf/IPdfProcessEngine.hpp"

namespace pdfstudio {

class QpdfEngine : public IPdfProcessEngine {
public:
    Result<int> getPageCount(const QString& inputPath) override;
    Result<void> mergePdfs(const QStringList& inputPaths, const QString& outputPath) override;
    Result<void> extractPages(const QString& inputPath,
                              const QVector<PageSpec>& pages,
                              const QString& outputPath,
                              bool allowInPlace = false) override;
};

} // namespace pdfstudio
