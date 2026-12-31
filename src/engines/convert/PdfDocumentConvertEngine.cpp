#include "engines/convert/PdfDocumentConvertEngine.hpp"
#include "core/FileSafety.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/convert/PdfTextAndLayoutExtractor.hpp"
#include "engines/convert/ZipArchive.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMarginsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QTextDocument>
#include <QUrl>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace pdfstudio {

namespace {

QPageSize::PageSizeId toQtPageSize(ConvertPageSize sz) {
    switch (sz) {
    case ConvertPageSize::Letter: return QPageSize::Letter;
    case ConvertPageSize::Legal:  return QPageSize::Legal;
    case ConvertPageSize::A4:
    default:                      return QPageSize::A4;
    }
}

QString htmlEscape(const QString& s) {
    return s.toHtmlEscaped();
}

QString csvEscape(const QString& field) {
    if (field.contains('"') || field.contains(',') || field.contains('\n') || field.contains('\r')) {
        QString esc = field;
        esc.replace('"', "\"\"");
        return "\"" + esc + "\"";
    }
    return field;
}

QString colIndexToLetters(int colZeroBased) {
    QString out;
    int n = colZeroBased + 1;
    while (n > 0) {
        const int rem = (n - 1) % 26;
        out.prepend(QChar('A' + rem));
        n = (n - 1) / 26;
    }
    return out;
}

int colLettersToIndex(const QString& ref) {
    int col = 0;
    for (QChar ch : ref) {
        if (ch.isLetter()) {
            col = col * 26 + (ch.toUpper().unicode() - 'A' + 1);
        } else {
            break;
        }
    }
    return std::max(0, col - 1);
}

QVector<int> resolvePageList(const QString& pdfPath, const ConvertOptions& opts, Error* errOut) {
    auto countRes = PdfTextAndLayoutExtractor::getPageCount(pdfPath, opts.password);
    if (countRes.isErr()) {
        if (errOut) *errOut = countRes.error();
        return {};
    }
    const int total = countRes.value();
    if (total <= 0) {
        if (errOut) *errOut = Error::make("EMPTY_PDF", "PDF contains no pages.");
        return {};
    }
    if (opts.pageRangeExpr.trimmed().isEmpty()) {
        QVector<int> all(total);
        std::iota(all.begin(), all.end(), 0);
        return all;
    }
    auto parsed = PageRangeParser::parsePageList(opts.pageRangeExpr, total);
    if (parsed.isErr()) {
        if (errOut) *errOut = parsed.error();
        return {};
    }
    return parsed.value();
}

Result<qint64> renderHtmlToPdf(const QString& html,
                               const QString& outPdfPath,
                               const ConvertOptions& opts,
                               const QUrl& baseUrl = {}) {
    const QFileInfo fi(outPdfPath);
    QDir().mkpath(fi.absolutePath());
    const QString tmpPath = FileSafety::createTempSiblingPath(outPdfPath);

    QPdfWriter writer(tmpPath);
    writer.setPageSize(QPageSize(toQtPageSize(opts.pageSize)));
    writer.setPageOrientation(opts.landscape ? QPageLayout::Landscape : QPageLayout::Portrait);
    writer.setResolution(150);
    const double m = std::clamp(opts.marginMm, 0.0, 50.0);
    writer.setPageMargins(QMarginsF(m, m, m, m), QPageLayout::Millimeter);

    QTextDocument doc;
    if (baseUrl.isValid()) {
        doc.setBaseUrl(baseUrl);
    }
    QFont baseFont(opts.monospaceTxt ? "Consolas" : "Segoe UI", std::clamp(opts.fontSizePt, 6, 32));
    doc.setDefaultFont(baseFont);
    doc.setHtml(html);

    // Match document width to printer page paint rect in logical pixels (96 DPI -> writer DPI)
    const QRect pageRect = writer.pageLayout().paintRectPixels(writer.resolution());
    doc.setTextWidth(std::max(100, pageRect.width()));
    doc.print(&writer);

    const QFileInfo outFi(tmpPath);
    if (!outFi.exists() || outFi.size() <= 0) {
        QFile::remove(tmpPath);
        return Result<qint64>::err("PDF_RENDER_FAILED", "Failed to generate output PDF.");
    }
    auto replaced = FileSafety::atomicReplace(tmpPath, outPdfPath);
    if (replaced.isErr()) {
        QFile::remove(tmpPath);
        return Result<qint64>::err(replaced.error());
    }
    return Result<qint64>::ok(QFileInfo(outPdfPath).size());
}

// Parse simple RFC 4180 CSV into rows of strings
QVector<QStringList> parseCsv(const QString& content) {
    QVector<QStringList> rows;
    QStringList currentRow;
    QString field;
    bool inQuotes = false;

    for (int i = 0; i < content.size(); ++i) {
        const QChar c = content[i];
        if (inQuotes) {
            if (c == '"') {
                if (i + 1 < content.size() && content[i + 1] == '"') {
                    field.append('"');
                    ++i;
                } else {
                    inQuotes = false;
                }
            } else {
                field.append(c);
            }
        } else {
            if (c == '"') {
                inQuotes = true;
            } else if (c == ',') {
                currentRow.append(field);
                field.clear();
            } else if (c == '\r') {
                // ignore CR before LF
            } else if (c == '\n') {
                currentRow.append(field);
                field.clear();
                rows.append(std::move(currentRow));
                currentRow.clear();
            } else {
                field.append(c);
            }
        }
    }
    if (!field.isEmpty() || !currentRow.isEmpty()) {
        currentRow.append(field);
        rows.append(std::move(currentRow));
    }
    return rows;
}

QString tableRowsToHtml(const QString& title, const QVector<QStringList>& rows) {
    QString html;
    if (!title.isEmpty()) {
        html += QString("<h2 style='font-family:\"Segoe UI\",sans-serif;color:#1f2937;margin:6px 0 8px 0;'>%1</h2>")
                    .arg(htmlEscape(title));
    }
    html += "<table border='1' cellspacing='0' cellpadding='4' "
            "style='border-collapse:collapse;border-color:#d1d5db;width:100%;font-size:9pt;'>";
    for (int r = 0; r < rows.size(); ++r) {
        const bool isHeader = (r == 0);
        html += isHeader ? "<tr style='background-color:#f3f4f6;font-weight:bold;'>" : "<tr>";
        for (const QString& cell : rows[r]) {
            const QString tag = isHeader ? "th" : "td";
            html += QString("<%1 style='border:1px solid #d1d5db;padding:4px 6px;'>%2</%1>")
                        .arg(tag, htmlEscape(cell));
        }
        html += "</tr>";
    }
    html += "</table>";
    return html;
}

// Extract shared strings from xl/sharedStrings.xml
QStringList readXlsxSharedStrings(const ZipArchive& zip) {
    QStringList list;
    const QByteArray data = zip.readEntry("xl/sharedStrings.xml");
    if (data.isEmpty()) return list;

    QXmlStreamReader xr(data);
    bool inSi = false;
    bool inT = false;
    QString cur;
    while (!xr.atEnd()) {
        const auto tok = xr.readNext();
        if (tok == QXmlStreamReader::StartElement) {
            const QString name = xr.name().toString();
            if (name == "si") {
                inSi = true;
                cur.clear();
            } else if (inSi && name == "t") {
                inT = true;
            }
        } else if (tok == QXmlStreamReader::Characters && inT) {
            cur.append(xr.text().toString());
        } else if (tok == QXmlStreamReader::EndElement) {
            const QString name = xr.name().toString();
            if (name == "t") {
                inT = false;
            } else if (name == "si") {
                list.append(cur);
                inSi = false;
            }
        }
    }
    return list;
}

// Parse a single worksheet XML into rows of cell text
QVector<QStringList> readXlsxSheet(const QByteArray& xmlBytes, const QStringList& sharedStrings) {
    QVector<QStringList> rows;
    QXmlStreamReader xr(xmlBytes);
    QMap<int, QString> curRow;
    int maxColSeen = 0;
    int curCol = 0;
    QString cellType;
    QString cellVal;
    bool inV = false;
    bool inIsT = false;

    while (!xr.atEnd()) {
        const auto tok = xr.readNext();
        if (tok == QXmlStreamReader::StartElement) {
            const QString name = xr.name().toString();
            if (name == "row") {
                curRow.clear();
                curCol = 0;
            } else if (name == "c") {
                cellType = xr.attributes().value("t").toString();
                const QString ref = xr.attributes().value("r").toString();
                curCol = ref.isEmpty() ? curCol : colLettersToIndex(ref);
                cellVal.clear();
            } else if (name == "v") {
                inV = true;
            } else if (name == "t" && cellType == "inlineStr") {
                inIsT = true;
            }
        } else if (tok == QXmlStreamReader::Characters && (inV || inIsT)) {
            cellVal.append(xr.text().toString());
        } else if (tok == QXmlStreamReader::EndElement) {
            const QString name = xr.name().toString();
            if (name == "v") {
                inV = false;
            } else if (name == "t" && inIsT) {
                inIsT = false;
            } else if (name == "c") {
                QString finalText = cellVal;
                if (cellType == "s") {
                    bool ok = false;
                    const int idx = cellVal.toInt(&ok);
                    if (ok && idx >= 0 && idx < sharedStrings.size()) {
                        finalText = sharedStrings[idx];
                    }
                } else if (cellType == "b") {
                    finalText = (cellVal == "1") ? "TRUE" : "FALSE";
                }
                curRow.insert(curCol, finalText);
                maxColSeen = std::max(maxColSeen, curCol + 1);
                ++curCol;
            } else if (name == "row") {
                if (!curRow.isEmpty()) {
                    const int rowWidth = std::max(maxColSeen, curRow.lastKey() + 1);
                    QStringList list;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                    list.fill(QString(), rowWidth);
#else
                    list.reserve(rowWidth);
                    for (int ci = 0; ci < rowWidth; ++ci) list.append(QString());
#endif
                    for (auto it = curRow.constBegin(); it != curRow.constEnd(); ++it) {
                        list[it.key()] = it.value();
                    }
                    rows.append(std::move(list));
                }
            }
        }
    }
    return rows;
}

// Extract numeric trailing index from XML entry like "ppt/slides/slide12.xml"
int extractTrailingNumber(const QString& entryName) {
    static const QRegularExpression re("(\\d+)\\.xml$");
    const auto m = re.match(entryName);
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

// Read relationship ID -> target map from a .rels file
QMap<QString, QString> readRels(const ZipArchive& zip, const QString& relsPath) {
    QMap<QString, QString> map;
    const QByteArray bytes = zip.readEntry(relsPath);
    if (bytes.isEmpty()) return map;
    QXmlStreamReader xr(bytes);
    while (!xr.atEnd()) {
        if (xr.readNext() == QXmlStreamReader::StartElement &&
            xr.name().toString() == "Relationship") {
            const QString id = xr.attributes().value("Id").toString();
            const QString target = xr.attributes().value("Target").toString();
            if (!id.isEmpty() && !target.isEmpty()) {
                map.insert(id, target);
            }
        }
    }
    return map;
}

} // namespace

QString PdfDocumentConvertEngine::formatDisplayName(ConvertFormat fmt) {
    switch (fmt) {
    case ConvertFormat::Txt:  return "TXT (Plain Text)";
    case ConvertFormat::Docx: return "DOCX (Word Document)";
    case ConvertFormat::Xlsx: return "XLSX (Excel Workbook)";
    case ConvertFormat::Csv:  return "CSV (Spreadsheet)";
    case ConvertFormat::Pptx: return "PPTX (PowerPoint)";
    case ConvertFormat::Html: return "HTML (Web Page)";
    }
    return "Document";
}

QString PdfDocumentConvertEngine::formatExtension(ConvertFormat fmt) {
    switch (fmt) {
    case ConvertFormat::Txt:  return "txt";
    case ConvertFormat::Docx: return "docx";
    case ConvertFormat::Xlsx: return "xlsx";
    case ConvertFormat::Csv:  return "csv";
    case ConvertFormat::Pptx: return "pptx";
    case ConvertFormat::Html: return "html";
    }
    return "bin";
}

QString PdfDocumentConvertEngine::limitationNotice(bool fromPdf, ConvertFormat fmt) {
    if (fromPdf) {
        switch (fmt) {
        case ConvertFormat::Txt:
            return "Extracts embedded digital text in reading order. Scanned/image-only PDFs require OCR (Stage 5).";
        case ConvertFormat::Docx:
            return "Generates an editable Word (.docx) document preserving paragraphs, headings, and page breaks. Complex multi-column layouts, graphics, and exact fonts may simplify.";
        case ConvertFormat::Xlsx:
            return "Infers spreadsheet columns/rows from horizontal text alignment. Works best on table-based, digital (non-scanned) PDFs.";
        case ConvertFormat::Csv:
            return "Exports inferred rows and columns as UTF-8 CSV. Multi-page tables are combined in order.";
        default:
            return "Offline conversion may simplify complex layouts.";
        }
    } else {
        switch (fmt) {
        case ConvertFormat::Txt:
            return "Renders UTF-8 plain text cleanly to paginated PDF using your selected page size and margins.";
        case ConvertFormat::Docx:
            return "Renders paragraphs, headings, bold/italic/underline, tables, lists, and embedded images offline. Macros, SmartArt, and complex Word layouts may simplify.";
        case ConvertFormat::Xlsx:
            return "Renders workbook sheets as styled paginated tables. Formulas use their cached values; charts are not rendered.";
        case ConvertFormat::Csv:
            return "Renders CSV rows as a clean paginated PDF table (Landscape recommended for wide data).";
        case ConvertFormat::Pptx:
            return "Flattens each slide's text, titles, bullets, simple tables, and images onto landscape PDF pages. Animations and complex themes simplify.";
        case ConvertFormat::Html:
            return "Uses Qt's offline static HTML/CSS renderer with local relative image support. JavaScript and external network assets are not executed.";
        }
    }
    return {};
}

Result<ConvertSummary> PdfDocumentConvertEngine::convert(const QString& inputPath,
                                                         const QString& outputPath,
                                                         const ConvertOptions& options) {
    if (options.fromPdf) {
        switch (options.format) {
        case ConvertFormat::Txt:  return pdfToTxt(inputPath, outputPath, options);
        case ConvertFormat::Docx: return pdfToDocx(inputPath, outputPath, options);
        case ConvertFormat::Xlsx: return pdfToXlsx(inputPath, outputPath, options);
        case ConvertFormat::Csv:  return pdfToCsv(inputPath, outputPath, options);
        default:
            return Result<ConvertSummary>::err(
                "UNSUPPORTED_DIRECTION",
                QString("PDF to %1 is not supported offline.").arg(formatDisplayName(options.format)));
        }
    } else {
        switch (options.format) {
        case ConvertFormat::Txt:  return txtToPdf(inputPath, outputPath, options);
        case ConvertFormat::Docx: return docxToPdf(inputPath, outputPath, options);
        case ConvertFormat::Xlsx: return xlsxToPdf(inputPath, outputPath, options);
        case ConvertFormat::Csv:  return csvToPdf(inputPath, outputPath, options);
        case ConvertFormat::Pptx: return pptxToPdf(inputPath, outputPath, options);
        case ConvertFormat::Html: return htmlToPdf(inputPath, outputPath, options);
        }
    }
    return Result<ConvertSummary>::err("UNSUPPORTED", "Unsupported conversion format.");
}

// ============================================================================
// PDF -> TXT
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::pdfToTxt(const QString& pdfPath,
                                                          const QString& outPath,
                                                          const ConvertOptions& options) {
    Error err;
    const QVector<int> pageList = resolvePageList(pdfPath, options, &err);
    if (!err.code.isEmpty()) return Result<ConvertSummary>::err(err);

    auto pagesRes = PdfTextAndLayoutExtractor::extractPages(pdfPath, pageList, options.password);
    if (pagesRes.isErr()) return Result<ConvertSummary>::err(pagesRes.error());

    const auto& pages = pagesRes.value();
    QString out;
    for (int i = 0; i < pages.size(); ++i) {
        if (options.includePageMarkers) {
            if (i > 0) out.append("\n\n");
            out.append(QString("--- Page %1 ---\n").arg(pages[i].pageIndex + 1));
        } else if (i > 0) {
            out.append("\n\n");
        }
        if (!pages[i].hasSubstantialText()) {
            out.append(QString("[Page %1 contains images/scanned content with no embedded text. OCR is planned for Stage 5.]")
                           .arg(pages[i].pageIndex + 1));
        } else {
            out.append(pages[i].toPlainText());
        }
    }

    const QFileInfo fi(outPath);
    QDir().mkpath(fi.absolutePath());
    const QString tmpPath = FileSafety::createTempSiblingPath(outPath);
    QFile f(tmpPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return Result<ConvertSummary>::err("FILE_WRITE_FAILED", "Cannot write output TXT file.");
    }
    const QByteArray bytes = out.toUtf8();
    f.write(bytes);
    f.close();
    auto replaced = FileSafety::atomicReplace(tmpPath, outPath);
    if (replaced.isErr()) {
        QFile::remove(tmpPath);
        return Result<ConvertSummary>::err(replaced.error());
    }

    return Result<ConvertSummary>::ok(ConvertSummary{pdfPath, outPath, static_cast<int>(pages.size()), bytes.size()});
}

// ============================================================================
// PDF -> DOCX (OpenXML WordprocessingML with Tables & Image-Page Fallback)
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::pdfToDocx(const QString& pdfPath,
                                                           const QString& outPath,
                                                           const ConvertOptions& options) {
    Error err;
    const QVector<int> pageList = resolvePageList(pdfPath, options, &err);
    if (!err.code.isEmpty()) return Result<ConvertSummary>::err(err);

    auto pagesRes = PdfTextAndLayoutExtractor::extractPages(pdfPath, pageList, options.password);
    if (pagesRes.isErr()) return Result<ConvertSummary>::err(pagesRes.error());
    const auto& pages = pagesRes.value();

    // Compute median font size across document to detect headings heuristically
    QVector<double> fontSizes;
    for (const auto& pg : pages) {
        for (const auto& ln : pg.lines) {
            if (ln.fontSize > 1.0) fontSizes.append(ln.fontSize);
        }
    }
    double bodyFontPt = 10.5;
    if (!fontSizes.isEmpty()) {
        std::sort(fontSizes.begin(), fontSizes.end());
        bodyFontPt = fontSizes[fontSizes.size() / 2];
    }

    ZipArchive zip;
    QVector<QPair<QString, QString>> imageRels; // {rId, "media/page_N.jpg"}

    QByteArray docXml;
    QXmlStreamWriter xw(&docXml);
    xw.writeStartDocument("1.0", true);
    xw.writeStartElement("w:document");
    xw.writeAttribute("xmlns:w", "http://schemas.openxmlformats.org/wordprocessingml/2006/main");
    xw.writeAttribute("xmlns:r", "http://schemas.openxmlformats.org/officeDocument/2006/relationships");
    xw.writeAttribute("xmlns:wp", "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing");
    xw.writeAttribute("xmlns:a", "http://schemas.openxmlformats.org/drawingml/2006/main");
    xw.writeAttribute("xmlns:pic", "http://schemas.openxmlformats.org/drawingml/2006/picture");
    xw.writeStartElement("w:body");

    auto writeParagraph = [&](const QString& text, double fontSize, bool forceBold = false) {
        const bool isH1 = fontSize >= bodyFontPt * 1.45;
        const bool isH2 = !isH1 && (fontSize >= bodyFontPt * 1.2);
        const int halfPts = std::clamp(static_cast<int>(std::round(fontSize * 2.0)), 14, 72);

        xw.writeStartElement("w:p");
        xw.writeStartElement("w:pPr");
        if (isH1) {
            xw.writeStartElement("w:pStyle");
            xw.writeAttribute("w:val", "Heading1");
            xw.writeEndElement();
        } else if (isH2) {
            xw.writeStartElement("w:pStyle");
            xw.writeAttribute("w:val", "Heading2");
            xw.writeEndElement();
        }
        xw.writeStartElement("w:spacing");
        xw.writeAttribute("w:after", (isH1 || isH2) ? "120" : "60");
        xw.writeEndElement();
        xw.writeEndElement(); // w:pPr

        xw.writeStartElement("w:r");
        xw.writeStartElement("w:rPr");
        if (isH1 || isH2 || forceBold) {
            xw.writeEmptyElement("w:b");
        }
        xw.writeStartElement("w:sz");
        xw.writeAttribute("w:val", QString::number(halfPts));
        xw.writeEndElement();
        xw.writeStartElement("w:szCs");
        xw.writeAttribute("w:val", QString::number(halfPts));
        xw.writeEndElement();
        xw.writeEndElement(); // w:rPr

        xw.writeStartElement("w:t");
        xw.writeAttribute("xml:space", "preserve");
        xw.writeCharacters(text);
        xw.writeEndElement(); // w:t
        xw.writeEndElement(); // w:r
        xw.writeEndElement(); // w:p
    };

    auto writeTableBlock = [&](const QVector<ExtractedLine>& block) {
        if (block.isEmpty()) return;

        // Infer column X-anchors across the table block
        QVector<double> anchors;
        for (const auto& ln : block) {
            for (const auto& ch : ln.chunks) {
                bool matched = false;
                for (double& a : anchors) {
                    if (std::abs(a - ch.xLeft) <= 22.0) {
                        a = (a + ch.xLeft) * 0.5;
                        matched = true;
                        break;
                    }
                }
                if (!matched) anchors.append(ch.xLeft);
            }
        }
        std::sort(anchors.begin(), anchors.end());
        const int colCount = std::clamp(static_cast<int>(anchors.size()), 1, 12);
        const int totalTwips = 9360; // ~6.5 inches usable width on A4/Letter
        const int colTwips = std::max(600, totalTwips / colCount);

        xw.writeStartElement("w:tbl");
        xw.writeStartElement("w:tblPr");
        xw.writeStartElement("w:tblW");
        xw.writeAttribute("w:w", QString::number(totalTwips));
        xw.writeAttribute("w:type", "dxa");
        xw.writeEndElement();
        xw.writeStartElement("w:tblBorders");
        for (const char* edge : {"top", "left", "bottom", "right", "insideH", "insideV"}) {
            xw.writeStartElement(QString("w:%1").arg(edge));
            xw.writeAttribute("w:val", "single");
            xw.writeAttribute("w:sz", "4");
            xw.writeAttribute("w:space", "0");
            xw.writeAttribute("w:color", "CBD5E1");
            xw.writeEndElement();
        }
        xw.writeEndElement(); // w:tblBorders
        xw.writeEndElement(); // w:tblPr

        xw.writeStartElement("w:tblGrid");
        for (int c = 0; c < colCount; ++c) {
            xw.writeStartElement("w:gridCol");
            xw.writeAttribute("w:w", QString::number(colTwips));
            xw.writeEndElement();
        }
        xw.writeEndElement(); // w:tblGrid

        // Map every visual line's chunks into column indices
        struct MappedLine {
            double baselineY = 0.0;
            double fontSize = 10.0;
            QStringList cells;
        };
        QVector<MappedLine> mapped;
        mapped.reserve(block.size());
        QVector<int> anchorIndices;

        for (int r = 0; r < block.size(); ++r) {
            const auto& ln = block[r];
            MappedLine ml;
            ml.baselineY = ln.baselineY;
            ml.fontSize = ln.fontSize;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            ml.cells.fill(QString(), colCount);
#else
            ml.cells.clear();
            ml.cells.reserve(colCount);
            for (int ci = 0; ci < colCount; ++ci) ml.cells.append(QString());
#endif
            for (const auto& ch : ln.chunks) {
                int bestCol = 0;
                double bestDist = std::abs(anchors[0] - ch.xLeft);
                for (int col = 1; col < std::min<int>(colCount, anchors.size()); ++col) {
                    const double d = std::abs(anchors[col] - ch.xLeft);
                    if (d < bestDist) {
                        bestDist = d;
                        bestCol = col;
                    }
                }
                if (ml.cells[bestCol].isEmpty()) ml.cells[bestCol] = ch.text;
                else ml.cells[bestCol] += " " + ch.text;
            }
            if (!ml.cells[0].trimmed().isEmpty()) {
                anchorIndices.append(r);
            }
            mapped.append(std::move(ml));
        }

        // Merge wrapped sub-lines (empty Col 0) into their closest logical anchor row
        // by vertical baseline distance, preserving top-to-bottom order inside each cell.
        struct LogicalRow {
            QStringList cells;
            double fontSize = 10.0;
        };
        QVector<LogicalRow> logicalRows;

        if (!anchorIndices.isEmpty()) {
            logicalRows.resize(anchorIndices.size());
            for (int a = 0; a < anchorIndices.size(); ++a) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                logicalRows[a].cells.fill(QString(), colCount);
#else
                logicalRows[a].cells.clear();
                logicalRows[a].cells.reserve(colCount);
                for (int ci = 0; ci < colCount; ++ci) logicalRows[a].cells.append(QString());
#endif
                logicalRows[a].fontSize = mapped[anchorIndices[a]].fontSize;
            }
            for (int r = 0; r < mapped.size(); ++r) {
                int bestAnchor = 0;
                double bestDist = std::abs(mapped[r].baselineY - mapped[anchorIndices[0]].baselineY);
                for (int a = 1; a < anchorIndices.size(); ++a) {
                    const double d = std::abs(mapped[r].baselineY - mapped[anchorIndices[a]].baselineY);
                    if (d < bestDist) {
                        bestDist = d;
                        bestAnchor = a;
                    }
                }
                for (int c = 0; c < colCount; ++c) {
                    const QString& piece = mapped[r].cells[c];
                    if (piece.isEmpty()) continue;
                    if (logicalRows[bestAnchor].cells[c].isEmpty()) {
                        logicalRows[bestAnchor].cells[c] = piece;
                    } else {
                        logicalRows[bestAnchor].cells[c] += " " + piece;
                    }
                }
            }
        } else {
            for (const auto& ml : mapped) {
                logicalRows.append(LogicalRow{ml.cells, ml.fontSize});
            }
        }

        for (int r = 0; r < logicalRows.size(); ++r) {
            const auto& row = logicalRows[r];
            xw.writeStartElement("w:tr");
            for (int c = 0; c < colCount; ++c) {
                xw.writeStartElement("w:tc");
                xw.writeStartElement("w:tcPr");
                xw.writeStartElement("w:tcW");
                xw.writeAttribute("w:w", QString::number(colTwips));
                xw.writeAttribute("w:type", "dxa");
                xw.writeEndElement();
                xw.writeStartElement("w:vAlign");
                xw.writeAttribute("w:val", "center");
                xw.writeEndElement();
                if (r == 0) {
                    xw.writeStartElement("w:shd");
                    xw.writeAttribute("w:val", "clear");
                    xw.writeAttribute("w:color", "auto");
                    xw.writeAttribute("w:fill", "EEF2F6");
                    xw.writeEndElement();
                }
                xw.writeEndElement(); // w:tcPr

                xw.writeStartElement("w:p");
                xw.writeStartElement("w:pPr");
                xw.writeStartElement("w:spacing");
                xw.writeAttribute("w:before", "40");
                xw.writeAttribute("w:after", "40");
                xw.writeEndElement();
                xw.writeEndElement();
                xw.writeStartElement("w:r");
                xw.writeStartElement("w:rPr");
                if (r == 0) xw.writeEmptyElement("w:b");
                const int halfPts = std::clamp(static_cast<int>(std::round(row.fontSize * 2.0)), 14, 24);
                xw.writeStartElement("w:sz");
                xw.writeAttribute("w:val", QString::number(halfPts));
                xw.writeEndElement();
                xw.writeEndElement(); // w:rPr
                xw.writeStartElement("w:t");
                xw.writeAttribute("xml:space", "preserve");
                xw.writeCharacters(row.cells[c]);
                xw.writeEndElement();
                xw.writeEndElement();
                xw.writeEndElement(); // w:p
                xw.writeEndElement(); // w:tc
            }
            xw.writeEndElement(); // w:tr
        }

        xw.writeEndElement(); // w:tbl
        xw.writeEmptyElement("w:p"); // subtle spacing after table
    };

