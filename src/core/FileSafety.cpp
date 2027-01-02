#include "core/FileSafety.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>
#ifdef _WIN32
#include <windows.h>
#endif

namespace pdfstudio {

bool FileSafety::pathsReferToSameFile(const QString& a, const QString& b) {
    if (a.isEmpty() || b.isEmpty()) {
        return false;
    }
    const QFileInfo fa(a);
    const QFileInfo fb(b);
    const QString ca = fa.canonicalFilePath();
    const QString cb = fb.canonicalFilePath();
    if (!ca.isEmpty() && !cb.isEmpty()) {
        return QString::compare(ca, cb, Qt::CaseInsensitive) == 0;
    }
    return QString::compare(QDir::cleanPath(fa.absoluteFilePath()),
                            QDir::cleanPath(fb.absoluteFilePath()),
                            Qt::CaseInsensitive) == 0;
}

Result<void> FileSafety::validateInputPdfPath(const QString& path) {
    if (path.trimmed().isEmpty()) {
        return Result<void>::err("EMPTY_PATH", "File path is empty.");
    }
    QFileInfo info(path);
    if (!info.exists()) {
        return Result<void>::err("NOT_FOUND", QString("File not found: %1").arg(path));
    }
    if (!info.isFile()) {
        return Result<void>::err("NOT_FILE", QString("Path is not a file: %1").arg(path));
    }
    if (!info.isReadable()) {
        return Result<void>::err("NOT_READABLE", QString("Cannot read file: %1").arg(path));
    }
    return Result<void>::ok();
}

Result<void> FileSafety::validateOutputPath(const QString& outputPath,
                                              const QStringList& protectedSourcePaths,
                                              bool allowOverwrite) {
    if (outputPath.trimmed().isEmpty()) {
        return Result<void>::err("EMPTY_OUTPUT", "Output file path is empty.");
    }
    const QFileInfo outInfo(outputPath);
    const QDir parentDir = outInfo.absoluteDir();
    if (!parentDir.exists()) {
        return Result<void>::err("DIR_MISSING",
                                 QString("Output folder does not exist: %1").arg(parentDir.absolutePath()));
    }
    for (const QString& src : protectedSourcePaths) {
        if (pathsReferToSameFile(outputPath, src)) {
            return Result<void>::err(
                "SOURCE_PROTECTED",
                "Cannot overwrite the original source PDF. Please choose a different output filename.");
        }
    }
    if (outInfo.exists() && !allowOverwrite) {
        return Result<void>::err("OUTPUT_EXISTS",
                                 QString("Output file already exists: %1").arg(outputPath));
    }
    return Result<void>::ok();
}

QString FileSafety::createTempSiblingPath(const QString& targetPath) {
    const QFileInfo info(targetPath);
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    return info.absolutePath() + "/." + info.fileName() + "." + token + ".tmp";
}

Result<void> FileSafety::atomicReplace(const QString& tempPath, const QString& finalPath) {
    if (!QFile::exists(tempPath)) {
        return Result<void>::err("TEMP_MISSING", "Temporary output file is missing.");
    }
#ifdef _WIN32
    const std::wstring srcW = QDir::toNativeSeparators(tempPath).toStdWString();
    const std::wstring dstW = QDir::toNativeSeparators(finalPath).toStdWString();
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (::MoveFileExW(srcW.c_str(), dstW.c_str(),
                          MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return Result<void>::ok();
        }
        ::Sleep(30);
    }
    QFile::remove(tempPath);
    return Result<void>::err(
        "REMOVE_FAILED",
        QString("Could not replace existing file (it may be open in PDF Reader or another app): %1")
            .arg(QFileInfo(finalPath).fileName()));
#else
    if (QFile::exists(finalPath)) {
        if (!QFile::remove(finalPath)) {
            QFile::remove(tempPath); // Never leak orphaned .tmp files
            return Result<void>::err(
                "REMOVE_FAILED",
                QString("Could not replace existing file (it may be open in PDF Reader or another app): %1")
                    .arg(QFileInfo(finalPath).fileName()));
        }
    }
    if (!QFile::rename(tempPath, finalPath)) {
        QFile::remove(tempPath); // Never leak orphaned .tmp files
        return Result<void>::err(
            "RENAME_FAILED",
            QString("Could not finalize output file: %1").arg(QFileInfo(finalPath).fileName()));
    }
    return Result<void>::ok();
#endif
}

} // namespace pdfstudio
