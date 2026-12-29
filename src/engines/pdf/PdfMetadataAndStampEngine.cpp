#include "engines/pdf/PdfMetadataAndStampEngine.hpp"
#include "core/FileSafety.hpp"

#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFPageObjectHelper.hh>
#include <qpdf/QPDFWriter.hh>
#include <sstream>

namespace pdfstudio {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMmToPt = 72.0 / 25.4;

QString readInfoString(QPDFObjectHandle info, const char* key) {
    if (!info.isDictionary() || !info.hasKey(key)) return {};
    QPDFObjectHandle val = info.getKey(key);
    if (!val.isString()) return {};
    return QString::fromStdString(val.getUTF8Value());
}

void writeInfoString(QPDFObjectHandle info, const char* key, const QString& value) {
    if (value.isEmpty()) {
        info.removeKey(key);
    } else {
        info.replaceKey(key, QPDFObjectHandle::newUnicodeString(value.toUtf8().constData()));
    }
}

std::string escapePdfLiteral(const QString& text) {
    const QByteArray latin = text.toLatin1();
    std::string out;
    out.reserve(static_cast<size_t>(latin.size()) + 8);
    for (char ch : latin) {
        if (ch == '\\' || ch == '(' || ch == ')') {
            out.push_back('\\');
        }
        out.push_back(ch);
    }
    return out;
}

QSet<int> buildTargetPageSet(const QVector<int>& zeroBasedPages, int pageCount) {
    QSet<int> set;
    if (zeroBasedPages.isEmpty()) {
        for (int i = 0; i < pageCount; ++i) set.insert(i);
    } else {
        for (int idx : zeroBasedPages) {
            if (idx >= 0 && idx < pageCount) set.insert(idx);
        }
    }
    return set;
}

QPDFObjectHandle ensurePageResourcesDict(QPDFObjectHandle pageObj) {
    if (!pageObj.hasKey("/Resources") || !pageObj.getKey("/Resources").isDictionary()) {
        pageObj.replaceKey("/Resources", QPDFObjectHandle::newDictionary());
    }
    return pageObj.getKey("/Resources");
}

void ensureHelveticaFontResource(QPDF& pdf, QPDFObjectHandle resources, const char* fontKey) {
    if (!resources.hasKey("/Font") || !resources.getKey("/Font").isDictionary()) {
        resources.replaceKey("/Font", QPDFObjectHandle::newDictionary());
    }
    QPDFObjectHandle fonts = resources.getKey("/Font");
    if (!fonts.hasKey(fontKey)) {
        QPDFObjectHandle font = QPDFObjectHandle::newDictionary();
        font.replaceKey("/Type", QPDFObjectHandle::newName("/Font"));
        font.replaceKey("/Subtype", QPDFObjectHandle::newName("/Type1"));
        font.replaceKey("/BaseFont", QPDFObjectHandle::newName("/Helvetica-Bold"));
        font.replaceKey("/Encoding", QPDFObjectHandle::newName("/WinAnsiEncoding"));
        fonts.replaceKey(fontKey, pdf.makeIndirectObject(font));
    }
}

void ensureExtGStateOpacity(QPDF& pdf, QPDFObjectHandle resources, const char* gsKey, double opacity) {
    if (!resources.hasKey("/ExtGState") || !resources.getKey("/ExtGState").isDictionary()) {
        resources.replaceKey("/ExtGState", QPDFObjectHandle::newDictionary());
    }
    QPDFObjectHandle gstates = resources.getKey("/ExtGState");
    QPDFObjectHandle gs = QPDFObjectHandle::newDictionary();
    gs.replaceKey("/Type", QPDFObjectHandle::newName("/ExtGState"));
    gs.replaceKey("/ca", QPDFObjectHandle::newReal(opacity, 3));
    gs.replaceKey("/CA", QPDFObjectHandle::newReal(opacity, 3));
    gstates.replaceKey(gsKey, pdf.makeIndirectObject(gs));
}

QPDFObjectHandle effectivePageBox(QPDFPageObjectHelper& page) {
    QPDFObjectHandle obj = page.getObjectHandle();
    if (obj.hasKey("/CropBox") && obj.getKey("/CropBox").isArray()) {
        return obj.getKey("/CropBox");
    }
    return page.getMediaBox();
}

void appendContentStream(QPDF& pdf, QPDFObjectHandle pageObj, const std::string& content) {
    QPDFObjectHandle stream = QPDFObjectHandle::newStream(&pdf, content);
    if (!pageObj.hasKey("/Contents")) {
        pageObj.replaceKey("/Contents", stream);
        return;
    }
    QPDFObjectHandle existing = pageObj.getKey("/Contents");
    QPDFObjectHandle arr = QPDFObjectHandle::newArray();
    if (existing.isArray()) {
        for (int i = 0; i < existing.getArrayNItems(); ++i) {
            arr.appendItem(existing.getArrayItem(i));
        }
    } else {
        arr.appendItem(existing);
    }
    arr.appendItem(stream);
    pageObj.replaceKey("/Contents", arr);
}

double estimateTextWidth(const QString& text, double fontSizePt) {
    return static_cast<double>(text.size()) * fontSizePt * 0.54;
}

} // namespace