    auto writeEmbeddedImagePage = [&](const ExtractedPage& pg) {
        auto jpgRes = PdfTextAndLayoutExtractor::renderPageToJpeg(pdfPath, pg.pageIndex, options.password, 150, 84);
        if (jpgRes.isErr() || jpgRes.value().isEmpty()) {
            writeParagraph(QString("[Could not render image-only page %1.]").arg(pg.pageIndex + 1), 10.5);
            return;
        }
        const int imgIdx = static_cast<int>(imageRels.size()) + 1;
        const QString rId = QString("rIdImg%1").arg(imgIdx);
        const QString mediaRel = QString("media/page_%1.jpg").arg(pg.pageIndex + 1);
        zip.setEntry("word/" + mediaRel, jpgRes.value());
        imageRels.append({rId, mediaRel});

        // Fit image conservatively inside 6.0 x 8.4 in (1 inch = 914400 EMU)
        // so it NEVER overflows onto an accidental blank page before the next break.
        constexpr double maxW = 6.0 * 914400.0;
        constexpr double maxH = 8.4 * 914400.0;
        const double aspect = (pg.heightPts > 0.0) ? (pg.widthPts / pg.heightPts) : (595.0 / 842.0);
        double emuW = maxW;
        double emuH = emuW / aspect;
        if (emuH > maxH) {
            emuH = maxH;
            emuW = emuH * aspect;
        }
        const qint64 cx = static_cast<qint64>(std::round(emuW));
        const qint64 cy = static_cast<qint64>(std::round(emuH));

        xw.writeStartElement("w:p");
        xw.writeStartElement("w:pPr");
        xw.writeStartElement("w:spacing");
        xw.writeAttribute("w:before", "0");
        xw.writeAttribute("w:after", "0");
        xw.writeAttribute("w:line", "240");
        xw.writeAttribute("w:lineRule", "auto");
        xw.writeEndElement();
        xw.writeStartElement("w:jc");
        xw.writeAttribute("w:val", "center");
        xw.writeEndElement();
        xw.writeEndElement(); // w:pPr
        xw.writeStartElement("w:r");
        xw.writeStartElement("w:drawing");
        xw.writeStartElement("wp:inline");
        xw.writeAttribute("distT", "0");
        xw.writeAttribute("distB", "0");
        xw.writeAttribute("distL", "0");
        xw.writeAttribute("distR", "0");

        xw.writeStartElement("wp:extent");
        xw.writeAttribute("cx", QString::number(cx));
        xw.writeAttribute("cy", QString::number(cy));
        xw.writeEndElement();

        xw.writeStartElement("wp:docPr");
        xw.writeAttribute("id", QString::number(imgIdx));
        xw.writeAttribute("name", QString("Page %1").arg(pg.pageIndex + 1));
        xw.writeEndElement();

        xw.writeStartElement("a:graphic");
        xw.writeAttribute("xmlns:a", "http://schemas.openxmlformats.org/drawingml/2006/main");
        xw.writeStartElement("a:graphicData");
        xw.writeAttribute("uri", "http://schemas.openxmlformats.org/drawingml/2006/picture");

        xw.writeStartElement("pic:pic");
        xw.writeAttribute("xmlns:pic", "http://schemas.openxmlformats.org/drawingml/2006/picture");
        xw.writeStartElement("pic:nvPicPr");
        xw.writeStartElement("pic:cNvPr");
        xw.writeAttribute("id", QString::number(imgIdx));
        xw.writeAttribute("name", QString("page_%1.jpg").arg(pg.pageIndex + 1));
        xw.writeEndElement();
        xw.writeEmptyElement("pic:cNvPicPr");
        xw.writeEndElement();

        xw.writeStartElement("pic:blipFill");
        xw.writeStartElement("a:blip");
        xw.writeAttribute("r:embed", rId);
        xw.writeEndElement();
        xw.writeStartElement("a:stretch");
        xw.writeEmptyElement("a:fillRect");
        xw.writeEndElement();
        xw.writeEndElement();

        xw.writeStartElement("pic:spPr");
        xw.writeStartElement("a:xfrm");
        xw.writeStartElement("a:off");
        xw.writeAttribute("x", "0");
        xw.writeAttribute("y", "0");
        xw.writeEndElement();
        xw.writeStartElement("a:ext");
        xw.writeAttribute("cx", QString::number(cx));
        xw.writeAttribute("cy", QString::number(cy));
        xw.writeEndElement();
        xw.writeEndElement();
        xw.writeStartElement("a:prstGeom");
        xw.writeAttribute("prst", "rect");
        xw.writeEmptyElement("a:avLst");
        xw.writeEndElement();
        xw.writeEndElement();

        xw.writeEndElement(); // pic:pic
        xw.writeEndElement(); // a:graphicData
        xw.writeEndElement(); // a:graphic
        xw.writeEndElement(); // wp:inline
        xw.writeEndElement(); // w:drawing
        xw.writeEndElement(); // w:r
        xw.writeEndElement(); // w:p
    };

