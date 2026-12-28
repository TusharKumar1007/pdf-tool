#pragma once

#include "core/Result.hpp"

#include <QString>
#include <QStringList>

namespace pdfstudio {

class FileSafety {
public:
    static Result<void> validateInputPdfPath(const QString& path);
    static Result<void> validateOutputPath(const QString& outputPath,
                                           const QStringList& protectedSourcePaths = {},
                                           bool allowOverwrite = false);
    static QString createTempSiblingPath(const QString& targetPath);
    static Result<void> atomicReplace(const QString& tempPath, const QString& finalPath);
    static bool pathsReferToSameFile(const QString& a, const QString& b);
};

} // namespace pdfstudio
