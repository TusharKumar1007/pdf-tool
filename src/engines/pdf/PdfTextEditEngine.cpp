#include "engines/pdf/PdfTextEditEngine.hpp"
#include "core/FileSafety.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

#include <QByteArray>
#include <QFile>
#include <QMap>
#include <algorithm>
#include <cmath>
#include <fpdf_edit.h>
#include <fpdf_save.h>
#include <fpdf_text.h>
#include <fpdfview.h>
#include <vector>

namespace pdfstudio {

namespace {

struct FileWriteContext {
    FPDF_FILEWRITE writer;
    QFile* file = nullptr;
    bool ok = true;
};

int writeBlockToQFile(FPDF_FILEWRITE* self, const void* data, unsigned long size) {
    auto* ctx = reinterpret_cast<FileWriteContext*>(self);
    if (!ctx || !ctx->file || !ctx->ok) return 0;
    const qint64 written = ctx->file->write(static_cast<const char*>(data), static_cast<qint64>(size));
    if (written != static_cast<qint64>(size)) {
        ctx->ok = false;
        return 0;
    }
    return 1;
}

QString readTextObjectString(FPDF_PAGEOBJECT obj, FPDF_TEXTPAGE textPage) {
    const unsigned long bytes = FPDFTextObj_GetText(obj, textPage, nullptr, 0);
    if (bytes <= 2) return {};
    std::vector<unsigned short> buf(bytes / 2 + 2, 0);
    const unsigned long got = FPDFTextObj_GetText(obj, textPage, buf.data(), bytes);
    if (got <= 2) return {};
    return QString::fromUtf16(reinterpret_cast<const char16_t*>(buf.data()));
}

QString readFontBaseName(FPDF_FONT font) {
    if (!font) return {};
    const size_t needed = FPDFFont_GetBaseFontName(font, nullptr, 0);
    if (needed <= 1) return {};
    std::vector<char> buf(needed + 1, 0);
    FPDFFont_GetBaseFontName(font, buf.data(), needed);
    return QString::fromUtf8(buf.data());
}

std::vector<FPDF_WCHAR> toPdfWideString(const QString& text) {
    std::vector<FPDF_WCHAR> out;
    out.reserve(static_cast<size_t>(text.size()) + 1);
    for (QChar ch : text) {
        out.push_back(static_cast<FPDF_WCHAR>(ch.unicode()));
    }
    out.push_back(0);
    return out;
}

} // namespace

QString PdfTextEditEngine::matchStandardFont(const QString& rawFontName) {
    // Strip subset prefix (e.g. "BCDFEE+TimesNewRomanPS-BoldMT" -> "TimesNewRomanPS-BoldMT")
    QString name = rawFontName;
    const int plusIdx = name.indexOf('+');
    if (plusIdx >= 0 && plusIdx + 1 < name.size()) {
        name = name.mid(plusIdx + 1);
    }
    const QString low = name.toLower();
    const bool bold = low.contains("bold") || low.contains("-b") || low.contains("heavy") || low.contains("semibold");
    const bool italic = low.contains("italic") || low.contains("oblique") || low.contains("-i");

    if (low.contains("courier") || low.contains("mono") || low.contains("consolas")) {
        if (bold && italic) return "Courier-BoldOblique";
        if (bold) return "Courier-Bold";
        if (italic) return "Courier-Oblique";
        return "Courier";
    }
    if (low.contains("times") || low.contains("serif") || low.contains("georgia") || low.contains("garamond")) {
        if (bold && italic) return "Times-BoldItalic";
        if (bold) return "Times-Bold";
        if (italic) return "Times-Italic";
        return "Times-Roman";
    }
    if (bold && italic) return "Helvetica-BoldOblique";
    if (bold) return "Helvetica-Bold";
    if (italic) return "Helvetica-Oblique";
    return "Helvetica";
}

Result<QVector<PdfTextObjectInfo>> PdfTextEditEngine::readTextObjects(const QString& pdfPath, int pageIndex) {
    const auto check = FileSafety::validateInputPdfPath(pdfPath);
    if (check.isErr()) return Result<QVector<PdfTextObjectInfo>>::err(check.error());

    // Local PdfiumEngine guarantees thread-safe global PDFium library init refcount
    PdfiumEngine guard;
    const QByteArray utf8Path = pdfPath.toUtf8();
    FPDF_DOCUMENT doc = FPDF_LoadDocument(utf8Path.constData(), nullptr);
    if (!doc) {
        return Result<QVector<PdfTextObjectInfo>>::err("PDF_OPEN_FAILED", "Could not open PDF for text editing.");
    }

    const int pageCount = FPDF_GetPageCount(doc);
    if (pageIndex < 0 || pageIndex >= pageCount) {
        FPDF_CloseDocument(doc);
        return Result<QVector<PdfTextObjectInfo>>::err("INVALID_PAGE", "Page index out of range.");
    }

    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) {
        FPDF_CloseDocument(doc);
        return Result<QVector<PdfTextObjectInfo>>::err("PAGE_LOAD_FAILED", "Could not load page.");
    }
    FPDF_TEXTPAGE textPage = FPDFText_LoadPage(page);

