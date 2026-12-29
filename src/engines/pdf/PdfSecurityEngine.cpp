#include "engines/pdf/PdfSecurityEngine.hpp"
#include "core/FileSafety.hpp"

#include <QFile>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFExc.hh>
#include <qpdf/QPDFWriter.hh>

namespace pdfstudio {

Result<bool> PdfSecurityEngine::isEncrypted(const QString& inputPath) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) {
        return Result<bool>::err(inCheck.error().code, inCheck.error().message);
    }

    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        return Result<bool>::ok(pdf.isEncrypted());
    } catch (const QPDFExc& ex) {
        const QString msg = QString::fromUtf8(ex.what());
        if (ex.getErrorCode() == qpdf_e_password || msg.contains("password", Qt::CaseInsensitive)) {
            return Result<bool>::ok(true);
        }
        return Result<bool>::err("QPDF_ERROR", msg);
    } catch (const std::exception& ex) {
        return Result<bool>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }
}

Result<bool> PdfSecurityEngine::verifyPassword(const QString& inputPath, const QString& password) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) {
        return Result<bool>::err(inCheck.error().code, inCheck.error().message);
    }

    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData(), password.toUtf8().constData());
        return Result<bool>::ok(true);
    } catch (const QPDFExc& ex) {
        const QString msg = QString::fromUtf8(ex.what());
        if (ex.getErrorCode() == qpdf_e_password || msg.contains("password", Qt::CaseInsensitive)) {
            return Result<bool>::ok(false);
        }
        return Result<bool>::err("QPDF_ERROR", msg);
    } catch (const std::exception& ex) {
        return Result<bool>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }
}

Result<void> PdfSecurityEngine::encryptPdf(const QString& inputPath,
                                           const QString& outputPath,
                                           const EncryptionOptions& opts,
                                           bool allowInPlace) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    auto outCheck = FileSafety::validateOutputPath(
        outputPath, allowInPlace ? QStringList{} : QStringList{inputPath}, true);
    if (outCheck.isErr()) return outCheck;

    const QString userPw = opts.userPassword;
    const QString ownerPw = opts.ownerPassword.isEmpty() ? userPw : opts.ownerPassword;
    if (userPw.isEmpty() && ownerPw.isEmpty()) {
        return Result<void>::err("EMPTY_PASSWORD", "Please enter a password to protect the PDF.");
    }

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.setObjectStreamMode(qpdf_o_generate);
        writer.setR6EncryptionParameters(
            userPw.toUtf8().constData(),
            ownerPw.toUtf8().constData(),
            /*allow_accessibility=*/true,
            /*allow_extract=*/opts.allowCopy,
            /*allow_assemble=*/opts.allowModify,
            /*allow_annotate_and_form=*/opts.allowModify,
            /*allow_form_filling=*/opts.allowModify,
            /*allow_modify_other=*/opts.allowModify,
            /*print=*/opts.allowPrint ? qpdf_r3p_full : qpdf_r3p_none,
            /*encrypt_metadata=*/true);
        writer.write();
    } catch (const QPDFExc& ex) {
        QFile::remove(tempPath);
        const QString msg = QString::fromUtf8(ex.what());
        if (ex.getErrorCode() == qpdf_e_password || msg.contains("password", Qt::CaseInsensitive)) {
            return Result<void>::err("PASSWORD_REQUIRED",
                                     "This PDF is already password-protected. Unlock it first.");
        }
        return Result<void>::err("QPDF_ERROR", msg);
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }

    return FileSafety::atomicReplace(tempPath, outputPath);
}

Result<void> PdfSecurityEngine::unlockPdf(const QString& inputPath,
                                          const QString& outputPath,
                                          const QString& password,
                                          bool allowInPlace) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    auto outCheck = FileSafety::validateOutputPath(
        outputPath, allowInPlace ? QStringList{} : QStringList{inputPath}, true);
    if (outCheck.isErr()) return outCheck;

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData(), password.toUtf8().constData());

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.setObjectStreamMode(qpdf_o_generate);
        writer.setPreserveEncryption(false);
        writer.write();
    } catch (const QPDFExc& ex) {
        QFile::remove(tempPath);
        const QString msg = QString::fromUtf8(ex.what());
        if (ex.getErrorCode() == qpdf_e_password || msg.contains("password", Qt::CaseInsensitive)) {
            return Result<void>::err("INVALID_PASSWORD", "Incorrect password. Please try again.");
        }
        return Result<void>::err("QPDF_ERROR", msg);
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }

    return FileSafety::atomicReplace(tempPath, outputPath);
}

} // namespace pdfstudio
