#include "engines/ocr/OcrEngine.hpp"
#include "core/FileSafety.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <algorithm>
#include <cmath>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFPageObjectHelper.hh>
#include <qpdf/QPDFWriter.hh>

#ifdef PDFSTUDIO_HAS_WINRT_OCR
#include <unknwn.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>
#endif

namespace pdfstudio {

namespace {

QByteArray escapePdfWinAnsi(const QString& text) {
    // Map common Unicode punctuation cleanly into WinAnsi/Latin-1 bytes for invisible OCR layer
    QByteArray out;
    out.reserve(text.size() + 8);
    for (QChar ch : text) {
        char c = '?';
        const ushort u = ch.unicode();
        if (u >= 0x20 && u <= 0xFF) {
            c = static_cast<char>(u);
        } else if (u == 0x2018 || u == 0x2019) {
            c = '\'';
        } else if (u == 0x201C || u == 0x201D) {
            c = '"';
        } else if (u == 0x2013 || u == 0x2014) {
            c = '-';
        } else if (u == 0x00A0) {
            c = ' ';
        }
        if (c == '\\' || c == '(' || c == ')') {
            out.append('\\');
        }
        out.append(c);
    }
    return out;
}

double estimateWordWidthEm(const QString& text) {
    double units = 0.0;
    for (QChar ch : text) {
        const ushort u = ch.unicode();
        if (u == 'i' || u == 'l' || u == 'I' || u == '!' || u == '.' || u == ',' || u == ':' || u == ';') {
            units += 0.27;
        } else if (u == 'j' || u == 'f' || u == 't' || u == 'r' || u == ' ' || u == '-') {
            units += 0.33;
        } else if (u == 'm' || u == 'w' || u == 'M' || u == 'W') {
            units += 0.80;
        } else if (ch.isUpper()) {
            units += 0.66;
        } else if (ch.isDigit()) {
            units += 0.56;
        } else {
            units += 0.52;
        }
    }
    return std::max(0.25, units);
}

void appendOcrLayerToPage(QPDF& pdf, QPDFObjectHandle& pageObj, const QByteArray& streamBytes) {
    if (streamBytes.isEmpty()) return;

    auto res = (pageObj.hasKey("/Resources") && pageObj.getKey("/Resources").isDictionary())
        ? pageObj.getKey("/Resources")
        : QPDFObjectHandle::newDictionary();
    auto fonts = (res.hasKey("/Font") && res.getKey("/Font").isDictionary())
        ? res.getKey("/Font")
        : QPDFObjectHandle::newDictionary();
    if (!fonts.hasKey("/PdfStudioOcr")) {
        auto helv = QPDFObjectHandle::newDictionary();
        helv.replaceKey("/Type", QPDFObjectHandle::newName("/Font"));
        helv.replaceKey("/Subtype", QPDFObjectHandle::newName("/Type1"));
        helv.replaceKey("/BaseFont", QPDFObjectHandle::newName("/Helvetica"));
        helv.replaceKey("/Encoding", QPDFObjectHandle::newName("/WinAnsiEncoding"));
        fonts.replaceKey("/PdfStudioOcr", pdf.makeIndirectObject(helv));
    }
    res.replaceKey("/Font", fonts);
    pageObj.replaceKey("/Resources", res);

    auto newStream = pdf.makeIndirectObject(QPDFObjectHandle::newStream(&pdf, streamBytes.toStdString()));
    auto qStream = pdf.makeIndirectObject(QPDFObjectHandle::newStream(&pdf, "q\n"));
    auto QStream = pdf.makeIndirectObject(QPDFObjectHandle::newStream(&pdf, "\nQ\n"));

    auto contentsArr = QPDFObjectHandle::newArray();
    contentsArr.appendItem(qStream);
    if (pageObj.hasKey("/Contents")) {
        auto existing = pageObj.getKey("/Contents");
        if (existing.isArray()) {
            for (int i = 0; i < existing.getArrayNItems(); ++i) {
                contentsArr.appendItem(existing.getArrayItem(i));
            }
        } else if (existing.isStream()) {
            contentsArr.appendItem(existing);
        }
    }
    contentsArr.appendItem(QStream);
    contentsArr.appendItem(newStream);
    pageObj.replaceKey("/Contents", contentsArr);
}

#ifdef PDFSTUDIO_HAS_WINRT_OCR
struct ComApartmentGuard {
    bool initialized = false;
    ComApartmentGuard() {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            initialized = true;
        } catch (const winrt::hresult_error&) {
            // Thread may already be initialized in another apartment mode; OCR calls still work.
        }
    }
    ~ComApartmentGuard() = default;
};

winrt::Windows::Media::Ocr::OcrEngine createWinRtOcrEngine(const QString& languageTag) {
    using winrt::Windows::Globalization::Language;
    using winrt::Windows::Media::Ocr::OcrEngine;

    if (!languageTag.trimmed().isEmpty()) {
        try {
            Language lang(winrt::hstring(languageTag.trimmed().toStdWString()));
            if (OcrEngine::IsLanguageSupported(lang)) {
                auto engine = OcrEngine::TryCreateFromLanguage(lang);
                if (engine) return engine;
            }
        } catch (...) {
        }
    }
    auto fallback = OcrEngine::TryCreateFromUserProfileLanguages();
    if (fallback) return fallback;

    auto langs = OcrEngine::AvailableRecognizerLanguages();
    if (langs.Size() > 0) {
        return OcrEngine::TryCreateFromLanguage(langs.GetAt(0));
    }
    return nullptr;
}
#endif

} // namespace