    for (int pIdx = 0; pIdx < pages.size(); ++pIdx) {
        const auto& pg = pages[pIdx];
        if (pIdx > 0) {
            xw.writeStartElement("w:p");
            xw.writeStartElement("w:r");
            xw.writeStartElement("w:br");
            xw.writeAttribute("w:type", "page");
            xw.writeEndElement();
            xw.writeEndElement();
            xw.writeEndElement();
        }

        // Image-only / scanned page fallback (like merged_new_protected.pdf)
        if (!pg.hasSubstantialText()) {
            writeEmbeddedImagePage(pg);
            continue;
        }

        // Check if layout-based table/line extraction missed words compared to
        // PDFium's exact native stream text (FPDFText_GetText). If so, emit the
        // exact native text paragraphs so ZERO words are ever lost.
        int lineNonSpace = 0;
        for (const auto& ln : pg.lines) {
            for (QChar c : ln.text) {
                if (!c.isSpace()) ++lineNonSpace;
            }
        }
        int rawNonSpace = 0;
        for (QChar c : pg.rawFullText) {
            if (!c.isSpace()) ++rawNonSpace;
        }
        if (!pg.rawFullText.trimmed().isEmpty() && lineNonSpace < static_cast<int>(rawNonSpace * 0.96)) {
            QString normalized = pg.rawFullText;
            normalized.replace("\r\n", "\n");
            normalized.replace('\r', "\n");
            const QStringList rawLines = normalized.split('\n');
            for (const QString& rl : rawLines) {
                const QString trimmed = rl.trimmed();
                if (!trimmed.isEmpty()) {
                    writeParagraph(trimmed, bodyFontPt);
                }
            }
            continue;
        }

        // Group contiguous table regions into real OpenXML tables.
        // Allow wrapped single-chunk sub-lines inside a table region as long as
        // they stay at body font size and aren't separated by a large section gap.
        int i = 0;
        while (i < pg.lines.size()) {
            if (pg.lines[i].chunks.size() >= 2 && pg.lines[i].fontSize < bodyFontPt * 1.18) {
                int j = i;
                int multiColCount = 0;
                QVector<ExtractedLine> tableBlock;
                while (j < pg.lines.size()) {
                    const auto& cand = pg.lines[j];
                    if (cand.fontSize >= bodyFontPt * 1.18) break;
                    if (!tableBlock.isEmpty()) {
                        const double vGap = cand.baselineY - tableBlock.last().baselineY;
                        if (vGap > 42.0) break;
                        // Stop if a single-chunk line is followed by another single-chunk line
                        // (likely prose paragraph after the table)
                        if (cand.chunks.size() == 1 && tableBlock.last().chunks.size() == 1) {
                            const bool nextIsMulti = (j + 1 < pg.lines.size() &&
                                                      pg.lines[j + 1].chunks.size() >= 2 &&
                                                      (pg.lines[j + 1].baselineY - cand.baselineY) <= 28.0);
                            if (!nextIsMulti) break;
                        }
                    }
                    if (cand.chunks.size() >= 2) ++multiColCount;
                    tableBlock.append(cand);
                    ++j;
                }
                // Trim trailing standalone single-chunk prose line if present
                while (!tableBlock.isEmpty() && tableBlock.last().chunks.size() == 1 && multiColCount >= 2) {
                    const double gap = (tableBlock.size() >= 2)
                        ? (tableBlock.last().baselineY - tableBlock[tableBlock.size() - 2].baselineY)
                        : 0.0;
                    if (gap > 20.0) {
                        tableBlock.removeLast();
                        --j;
                    } else {
                        break;
                    }
                }
                if (multiColCount >= 2 && tableBlock.size() >= 2) {
                    writeTableBlock(tableBlock);
                    i = j;
                    continue;
                }
            }
            const auto& ln = pg.lines[i];
            QString text = ln.text;
            text.replace('\t', "    ");
            if (!text.trimmed().isEmpty()) {
                writeParagraph(text, ln.fontSize);
            }
            ++i;
        }
    }

