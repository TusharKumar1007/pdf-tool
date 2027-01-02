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

Result<QVector<PdfPathObjectInfo>> PdfTextEditEngine::readPathObjects(const QString& pdfPath, int pageIndex) {
    const auto check = FileSafety::validateInputPdfPath(pdfPath);
    if (check.isErr()) return Result<QVector<PdfPathObjectInfo>>::err(check.error());

    PdfiumEngine guard;
    const QByteArray utf8Path = pdfPath.toUtf8();
    FPDF_DOCUMENT doc = FPDF_LoadDocument(utf8Path.constData(), nullptr);
    if (!doc) {
        return Result<QVector<PdfPathObjectInfo>>::err("PDF_OPEN_FAILED", "Could not open PDF for shape inspection.");
    }

    const int pageCount = FPDF_GetPageCount(doc);
    if (pageIndex < 0 || pageIndex >= pageCount) {
        FPDF_CloseDocument(doc);
        return Result<QVector<PdfPathObjectInfo>>::err("INVALID_PAGE", "Page index out of range.");
    }

    FPDF_PAGE page = FPDF_LoadPage(doc, pageIndex);
    if (!page) {
        FPDF_CloseDocument(doc);
        return Result<QVector<PdfPathObjectInfo>>::err("PAGE_LOAD_FAILED", "Could not load page.");
    }

    const double pageW = FPDF_GetPageWidthF(page);
    const double pageH = FPDF_GetPageHeightF(page);
    QVector<PdfPathObjectInfo> out;
    const int objCount = FPDFPage_CountObjects(page);
    for (int i = 0; i < objCount; ++i) {
        FPDF_PAGEOBJECT obj = FPDFPage_GetObject(page, i);
        if (!obj || FPDFPageObj_GetType(obj) != FPDF_PAGEOBJ_PATH) continue;

        int fillMode = FPDF_FILLMODE_NONE;
        FPDF_BOOL stroked = 0;
        if (!FPDFPath_GetDrawMode(obj, &fillMode, &stroked)) continue;
        if (fillMode == FPDF_FILLMODE_NONE && !stroked) continue;

        float l = 0, b = 0, r = 0, t = 0;
        if (!FPDFPageObj_GetBounds(obj, &l, &b, &r, &t)) continue;
        const double w = r - l;
        const double h = t - b;
        if (w < 0.5 && h < 0.5) continue;
        // Skip full-page white background rectangles
        if (w > pageW * 0.92 && h > pageH * 0.92) continue;

        PdfPathObjectInfo info;
        info.objectIndex = i;
        info.boundsPdf = QRectF(l, b, w, h);
        info.hasFill = (fillMode != FPDF_FILLMODE_NONE);
        info.hasStroke = (stroked != 0);

        float sw = 0.0f;
        if (FPDFPageObj_GetStrokeWidth(obj, &sw)) info.strokeWidth = sw;
        unsigned int cr = 0, cg = 0, cb = 0, ca = 255;
        if (info.hasStroke && FPDFPageObj_GetStrokeColor(obj, &cr, &cg, &cb, &ca)) {
            info.strokeColor = QColor(static_cast<int>(cr), static_cast<int>(cg),
                                      static_cast<int>(cb), static_cast<int>(ca));
        }
        if (info.hasFill && FPDFPageObj_GetFillColor(obj, &cr, &cg, &cb, &ca)) {
            info.fillColor = QColor(static_cast<int>(cr), static_cast<int>(cg),
                                    static_cast<int>(cb), static_cast<int>(ca));
        }

        const double effectiveH = std::max(h, info.strokeWidth);
        const double effectiveW = std::max(w, info.strokeWidth);
        if (w > 8.0 && effectiveH <= 6.0) {
            info.isHorizontalLine = true;
            info.label = "Horizontal line";
        } else if (h > 8.0 && effectiveW <= 6.0) {
            info.isVerticalLine = true;
            info.label = "Vertical line";
        } else if (info.hasFill && !info.hasStroke) {
            info.label = "Filled shape";
        } else {
            info.label = "Vector shape";
        }
        out.append(info);
    }

    FPDF_ClosePage(page);
    FPDF_CloseDocument(doc);
    return Result<QVector<PdfPathObjectInfo>>::ok(std::move(out));
}