    QVector<PdfTextObjectInfo> out;
    const int objCount = FPDFPage_CountObjects(page);
    for (int i = 0; i < objCount; ++i) {
        FPDF_PAGEOBJECT obj = FPDFPage_GetObject(page, i);
        if (!obj || FPDFPageObj_GetType(obj) != FPDF_PAGEOBJ_TEXT) continue;

        // Skip invisible OCR text layers (render mode 3 = FPDF_TEXTRENDERMODE_INVISIBLE)
        if (FPDFTextObj_GetTextRenderMode(obj) == FPDF_TEXTRENDERMODE_INVISIBLE) continue;

        const QString text = readTextObjectString(obj, textPage);
        if (text.trimmed().isEmpty()) continue;

        float l = 0, b = 0, r = 0, t = 0;
        if (!FPDFPageObj_GetBounds(obj, &l, &b, &r, &t)) continue;
        if (r - l < 0.5f || t - b < 0.5f) continue;

        PdfTextObjectInfo info;
        info.objectIndex = i;
        info.text = text;
        info.boundsPdf = QRectF(l, b, r - l, t - b);

        float fs = 16.0f;
        if (FPDFTextObj_GetFontSize(obj, &fs) && fs > 0.5f) {
            info.fontSize = fs;
        }
        // Only apply matrix scale when FPDFTextObj_GetFontSize looks unscaled relative to boundsPdf height
        FS_MATRIX mat{};
        if (FPDFPageObj_GetMatrix(obj, &mat)) {
            info.originX = mat.e;
            info.originY = mat.f;
            const double yScale = std::hypot(mat.c, mat.d);
            const double bh = info.boundsPdf.height();
            if (bh > 1.0) {
                const double scaledFs = info.fontSize * yScale;
                const double errRaw = std::abs(info.fontSize - bh * 1.15);
                const double errScaled = std::abs(scaledFs - bh * 1.15);
                if (yScale > 0.05 && std::abs(yScale - 1.0) > 0.05 && errScaled < errRaw) {
                    info.fontSize = scaledFs;
                }
                // Guard against pathological PDF font matrices (e.g. 1/100 scale showing 144pt)
                if (info.fontSize > bh * 2.8 || info.fontSize < bh * 0.4) {
                    info.fontSize = bh * 0.95;
                }
            }
            info.fontSize = std::clamp(info.fontSize, 4.0, 144.0);
        } else {
            info.originX = l;
            info.originY = b + (t - b) * 0.2;
        }

        FPDF_FONT font = FPDFTextObj_GetFont(obj);
        info.fontName = readFontBaseName(font);
        info.isSubsetted = info.fontName.contains('+');
        info.matchedStdFont = matchStandardFont(info.fontName);

        unsigned int cr = 0, cg = 0, cb = 0, ca = 255;
        if (FPDFPageObj_GetFillColor(obj, &cr, &cg, &cb, &ca)) {
            info.color = QColor(static_cast<int>(cr), static_cast<int>(cg),
                                static_cast<int>(cb), static_cast<int>(ca));
        }
        out.append(info);
    }

    if (textPage) FPDFText_ClosePage(textPage);
    FPDF_ClosePage(page);
    FPDF_CloseDocument(doc);
    return Result<QVector<PdfTextObjectInfo>>::ok(std::move(out));
}