    xw.writeStartElement("w:sectPr");
    xw.writeStartElement("w:pgSz");
    xw.writeAttribute("w:w", "12240");
    xw.writeAttribute("w:h", "15840");
    xw.writeEndElement();
    xw.writeStartElement("w:pgMar");
    xw.writeAttribute("w:top", "720");
    xw.writeAttribute("w:right", "720");
    xw.writeAttribute("w:bottom", "720");
    xw.writeAttribute("w:left", "720");
    xw.writeAttribute("w:header", "360");
    xw.writeAttribute("w:footer", "360");
    xw.writeAttribute("w:gutter", "0");
    xw.writeEndElement();
    xw.writeEndElement(); // w:sectPr
    xw.writeEndElement(); // w:body
    xw.writeEndElement(); // w:document
    xw.writeEndDocument();

    QByteArray contentTypes = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
  <Default Extension="xml" ContentType="application/xml"/>)";
    if (!imageRels.isEmpty()) {
        contentTypes += "\n  <Default Extension=\"jpg\" ContentType=\"image/jpeg\"/>";
    }
    contentTypes += R"(
  <Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/>
  <Override PartName="/word/styles.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml"/>
</Types>)";

    const QByteArray rootRels = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/>
</Relationships>)";

    QByteArray docRels = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>)";
    for (const auto& pair : imageRels) {
        docRels += QString("\n  <Relationship Id=\"%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"%2\"/>")
                       .arg(pair.first, pair.second)
                       .toUtf8();
    }
    docRels += "\n</Relationships>";

    const QByteArray stylesXml = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:style w:type="paragraph" w:default="1" w:styleId="Normal">
    <w:name w:val="Normal"/>
    <w:rPr><w:rFonts w:ascii="Calibri" w:hAnsi="Calibri"/><w:sz w:val="22"/></w:rPr>
  </w:style>
  <w:style w:type="paragraph" w:styleId="Heading1">
    <w:name w:val="heading 1"/>
    <w:basedOn w:val="Normal"/>
    <w:rPr><w:b/><w:sz w:val="32"/></w:rPr>
  </w:style>
  <w:style w:type="paragraph" w:styleId="Heading2">
    <w:name w:val="heading 2"/>
    <w:basedOn w:val="Normal"/>
    <w:rPr><w:b/><w:sz w:val="26"/></w:rPr>
  </w:style>