ScannedRegionColors PdfTextEditEngine::sampleRegionColors(const QImage& pageImg,
                                                          const QSizeF& pagePts,
                                                          const QRectF& rectPdf,
                                                          const QRectF& fontSampleRectPdf) {
    ScannedRegionColors result;
    if (pageImg.isNull() || pagePts.width() <= 0 || pagePts.height() <= 0) return result;

    const double sx = pageImg.width() / pagePts.width();
    const double sy = pageImg.height() / pagePts.height();
    const QRectF pxRectF(rectPdf.left() * sx,
                         (pagePts.height() - rectPdf.bottom()) * sy,
                         rectPdf.width() * sx,
                         rectPdf.height() * sy);
    const QRect inner = pxRectF.toAlignedRect().intersected(pageImg.rect());
    if (inner.isEmpty()) return result;

    const QImage img = (pageImg.format() == QImage::Format_RGB32 || pageImg.format() == QImage::Format_ARGB32)
                           ? pageImg
                           : pageImg.convertToFormat(QImage::Format_ARGB32);

    auto medianChannel = [](std::vector<int>& vals, int fallback) -> int {
        if (vals.empty()) return fallback;
        std::nth_element(vals.begin(), vals.begin() + vals.size() / 2, vals.end());
        return vals[vals.size() / 2];
    };

    // Sample border ring (2–5 px outside the word box) for robust median paper background color
    std::vector<int> br, bg, bb;
    const QRect outer = inner.adjusted(-5, -5, 5, 5).intersected(img.rect());
    const QRect hole = inner.adjusted(-1, -1, 1, 1);
    const int bStep = std::max(1, (outer.width() + outer.height()) / 120);
    for (int y = outer.top(); y <= outer.bottom(); y += bStep) {
        const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = outer.left(); x <= outer.right(); x += bStep) {
            if (hole.contains(x, y)) continue;
            const QRgb p = line[x];
            br.push_back(qRed(p));
            bg.push_back(qGreen(p));
            bb.push_back(qBlue(p));
        }
    }
    // Fallback to whole outer corners if ring was empty
    if (br.empty()) {
        const QPoint corners[4] = {outer.topLeft(), outer.topRight(), outer.bottomLeft(), outer.bottomRight()};
        for (const QPoint& c : corners) {
            const QRgb p = img.pixel(c);
            br.push_back(qRed(p));
            bg.push_back(qGreen(p));
            bb.push_back(qBlue(p));
        }
    }
    const int bgR = medianChannel(br, 255);
    const int bgG = medianChannel(bg, 255);
    const int bgB = medianChannel(bb, 255);
    result.background = QColor(bgR, bgG, bgB);

    // Sample interior pixels that contrast strongly against background for foreground ink color
    struct InkSample {
        int dist;
        int r;
        int g;
        int b;
    };
    std::vector<InkSample> ink;
    const int iStep = std::max(1, std::min(inner.width(), inner.height()) / 24);
    for (int y = inner.top(); y <= inner.bottom(); y += iStep) {
        const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = inner.left(); x <= inner.right(); x += iStep) {
            const QRgb p = line[x];
            const int r = qRed(p), g = qGreen(p), b = qBlue(p);
            const int d = std::abs(r - bgR) + std::abs(g - bgG) + std::abs(b - bgB);
            if (d >= 75) {
                ink.push_back({d, r, g, b});
            }
        }
    }
    if (!ink.empty()) {
        std::sort(ink.begin(), ink.end(), [](const InkSample& a, const InkSample& b) {
            return a.dist > b.dist;
        });
        const size_t take = std::max<size_t>(1, ink.size() / 3);
        std::vector<int> fr, fg, fb;
        fr.reserve(take);
        fg.reserve(take);
        fb.reserve(take);
        for (size_t i = 0; i < take; ++i) {
            fr.push_back(ink[i].r);
            fg.push_back(ink[i].g);
            fb.push_back(ink[i].b);
        }
        result.foreground = QColor(medianChannel(fr, 0), medianChannel(fg, 0), medianChannel(fb, 0));
    } else {
        const double bgLum = 0.299 * bgR + 0.587 * bgG + 0.114 * bgB;
        result.foreground = (bgLum > 128.0) ? QColor(Qt::black) : QColor(Qt::white);
    }

    // Full-line serif vs sans-serif & weight classifier:
    // Uses the full OCR line (when provided) for 5-10x more glyph pixels so anti-aliasing cancels out.
    // Combines:
    //   1. Horizontal ink-run width variance (classic serif fonts mix thin hairlines/serifs with thick stems)
    //   2. Baseline/top flare ratio vs adjacent stem bands
    //   3. Overall stroke density for Bold vs Regular weight
    const QRectF fontPdf = fontSampleRectPdf.isEmpty() ? rectPdf : fontSampleRectPdf;
    const QRectF fontPxF(fontPdf.left() * sx,
                         (pagePts.height() - fontPdf.bottom()) * sy,
                         fontPdf.width() * sx,
                         fontPdf.height() * sy);
    const QRect fBox = fontPxF.toAlignedRect().intersected(img.rect());
    if (fBox.width() >= 12 && fBox.height() >= 10) {
        const int h = fBox.height();
        const int topBandEnd = fBox.top() + std::max(1, h / 6);
        const int upperStemStart = fBox.top() + std::max(2, h / 5);
        const int upperStemEnd = fBox.top() + (h * 2) / 5;
        const int lowerStemStart = fBox.top() + (h * 3) / 5;
        const int lowerStemEnd = fBox.top() + (h * 4) / 5;
        const int botBandStart = fBox.bottom() - std::max(1, h / 6);

        int topInk = 0, topTotal = 0;
        int uStemInk = 0, uStemTotal = 0;
        int lStemInk = 0, lStemTotal = 0;
        int botInk = 0, botTotal = 0;
        int allInk = 0, allTotal = 0;

        // Track horizontal ink-run widths (CV = std/mean measures stroke-width contrast)
        double runSum = 0.0;
        double runSqSum = 0.0;
        int runCount = 0;

        // Track vertical ink-run widths on a sampled column stride
        double vRunSum = 0.0;
        int vRunCount = 0;

        auto isInk = [&](QRgb p) {
            const int d = std::abs(qRed(p) - bgR) + std::abs(qGreen(p) - bgG) + std::abs(qBlue(p) - bgB);
            return d >= 80;
        };

        for (int y = fBox.top(); y <= fBox.bottom(); ++y) {
            const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
            int curRun = 0;
            for (int x = fBox.left(); x <= fBox.right(); ++x) {
                const bool inkPix = isInk(line[x]);
                if (inkPix) {
                    ++allInk;
                    ++curRun;
                } else if (curRun > 0) {
                    runSum += curRun;
                    runSqSum += static_cast<double>(curRun) * curRun;
                    ++runCount;
                    curRun = 0;
                }
                ++allTotal;
                if (y <= topBandEnd) { if (inkPix) ++topInk; ++topTotal; }
                if (y >= upperStemStart && y <= upperStemEnd) { if (inkPix) ++uStemInk; ++uStemTotal; }
                if (y >= lowerStemStart && y <= lowerStemEnd) { if (inkPix) ++lStemInk; ++lStemTotal; }
                if (y >= botBandStart) { if (inkPix) ++botInk; ++botTotal; }
            }
            if (curRun > 0) {
                runSum += curRun;
                runSqSum += static_cast<double>(curRun) * curRun;
                ++runCount;
            }
        }

        const int colStep = std::max(1, fBox.width() / 90);
        for (int x = fBox.left(); x <= fBox.right(); x += colStep) {
            int curVRun = 0;
            for (int y = fBox.top(); y <= fBox.bottom(); ++y) {
                const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
                if (isInk(line[x])) {
                    ++curVRun;
                } else if (curVRun > 0) {
                    vRunSum += curVRun;
                    ++vRunCount;
                    curVRun = 0;
                }
            }
            if (curVRun > 0) {
                vRunSum += curVRun;
                ++vRunCount;
            }
        }

        const double totalDensity = (allTotal > 0) ? static_cast<double>(allInk) / allTotal : 0.0;
        const double topDensity = (topTotal > 0) ? static_cast<double>(topInk) / topTotal : 0.0;
        const double uStemDensity = (uStemTotal > 0) ? static_cast<double>(uStemInk) / uStemTotal : 0.0;
        const double lStemDensity = (lStemTotal > 0) ? static_cast<double>(lStemInk) / lStemTotal : 0.0;
        const double botDensity = (botTotal > 0) ? static_cast<double>(botInk) / botTotal : 0.0;

        double hRunMean = 0.0;
        double hRunCV = 0.0;
        if (runCount > 5) {
            hRunMean = runSum / runCount;
            const double var = std::max(0.0, (runSqSum / runCount) - (hRunMean * hRunMean));
            hRunCV = (hRunMean > 0.1) ? (std::sqrt(var) / hRunMean) : 0.0;
        }
        const double vRunMean = (vRunCount > 5) ? (vRunSum / vRunCount) : hRunMean;
        // Classic serif fonts (Times, Garamond) have thicker vertical stems relative to thin crossbars/serifs
        const double stemContrast = (vRunMean > 0.1) ? (hRunMean / vRunMean) : 1.0;

        int serifVotes = 0;
        if (lStemDensity > 0.02 && botDensity > lStemDensity * 1.08) ++serifVotes;
        if (uStemDensity > 0.02 && topDensity > uStemDensity * 1.08) ++serifVotes;
        if (hRunCV > 0.62) ++serifVotes;
        if (stemContrast < 0.78) ++serifVotes;

        const bool looksBold = (totalDensity > 0.36);
        const bool looksSerif = (serifVotes >= 2);
        if (looksSerif) {
            result.suggestedFont = looksBold ? "Times-Bold" : "Times-Roman";
        } else {
            result.suggestedFont = looksBold ? "Helvetica-Bold" : "Helvetica";
        }
    }
    return result;
}