Result<PdfDocumentInfoData> PdfMetadataAndStampEngine::readMetadata(const QString& inputPath) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) {
        return Result<PdfDocumentInfoData>::err(inCheck.error().code, inCheck.error().message);
    }

    PdfDocumentInfoData data;
    data.fileSizeBytes = QFileInfo(inputPath).size();

    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        data.pdfVersion = QString::fromStdString(pdf.getPDFVersion());
        QPDFPageDocumentHelper helper(pdf);
        data.pageCount = static_cast<int>(helper.getAllPages().size());

        QPDFObjectHandle trailer = pdf.getTrailer();
        if (trailer.hasKey("/Info") && trailer.getKey("/Info").isDictionary()) {
            QPDFObjectHandle info = trailer.getKey("/Info");
            data.title = readInfoString(info, "/Title");
            data.author = readInfoString(info, "/Author");
            data.subject = readInfoString(info, "/Subject");
            data.keywords = readInfoString(info, "/Keywords");
            data.creator = readInfoString(info, "/Creator");
            data.producer = readInfoString(info, "/Producer");
        }
    } catch (const std::exception& ex) {
        return Result<PdfDocumentInfoData>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }

    return Result<PdfDocumentInfoData>::ok(std::move(data));
}

Result<void> PdfMetadataAndStampEngine::writeMetadata(const QString& inputPath,
                                                      const QString& outputPath,
                                                      const PdfDocumentInfoData& meta,
                                                      bool allowInPlace) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    auto outCheck = FileSafety::validateOutputPath(
        outputPath, allowInPlace ? QStringList{} : QStringList{inputPath}, true);
    if (outCheck.isErr()) return outCheck;

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFObjectHandle trailer = pdf.getTrailer();
        if (!trailer.hasKey("/Info") || !trailer.getKey("/Info").isDictionary()) {
            trailer.replaceKey("/Info", pdf.makeIndirectObject(QPDFObjectHandle::newDictionary()));
        }
        QPDFObjectHandle info = trailer.getKey("/Info");
        writeInfoString(info, "/Title", meta.title.trimmed());
        writeInfoString(info, "/Author", meta.author.trimmed());
        writeInfoString(info, "/Subject", meta.subject.trimmed());
        writeInfoString(info, "/Keywords", meta.keywords.trimmed());
        writeInfoString(info, "/Creator", meta.creator.trimmed());
        writeInfoString(info, "/Producer", meta.producer.trimmed());

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.setObjectStreamMode(qpdf_o_generate);
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }

    return FileSafety::atomicReplace(tempPath, outputPath);
}

Result<void> PdfMetadataAndStampEngine::addWatermark(const QString& inputPath,
                                                     const QString& outputPath,
                                                     const WatermarkOptions& opts,
                                                     bool allowInPlace) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    auto outCheck = FileSafety::validateOutputPath(
        outputPath, allowInPlace ? QStringList{} : QStringList{inputPath}, true);
    if (outCheck.isErr()) return outCheck;

    const QString text = opts.text.trimmed();
    if (text.isEmpty()) {
        return Result<void>::err("EMPTY_TEXT", "Please enter watermark text.");
    }

    const double fontSize = std::clamp(opts.fontSizePt, 8.0, 200.0);
    const double opacity = std::clamp(opts.opacity, 0.05, 0.95);
    const double rad = opts.angleDeg * kPi / 180.0;
    const double cosA = std::cos(rad);
    const double sinA = std::sin(rad);
    const double r = opts.color.redF();
    const double g = opts.color.greenF();
    const double b = opts.color.blueF();
    const double estW = estimateTextWidth(text, fontSize);
    const std::string escaped = escapePdfLiteral(text);

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        auto pages = helper.getAllPages();
        const QSet<int> targets = buildTargetPageSet(opts.zeroBasedPages, static_cast<int>(pages.size()));

        for (int i = 0; i < static_cast<int>(pages.size()); ++i) {
            if (!targets.contains(i)) continue;
            QPDFPageObjectHelper& page = pages[i];
            QPDFObjectHandle pageObj = page.getObjectHandle();
            QPDFObjectHandle resources = ensurePageResourcesDict(pageObj);
            ensureHelveticaFontResource(pdf, resources, "/PdfStudioWmFont");
            ensureExtGStateOpacity(pdf, resources, "/PdfStudioWmGs", opacity);

            QPDFObjectHandle::Rectangle box = effectivePageBox(page).getArrayAsRectangle();
            const double cx = (box.llx + box.urx) * 0.5;
            const double cy = (box.lly + box.ury) * 0.5;

            // Offset baseline so the rotated text is optically centered on the page
            const double halfW = estW * 0.5;
            const double halfH = fontSize * 0.30;
            const double tx = cx - (halfW * cosA - halfH * sinA);
            const double ty = cy - (halfW * sinA + halfH * cosA);

            std::ostringstream ss;
            ss << "q\n"
               << "/PdfStudioWmGs gs\n"
               << r << " " << g << " " << b << " rg\n"
               << "BT\n"
               << "/PdfStudioWmFont " << fontSize << " Tf\n"
               << cosA << " " << sinA << " " << (-sinA) << " " << cosA << " " << tx << " " << ty << " Tm\n"
               << "(" << escaped << ") Tj\n"
               << "ET\n"
               << "Q\n";
            appendContentStream(pdf, pageObj, ss.str());
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.setObjectStreamMode(qpdf_o_generate);
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }

    return FileSafety::atomicReplace(tempPath, outputPath);
}

