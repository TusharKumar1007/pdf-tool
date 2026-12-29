#pragma once

#include "core/Result.hpp"

#include <QString>

namespace pdfstudio {

struct EncryptionOptions {
    QString userPassword;
    QString ownerPassword; // Optional: if empty, defaults to userPassword
    bool allowPrint = true;
    bool allowCopy = true;
    bool allowModify = true;
};

class PdfSecurityEngine {
public:
    /// Returns true if the PDF requires a password (or is encrypted) to open.
    static Result<bool> isEncrypted(const QString& inputPath);

    /// Checks whether the supplied password can decrypt the PDF without writing any file.
    static Result<bool> verifyPassword(const QString& inputPath, const QString& password);

    /// Encrypts an unencrypted PDF using QPDF AES-256 (R6).
    static Result<void> encryptPdf(const QString& inputPath,
                                   const QString& outputPath,
                                   const EncryptionOptions& opts,
                                   bool allowInPlace = false);

    /// Decrypts a password-protected PDF and writes an unencrypted copy.
    static Result<void> unlockPdf(const QString& inputPath,
                                  const QString& outputPath,
                                  const QString& password,
                                  bool allowInPlace = false);
};

} // namespace pdfstudio