</w:styles>)";

    zip.setEntry("[Content_Types].xml", contentTypes);
    zip.setEntry("_rels/.rels", rootRels);
    zip.setEntry("word/_rels/document.xml.rels", docRels);
    zip.setEntry("word/styles.xml", stylesXml);
    zip.setEntry("word/document.xml", docXml);

    auto saved = zip.saveToFile(outPath);
    if (saved.isErr()) return Result<ConvertSummary>::err(saved.error());

    return Result<ConvertSummary>::ok(
        ConvertSummary{pdfPath, outPath, static_cast<int>(pages.size()), QFileInfo(outPath).size()});
}

// ============================================================================
// PDF -> XLSX (OpenXML SpreadsheetML)
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::pdfToXlsx(const QString& pdfPath,
                                                           const QString& outPath,
                                                           const ConvertOptions& options) {
    Error err;
    const QVector<int> pageList = resolvePageList(pdfPath, options, &err);
    if (!err.code.isEmpty()) return Result<ConvertSummary>::err(err);

    auto pagesRes = PdfTextAndLayoutExtractor::extractPages(pdfPath, pageList, options.password);
    if (pagesRes.isErr()) return Result<ConvertSummary>::err(pagesRes.error());
    const auto& pages = pagesRes.value();

    struct SheetData {
        QString name;
        QVector<QStringList> rows;
    };
    QVector<SheetData> sheets;

    if (options.separateSheetsPerPage) {
        for (const auto& pg : pages) {
            sheets.append(SheetData{QString("Page %1").arg(pg.pageIndex + 1), pg.toTableRows()});
        }
    } else {
        QVector<QStringList> combined;
        for (const auto& pg : pages) {
            const auto rows = pg.toTableRows();
            if (!combined.isEmpty() && !rows.isEmpty()) {
                combined.append({QString("--- Page %1 ---").arg(pg.pageIndex + 1)});
            }
            for (const auto& r : rows) combined.append(r);
        }
        sheets.append(SheetData{"Extracted Data", std::move(combined)});
    }

    if (sheets.isEmpty()) {
        sheets.append(SheetData{"Sheet1", {}});
    }

    ZipArchive zip;

    QByteArray contentTypes;
    QXmlStreamWriter ctw(&contentTypes);
    ctw.writeStartDocument("1.0", true);
    ctw.writeStartElement("Types");
    ctw.writeAttribute("xmlns", "http://schemas.openxmlformats.org/package/2006/content-types");
    ctw.writeStartElement("Default");
    ctw.writeAttribute("Extension", "rels");
    ctw.writeAttribute("ContentType", "application/vnd.openxmlformats-package.relationships+xml");
    ctw.writeEndElement();
    ctw.writeStartElement("Default");
    ctw.writeAttribute("Extension", "xml");
    ctw.writeAttribute("ContentType", "application/xml");
    ctw.writeEndElement();
    ctw.writeStartElement("Override");
    ctw.writeAttribute("PartName", "/xl/workbook.xml");
    ctw.writeAttribute("ContentType", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml");
    ctw.writeEndElement();

    QByteArray wbXml;
    QXmlStreamWriter wbw(&wbXml);
    wbw.writeStartDocument("1.0", true);
    wbw.writeStartElement("workbook");
    wbw.writeAttribute("xmlns", "http://schemas.openxmlformats.org/spreadsheetml/2006/main");
    wbw.writeAttribute("xmlns:r", "http://schemas.openxmlformats.org/officeDocument/2006/relationships");
    wbw.writeStartElement("sheets");

    QByteArray wbRels;
    QXmlStreamWriter wrw(&wbRels);
    wrw.writeStartDocument("1.0", true);
    wrw.writeStartElement("Relationships");
    wrw.writeAttribute("xmlns", "http://schemas.openxmlformats.org/package/2006/relationships");

    for (int s = 0; s < sheets.size(); ++s) {
        const int num = s + 1;
        const QString rId = QString("rId%1").arg(num);
        const QString sheetPart = QString("worksheets/sheet%1.xml").arg(num);

        ctw.writeStartElement("Override");
        ctw.writeAttribute("PartName", "/xl/" + sheetPart);
        ctw.writeAttribute("ContentType", "application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml");
        ctw.writeEndElement();

        wbw.writeStartElement("sheet");
        wbw.writeAttribute("name", sheets[s].name.left(31));
        wbw.writeAttribute("sheetId", QString::number(num));
        wbw.writeAttribute("r:id", rId);
        wbw.writeEndElement();

        wrw.writeStartElement("Relationship");
        wrw.writeAttribute("Id", rId);
        wrw.writeAttribute("Type", "http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet");
        wrw.writeAttribute("Target", sheetPart);
        wrw.writeEndElement();

        QByteArray sXml;
        QXmlStreamWriter sw(&sXml);
        sw.writeStartDocument("1.0", true);
        sw.writeStartElement("worksheet");
        sw.writeAttribute("xmlns", "http://schemas.openxmlformats.org/spreadsheetml/2006/main");
        sw.writeStartElement("sheetData");

        const auto& rows = sheets[s].rows;
        for (int r = 0; r < rows.size(); ++r) {
            sw.writeStartElement("row");
            sw.writeAttribute("r", QString::number(r + 1));
            for (int c = 0; c < rows[r].size(); ++c) {
                const QString& val = rows[r][c];
                if (val.isEmpty()) continue;

                const QString cellRef = QString("%1%2").arg(colIndexToLetters(c)).arg(r + 1);
                sw.writeStartElement("c");
                sw.writeAttribute("r", cellRef);

                bool isNum = false;
                const double d = val.toDouble(&isNum);
                if (isNum && std::isfinite(d) && !val.startsWith('0')) {
                    sw.writeStartElement("v");
                    sw.writeCharacters(val.trimmed());
                    sw.writeEndElement();
                } else {
                    sw.writeAttribute("t", "inlineStr");
                    sw.writeStartElement("is");
                    sw.writeStartElement("t");
                    sw.writeAttribute("xml:space", "preserve");
                    sw.writeCharacters(val);
                    sw.writeEndElement(); // t
                    sw.writeEndElement(); // is
                }
                sw.writeEndElement(); // c
            }
            sw.writeEndElement(); // row
        }
        sw.writeEndElement(); // sheetData
        sw.writeEndElement(); // worksheet
        sw.writeEndDocument();

        zip.setEntry("xl/" + sheetPart, sXml);
    }

    ctw.writeEndElement(); // Types
    ctw.writeEndDocument();
    wbw.writeEndElement(); // sheets
    wbw.writeEndElement(); // workbook
    wbw.writeEndDocument();
    wrw.writeEndElement(); // Relationships
    wrw.writeEndDocument();

    const QByteArray rootRels = R"(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="xl/workbook.xml"/>
</Relationships>)";

    zip.setEntry("[Content_Types].xml", contentTypes);
    zip.setEntry("_rels/.rels", rootRels);
    zip.setEntry("xl/workbook.xml", wbXml);
    zip.setEntry("xl/_rels/workbook.xml.rels", wbRels);

    auto saved = zip.saveToFile(outPath);
    if (saved.isErr()) return Result<ConvertSummary>::err(saved.error());

    return Result<ConvertSummary>::ok(
        ConvertSummary{pdfPath, outPath, static_cast<int>(sheets.size()), QFileInfo(outPath).size()});
}

