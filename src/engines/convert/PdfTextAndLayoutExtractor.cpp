#include "engines/convert/PdfTextAndLayoutExtractor.hpp"
#include "core/FileSafety.hpp"

#include <QBuffer>
#include <QFile>
#include <QImage>
#include <algorithm>
#include <cmath>
#include <fpdf_text.h>
#include <fpdfview.h>

namespace pdfstudio {

namespace {

struct RawChar {
    QChar ch;
    double left = 0.0;
    double right = 0.0;
    double top = 0.0;       // top-down coordinate
    double bottom = 0.0;    // top-down coordinate
    double baselineY = 0.0; // top-down coordinate of font baseline
    double fontSize = 10.0;
};

QVector<ExtractedLine> buildLinesFromChars(const QVector<RawChar>& chars) {
    if (chars.isEmpty()) return {};

    QVector<RawChar> filtered;
    filtered.reserve(chars.size());
    for (const auto& c : chars) {
        if (c.ch == '\r' || c.ch == '\n' || c.ch == '\0') continue;
        if (c.ch.unicode() == 0xFFFE || c.ch.unicode() == 0xFEFF) continue;
        filtered.append(c);
    }
    if (filtered.isEmpty()) return {};

    // Sort strictly by baseline Y (top-to-bottom), then X (left-to-right).
    // Grouping by baseline Y keeps ascenders ('d','T') and descenders ('p','g','y')
    // together on the exact same line instead of splitting words apart.
    std::stable_sort(filtered.begin(), filtered.end(), [](const RawChar& a, const RawChar& b) {
        if (std::abs(a.baselineY - b.baselineY) > 2.2) {
            return a.baselineY < b.baselineY;
        }
        return a.left < b.left;
    });

    QVector<QVector<RawChar>> rawLines;
    for (const auto& c : filtered) {
        if (!rawLines.isEmpty()) {
            const auto& lastLine = rawLines.last();
            const double refBase = lastLine.first().baselineY;
            const double refFont = std::max(lastLine.first().fontSize, c.fontSize);
            // Tight baseline tolerance prevents merging distinct table rows while
            // keeping mixed bold/italic/punctuation on the same line intact.
            const double tol = std::clamp(refFont * 0.35, 2.5, 6.0);
            if (std::abs(c.baselineY - refBase) <= tol) {
                rawLines.last().append(c);
                continue;
            }
        }
        rawLines.append({c});
    }

    QVector<ExtractedLine> lines;
    lines.reserve(rawLines.size());

    for (auto& rl : rawLines) {
        std::sort(rl.begin(), rl.end(), [](const RawChar& a, const RawChar& b) {
            return a.left < b.left;
        });

        ExtractedLine line;
        line.baselineY = rl.first().baselineY;
        double fontSum = 0.0;
        int fontCount = 0;

        QString chunkText;
        double chunkLeft = rl.first().left;
        double chunkRight = rl.first().right;
        double chunkTop = rl.first().top;
        double chunkBottom = rl.first().bottom;
        double chunkFontSum = 0.0;
        int chunkFontCount = 0;

        double prevRight = rl.first().left;
        double lineLeft = rl.first().left;
        double lineRight = rl.first().right;
        double lineTop = rl.first().top;
        double lineBottom = rl.first().bottom;

        auto flushChunk = [&] {
            const QString trimmed = chunkText.trimmed();
            if (!trimmed.isEmpty()) {
                ExtractedChunk ch;
                ch.text = trimmed;
                ch.xLeft = chunkLeft;
                ch.xRight = chunkRight;
                ch.yTop = chunkTop;
                ch.yBottom = chunkBottom;
                ch.fontSize = (chunkFontCount > 0) ? (chunkFontSum / chunkFontCount) : 10.0;
                line.chunks.append(std::move(ch));
            }
            chunkText.clear();
            chunkFontSum = 0.0;
            chunkFontCount = 0;
        };

        for (int i = 0; i < rl.size(); ++i) {
            const auto& c = rl[i];
            const double fs = (c.fontSize > 1.0 && c.fontSize < 200.0) ? c.fontSize : 10.0;
            const double gap = (i == 0) ? 0.0 : (c.left - prevRight);
            // Column gap threshold separates table cells without breaking headings
            const double colGapThreshold = std::max(15.0, fs * 1.55);
            const double wordGapThreshold = std::max(2.8, fs * 0.35);

            if (i > 0 && gap > colGapThreshold && !chunkText.trimmed().isEmpty()) {
                flushChunk();
                chunkLeft = c.left;
                chunkRight = c.right;
                chunkTop = c.top;
                chunkBottom = c.bottom;
            } else if (i > 0 && gap > wordGapThreshold && !c.ch.isSpace() &&
                       !chunkText.isEmpty() && !chunkText.endsWith(' ')) {
                chunkText.append(' ');
            }

            if (chunkText.isEmpty() && c.ch.isSpace()) {
                prevRight = std::max(prevRight, c.right);
                continue;
            }

            if (chunkText.isEmpty()) {
                chunkLeft = c.left;
                chunkTop = c.top;
                chunkBottom = c.bottom;
            }
            chunkText.append(c.ch);
            chunkRight = std::max(chunkRight, c.right);
            chunkTop = std::min(chunkTop, c.top);
            chunkBottom = std::max(chunkBottom, c.bottom);
            if (!c.ch.isSpace()) {
                chunkFontSum += fs;
                ++chunkFontCount;
                fontSum += fs;
                ++fontCount;
            }

            lineLeft = std::min(lineLeft, c.left);
            lineRight = std::max(lineRight, c.right);
            lineTop = std::min(lineTop, c.top);
            lineBottom = std::max(lineBottom, c.bottom);
            prevRight = std::max(prevRight, c.right);
        }
        flushChunk();

        if (line.chunks.isEmpty()) continue;

        QStringList parts;
        for (const auto& ch : line.chunks) parts.append(ch.text);
        line.text = parts.join(line.chunks.size() > 1 ? "\t" : " ");
        line.xLeft = lineLeft;
        line.xRight = lineRight;
        line.yTop = lineTop;
        line.yBottom = lineBottom;
        line.fontSize = (fontCount > 0) ? (fontSum / fontCount) : 10.0;
        lines.append(std::move(line));
    }

    return lines;
}

} // namespace

bool ExtractedPage::hasSubstantialText() const {
    int nonSpace = 0;
    for (QChar c : rawFullText) {
        if (!c.isSpace()) ++nonSpace;
    }
    if (nonSpace >= 3) return true;
    for (const auto& ln : lines) {
        for (QChar c : ln.text) {
            if (!c.isSpace()) ++nonSpace;
        }
    }
    return nonSpace >= 3;
}

QString ExtractedPage::toPlainText() const {
    // Prefer PDFium's exact native stream text when available so zero words/letters
    // are ever dropped or split across lines.
    if (!rawFullText.trimmed().isEmpty()) {
        QString cleaned = rawFullText;
        cleaned.replace("\r\n", "\n");
        cleaned.replace('\r', '\n');
        return cleaned.trimmed();
    }
    if (lines.isEmpty()) return {};
    QString out;
    double prevBase = lines.first().baselineY;
    for (int i = 0; i < lines.size(); ++i) {
        const auto& ln = lines[i];
        if (i > 0) {
            const double gap = ln.baselineY - prevBase;
            if (gap > std::max(18.0, ln.fontSize * 1.9)) {
                out.append("\n\n");
            } else {
                out.append('\n');
            }
        }
        QString lineStr;
        for (int c = 0; c < ln.chunks.size(); ++c) {
            if (c > 0) lineStr.append("   ");
            lineStr.append(ln.chunks[c].text);
        }
        out.append(lineStr);
        prevBase = ln.baselineY;
    }
    return out;
}

QVector<QStringList> ExtractedPage::toTableRows() const {
    if (lines.isEmpty()) return {};

    QVector<double> anchors;
    for (const auto& ln : lines) {
        for (const auto& ch : ln.chunks) {
            bool matched = false;
            for (double& a : anchors) {
                if (std::abs(a - ch.xLeft) <= 20.0) {
                    a = (a + ch.xLeft) * 0.5;
                    matched = true;
                    break;
                }
            }
            if (!matched) {
                anchors.append(ch.xLeft);
            }
        }
    }
    std::sort(anchors.begin(), anchors.end());

    if (anchors.size() <= 1) {
        QVector<QStringList> rows;
        for (const auto& ln : lines) {
            rows.append({ln.text.trimmed()});
        }
        return rows;
    }

    if (anchors.size() > 24) {
        QVector<QStringList> rows;
        for (const auto& ln : lines) {
            QStringList r;
            for (const auto& ch : ln.chunks) r.append(ch.text);
            rows.append(std::move(r));
        }
        return rows;
    }

    QVector<QStringList> rows;
    rows.reserve(lines.size());
    for (const auto& ln : lines) {
        QStringList row;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        row.fill(QString(), anchors.size());
#else
        row.reserve(anchors.size());
        for (int ci = 0; ci < anchors.size(); ++ci) row.append(QString());
#endif
        for (const auto& ch : ln.chunks) {
            int bestCol = 0;
            double bestDist = std::abs(anchors[0] - ch.xLeft);
            for (int col = 1; col < anchors.size(); ++col) {
                const double d = std::abs(anchors[col] - ch.xLeft);
                if (d < bestDist) {
                    bestDist = d;
                    bestCol = col;
                }
            }
            if (row[bestCol].isEmpty()) {
                row[bestCol] = ch.text;
            } else {
                row[bestCol] += " " + ch.text;
            }
        }
        rows.append(std::move(row));
    }
    return rows;
}

Result<int> PdfTextAndLayoutExtractor::getPageCount(const QString& pdfPath, const QString& password) {
    const auto check = FileSafety::validateInputPdfPath(pdfPath);
    if (check.isErr()) return Result<int>::err(check.error());

    const QByteArray utf8Path = pdfPath.toUtf8();
    const QByteArray utf8Pass = password.toUtf8();
    QByteArray fileData;
    FPDF_DOCUMENT doc = nullptr;
    QFile f(pdfPath);
    if (f.open(QIODevice::ReadOnly)) {
        fileData = f.readAll();
        f.close();
        if (!fileData.isEmpty()) {
            doc = FPDF_LoadMemDocument(fileData.constData(),
                                       fileData.size(),
                                       password.isEmpty() ? nullptr : utf8Pass.constData());
        }
    }
    if (!doc) {
        doc = FPDF_LoadDocument(utf8Path.constData(),
                                password.isEmpty() ? nullptr : utf8Pass.constData());
    }
    if (!doc) {
        const unsigned long err = FPDF_GetLastError();
        if (err == FPDF_ERR_PASSWORD) {
            return Result<int>::err("PASSWORD_REQUIRED", "Password required or incorrect password.");
        }
        return Result<int>::err("OPEN_FAILED", "Could not open PDF document.");
    }
    const int count = FPDF_GetPageCount(doc);
    FPDF_CloseDocument(doc);
    return Result<int>::ok(count);
}

Result<QByteArray> PdfTextAndLayoutExtractor::renderPageToJpeg(const QString& pdfPath,
                                                               int zeroBasedPage,
                                                               const QString& password,
                                                               int dpi,
                                                               int jpegQuality) {
    const QByteArray utf8Path = pdfPath.toUtf8();
    const QByteArray utf8Pass = password.toUtf8();
    QByteArray fileData;
    FPDF_DOCUMENT doc = nullptr;
    QFile f(pdfPath);
    if (f.open(QIODevice::ReadOnly)) {
        fileData = f.readAll();
        f.close();
        if (!fileData.isEmpty()) {
            doc = FPDF_LoadMemDocument(fileData.constData(),
                                       fileData.size(),
                                       password.isEmpty() ? nullptr : utf8Pass.constData());
        }
    }
    if (!doc) {
        doc = FPDF_LoadDocument(utf8Path.constData(),
                                password.isEmpty() ? nullptr : utf8Pass.constData());
    }
    if (!doc) {
        return Result<QByteArray>::err("OPEN_FAILED", "Could not open PDF for page image rendering.");
    }
    FPDF_PAGE page = FPDF_LoadPage(doc, zeroBasedPage);
    if (!page) {
        FPDF_CloseDocument(doc);
        return Result<QByteArray>::err("PAGE_FAILED", "Could not load PDF page for rendering.");
    }

    const double wPts = FPDF_GetPageWidthF(page);
    const double hPts = FPDF_GetPageHeightF(page);
    const double scale = std::clamp(dpi, 72, 240) / 72.0;
    const int pxW = std::clamp(static_cast<int>(std::round(wPts * scale)), 100, 2600);
    const int pxH = std::clamp(static_cast<int>(std::round(hPts * scale)), 100, 3400);

    QImage img(pxW, pxH, QImage::Format_ARGB32);
    img.fill(Qt::white);
    FPDF_BITMAP bitmap = FPDFBitmap_CreateEx(pxW, pxH, FPDFBitmap_BGRA,
                                             img.bits(), img.bytesPerLine());
    if (bitmap) {
        FPDFBitmap_FillRect(bitmap, 0, 0, pxW, pxH, 0xFFFFFFFF);
        FPDF_RenderPageBitmap(bitmap, page, 0, 0, pxW, pxH, 0, FPDF_ANNOT);
        FPDFBitmap_Destroy(bitmap);
    }

    FPDF_ClosePage(page);
    FPDF_CloseDocument(doc);

    QByteArray jpgBytes;
    QBuffer buf(&jpgBytes);
    buf.open(QIODevice::WriteOnly);
    const bool ok = img.convertToFormat(QImage::Format_RGB888).save(&buf, "JPEG", std::clamp(jpegQuality, 50, 95));
    buf.close();
    if (!ok || jpgBytes.isEmpty()) {
        return Result<QByteArray>::err("JPEG_FAILED", "Failed to encode rendered PDF page to JPEG.");
    }
    return Result<QByteArray>::ok(std::move(jpgBytes));
}

Result<QVector<ExtractedPage>> PdfTextAndLayoutExtractor::extractPages(const QString& pdfPath,
                                                                       const QVector<int>& zeroBasedPages,
                                                                       const QString& password) {
    const auto check = FileSafety::validateInputPdfPath(pdfPath);
    if (check.isErr()) return Result<QVector<ExtractedPage>>::err(check.error());

    const QByteArray utf8Path = pdfPath.toUtf8();
    const QByteArray utf8Pass = password.toUtf8();
    QByteArray fileData;
    FPDF_DOCUMENT doc = nullptr;
    QFile f(pdfPath);
    if (f.open(QIODevice::ReadOnly)) {
        fileData = f.readAll();
        f.close();
        if (!fileData.isEmpty()) {
            doc = FPDF_LoadMemDocument(fileData.constData(),
                                       fileData.size(),
                                       password.isEmpty() ? nullptr : utf8Pass.constData());
        }
    }
    if (!doc) {
        doc = FPDF_LoadDocument(utf8Path.constData(),
                                password.isEmpty() ? nullptr : utf8Pass.constData());
    }
    if (!doc) {
        const unsigned long err = FPDF_GetLastError();
        if (err == FPDF_ERR_PASSWORD) {
            return Result<QVector<ExtractedPage>>::err("PASSWORD_REQUIRED",
                                                       "Password required or incorrect password.");
        }
        return Result<QVector<ExtractedPage>>::err("OPEN_FAILED", "Could not open PDF document.");
    }

    const int totalPages = FPDF_GetPageCount(doc);
    QVector<int> targets;
    if (zeroBasedPages.isEmpty()) {
        targets.reserve(totalPages);
        for (int i = 0; i < totalPages; ++i) targets.append(i);
    } else {
        for (int p : zeroBasedPages) {
            if (p >= 0 && p < totalPages) targets.append(p);
        }
    }

    QVector<ExtractedPage> result;
    result.reserve(targets.size());

    for (int idx : targets) {
        FPDF_PAGE page = FPDF_LoadPage(doc, idx);
        if (!page) continue;

        ExtractedPage ep;
        ep.pageIndex = idx;
        ep.widthPts = FPDF_GetPageWidthF(page);
        ep.heightPts = FPDF_GetPageHeightF(page);
        if (ep.widthPts <= 0.0) ep.widthPts = 595.0;
        if (ep.heightPts <= 0.0) ep.heightPts = 842.0;

        FPDF_TEXTPAGE tp = FPDFText_LoadPage(page);
        if (tp) {
            const int charCount = FPDFText_CountChars(tp);
            if (charCount > 0) {
                QVector<unsigned short> utf16(charCount + 1, 0);
                const int got = FPDFText_GetText(tp, 0, charCount, utf16.data());
                if (got > 1) {
                    ep.rawFullText = QString::fromUtf16(reinterpret_cast<const char16_t*>(utf16.constData()),
                                                        got - 1);
                }
            }
            QVector<RawChar> chars;
            chars.reserve(std::max(0, charCount));

            for (int c = 0; c < charCount; ++c) {
                const unsigned int uni = FPDFText_GetUnicode(tp, c);
                if (uni == 0 || uni > 0xFFFF) continue;

                double l = 0, r = 0, b = 0, t = 0;
                if (!FPDFText_GetCharBox(tp, c, &l, &r, &b, &t)) {
                    FS_RECTF rect{};
                    if (!FPDFText_GetLooseCharBox(tp, c, &rect)) {
                        continue;
                    }
                    l = rect.left;
                    r = rect.right;
                    b = rect.bottom;
                    t = rect.top;
                }

                double ox = l, oy = b;
                FPDFText_GetCharOrigin(tp, c, &ox, &oy);

                const double fs = FPDFText_GetFontSize(tp, c);
                RawChar rc;
                rc.ch = QChar(static_cast<ushort>(uni));
                rc.left = std::min(l, r);
                rc.right = std::max(l, r);
                rc.top = ep.heightPts - std::max(t, b);
                rc.bottom = ep.heightPts - std::min(t, b);
                rc.baselineY = ep.heightPts - oy;
                rc.fontSize = (fs > 1.0 && fs < 200.0) ? fs : 10.0;
                chars.append(rc);
            }
            ep.lines = buildLinesFromChars(chars);
            FPDFText_ClosePage(tp);
        }

        FPDF_ClosePage(page);
        result.append(std::move(ep));
    }

    FPDF_CloseDocument(doc);
    return Result<QVector<ExtractedPage>>::ok(std::move(result));
}

} // namespace pdfstudio