Result<void> PdfMetadataAndStampEngine::addPageNumbers(const QString& inputPath,
                                                       const QString& outputPath,
                                                       const PageNumberOptions& opts,
                                                       bool allowInPlace) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    auto outCheck = FileSafety::validateOutputPath(
        outputPath, allowInPlace ? QStringList{} : QStringList{inputPath}, true);
    if (outCheck.isErr()) return outCheck;

    const double fontSize = std::clamp(opts.fontSizePt, 6.0, 48.0);
    const double marginPt = std::max(2.0, opts.marginMm * kMmToPt);
    const double r = opts.color.redF();
    const double g = opts.color.greenF();
    const double b = opts.color.blueF();

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        auto pages = helper.getAllPages();
        const int totalPages = static_cast<int>(pages.size());
        const QSet<int> targets = buildTargetPageSet(opts.zeroBasedPages, totalPages);

        for (int i = 0; i < totalPages; ++i) {
            if (!targets.contains(i)) continue;
            const int displayNum = opts.startNumber + i;
            QString label;
            switch (opts.format) {
            case PageNumberFormat::NumberOnly:
                label = QString::number(displayNum);
                break;
            case PageNumberFormat::PageN:
                label = QString("Page %1").arg(displayNum);
                break;
            case PageNumberFormat::PageNOfTotal:
            default:
                label = QString("Page %1 of %2").arg(displayNum).arg(opts.startNumber + totalPages - 1);
                break;
            }

            QPDFPageObjectHelper& page = pages[i];
            QPDFObjectHandle pageObj = page.getObjectHandle();
            QPDFObjectHandle resources = ensurePageResourcesDict(pageObj);
            ensureHelveticaFontResource(pdf, resources, "/PdfStudioPgFont");

            QPDFObjectHandle::Rectangle box = effectivePageBox(page).getArrayAsRectangle();
            const double minX = std::min(box.llx, box.urx);
            const double maxX = std::max(box.llx, box.urx);
            const double minY = std::min(box.lly, box.ury);
            const double maxY = std::max(box.lly, box.ury);
            const double estW = estimateTextWidth(label, fontSize);

            double x = (minX + maxX - estW) * 0.5;
            double y = minY + marginPt;

            switch (opts.position) {
            case PageNumberPosition::BottomLeft:   x = minX + marginPt;           y = minY + marginPt; break;
            case PageNumberPosition::BottomCenter: x = (minX + maxX - estW) * 0.5; y = minY + marginPt; break;
            case PageNumberPosition::BottomRight:  x = maxX - marginPt - estW;     y = minY + marginPt; break;
            case PageNumberPosition::TopLeft:      x = minX + marginPt;           y = maxY - marginPt - fontSize; break;
            case PageNumberPosition::TopCenter:    x = (minX + maxX - estW) * 0.5; y = maxY - marginPt - fontSize; break;
            case PageNumberPosition::TopRight:     x = maxX - marginPt - estW;     y = maxY - marginPt - fontSize; break;
            }

            std::ostringstream ss;
            ss << "q\n"
               << r << " " << g << " " << b << " rg\n"
               << "BT\n"
               << "/PdfStudioPgFont " << fontSize << " Tf\n"
               << "1 0 0 1 " << x << " " << y << " Tm\n"
               << "(" << escapePdfLiteral(label) << ") Tj\n"
               << "ET\n"
               << "Q\n";
            appendContentStream(pdf, pageObj, ss.str());
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.setObjectStreamMode(qpdf_o_generate);
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }

    return FileSafety::atomicReplace(tempPath, outputPath);
}

} // namespace pdfstudio