bool OcrEngine::isAvailable() {
#ifdef PDFSTUDIO_HAS_WINRT_OCR
    try {
        ComApartmentGuard guard;
        auto langs = winrt::Windows::Media::Ocr::OcrEngine::AvailableRecognizerLanguages();
        return langs.Size() > 0;
    } catch (...) {
        return false;
    }
#else
    return false;
#endif
}

QVector<OcrLanguage> OcrEngine::availableLanguages() {
    QVector<OcrLanguage> out;
#ifdef PDFSTUDIO_HAS_WINRT_OCR
    try {
        ComApartmentGuard guard;
        auto langs = winrt::Windows::Media::Ocr::OcrEngine::AvailableRecognizerLanguages();
        for (const auto& lang : langs) {
            OcrLanguage item;
            item.tag = QString::fromStdWString(std::wstring(lang.LanguageTag()));
            item.displayName = QString::fromStdWString(std::wstring(lang.DisplayName()));
            out.append(item);
        }
    } catch (...) {
    }
#endif
    return out;
}

Result<OcrPageResult> OcrEngine::recognizeImage(const QImage& image, const QString& languageTag) {
#ifdef PDFSTUDIO_HAS_WINRT_OCR
    if (image.isNull()) {
        return Result<OcrPageResult>::err("OCR_EMPTY_IMAGE", "Cannot run OCR on an empty image.");
    }

    try {
        ComApartmentGuard guard;
        auto engine = createWinRtOcrEngine(languageTag);
        if (!engine) {
            return Result<OcrPageResult>::err(
                "OCR_NO_LANGUAGE",
                "No Windows OCR language pack is installed. Add a language in Windows Settings → Time & Language.");
        }

        // Clamp extremely large images to Windows OCR max dimension to avoid errors & high RAM usage
        const uint32_t maxDim = winrt::Windows::Media::Ocr::OcrEngine::MaxImageDimension();
        QImage work = image;
        if (static_cast<uint32_t>(work.width()) > maxDim || static_cast<uint32_t>(work.height()) > maxDim) {
            work = work.scaled(static_cast<int>(maxDim), static_cast<int>(maxDim),
                               Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }

        // Little-endian Format_ARGB32 matches WinRT Bgra8 directly (zero channel swap!)
        if (work.format() != QImage::Format_ARGB32_Premultiplied && work.format() != QImage::Format_ARGB32) {
            work = work.convertToFormat(QImage::Format_ARGB32);
        }

        const int w = work.width();
        const int h = work.height();
        const size_t rowBytes = static_cast<size_t>(w) * 4;
        std::vector<uint8_t> packed(rowBytes * static_cast<size_t>(h));
        for (int y = 0; y < h; ++y) {
            std::memcpy(packed.data() + static_cast<size_t>(y) * rowBytes, work.constScanLine(y), rowBytes);
        }

        winrt::Windows::Storage::Streams::DataWriter writer;
        writer.WriteBytes(winrt::array_view<const uint8_t>(packed.data(), packed.data() + packed.size()));
        auto buffer = writer.DetachBuffer();

        auto alphaMode = (work.format() == QImage::Format_ARGB32_Premultiplied)
            ? winrt::Windows::Graphics::Imaging::BitmapAlphaMode::Premultiplied
            : winrt::Windows::Graphics::Imaging::BitmapAlphaMode::Ignore;

        auto bitmap = winrt::Windows::Graphics::Imaging::SoftwareBitmap::CreateCopyFromBuffer(
            buffer,
            winrt::Windows::Graphics::Imaging::BitmapPixelFormat::Bgra8,
            w, h, alphaMode);

        auto ocrResult = engine.RecognizeAsync(bitmap).get();

        OcrPageResult out;
        out.imageWidth = w;
        out.imageHeight = h;

        QStringList lineTexts;
        for (const auto& line : ocrResult.Lines()) {
            const QString lt = QString::fromStdWString(std::wstring(line.Text())).trimmed();
            if (!lt.isEmpty()) lineTexts.append(lt);
            QRectF lineUnion;
            for (const auto& word : line.Words()) {
                const auto r = word.BoundingRect();
                OcrWord ow;
                ow.text = QString::fromStdWString(std::wstring(word.Text()));
                ow.rectPx = QRectF(r.X, r.Y, r.Width, r.Height);
                if (!ow.text.isEmpty() && ow.rectPx.width() > 0 && ow.rectPx.height() > 0) {
                    out.words.append(ow);
                    lineUnion = lineUnion.isNull() ? ow.rectPx : lineUnion.united(ow.rectPx);
                }
            }
            if (!lt.isEmpty() && !lineUnion.isNull() && lineUnion.width() > 0 && lineUnion.height() > 0) {
                out.lines.append(OcrLine{lt, lineUnion});
            }
        }
        out.fullText = lineTexts.join('\n');
        return Result<OcrPageResult>::ok(std::move(out));
    } catch (const winrt::hresult_error& ex) {
        return Result<OcrPageResult>::err(
            "OCR_FAILED",
            QString::fromStdWString(std::wstring(ex.message())));
    } catch (const std::exception& ex) {
        return Result<OcrPageResult>::err("OCR_FAILED", QString::fromUtf8(ex.what()));
    }
#else
    Q_UNUSED(image);
    Q_UNUSED(languageTag);
    return Result<OcrPageResult>::err(
        "OCR_UNSUPPORTED",
        "Offline OCR requires Windows 10/11 (64-bit).");
#endif
}

Result<int> OcrEngine::createSearchablePdf(
    const QString& inputPdfPath,
    const QString& outputPdfPath,
    const OcrOptions& options,
    const std::function<void(int done, int total, const QString& status)>& onProgress,
    std::atomic_bool* cancelFlag,
    bool allowInPlace) {
    if (!isAvailable()) {
        return Result<int>::err(
            "OCR_UNSUPPORTED",
            "Offline OCR is unavailable on this system (requires Windows 10/11 64-bit with an installed language pack).");
    }
    const auto inCheck = FileSafety::validateInputPdfPath(inputPdfPath);
    if (inCheck.isErr()) return Result<int>::err(inCheck.error());
    const QStringList protectedSources = allowInPlace ? QStringList{} : QStringList{inputPdfPath};
    const auto outCheck = FileSafety::validateOutputPath(outputPdfPath, protectedSources, true);
    if (outCheck.isErr()) return Result<int>::err(outCheck.error());

    PdfiumEngine renderEngine;
    auto openRes = renderEngine.openDocument(inputPdfPath);
    if (openRes.isErr()) return Result<int>::err(openRes.error());
    const uint64_t docId = openRes.value().docId;
    const int pageCount = openRes.value().pageCount;

    QVector<int> targets = options.pageIndices;
    if (targets.isEmpty()) {
        targets.reserve(pageCount);
        for (int i = 0; i < pageCount; ++i) targets.append(i);
    }

    const double dpi = std::clamp(options.renderDpi, 100.0, 350.0);
    const double renderScale = dpi / 72.0;

    // 1. Run OCR on each requested page (off UI thread)
    QVector<QPair<int, OcrPageResult>> pageResults;
    pageResults.reserve(targets.size());
    int totalWords = 0;

    for (int i = 0; i < targets.size(); ++i) {
        if (cancelFlag && cancelFlag->load()) {
            renderEngine.closeDocument(docId);
            return Result<int>::err("CANCELLED", "OCR cancelled.");
        }
        const int pageIdx = targets[i];
        if (pageIdx < 0 || pageIdx >= pageCount) continue;

        if (onProgress) {
            onProgress(i, static_cast<int>(targets.size()),
                       QString("Recognizing page %1 (%2 of %3)…")
                           .arg(pageIdx + 1).arg(i + 1).arg(targets.size()));
        }

        auto imgRes = renderEngine.renderPage(docId, pageIdx, renderScale, ReadingMode::Light);
        if (imgRes.isErr()) {
            renderEngine.closeDocument(docId);
            return Result<int>::err(imgRes.error());
        }
        auto ocrRes = recognizeImage(imgRes.value(), options.languageTag);
        if (ocrRes.isErr()) {
            renderEngine.closeDocument(docId);
            return Result<int>::err(ocrRes.error());
        }
        totalWords += static_cast<int>(ocrRes.value().words.size());
        pageResults.append({pageIdx, std::move(ocrRes.value())});
    }
    renderEngine.closeDocument(docId);

    // 2. Embed invisible searchable text layer (3 Tr) losslessly via QPDF
    const QString tempPath = FileSafety::createTempSiblingPath(outputPdfPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPdfPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        auto pages = helper.getAllPages();

        for (const auto& [pageIdx, ocr] : pageResults) {
            if (ocr.words.isEmpty() || ocr.imageWidth <= 0 || ocr.imageHeight <= 0) continue;
            if (pageIdx < 0 || static_cast<size_t>(pageIdx) >= pages.size()) continue;

            auto pageHelper = pages[static_cast<size_t>(pageIdx)];
            auto mb = pageHelper.getMediaBox();
            double llx = 0.0, lly = 0.0, boxW = 612.0, boxH = 792.0;
            if (mb.isRectangle()) {
                const auto rect = mb.getArrayAsRectangle();
                llx = rect.llx;
                lly = rect.lly;
                if (rect.urx - rect.llx > 10.0) boxW = rect.urx - rect.llx;
                if (rect.ury - rect.lly > 10.0) boxH = rect.ury - rect.lly;
            }

            const double sx = boxW / static_cast<double>(ocr.imageWidth);
            const double sy = boxH / static_cast<double>(ocr.imageHeight);

            QByteArray stream;
            stream.reserve(std::max<int>(1, static_cast<int>(ocr.words.size())) * 64);
            stream.append("q\nBT\n3 Tr\n"); // 3 Tr = invisible (selectable & searchable!)

            // Word-level invisible text runs snap accurately to scanned words across all fonts
            for (const auto& w : ocr.words) {
                const double xPt = llx + w.rectPx.left() * sx;
                const double hPt = std::max(4.0, w.rectPx.height() * sy);
                const double wPt = std::max(4.0, w.rectPx.width() * sx);
                const double yPt = lly + boxH - (w.rectPx.bottom() * sy) + hPt * 0.16;

                const double fontSize = hPt * 0.92;
                const double naturalW = estimateWordWidthEm(w.text) * fontSize;
                const double tz = std::clamp((wPt / std::max(0.5, naturalW)) * 100.0, 25.0, 400.0);

                stream.append("/PdfStudioOcr ");
                stream.append(QByteArray::number(fontSize, 'f', 2));
                stream.append(" Tf ");
                stream.append(QByteArray::number(tz, 'f', 1));
                stream.append(" Tz 1 0 0 1 ");
                stream.append(QByteArray::number(xPt, 'f', 2));
                stream.append(' ');
                stream.append(QByteArray::number(yPt, 'f', 2));
                stream.append(" Tm (");
                stream.append(escapePdfWinAnsi(w.text));
                stream.append(") Tj\n");
            }
            stream.append("ET\nQ\n");

            QPDFObjectHandle pageObj = pageHelper.getObjectHandle();
            appendOcrLayerToPage(pdf, pageObj, stream);
        }

        if (onProgress) {
            onProgress(static_cast<int>(targets.size()), static_cast<int>(targets.size()),
                       "Saving searchable PDF…");
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<int>::err("OCR_SAVE_FAILED", QString::fromUtf8(ex.what()));
    }

    auto rep = FileSafety::atomicReplace(tempPath, outputPdfPath);
    if (rep.isErr()) return Result<int>::err(rep.error());
    return Result<int>::ok(totalWords);
}

Result<QString> OcrEngine::extractText(
    const QString& inputPath,
    const QString& outputTxtPath,
    const OcrOptions& options,
    const std::function<void(int done, int total, const QString& status)>& onProgress,
    std::atomic_bool* cancelFlag) {
    if (!isAvailable()) {
        return Result<QString>::err(
            "OCR_UNSUPPORTED",
            "Offline OCR is unavailable on this system (requires Windows 10/11 64-bit with an installed language pack).");
    }

    const QFileInfo fi(inputPath);
    if (!fi.exists() || !fi.isFile()) {
        return Result<QString>::err("FILE_NOT_FOUND", "Input file does not exist.");
    }

    QString combined;
    const QString ext = fi.suffix().toLower();
    if (ext == "pdf") {
        PdfiumEngine renderEngine;
        auto openRes = renderEngine.openDocument(inputPath);
        if (openRes.isErr()) return Result<QString>::err(openRes.error());
        const uint64_t docId = openRes.value().docId;
        const int pageCount = openRes.value().pageCount;

        QVector<int> targets = options.pageIndices;
        if (targets.isEmpty()) {
            targets.reserve(pageCount);
            for (int i = 0; i < pageCount; ++i) targets.append(i);
        }

        const double dpi = std::clamp(options.renderDpi, 100.0, 350.0);
        const double renderScale = dpi / 72.0;

        QStringList sections;
        for (int i = 0; i < targets.size(); ++i) {
            if (cancelFlag && cancelFlag->load()) {
                renderEngine.closeDocument(docId);
                return Result<QString>::err("CANCELLED", "OCR cancelled.");
            }
            const int pageIdx = targets[i];
            if (pageIdx < 0 || pageIdx >= pageCount) continue;

            if (onProgress) {
                onProgress(i, static_cast<int>(targets.size()),
                           QString("Recognizing page %1 (%2 of %3)…")
                               .arg(pageIdx + 1).arg(i + 1).arg(targets.size()));
            }
            auto imgRes = renderEngine.renderPage(docId, pageIdx, renderScale, ReadingMode::Light);
            if (imgRes.isErr()) {
                renderEngine.closeDocument(docId);
                return Result<QString>::err(imgRes.error());
            }
            auto ocrRes = recognizeImage(imgRes.value(), options.languageTag);
            if (ocrRes.isErr()) {
                renderEngine.closeDocument(docId);
                return Result<QString>::err(ocrRes.error());
            }
            if (targets.size() > 1) {
                sections.append(QString("--- Page %1 ---\n%2").arg(pageIdx + 1).arg(ocrRes.value().fullText));
            } else {
                sections.append(ocrRes.value().fullText);
            }
        }
        renderEngine.closeDocument(docId);
        combined = sections.join("\n\n");
    } else {
        QImage img(inputPath);
        if (img.isNull()) {
            return Result<QString>::err("IMAGE_LOAD_FAILED", "Could not load the selected image.");
        }
        if (onProgress) onProgress(0, 1, "Recognizing text from image…");
        auto ocrRes = recognizeImage(img, options.languageTag);
        if (ocrRes.isErr()) return Result<QString>::err(ocrRes.error());
        combined = ocrRes.value().fullText;
    }

    if (!outputTxtPath.trimmed().isEmpty()) {
        QFile out(outputTxtPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            return Result<QString>::err("WRITE_FAILED", "Could not write output text file.");
        }
        QTextStream ts(&out);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        ts.setEncoding(QStringConverter::Utf8);
#else
        ts.setCodec("UTF-8");
#endif
        ts << combined;
        out.close();
    }

    if (onProgress) onProgress(1, 1, "Done");
    return Result<QString>::ok(combined);
}

} // namespace pdfstudio