// ============================================================================
// PDF -> CSV
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::pdfToCsv(const QString& pdfPath,
                                                          const QString& outPath,
                                                          const ConvertOptions& options) {
    Error err;
    const QVector<int> pageList = resolvePageList(pdfPath, options, &err);
    if (!err.code.isEmpty()) return Result<ConvertSummary>::err(err);

    auto pagesRes = PdfTextAndLayoutExtractor::extractPages(pdfPath, pageList, options.password);
    if (pagesRes.isErr()) return Result<ConvertSummary>::err(pagesRes.error());
    const auto& pages = pagesRes.value();

    QString out;
    for (int i = 0; i < pages.size(); ++i) {
        const auto rows = pages[i].toTableRows();
        for (const auto& row : rows) {
            QStringList escaped;
            escaped.reserve(row.size());
            for (const QString& cell : row) escaped.append(csvEscape(cell));
            out.append(escaped.join(','));
            out.append('\n');
        }
    }

    const QFileInfo fi(outPath);
    QDir().mkpath(fi.absolutePath());
    const QString tmpPath = FileSafety::createTempSiblingPath(outPath);
    QFile f(tmpPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return Result<ConvertSummary>::err("FILE_WRITE_FAILED", "Cannot write output CSV file.");
    }
    const QByteArray bytes = out.toUtf8();
    f.write(bytes);
    f.close();
    auto replaced = FileSafety::atomicReplace(tmpPath, outPath);
    if (replaced.isErr()) {
        QFile::remove(tmpPath);
        return Result<ConvertSummary>::err(replaced.error());
    }

    return Result<ConvertSummary>::ok(
        ConvertSummary{pdfPath, outPath, static_cast<int>(pages.size()), bytes.size()});
}

// ============================================================================
// TXT -> PDF
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::txtToPdf(const QString& txtPath,
                                                          const QString& outPdfPath,
                                                          const ConvertOptions& options) {
    QFile f(txtPath);
    if (!f.open(QIODevice::ReadOnly)) {
        return Result<ConvertSummary>::err("FILE_OPEN_FAILED", QString("Cannot open TXT file: %1").arg(txtPath));
    }
    const QString text = QString::fromUtf8(f.readAll());
    f.close();

    const QString fontFam = options.monospaceTxt ? "'Consolas','Courier New',monospace" : "'Segoe UI',sans-serif";
    const QString html = QString(
        "<html><body style='font-family:%1;font-size:%2pt;color:#111827;white-space:pre-wrap;'>%3</body></html>")
        .arg(fontFam)
        .arg(std::clamp(options.fontSizePt, 6, 32))
        .arg(htmlEscape(text).replace("\r\n", "<br/>").replace('\n', "<br/>"));

    auto res = renderHtmlToPdf(html, outPdfPath, options);
    if (res.isErr()) return Result<ConvertSummary>::err(res.error());
    return Result<ConvertSummary>::ok(ConvertSummary{txtPath, outPdfPath, 1, res.value()});
}