Result<int> PdfTextEditEngine::applyEdits(const QString& inputPath,
                                          const QString& outputPath,
                                          const QVector<PdfTextEditOp>& edits,
                                          bool allowInPlace) {
    const auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return Result<int>::err(inCheck.error());
    if (edits.isEmpty()) {
        return Result<int>::err("NO_EDITS", "No text edits to save.");
    }
    const QStringList protectedSources = allowInPlace ? QStringList{} : QStringList{inputPath};
    const auto outCheck = FileSafety::validateOutputPath(outputPath, protectedSources, true);
    if (outCheck.isErr()) return Result<int>::err(outCheck.error());

    PdfiumEngine guard;
    const QByteArray utf8In = inputPath.toUtf8();
    FPDF_DOCUMENT doc = FPDF_LoadDocument(utf8In.constData(), nullptr);
    if (!doc) {
        return Result<int>::err("PDF_OPEN_FAILED", "Could not open PDF for saving text edits.");
    }

    const int pageCount = FPDF_GetPageCount(doc);
    QMap<int, QVector<PdfTextEditOp>> byPage;
    for (const auto& op : edits) {
        if (op.pageIndex >= 0 && op.pageIndex < pageCount) {
            byPage[op.pageIndex].append(op);
        }
    }

    int applied = 0;
    for (auto it = byPage.constBegin(); it != byPage.constEnd(); ++it) {
        const int pageIdx = it.key();
        FPDF_PAGE page = FPDF_LoadPage(doc, pageIdx);
        if (!page) continue;

        // Deduplicate & sort deletions/replacements descending so object indices never shift
        QMap<int, PdfTextEditOp> objOps;
        QVector<PdfTextEditOp> addOps;
        for (const auto& op : it.value()) {
            if (op.kind == TextEditKind::Add) {
                addOps.append(op);
            } else if (op.objectIndex >= 0) {
                objOps[op.objectIndex] = op; // Latest edit on the same object wins
            }
        }

        const int totalObjs = FPDFPage_CountObjects(page);
        QList<int> indices = objOps.keys();
        std::sort(indices.begin(), indices.end(), std::greater<int>());

        for (int objIdx : indices) {
            if (objIdx < 0 || objIdx >= totalObjs) continue;
            const PdfTextEditOp& op = objOps[objIdx];
            FPDF_PAGEOBJECT oldObj = FPDFPage_GetObject(page, objIdx);
            if (!oldObj || FPDFPageObj_GetType(oldObj) != FPDF_PAGEOBJ_TEXT) continue;

            if (op.kind == TextEditKind::Move) {
                // Keep the original embedded font, kerning, glyphs, and color 100% untouched!
                FS_MATRIX mat{};
                if (FPDFPageObj_GetMatrix(oldObj, &mat)) {
                    mat.e = static_cast<float>(op.originX);
                    mat.f = static_cast<float>(op.originY);
                    FPDFPageObj_SetMatrix(oldObj, &mat);
                    ++applied;
                }
                continue;
            }

            // Remove the true original text object from the PDF content stream
            if (FPDFPage_RemoveObject(page, oldObj)) {
                FPDFPageObj_Destroy(oldObj);
                ++applied;
            }
            if (op.kind == TextEditKind::Replace && !op.newText.isEmpty()) {
                addOps.append(op);
            }
        }

        // Insert new/replacement native vector text objects
        for (const auto& op : addOps) {
            if (op.newText.isEmpty()) continue;
            const QByteArray fontBytes = op.stdFont.isEmpty() ? QByteArray("Helvetica") : op.stdFont.toLatin1();
            FPDF_PAGEOBJECT newObj = FPDFPageObj_NewTextObj(
                doc, fontBytes.constData(), static_cast<float>(std::clamp(op.fontSize, 4.0, 144.0)));
            if (!newObj) continue;

            const auto ws = toPdfWideString(op.newText);
            FPDFText_SetText(newObj, ws.data());
            FPDFPageObj_SetFillColor(newObj,
                                     static_cast<unsigned int>(op.color.red()),
                                     static_cast<unsigned int>(op.color.green()),
                                     static_cast<unsigned int>(op.color.blue()),
                                     static_cast<unsigned int>(op.color.alpha()));
            const FS_MATRIX mat{1.0f, 0.0f, 0.0f, 1.0f,
                                static_cast<float>(op.originX),
                                static_cast<float>(op.originY)};
            FPDFPageObj_SetMatrix(newObj, &mat);
            FPDFPage_InsertObject(page, newObj);
            if (op.kind == TextEditKind::Add) {
                ++applied;
            }
        }

        // Preserve fill colors on untouched text objects before FPDFPage_GenerateContent re-serializes the stream
        const int remainingObjs = FPDFPage_CountObjects(page);
        for (int i = 0; i < remainingObjs; ++i) {
            FPDF_PAGEOBJECT obj = FPDFPage_GetObject(page, i);
            if (!obj || FPDFPageObj_GetType(obj) != FPDF_PAGEOBJ_TEXT) continue;
            unsigned int cr = 0, cg = 0, cb = 0, ca = 255;
            if (FPDFPageObj_GetFillColor(obj, &cr, &cg, &cb, &ca)) {
                FPDFPageObj_SetFillColor(obj, cr, cg, cb, ca);
            }
        }

        FPDFPage_GenerateContent(page);
        FPDF_ClosePage(page);
    }

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    QFile outFile(tempPath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        FPDF_CloseDocument(doc);
        return Result<int>::err("WRITE_FAILED", "Could not create temporary output PDF.");
    }

    FileWriteContext ctx{};
    ctx.writer.version = 1;
    ctx.writer.WriteBlock = &writeBlockToQFile;
    ctx.file = &outFile;
    const FPDF_BOOL saved = FPDF_SaveAsCopy(doc, &ctx.writer, FPDF_NO_INCREMENTAL);
    outFile.close();
    FPDF_CloseDocument(doc);

    if (!saved || !ctx.ok) {
        QFile::remove(tempPath);
        return Result<int>::err("SAVE_FAILED", "PDFium failed to save the edited PDF.");
    }

    auto rep = FileSafety::atomicReplace(tempPath, outputPath);
    if (rep.isErr()) return Result<int>::err(rep.error());
    return Result<int>::ok(applied);
}

} // namespace pdfstudio
