#pragma once

#include "core/Result.hpp"

#include <QByteArray>
#include <QMap>
#include <QString>
#include <QStringList>

namespace pdfstudio {

/**
 * Lightweight, dependency-free ZIP archive reader/writer for OpenXML packages
 * (.docx, .xlsx, .pptx).
 *
 * - Reading supports STORE (method 0) and raw DEFLATE (method 8, RFC 1951).
 * - Writing uses STORE (method 0) with valid CRC-32 and UTF-8 entry names,
 *   which is universally accepted by Microsoft Office, LibreOffice, and Google Docs.
 */
class ZipArchive {
public:
    ZipArchive() = default;

    Result<void> loadFromFile(const QString& filePath);
    Result<void> loadFromBytes(const QByteArray& zipBytes);

    [[nodiscard]] bool contains(const QString& entryName) const;
    [[nodiscard]] QStringList entries() const;
    [[nodiscard]] QByteArray readEntry(const QString& entryName) const;

    void setEntry(const QString& entryName, const QByteArray& data);
    void removeEntry(const QString& entryName);

    [[nodiscard]] QByteArray toBytes() const;
    Result<void> saveToFile(const QString& filePath) const;

    static uint32_t crc32(const uint8_t* data, size_t len);
    static Result<QByteArray> inflateRawDeflate(const QByteArray& compressed);

private:
    static QString normalizeEntryName(const QString& name);
    QMap<QString, QByteArray> m_entries;
};

} // namespace pdfstudio