// ============================================================================
// DOCX -> PDF
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::docxToPdf(const QString& docxPath,
                                                           const QString& outPdfPath,
                                                           const ConvertOptions& options) {
    ZipArchive zip;
    auto loaded = zip.loadFromFile(docxPath);
    if (loaded.isErr()) return Result<ConvertSummary>::err(loaded.error());

    const QByteArray docXml = zip.readEntry("word/document.xml");
    if (docXml.isEmpty()) {
        return Result<ConvertSummary>::err("DOCX_INVALID", "Missing word/document.xml in DOCX archive.");
    }

    const QMap<QString, QString> rels = readRels(zip, "word/_rels/document.xml.rels");

    QString html = "<html><body style='font-family:\"Segoe UI\",Calibri,sans-serif;font-size:10.5pt;color:#111827;'>";
    QXmlStreamReader xr(docXml);

    bool inParagraph = false;
    bool inRun = false;
    bool inText = false;
    bool inTable = false;
    bool inRow = false;
    bool inCell = false;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    QString pStyle;
    QString pAlign;
    QString pContent;
    QString rText;

    auto flushRun = [&] {
        if (rText.isEmpty()) return;
        QString esc = htmlEscape(rText);
        if (bold) esc = "<b>" + esc + "</b>";
        if (italic) esc = "<i>" + esc + "</i>";
        if (underline) esc = "<u>" + esc + "</u>";
        pContent.append(esc);
        rText.clear();
    };

    auto flushParagraph = [&] {
        flushRun();
        QString styleAttr;
        if (!pAlign.isEmpty()) styleAttr += QString("text-align:%1;").arg(pAlign);
        if (pStyle.startsWith("Heading1", Qt::CaseInsensitive) || pStyle == "Title") {
            html += QString("<h1 style='font-size:18pt;margin:10px 0 4px 0;%1'>%2</h1>").arg(styleAttr, pContent);
        } else if (pStyle.startsWith("Heading2", Qt::CaseInsensitive) || pStyle == "Subtitle") {
            html += QString("<h2 style='font-size:14pt;margin:8px 0 3px 0;%1'>%2</h2>").arg(styleAttr, pContent);
        } else if (pStyle.startsWith("Heading3", Qt::CaseInsensitive)) {
            html += QString("<h3 style='font-size:12pt;margin:6px 0 2px 0;%1'>%2</h3>").arg(styleAttr, pContent);
        } else {
            const QString body = pContent.isEmpty() ? "&nbsp;" : pContent;
            html += QString("<p style='margin:3px 0;%1'>%2</p>").arg(styleAttr, body);
        }
        pContent.clear();
        pStyle.clear();
        pAlign.clear();
    };

    while (!xr.atEnd()) {
        const auto tok = xr.readNext();
        if (tok == QXmlStreamReader::StartElement) {
            const QString name = xr.name().toString();
            if (name == "tbl") {
                inTable = true;
                html += "<table border='1' cellspacing='0' cellpadding='4' "
                        "style='border-collapse:collapse;border-color:#d1d5db;margin:6px 0;width:100%;'>";
            } else if (name == "tr" && inTable) {
                inRow = true;
                html += "<tr>";
            } else if (name == "tc" && inRow) {
                inCell = true;
                html += "<td style='border:1px solid #d1d5db;padding:4px 6px;vertical-align:top;'>";
            } else if (name == "p") {
                inParagraph = true;
                pContent.clear();
                pStyle.clear();
                pAlign.clear();
            } else if (name == "pStyle" && inParagraph) {
                pStyle = xr.attributes().value("w:val").toString();
                if (pStyle.isEmpty()) pStyle = xr.attributes().value("val").toString();
            } else if (name == "jc" && inParagraph) {
                QString v = xr.attributes().value("w:val").toString();
                if (v.isEmpty()) v = xr.attributes().value("val").toString();
                if (v == "center" || v == "right" || v == "both") {
                    pAlign = (v == "both") ? "justify" : v;
                }
            } else if (name == "r" && inParagraph) {
                inRun = true;
                bold = italic = underline = false;
                rText.clear();
            } else if (name == "b" && inRun) {
                QString v = xr.attributes().value("w:val").toString();
                bold = (v != "0" && v != "false");
            } else if (name == "i" && inRun) {
                QString v = xr.attributes().value("w:val").toString();
                italic = (v != "0" && v != "false");
            } else if (name == "u" && inRun) {
                QString v = xr.attributes().value("w:val").toString();
                underline = (v != "none");
            } else if (name == "t" && inRun) {
                inText = true;
            } else if (name == "tab" && inRun) {
                rText.append("    ");
            } else if (name == "br" && inRun) {
                QString brType = xr.attributes().value("w:type").toString();
                if (brType.isEmpty()) brType = xr.attributes().value("type").toString();
                flushRun();
                if (brType == "page") {
                    pContent.append("<div style='page-break-before:always;'></div>");
                } else {
                    pContent.append("<br/>");
                }
            } else if (name == "blip") {
                QString embed = xr.attributes().value("r:embed").toString();
                if (embed.isEmpty()) embed = xr.attributes().value("embed").toString();
                if (!embed.isEmpty() && rels.contains(embed)) {
                    QString target = rels[embed];
                    if (!target.startsWith("word/")) target = "word/" + target;
                    const QByteArray imgBytes = zip.readEntry(target);
                    if (!imgBytes.isEmpty()) {
                        const QString ext = QFileInfo(target).suffix().toLower();
                        const QString mime = (ext == "jpg" || ext == "jpeg") ? "image/jpeg" : "image/png";
                        pContent.append(QString("<img src='data:%1;base64,%2' style='max-width:100%;'/>")
                                            .arg(mime, QString::fromLatin1(imgBytes.toBase64())));
                    }
                }
            }
        } else if (tok == QXmlStreamReader::Characters && inText) {
            rText.append(xr.text().toString());
        } else if (tok == QXmlStreamReader::EndElement) {
            const QString name = xr.name().toString();
            if (name == "t") {
                inText = false;
            } else if (name == "r" && inRun) {
                flushRun();
                inRun = false;
            } else if (name == "p" && inParagraph) {
                flushParagraph();
                inParagraph = false;
            } else if (name == "tc" && inCell) {
                html += "</td>";
                inCell = false;
            } else if (name == "tr" && inRow) {
                html += "</tr>";
                inRow = false;
            } else if (name == "tbl" && inTable) {
                html += "</table>";
                inTable = false;
            }
        }
    }

    html += "</body></html>";

    auto res = renderHtmlToPdf(html, outPdfPath, options);
    if (res.isErr()) return Result<ConvertSummary>::err(res.error());
    return Result<ConvertSummary>::ok(ConvertSummary{docxPath, outPdfPath, 1, res.value()});
}

// ============================================================================
// XLSX -> PDF
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::xlsxToPdf(const QString& xlsxPath,
                                                           const QString& outPdfPath,
                                                           const ConvertOptions& options) {
    ZipArchive zip;
    auto loaded = zip.loadFromFile(xlsxPath);
    if (loaded.isErr()) return Result<ConvertSummary>::err(loaded.error());

    const QStringList sharedStrings = readXlsxSharedStrings(zip);

    // Map sheet names from xl/workbook.xml if available
    QStringList sheetNames;
    const QByteArray wbXml = zip.readEntry("xl/workbook.xml");
    if (!wbXml.isEmpty()) {
        QXmlStreamReader xr(wbXml);
        while (!xr.atEnd()) {
            if (xr.readNext() == QXmlStreamReader::StartElement && xr.name().toString() == "sheet") {
                sheetNames.append(xr.attributes().value("name").toString());
            }
        }
    }

    QStringList sheetEntries;
    for (const QString& e : zip.entries()) {
        if (e.startsWith("xl/worksheets/sheet") && e.endsWith(".xml")) {
            sheetEntries.append(e);
        }
    }
    std::sort(sheetEntries.begin(), sheetEntries.end(), [](const QString& a, const QString& b) {
        return extractTrailingNumber(a) < extractTrailingNumber(b);
    });

    if (sheetEntries.isEmpty()) {
        return Result<ConvertSummary>::err("XLSX_NO_SHEETS", "No worksheets found in XLSX workbook.");
    }

    QString html = "<html><body style='font-family:\"Segoe UI\",sans-serif;font-size:9pt;color:#111827;'>";
    for (int i = 0; i < sheetEntries.size(); ++i) {
        if (i > 0) html += "<div style='page-break-before:always;'></div>";
        const QString title = (i < sheetNames.size() && !sheetNames[i].isEmpty())
                                  ? sheetNames[i]
                                  : QString("Sheet %1").arg(i + 1);
        const auto rows = readXlsxSheet(zip.readEntry(sheetEntries[i]), sharedStrings);
        html += tableRowsToHtml(title, rows);
    }
    html += "</body></html>";

    auto res = renderHtmlToPdf(html, outPdfPath, options);
    if (res.isErr()) return Result<ConvertSummary>::err(res.error());
    return Result<ConvertSummary>::ok(
        ConvertSummary{xlsxPath, outPdfPath, static_cast<int>(sheetEntries.size()), res.value()});
}

