#include "engines/image/PdfImageExporter.hpp"
#include "core/FileSafety.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSet>
#include <algorithm>
#include <qpdf/Buffer.hh>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <set>

namespace pdfstudio {

namespace {

bool isCancelled(std::atomic<bool>* flag) {
    return flag && flag->load(std::memory_order_relaxed);
}

QString resolveColorSpaceName(QPDFObjectHandle cs) {
    if (cs.isName()) {
        return QString::fromStdString(cs.getName());
    }
    if (cs.isArray() && cs.getArrayNItems() > 0) {
        auto first = cs.getArrayItem(0);
        if (first.isName()) {
            return QString::fromStdString(first.getName());
        }
    }
    return {};
}

bool streamIsPureDct(QPDFObjectHandle stream) {
    QPDFObjectHandle dict = stream.getDict();
    if (!dict.hasKey("/Filter")) return false;
    QPDFObjectHandle filter = dict.getKey("/Filter");
    if (filter.isName()) {
        return filter.getName() == "/DCTDecode";
    }
    if (filter.isArray() && filter.getArrayNItems() == 1) {
        auto f0 = filter.getArrayItem(0);
        return f0.isName() && f0.getName() == "/DCTDecode";
    }
    return false;
}

void collectImageXObjects(QPDFObjectHandle resources,
                          std::set<QPDFObjGen>& seenForms,
                          std::set<QPDFObjGen>& seenImages,
                          QVector<QPDFObjectHandle>& outImages) {
    if (!resources.isDictionary() || !resources.hasKey("/XObject")) {
        return;
    }
    QPDFObjectHandle xobjs = resources.getKey("/XObject");
    if (!xobjs.isDictionary()) {
        return;
    }
    for (const auto& key : xobjs.getKeys()) {
        QPDFObjectHandle obj = xobjs.getKey(key);
        if (!obj.isStream()) {
            continue;
        }
        QPDFObjectHandle dict = obj.getDict();
        if (!dict.hasKey("/Subtype") || !dict.getKey("/Subtype").isName()) {
            continue;
        }
        const std::string subtype = dict.getKey("/Subtype").getName();
        const QPDFObjGen og = obj.getObjGen();
        if (subtype == "/Image") {
            if (seenImages.insert(og).second) {
                outImages.append(obj);
            }
        } else if (subtype == "/Form") {
            if (seenForms.insert(og).second && dict.hasKey("/Resources")) {
                collectImageXObjects(dict.getKey("/Resources"), seenForms, seenImages, outImages);
            }
        }
    }
}

bool saveDecodedImageStreamAsPng(QPDFObjectHandle stream, const QString& outPath) {
    QPDFObjectHandle dict = stream.getDict();
    if (!dict.hasKey("/Width") || !dict.hasKey("/Height")) {
        return false;
    }
    const int w = dict.getKey("/Width").getIntValueAsInt();
    const int h = dict.getKey("/Height").getIntValueAsInt();
    if (w <= 0 || h <= 0) {
        return false;
    }
    const int bpc = dict.hasKey("/BitsPerComponent") ? dict.getKey("/BitsPerComponent").getIntValueAsInt() : 8;
    if (bpc != 8) {
        return false;
    }
    const QString cs = dict.hasKey("/ColorSpace") ? resolveColorSpaceName(dict.getKey("/ColorSpace")) : QString();
    int channels = 0;
    if (cs == "/DeviceRGB") channels = 3;
    else if (cs == "/DeviceGray") channels = 1;
    else if (cs == "/DeviceCMYK") channels = 4;
    else return false;

    std::shared_ptr<Buffer> buf;
    try {
        buf = stream.getStreamData(qpdf_dl_generalized);
    } catch (...) {
        return false;
    }
    if (!buf) {
        return false;
    }

    const size_t expected = static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(channels);
    if (buf->getSize() < expected) {
        return false;
    }

    const unsigned char* raw = buf->getBuffer();
    QImage img;
    if (channels == 3) {
        img = QImage(raw, w, h, w * 3, QImage::Format_RGB888).copy();
    } else if (channels == 1) {
        img = QImage(raw, w, h, w, QImage::Format_Grayscale8).copy();
    } else if (channels == 4) {
        img = QImage(w, h, QImage::Format_RGB888);
        for (int y = 0; y < h; ++y) {
            uchar* dst = img.scanLine(y);
            const unsigned char* src = raw + static_cast<size_t>(y) * static_cast<size_t>(w) * 4;
            for (int x = 0; x < w; ++x) {
                const int c = src[x * 4 + 0];
                const int m = src[x * 4 + 1];
                const int yy = src[x * 4 + 2];
                const int k = src[x * 4 + 3];
                dst[x * 3 + 0] = static_cast<uchar>((255 - c) * (255 - k) / 255);
                dst[x * 3 + 1] = static_cast<uchar>((255 - m) * (255 - k) / 255);
                dst[x * 3 + 2] = static_cast<uchar>((255 - yy) * (255 - k) / 255);
            }
        }
    }

    return !img.isNull() && img.save(outPath, "PNG");
}

} // namespace

Result<PdfImageExportResult> PdfImageExporter::exportPagesToImages(
    const PdfToImagesOptions& opts,
    std::atomic<bool>* cancelFlag,
    std::function<void(int done, int total)> onProgress) {
    auto inCheck = FileSafety::validateInputPdfPath(opts.inputPath);
    if (inCheck.isErr()) {
        return Result<PdfImageExportResult>::err(inCheck.error().code, inCheck.error().message);
    }
    if (opts.outputDir.trimmed().isEmpty()) {
        return Result<PdfImageExportResult>::err("INVALID_OUTPUT", "Please choose a valid output folder.");
    }
    QDir outDir(opts.outputDir);
    if (!outDir.exists() && !outDir.mkpath(".")) {
        return Result<PdfImageExportResult>::err("MKDIR_FAILED", "Could not create the output folder.");
    }

    PdfiumEngine engine;
    auto openRes = engine.openDocument(opts.inputPath);
    if (openRes.isErr()) {
        return Result<PdfImageExportResult>::err(openRes.error().code, openRes.error().message);
    }
    const uint64_t docId = openRes.value().docId;
    const int pageCount = openRes.value().pageCount;

    QVector<int> pages = opts.zeroBasedPages;
    if (pages.isEmpty()) {
        pages.reserve(pageCount);
        for (int i = 0; i < pageCount; ++i) {
            pages.append(i);
        }
    }

    const int dpi = std::clamp(opts.dpi, 72, 600);
    const double scale = static_cast<double>(dpi) / 72.0;
    const int quality = std::clamp(opts.jpegQuality, 10, 100);
    const QString prefix = opts.filenamePrefix.trimmed().isEmpty()
        ? QFileInfo(opts.inputPath).completeBaseName()
        : opts.filenamePrefix.trimmed();
    const bool isJpg = (opts.format == ExportImageFormat::Jpg);
    const QString ext = isJpg ? QStringLiteral("jpg") : QStringLiteral("png");
    const int total = static_cast<int>(pages.size());

    PdfImageExportResult result;
    for (int i = 0; i < total; ++i) {
        if (isCancelled(cancelFlag)) {
            result.cancelled = true;
            break;
        }
        const int pageIdx = pages[i];
        if (pageIdx < 0 || pageIdx >= pageCount) {
            ++result.skippedCount;
            if (onProgress) onProgress(i + 1, total);
            continue;
        }

        auto renderRes = engine.renderPage(docId, pageIdx, scale, ReadingMode::Light);
        if (renderRes.isErr() || renderRes.value().isNull()) {
            ++result.skippedCount;
            if (onProgress) onProgress(i + 1, total);
            continue;
        }

        QImage img = std::move(renderRes).value();
        if (isJpg) {
            img = img.convertToFormat(QImage::Format_RGB888);
        }

        const QString fileName = QString("%1_page_%2.%3")
                                     .arg(prefix)
                                     .arg(pageIdx + 1, 3, 10, QLatin1Char('0'))
                                     .arg(ext);
        const QString outPath = outDir.filePath(fileName);
        const bool ok = isJpg ? img.save(outPath, "JPG", quality) : img.save(outPath, "PNG");
        if (ok) {
            result.outputFiles.append(outPath);
        } else {
            ++result.skippedCount;
        }
        if (onProgress) onProgress(i + 1, total);
    }

    engine.closeDocument(docId);
    return Result<PdfImageExportResult>::ok(std::move(result));
}

Result<PdfImageExportResult> PdfImageExporter::extractEmbeddedImages(
    const QString& inputPath,
    const QString& outputDir,
    const QString& filenamePrefix,
    std::atomic<bool>* cancelFlag,
    std::function<void(int done, int total)> onProgress) {
    auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) {
        return Result<PdfImageExportResult>::err(inCheck.error().code, inCheck.error().message);
    }
    if (outputDir.trimmed().isEmpty()) {
        return Result<PdfImageExportResult>::err("INVALID_OUTPUT", "Please choose a valid output folder.");
    }
    QDir outDir(outputDir);
    if (!outDir.exists() && !outDir.mkpath(".")) {
        return Result<PdfImageExportResult>::err("MKDIR_FAILED", "Could not create the output folder.");
    }