Result<int> PdfTextEditEngine::applyEdits(const QString& inputPath,
                                          const QString& outputPath,
                                          const QVector<PdfTextEditOp>& edits,
                                          bool allowInPlace) {
    const auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return Result<int>::err(inCheck.error());
    if (edits.isEmpty()) {
        return Result<int>::err("NO_EDITS", "No edits to save.");
    }
    const QStringList protectedSources = allowInPlace ? QStringList{} : QStringList{inputPath};
    const auto outCheck = FileSafety::validateOutputPath(outputPath, protectedSources, true);
    if (outCheck.isErr()) return Result<int>::err(outCheck.error());

    PdfiumEngine guard;
    const QByteArray utf8In = inputPath.toUtf8();
    FPDF_DOCUMENT doc = FPDF_LoadDocument(utf8In.constData(), nullptr);
    if (!doc) {
        return Result<int>::err("PDF_OPEN_FAILED", "Could not open PDF for saving edits.");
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
            if (op.kind == TextEditKind::Add || op.kind == TextEditKind::ScanReplace) {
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
            if (!oldObj) continue;

            const int objType = FPDFPageObj_GetType(oldObj);
            if (op.kind == TextEditKind::PathDelete) {
                if (objType == FPDF_PAGEOBJ_PATH && FPDFPage_RemoveObject(page, oldObj)) {
                    FPDFPageObj_Destroy(oldObj);
                    ++applied;
                }
                continue;
            }
            if (op.kind == TextEditKind::PathMove) {
                if (objType == FPDF_PAGEOBJ_PATH) {
                    float l = 0, b = 0, r = 0, t = 0;
                    FS_MATRIX mat{};
                    if (FPDFPageObj_GetBounds(oldObj, &l, &b, &r, &t) && FPDFPageObj_GetMatrix(oldObj, &mat)) {
                        const double dx = op.originX - l;
                        const double dy = op.originY - b;
                        mat.e = static_cast<float>(mat.e + dx);
                        mat.f = static_cast<float>(mat.f + dy);
                        FPDFPageObj_SetMatrix(oldObj, &mat);
                        ++applied;
                    }
                }
                continue;
            }

            if (objType != FPDF_PAGEOBJ_TEXT) continue;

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

        // Detect whether this page has images (and specifically a full-page scanned background).
        bool hasImages = false;
        bool hasFullPageImage = false;
        const double pageW = FPDF_GetPageWidthF(page);
        const double pageH = FPDF_GetPageHeightF(page);
        const double pageArea = std::max(1.0, pageW * pageH);
        size_t maskInsertIdx = 0;
        const int curCount = FPDFPage_CountObjects(page);
        for (int i = 0; i < curCount; ++i) {
            FPDF_PAGEOBJECT obj = FPDFPage_GetObject(page, i);
            if (obj && FPDFPageObj_GetType(obj) == FPDF_PAGEOBJ_IMAGE) {
                hasImages = true;
                maskInsertIdx = static_cast<size_t>(i + 1);
                float il = 0, ib = 0, ir = 0, itop = 0;
                if (FPDFPageObj_GetBounds(obj, &il, &ib, &ir, &itop)) {
                    const double imgArea = std::max(0.0, static_cast<double>(ir - il) * (itop - ib));
                    if (imgArea >= pageArea * 0.55) {
                        hasFullPageImage = true;
                    }
                }
            }
        }

        // On scanned PDFs re-edited via ScanReplace, remove any previous visible vector text
        // whose center sits directly inside a new ScanReplace mask so old colors/words never
        // show through behind the new replacement.
        if (hasFullPageImage) {
            std::vector<int> staleTextIndices;
            const int scanCheckCount = FPDFPage_CountObjects(page);
            for (int i = 0; i < scanCheckCount; ++i) {
                FPDF_PAGEOBJECT obj = FPDFPage_GetObject(page, i);
                if (!obj || FPDFPageObj_GetType(obj) != FPDF_PAGEOBJ_TEXT) continue;
                if (FPDFTextObj_GetTextRenderMode(obj) == FPDF_TEXTRENDERMODE_INVISIBLE) continue;
                float tl = 0, tb = 0, tr = 0, tt = 0;
                if (!FPDFPageObj_GetBounds(obj, &tl, &tb, &tr, &tt)) continue;
                const QRectF tRect(tl, tb, std::max(0.0f, tr - tl), std::max(0.0f, tt - tb));
                const QPointF tCenter = tRect.center();
                for (const auto& op : addOps) {
                    if (op.kind != TextEditKind::ScanReplace || op.maskRectPdf.isEmpty()) continue;
                    const QRectF expanded = op.maskRectPdf.adjusted(-1.0, -1.0, 1.0, 1.0);
                    if (expanded.contains(tCenter) && tRect.width() <= expanded.width() * 1.45) {
                        staleTextIndices.push_back(i);
                        break;
                    }
                }
            }
            std::sort(staleTextIndices.begin(), staleTextIndices.end(), std::greater<int>());
            for (int idx : staleTextIndices) {
                FPDF_PAGEOBJECT oldObj = FPDFPage_GetObject(page, idx);
                if (oldObj && FPDFPage_RemoveObject(page, oldObj)) {
                    FPDFPageObj_Destroy(oldObj);
                    if (static_cast<size_t>(idx) < maskInsertIdx && maskInsertIdx > 0) {
                        --maskInsertIdx;
                    }
                }
            }
        }

        // Insert ScanReplace background cover masks directly above the last image object
        // on scanned/image PDFs. On pure vector PDFs (no images), insert tightly right
        // before the new text so the replaced word is cleanly covered without bleeding.
        for (const auto& op : addOps) {
            if (op.kind != TextEditKind::ScanReplace) continue;
            const double pad = hasImages ? 0.75 : 0.25;
            const QRectF mr = op.maskRectPdf.adjusted(-pad, -pad, pad, pad);
            if (mr.width() <= 0.1 || mr.height() <= 0.1) continue;
            FPDF_PAGEOBJECT rect = FPDFPageObj_CreateNewRect(
                static_cast<float>(mr.left()),
                static_cast<float>(mr.top()), // QRectF::top() stores PDF bottom Y
                static_cast<float>(mr.width()),
                static_cast<float>(mr.height()));
            if (rect) {
                FPDFPageObj_SetFillColor(rect,
                                         static_cast<unsigned int>(op.bgColor.red()),
                                         static_cast<unsigned int>(op.bgColor.green()),
                                         static_cast<unsigned int>(op.bgColor.blue()),
                                         255u);
                FPDFPath_SetDrawMode(rect, FPDF_FILLMODE_WINDING, 0);
                if (hasImages && FPDFPage_InsertObjectAtIndex(page, rect, maskInsertIdx)) {
                    ++maskInsertIdx;
                } else {
                    FPDFPage_InsertObject(page, rect);
                }
                if (op.newText.isEmpty()) {
                    ++applied;
                }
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
            if (op.kind == TextEditKind::Add || op.kind == TextEditKind::ScanReplace) {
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
