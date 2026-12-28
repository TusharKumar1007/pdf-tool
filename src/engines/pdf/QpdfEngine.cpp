#include "engines/pdf/QpdfEngine.hpp"
#include "core/FileSafety.hpp"

#include <QFile>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFPageObjectHelper.hh>
#include <qpdf/QPDFWriter.hh>
#include <exception>

namespace pdfstudio {

Result<int> QpdfEngine::getPageCount(const QString& inputPath) {
    const auto check = FileSafety::validateInputPdfPath(inputPath);
    if (check.isErr()) {
        return Result<int>::err(check.error());
    }
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        return Result<int>::ok(static_cast<int>(helper.getAllPages().size()));
    } catch (const std::exception& ex) {
        return Result<int>::err("QPDF_READ_FAILED", QString::fromUtf8(ex.what()));
    }
}

Result<void> QpdfEngine::mergePdfs(const QStringList& inputPaths, const QString& outputPath) {
    if (inputPaths.size() < 2) {
        return Result<void>::err("TOO_FEW_FILES", "Select at least two PDF files to merge.");
    }
    for (const QString& p : inputPaths) {
        const auto check = FileSafety::validateInputPdfPath(p);
        if (check.isErr()) {
            return check;
        }
    }
    const auto outCheck = FileSafety::validateOutputPath(outputPath, inputPaths, true);
    if (outCheck.isErr()) {
        return outCheck;
    }

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF outPdf;
        outPdf.emptyPDF();
        QPDFPageDocumentHelper outHelper(outPdf);

        for (const QString& path : inputPaths) {
            QPDF srcPdf;
            srcPdf.processFile(path.toUtf8().constData());
            QPDFPageDocumentHelper srcHelper(srcPdf);
            for (auto& page : srcHelper.getAllPages()) {
                outHelper.addPage(page, false);
            }
        }

        QPDFWriter writer(outPdf, tempPath.toUtf8().constData());
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("QPDF_MERGE_FAILED", QString::fromUtf8(ex.what()));
    }
    return FileSafety::atomicReplace(tempPath, outputPath);
}

Result<void> QpdfEngine::extractPages(const QString& inputPath,
                                      const QVector<PageSpec>& pages,
                                      const QString& outputPath,
                                      bool allowInPlace) {
    const auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) {
        return inCheck;
    }
    if (pages.isEmpty()) {
        return Result<void>::err("NO_PAGES", "No pages specified for extraction.");
    }
    const QStringList protectedSources = allowInPlace ? QStringList{} : QStringList{inputPath};
    const auto outCheck = FileSafety::validateOutputPath(outputPath, protectedSources, true);
    if (outCheck.isErr()) {
        return outCheck;
    }

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF srcPdf;
        srcPdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper srcHelper(srcPdf);
        const auto allPages = srcHelper.getAllPages();

        QPDF outPdf;
        outPdf.emptyPDF();
        QPDFPageDocumentHelper outHelper(outPdf);

        for (const PageSpec& spec : pages) {
            if (spec.zeroBasedIndex < 0 ||
                static_cast<size_t>(spec.zeroBasedIndex) >= allPages.size()) {
                QFile::remove(tempPath);
                return Result<void>::err("PAGE_RANGE",
                                         QString("Page %1 out of range.").arg(spec.zeroBasedIndex + 1));
            }
            QPDFPageObjectHelper page = allPages[static_cast<size_t>(spec.zeroBasedIndex)];
            if (spec.rotationDeltaDegrees != 0) {
                page.rotatePage(spec.rotationDeltaDegrees, true);
            }
            outHelper.addPage(page, false);
        }

        QPDFWriter writer(outPdf, tempPath.toUtf8().constData());
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("QPDF_EXTRACT_FAILED", QString::fromUtf8(ex.what()));
    }
    return FileSafety::atomicReplace(tempPath, outputPath);
}

} // namespace pdfstudio
