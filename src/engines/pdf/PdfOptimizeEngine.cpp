#include "engines/pdf/PdfOptimizeEngine.hpp"
#include "core/FileSafety.hpp"

#include <QBuffer>
#include <QByteArray>
#include <QFileInfo>
#include <QImage>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <qpdf/Buffer.hh>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFPageObjectHelper.hh>
#include <qpdf/QPDFWriter.hh>
#include <set>

namespace pdfstudio {

namespace {

bool isCancelled(std::atomic<bool>* flag) {
    return flag && flag->load(std::memory_order_relaxed);
}

QString resolveColorSpaceName(QPDFObjectHandle cs) {
    if (cs.isName()) return QString::fromStdString(cs.getName());
    if (cs.isArray() && cs.getArrayNItems() > 0 && cs.getArrayItem(0).isName()) {
        return QString::fromStdString(cs.getArrayItem(0).getName());
    }
    return {};
}

bool streamIsPureDct(QPDFObjectHandle stream) {
    QPDFObjectHandle dict = stream.getDict();
    if (!dict.hasKey("/Filter")) return false;
    QPDFObjectHandle filter = dict.getKey("/Filter");
    if (filter.isName()) return filter.getName() == "/DCTDecode";
    if (filter.isArray() && filter.getArrayNItems() == 1 && filter.getArrayItem(0).isName()) {
        return filter.getArrayItem(0).getName() == "/DCTDecode";
    }
    return false;
}

void collectUniqueImages(QPDFObjectHandle resources,
                         std::set<QPDFObjGen>& seenForms,
                         std::set<QPDFObjGen>& seenImages,
                         QVector<QPDFObjectHandle>& outImages) {
    if (!resources.isDictionary() || !resources.hasKey("/XObject")) return;
    QPDFObjectHandle xobjs = resources.getKey("/XObject");
    if (!xobjs.isDictionary()) return;

    for (const auto& key : xobjs.getKeys()) {
        QPDFObjectHandle obj = xobjs.getKey(key);
        if (!obj.isStream()) continue;
        QPDFObjectHandle dict = obj.getDict();
        if (!dict.hasKey("/Subtype") || !dict.getKey("/Subtype").isName()) continue;
        const std::string subtype = dict.getKey("/Subtype").getName();
        const QPDFObjGen og = obj.getObjGen();
        if (subtype == "/Image") {
            if (seenImages.insert(og).second) {
                outImages.append(obj);
            }
        } else if (subtype == "/Form" && seenForms.insert(og).second && dict.hasKey("/Resources")) {
            collectUniqueImages(dict.getKey("/Resources"), seenForms, seenImages, outImages);
        }
    }
}

bool recompressImageStream(QPDFObjectHandle stream, int maxEdgePx, int jpegQuality) {
    QPDFObjectHandle dict = stream.getDict();
    // Skip masks, stencils, or images with soft masks (to preserve transparency cleanly)
    if (dict.hasKey("/ImageMask") && dict.getKey("/ImageMask").isBool() && dict.getKey("/ImageMask").getBoolValue()) {
        return false;
    }
    if (dict.hasKey("/SMask") || dict.hasKey("/Mask")) {
        return false;
    }
    if (!dict.hasKey("/Width") || !dict.hasKey("/Height")) {
        return false;
    }
    const int origW = dict.getKey("/Width").getIntValueAsInt();
    const int origH = dict.getKey("/Height").getIntValueAsInt();
    if (origW <= 0 || origH <= 0) {
        return false;
    }

    const QString cs = dict.hasKey("/ColorSpace") ? resolveColorSpaceName(dict.getKey("/ColorSpace")) : QString();
    QImage img;
    size_t origBytes = 0;

    if (streamIsPureDct(stream)) {
        std::shared_ptr<Buffer> rawBuf;
        try {
            rawBuf = stream.getRawStreamData();
        } catch (...) {
            return false;
        }
        if (!rawBuf || rawBuf->getSize() == 0) return false;
        origBytes = rawBuf->getSize();
        if (!img.loadFromData(rawBuf->getBuffer(), static_cast<int>(rawBuf->getSize()), "JPG")) {
            return false;
        }
    } else {
        const int bpc = dict.hasKey("/BitsPerComponent") ? dict.getKey("/BitsPerComponent").getIntValueAsInt() : 8;
        if (bpc != 8) return false;
        int channels = 0;
        if (cs == "/DeviceRGB") channels = 3;
        else if (cs == "/DeviceGray") channels = 1;
        else return false;

        std::shared_ptr<Buffer> rawBuf;
        std::shared_ptr<Buffer> decoded;
        try {
            rawBuf = stream.getRawStreamData();
            decoded = stream.getStreamData(qpdf_dl_generalized);
        } catch (...) {
            return false;
        }
        if (!rawBuf || !decoded) return false;
        origBytes = rawBuf->getSize();
        const size_t expected = static_cast<size_t>(origW) * static_cast<size_t>(origH) * static_cast<size_t>(channels);
        if (decoded->getSize() < expected) return false;

        if (channels == 3) {
            img = QImage(decoded->getBuffer(), origW, origH, origW * 3, QImage::Format_RGB888).copy();
        } else {
            img = QImage(decoded->getBuffer(), origW, origH, origW, QImage::Format_Grayscale8).copy();
        }
    }

    if (img.isNull()) return false;

    const int longEdge = std::max(img.width(), img.height());
    if (longEdge > maxEdgePx) {
        img = img.scaled(maxEdgePx, maxEdgePx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    const bool keepGray = (cs == "/DeviceGray");
    img = keepGray ? img.convertToFormat(QImage::Format_Grayscale8)
                   : img.convertToFormat(QImage::Format_RGB888);

    QByteArray encoded;
    QBuffer qbuf(&encoded);
    qbuf.open(QIODevice::WriteOnly);
    if (!img.save(&qbuf, "JPG", std::clamp(jpegQuality, 25, 95))) {
        return false;
    }

    // Only replace if strictly smaller than the original encoded stream
    if (encoded.isEmpty() || static_cast<size_t>(encoded.size()) >= origBytes) {
        return false;
    }

    stream.replaceStreamData(
        std::string(encoded.constData(), static_cast<size_t>(encoded.size())),
        QPDFObjectHandle::newName("/DCTDecode"),
        QPDFObjectHandle::newNull());
    dict.replaceKey("/Width", QPDFObjectHandle::newInteger(img.width()));
    dict.replaceKey("/Height", QPDFObjectHandle::newInteger(img.height()));
    dict.replaceKey("/BitsPerComponent", QPDFObjectHandle::newInteger(8));
    dict.replaceKey("/ColorSpace", QPDFObjectHandle::newName(keepGray ? "/DeviceGray" : "/DeviceRGB"));
    dict.removeKey("/DecodeParms");
    return true;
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

} // namespace

Result<CompressionResult> PdfOptimizeEngine::compressPdf(
    const QString& inputPath,
    const QString& outputPath,
    CompressionLevel level,
    bool allowInPlace,
    std::atomic<bool>* cancelFlag,
    std::function<void(int done, int total)> onProgress) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) {
        return Result<CompressionResult>::err(inCheck.error().code, inCheck.error().message);
    }
    auto outCheck = FileSafety::validateOutputPath(
        outputPath, allowInPlace ? QStringList{} : QStringList{inputPath}, true);
    if (outCheck.isErr()) {
        return Result<CompressionResult>::err(outCheck.error().code, outCheck.error().message);
    }

    CompressionResult result;
    result.originalBytes = QFileInfo(inputPath).size();

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());