    QVector<QPDFObjectHandle> imageStreams;
    QPDF pdf;
    try {
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        std::set<QPDFObjGen> seenForms;
        std::set<QPDFObjGen> seenImages;
        for (auto& page : helper.getAllPages()) {
            QPDFObjectHandle pageObj = page.getObjectHandle();
            if (pageObj.hasKey("/Resources")) {
                collectImageXObjects(pageObj.getKey("/Resources"), seenForms, seenImages, imageStreams);
            }
        }
    } catch (const std::exception& ex) {
        return Result<PdfImageExportResult>::err("QPDF_ERROR", QString::fromUtf8(ex.what()));
    }

    const QString prefix = filenamePrefix.trimmed().isEmpty()
        ? QFileInfo(inputPath).completeBaseName()
        : filenamePrefix.trimmed();
    const int total = static_cast<int>(imageStreams.size());
    PdfImageExportResult result;

    for (int i = 0; i < total; ++i) {
        if (isCancelled(cancelFlag)) {
            result.cancelled = true;
            break;
        }
        QPDFObjectHandle stream = imageStreams[i];
        bool saved = false;
        QString outPath;

        if (streamIsPureDct(stream)) {
            try {
                auto rawBuf = stream.getRawStreamData();
                if (rawBuf && rawBuf->getSize() > 0) {
                    outPath = outDir.filePath(QString("%1_img_%2.jpg").arg(prefix).arg(i + 1, 3, 10, QLatin1Char('0')));
                    QFile f(outPath);
                    if (f.open(QIODevice::WriteOnly)) {
                        const qint64 written = f.write(reinterpret_cast<const char*>(rawBuf->getBuffer()),
                                                       static_cast<qint64>(rawBuf->getSize()));
                        f.close();
                        saved = (written == static_cast<qint64>(rawBuf->getSize()));
                    }
                }
            } catch (...) {
                saved = false;
            }
        } else {
            outPath = outDir.filePath(QString("%1_img_%2.png").arg(prefix).arg(i + 1, 3, 10, QLatin1Char('0')));
            saved = saveDecodedImageStreamAsPng(stream, outPath);
        }

        if (saved) {
            result.outputFiles.append(outPath);
        } else {
            if (!outPath.isEmpty()) {
                QFile::remove(outPath);
            }
            ++result.skippedCount;
        }
        if (onProgress) onProgress(i + 1, total);
    }

    return Result<PdfImageExportResult>::ok(std::move(result));
}

} // namespace pdfstudio