// ============================================================================
// CSV -> PDF
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::csvToPdf(const QString& csvPath,
                                                          const QString& outPdfPath,
                                                          const ConvertOptions& options) {
    QFile f(csvPath);
    if (!f.open(QIODevice::ReadOnly)) {
        return Result<ConvertSummary>::err("FILE_OPEN_FAILED", QString("Cannot open CSV file: %1").arg(csvPath));
    }
    const QString content = QString::fromUtf8(f.readAll());
    f.close();

    const auto rows = parseCsv(content);
    const QString html = "<html><body style='font-family:\"Segoe UI\",sans-serif;font-size:9pt;color:#111827;'>" +
                         tableRowsToHtml(QFileInfo(csvPath).completeBaseName(), rows) +
                         "</body></html>";

    auto res = renderHtmlToPdf(html, outPdfPath, options);
    if (res.isErr()) return Result<ConvertSummary>::err(res.error());
    return Result<ConvertSummary>::ok(ConvertSummary{csvPath, outPdfPath, 1, res.value()});
}

// ============================================================================
// PPTX -> PDF
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::pptxToPdf(const QString& pptxPath,
                                                           const QString& outPdfPath,
                                                           const ConvertOptions& options) {
    ZipArchive zip;
    auto loaded = zip.loadFromFile(pptxPath);
    if (loaded.isErr()) return Result<ConvertSummary>::err(loaded.error());

    QStringList slideEntries;
    for (const QString& e : zip.entries()) {
        if (e.startsWith("ppt/slides/slide") && e.endsWith(".xml")) {
            slideEntries.append(e);
        }
    }
    std::sort(slideEntries.begin(), slideEntries.end(), [](const QString& a, const QString& b) {
        return extractTrailingNumber(a) < extractTrailingNumber(b);
    });

    if (slideEntries.isEmpty()) {
        return Result<ConvertSummary>::err("PPTX_NO_SLIDES", "No slides found in PPTX presentation.");
    }

    ConvertOptions slideOpts = options;
    slideOpts.landscape = true;

    const QFileInfo fi(outPdfPath);
    QDir().mkpath(fi.absolutePath());
    const QString tmpPath = FileSafety::createTempSiblingPath(outPdfPath);

    QPdfWriter writer(tmpPath);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageOrientation(QPageLayout::Landscape);
    writer.setResolution(150);
    writer.setPageMargins(QMarginsF(12, 12, 12, 12), QPageLayout::Millimeter);

    QPainter painter(&writer);
    if (!painter.isActive()) {
        QFile::remove(tmpPath);
        return Result<ConvertSummary>::err("PDF_RENDER_FAILED", "Could not initialize PDF painter for PPTX.");
    }

    const QRect paintRect = writer.pageLayout().paintRectPixels(writer.resolution());

    for (int i = 0; i < slideEntries.size(); ++i) {
        if (i > 0) writer.newPage();

        const QString slideXmlPath = slideEntries[i];
        const QString slideFileName = QFileInfo(slideXmlPath).fileName();
        const QMap<QString, QString> rels = readRels(zip, "ppt/slides/_rels/" + slideFileName + ".rels");

        QStringList paragraphs;
        QStringList imageDataUris;

        QXmlStreamReader xr(zip.readEntry(slideXmlPath));
        bool inParagraph = false;
        bool inText = false;
        QString pBuf;
        while (!xr.atEnd()) {
            const auto tok = xr.readNext();
            if (tok == QXmlStreamReader::StartElement) {
                const QString name = xr.name().toString();
                if (name == "p") {
                    inParagraph = true;
                    pBuf.clear();
                } else if (name == "t" && inParagraph) {
                    inText = true;
                } else if (name == "blip") {
                    QString embed = xr.attributes().value("r:embed").toString();
                    if (embed.isEmpty()) embed = xr.attributes().value("embed").toString();
                    if (!embed.isEmpty() && rels.contains(embed)) {
                        QString target = rels[embed];
                        if (target.startsWith("../")) {
                            target = "ppt/" + target.mid(3);
                        } else if (!target.startsWith("ppt/")) {
                            target = "ppt/slides/" + target;
                        }
                        const QByteArray imgBytes = zip.readEntry(target);
                        if (!imgBytes.isEmpty()) {
                            const QString ext = QFileInfo(target).suffix().toLower();
                            const QString mime = (ext == "jpg" || ext == "jpeg") ? "image/jpeg" : "image/png";
                            imageDataUris.append(QString("data:%1;base64,%2")
                                                     .arg(mime, QString::fromLatin1(imgBytes.toBase64())));
                        }
                    }
                }
            } else if (tok == QXmlStreamReader::Characters && inText) {
                pBuf.append(xr.text().toString());
            } else if (tok == QXmlStreamReader::EndElement) {
                const QString name = xr.name().toString();
                if (name == "t") {
                    inText = false;
                } else if (name == "p" && inParagraph) {
                    const QString trimmed = pBuf.trimmed();
                    if (!trimmed.isEmpty()) paragraphs.append(trimmed);
                    inParagraph = false;
                }
            }
        }

        // Draw slide frame
        painter.fillRect(paintRect, Qt::white);
        painter.setPen(QPen(QColor("#e5e7eb"), 2));
        painter.drawRect(paintRect.adjusted(1, 1, -1, -1));

        // Slide header bar accent
        painter.fillRect(QRect(paintRect.left(), paintRect.top(), paintRect.width(), 10), QColor("#2563eb"));

        QString html = "<div style='font-family:\"Segoe UI\",sans-serif;color:#111827;padding:24px;'>";
        if (!paragraphs.isEmpty()) {
            html += QString("<h1 style='font-size:22pt;color:#0f172a;margin:0 0 18px 0;'>%1</h1>")
                        .arg(htmlEscape(paragraphs.first()));
            for (int p = 1; p < paragraphs.size(); ++p) {
                html += QString("<p style='font-size:13pt;line-height:1.4;margin:8px 0;'>• %1</p>")
                            .arg(htmlEscape(paragraphs[p]));
            }
        }
        for (const QString& uri : imageDataUris) {
            html += QString("<p><img src='%1' style='max-width:480px;max-height:300px;'/></p>").arg(uri);
        }
        html += "</div>";

        QTextDocument doc;
        doc.setTextWidth(paintRect.width());
        doc.setHtml(html);

        painter.save();
        painter.translate(paintRect.left(), paintRect.top() + 20);
        doc.drawContents(&painter, QRectF(0, 0, paintRect.width(), paintRect.height() - 60));
        painter.restore();

        // Footer slide number
        painter.setPen(QColor("#6b7280"));
        painter.setFont(QFont("Segoe UI", 9));
        painter.drawText(paintRect.adjusted(0, 0, -18, -12),
                         Qt::AlignRight | Qt::AlignBottom,
                         QString("Slide %1 / %2").arg(i + 1).arg(slideEntries.size()));
    }
    painter.end();

    const QFileInfo outFi(tmpPath);
    if (!outFi.exists() || outFi.size() <= 0) {
        QFile::remove(tmpPath);
        return Result<ConvertSummary>::err("PDF_RENDER_FAILED", "Failed to generate PDF from PPTX.");
    }
    auto replaced = FileSafety::atomicReplace(tmpPath, outPdfPath);
    if (replaced.isErr()) {
        QFile::remove(tmpPath);
        return Result<ConvertSummary>::err(replaced.error());
    }

    return Result<ConvertSummary>::ok(
        ConvertSummary{pptxPath, outPdfPath, static_cast<int>(slideEntries.size()), QFileInfo(outPdfPath).size()});
}

// ============================================================================
// HTML -> PDF
// ============================================================================
Result<ConvertSummary> PdfDocumentConvertEngine::htmlToPdf(const QString& htmlPath,
                                                           const QString& outPdfPath,
                                                           const ConvertOptions& options) {
    QFile f(htmlPath);
    if (!f.open(QIODevice::ReadOnly)) {
        return Result<ConvertSummary>::err("FILE_OPEN_FAILED", QString("Cannot open HTML file: %1").arg(htmlPath));
    }
    const QString html = QString::fromUtf8(f.readAll());
    f.close();

    const QUrl baseUrl = QUrl::fromLocalFile(QFileInfo(htmlPath).absolutePath() + "/");
    auto res = renderHtmlToPdf(html, outPdfPath, options, baseUrl);
    if (res.isErr()) return Result<ConvertSummary>::err(res.error());
    return Result<ConvertSummary>::ok(ConvertSummary{htmlPath, outPdfPath, 1, res.value()});
}

} // namespace pdfstudio