        if (level != CompressionLevel::HighQuality) {
            const int maxEdge = (level == CompressionLevel::Balanced) ? 1600 : 1200;
            const int quality = (level == CompressionLevel::Balanced) ? 78 : 55;

            QPDFPageDocumentHelper helper(pdf);
            QVector<QPDFObjectHandle> images;
            std::set<QPDFObjGen> seenForms;
            std::set<QPDFObjGen> seenImages;
            for (auto& page : helper.getAllPages()) {
                QPDFObjectHandle obj = page.getObjectHandle();
                if (obj.hasKey("/Resources")) {
                    collectUniqueImages(obj.getKey("/Resources"), seenForms, seenImages, images);
                }
            }

            const int total = static_cast<int>(images.size());
            for (int i = 0; i < total; ++i) {
                if (isCancelled(cancelFlag)) {
                    QFile::remove(tempPath);
                    result.cancelled = true;
                    return Result<CompressionResult>::ok(std::move(result));
                }
                if (recompressImageStream(images[i], maxEdge, quality)) {
                    ++result.imagesCompressed;
                }
                if (onProgress) onProgress(i + 1, total);
            }
        }

        if (isCancelled(cancelFlag)) {
            QFile::remove(tempPath);
            result.cancelled = true;
            return Result<CompressionResult>::ok(std::move(result));
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.setObjectStreamMode(qpdf_o_generate);
        writer.setCompressStreams(true);
        writer.setRecompressFlate(true);
        writer.setDecodeLevel(qpdf_dl_none);
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<CompressionResult>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }

    auto replaceRes = FileSafety::atomicReplace(tempPath, outputPath);
    if (replaceRes.isErr()) {
        return Result<CompressionResult>::err(replaceRes.error().code, replaceRes.error().message);
    }

    result.outputBytes = QFileInfo(outputPath).size();
    result.alreadyCompact = (result.outputBytes >= result.originalBytes);
    return Result<CompressionResult>::ok(std::move(result));
}

Result<void> PdfOptimizeEngine::rotatePdf(
    const QString& inputPath,
    const QString& outputPath,
    const QVector<int>& zeroBasedPages,
    int deltaDegrees,
    bool allowInPlace) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    auto outCheck = FileSafety::validateOutputPath(
        outputPath, allowInPlace ? QStringList{} : QStringList{inputPath}, true);
    if (outCheck.isErr()) return outCheck;

    const int normDelta = ((deltaDegrees % 360) + 360) % 360;
    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);

    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        auto pages = helper.getAllPages();
        const QSet<int> targets = buildTargetPageSet(zeroBasedPages, static_cast<int>(pages.size()));

        for (int i = 0; i < static_cast<int>(pages.size()); ++i) {
            if (targets.contains(i)) {
                pages[i].rotatePage(normDelta, true);
            }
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

Result<void> PdfOptimizeEngine::cropPdf(
    const QString& inputPath,
    const QString& outputPath,
    const QVector<int>& zeroBasedPages,
    const CropMarginsPt& marginsPt,
    bool allowInPlace) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    auto outCheck = FileSafety::validateOutputPath(
        outputPath, allowInPlace ? QStringList{} : QStringList{inputPath}, true);
    if (outCheck.isErr()) return outCheck;

    const double top = std::max(0.0, marginsPt.top);
    const double right = std::max(0.0, marginsPt.right);
    const double bottom = std::max(0.0, marginsPt.bottom);
    const double left = std::max(0.0, marginsPt.left);

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        auto pages = helper.getAllPages();
        const QSet<int> targets = buildTargetPageSet(zeroBasedPages, static_cast<int>(pages.size()));

        for (int i = 0; i < static_cast<int>(pages.size()); ++i) {
            if (!targets.contains(i)) continue;
            QPDFPageObjectHelper& page = pages[i];
            QPDFObjectHandle::Rectangle box = page.getMediaBox().getArrayAsRectangle();
            const double minX = std::min(box.llx, box.urx);
            const double maxX = std::max(box.llx, box.urx);
            const double minY = std::min(box.lly, box.ury);
            const double maxY = std::max(box.lly, box.ury);

            const double newLlx = minX + left;
            const double newLly = minY + bottom;
            const double newUrx = maxX - right;
            const double newUry = maxY - top;

            if ((newUrx - newLlx) < 36.0 || (newUry - newLly) < 36.0) {
                QFile::remove(tempPath);
                return Result<void>::err(
                    "CROP_TOO_LARGE",
                    QString("Crop margins are too large for page %1 (at least 0.5 in / 36 pt must remain).")
                        .arg(i + 1));
            }

            QPDFObjectHandle cropArray = QPDFObjectHandle::newArray();
            cropArray.appendItem(QPDFObjectHandle::newReal(newLlx, 2));
            cropArray.appendItem(QPDFObjectHandle::newReal(newLly, 2));
            cropArray.appendItem(QPDFObjectHandle::newReal(newUrx, 2));
            cropArray.appendItem(QPDFObjectHandle::newReal(newUry, 2));
            page.getObjectHandle().replaceKey("/CropBox", cropArray);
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
