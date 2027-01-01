#include "engines/pdf/PdfFormEngine.hpp"
#include "core/FileSafety.hpp"

#include <QByteArray>
#include <QFile>
#include <QMap>
#include <QSet>
#include <algorithm>
#include <qpdf/Buffer.hh>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>
#include <set>

namespace pdfstudio {

namespace {

constexpr int kBtnFlagReadOnly = (1 << 0);
constexpr int kTxFlagMultiline = (1 << 12);
constexpr int kBtnFlagRadio = (1 << 15);
constexpr int kBtnFlagPushbutton = (1 << 16);

QString pdfStringToQString(QPDFObjectHandle obj) {
    if (!obj.isString()) return {};
    return QString::fromStdString(obj.getUTF8Value());
}

QString escapePdfLiteral(const QString& text) {
    QByteArray out;
    const QByteArray latin = text.toLatin1();
    for (char c : latin) {
        if (c == '\\' || c == '(' || c == ')') {
            out.append('\\');
        }
        out.append(c);
    }
    return QString::fromLatin1(out);
}

QRectF parsePdfRect(QPDFObjectHandle rectObj) {
    if (!rectObj.isArray() || rectObj.getArrayNItems() != 4) return {};
    const double x0 = rectObj.getArrayItem(0).getNumericValue();
    const double y0 = rectObj.getArrayItem(1).getNumericValue();
    const double x1 = rectObj.getArrayItem(2).getNumericValue();
    const double y1 = rectObj.getArrayItem(3).getNumericValue();
    const double left = std::min(x0, x1);
    const double bottom = std::min(y0, y1);
    return QRectF(left, bottom, std::abs(x1 - x0), std::abs(y1 - y0));
}

QString inheritedKeyName(QPDFObjectHandle field, const std::string& key) {
    QPDFObjectHandle cur = field;
    int guard = 0;
    while (cur.isDictionary() && guard++ < 16) {
        if (cur.hasKey(key) && cur.getKey(key).isName()) {
            return QString::fromStdString(cur.getKey(key).getName());
        }
        if (cur.hasKey("/Parent")) cur = cur.getKey("/Parent");
        else break;
    }
    return {};
}

long long inheritedFlags(QPDFObjectHandle field) {
    QPDFObjectHandle cur = field;
    int guard = 0;
    while (cur.isDictionary() && guard++ < 16) {
        if (cur.hasKey("/Ff") && cur.getKey("/Ff").isInteger()) {
            return cur.getKey("/Ff").getIntValue();
        }
        if (cur.hasKey("/Parent")) cur = cur.getKey("/Parent");
        else break;
    }
    return 0;
}

QPDFObjectHandle inheritedKeyObj(QPDFObjectHandle field, const std::string& key) {
    QPDFObjectHandle cur = field;
    int guard = 0;
    while (cur.isDictionary() && guard++ < 16) {
        if (cur.hasKey(key)) return cur.getKey(key);
        if (cur.hasKey("/Parent")) cur = cur.getKey("/Parent");
        else break;
    }
    return QPDFObjectHandle::newNull();
}

QString fullFieldName(QPDFObjectHandle field) {
    QStringList parts;
    QPDFObjectHandle cur = field;
    int guard = 0;
    while (cur.isDictionary() && guard++ < 16) {
        if (cur.hasKey("/T") && cur.getKey("/T").isString()) {
            parts.prepend(pdfStringToQString(cur.getKey("/T")));
        }
        if (cur.hasKey("/Parent")) cur = cur.getKey("/Parent");
        else break;
    }
    return parts.join('.');
}

QStringList extractChoiceOptions(QPDFObjectHandle optObj) {
    QStringList out;
    if (!optObj.isArray()) return out;
    const int n = optObj.getArrayNItems();
    for (int i = 0; i < n; ++i) {
        auto item = optObj.getArrayItem(i);
        if (item.isString()) {
            out.append(pdfStringToQString(item));
        } else if (item.isArray() && item.getArrayNItems() >= 2 && item.getArrayItem(1).isString()) {
            out.append(pdfStringToQString(item.getArrayItem(1)));
        }
    }
    return out;
}

QString checkboxOnName(QPDFObjectHandle widget) {
    if (widget.hasKey("/AP") && widget.getKey("/AP").isDictionary()) {
        auto ap = widget.getKey("/AP");
        if (ap.hasKey("/N") && ap.getKey("/N").isDictionary()) {
            for (const auto& k : ap.getKey("/N").getKeys()) {
                if (k != "/Off") {
                    return QString::fromStdString(k);
                }
            }
        }
    }
    return QStringLiteral("/Yes");
}

QPDFObjectHandle makeFormXObject(QPDF& pdf, const QRectF& rect, const QByteArray& contentStream) {
    auto dict = QPDFObjectHandle::newDictionary();
    dict.replaceKey("/Type", QPDFObjectHandle::newName("/XObject"));
    dict.replaceKey("/Subtype", QPDFObjectHandle::newName("/Form"));
    dict.replaceKey("/BBox", QPDFObjectHandle::parse(
                                 QString("[0 0 %1 %2]")
                                     .arg(rect.width(), 0, 'f', 2)
                                     .arg(rect.height(), 0, 'f', 2)
                                     .toStdString()));
    auto res = QPDFObjectHandle::newDictionary();
    auto fonts = QPDFObjectHandle::newDictionary();
    auto helv = QPDFObjectHandle::newDictionary();
    helv.replaceKey("/Type", QPDFObjectHandle::newName("/Font"));
    helv.replaceKey("/Subtype", QPDFObjectHandle::newName("/Type1"));
    helv.replaceKey("/BaseFont", QPDFObjectHandle::newName("/Helvetica"));
    fonts.replaceKey("/Helv", pdf.makeIndirectObject(helv));
    res.replaceKey("/Font", fonts);
    dict.replaceKey("/Resources", res);

    auto stream = QPDFObjectHandle::newStream(&pdf, contentStream.toStdString());
    stream.replaceDict(dict);
    return pdf.makeIndirectObject(stream);
}

QByteArray buildTextApStream(const QRectF& rect, const QString& value, bool multiline) {
    const double h = std::max(8.0, rect.height());
    const double fontSize = multiline ? 10.0 : std::clamp(h * 0.56, 7.0, 12.0);
    const double yBase = multiline ? (h - fontSize - 3.0) : ((h - fontSize) * 0.5 + 1.5);

    QByteArray s;
    s += "q\n";
    s += "1 1 1 rg 0 0 ";
    s += QByteArray::number(rect.width(), 'f', 2) + " " + QByteArray::number(h, 'f', 2) + " re f\n";
    s += "0 0 0 rg\n";
    if (!value.isEmpty()) {
        const QStringList lines = multiline ? value.split('\n') : QStringList{value};
        s += "BT\n/Helv " + QByteArray::number(fontSize, 'f', 2) + " Tf\n";
        double y = yBase;
        for (const QString& ln : lines) {
            if (y < 1.0) break;
            s += "1 0 0 1 3.0 " + QByteArray::number(y, 'f', 2) + " Tm ";
            s += "(" + escapePdfLiteral(ln).toLatin1() + ") Tj\n";
            y -= (fontSize * 1.25);
        }
        s += "ET\n";
    }
    s += "Q\n";
    return s;
}

QByteArray buildCheckboxApStream(const QRectF& rect, bool checked) {
    const double w = std::max(6.0, rect.width());
    const double h = std::max(6.0, rect.height());
    QByteArray s;
    s += "q\n";
    s += "1 1 1 rg 0 0 " + QByteArray::number(w, 'f', 2) + " " + QByteArray::number(h, 'f', 2) + " re f\n";
    s += "0.25 0.25 0.25 RG 0.8 w 0.5 0.5 "
         + QByteArray::number(w - 1.0, 'f', 2) + " " + QByteArray::number(h - 1.0, 'f', 2) + " re S\n";
    if (checked) {
        s += "0.08 0.28 0.65 RG 1.8 w 1 J 1 j\n";
        s += QByteArray::number(w * 0.22, 'f', 2) + " " + QByteArray::number(h * 0.48, 'f', 2) + " m "
             + QByteArray::number(w * 0.42, 'f', 2) + " " + QByteArray::number(h * 0.24, 'f', 2) + " l "
             + QByteArray::number(w * 0.80, 'f', 2) + " " + QByteArray::number(h * 0.76, 'f', 2) + " l S\n";
    }
    s += "Q\n";
    return s;
}

void collectFieldWidgets(QPDFObjectHandle pageObj,
                         int pageIndex,
                         QVector<FormFieldInfo>& outFields,
                         QSet<QString>& seenIds) {
    if (!pageObj.hasKey("/Annots") || !pageObj.getKey("/Annots").isArray()) return;
    auto annots = pageObj.getKey("/Annots");
    const int n = annots.getArrayNItems();
    for (int i = 0; i < n; ++i) {
        auto w = annots.getArrayItem(i);
        if (!w.isDictionary()) continue;
        if (!w.hasKey("/Subtype") || !w.getKey("/Subtype").isName()) continue;
        if (w.getKey("/Subtype").getName() != "/Widget") continue;

        const QString ft = inheritedKeyName(w, "/FT");
        const long long ff = inheritedFlags(w);
        if (ft == "/Btn" && (ff & kBtnFlagPushbutton)) continue;

        FormFieldInfo info;
        info.id = fullFieldName(w);
        if (info.id.isEmpty()) {
            info.id = QString("field_p%1_%2").arg(pageIndex + 1).arg(i + 1);
        }
        // Keep unique ID per widget if radio buttons share a parent field name
        QString uniqueId = info.id;
        int dup = 2;
        while (seenIds.contains(uniqueId)) {
            uniqueId = QString("%1#%2").arg(info.id).arg(dup++);
        }
        info.id = uniqueId;
        seenIds.insert(info.id);

        auto tu = inheritedKeyObj(w, "/TU");
        if (tu.isString() && !pdfStringToQString(tu).trimmed().isEmpty()) {
            info.displayName = pdfStringToQString(tu).trimmed();
        } else {
            auto leaf = inheritedKeyObj(w, "/T");
            info.displayName = leaf.isString() ? pdfStringToQString(leaf) : info.id;
        }

        info.pageIndex = pageIndex;
        info.rectPdf = w.hasKey("/Rect") ? parsePdfRect(w.getKey("/Rect")) : QRectF();
        info.readOnly = (ff & kBtnFlagReadOnly) != 0;

        auto vObj = inheritedKeyObj(w, "/V");
        if (ft == "/Tx") {
            info.type = FormFieldType::Text;
            info.multiline = (ff & kTxFlagMultiline) != 0;
            info.value = vObj.isString() ? pdfStringToQString(vObj) : QString();
        } else if (ft == "/Btn") {
            if (ff & kBtnFlagRadio) {
                info.type = FormFieldType::Radio;
                info.value = vObj.isName() ? QString::fromStdString(vObj.getName()).mid(1) : QString();
            } else {
                info.type = FormFieldType::Checkbox;
                const bool checked = (w.hasKey("/AS") && w.getKey("/AS").isName() && w.getKey("/AS").getName() != "/Off")
                                     || (vObj.isName() && vObj.getName() != "/Off");
                info.value = checked ? QStringLiteral("Yes") : QStringLiteral("Off");
            }
        } else if (ft == "/Ch") {
            info.type = FormFieldType::Choice;
            info.options = extractChoiceOptions(inheritedKeyObj(w, "/Opt"));
            info.value = vObj.isString() ? pdfStringToQString(vObj) : QString();
        } else {
            info.type = FormFieldType::Unknown;
            info.value = vObj.isString() ? pdfStringToQString(vObj) : QString();
        }

        outFields.append(std::move(info));
    }
}

void appendContentToPage(QPDF& pdf, QPDFObjectHandle pageObj, const QByteArray& cmd) {
    auto newStream = QPDFObjectHandle::newStream(&pdf, cmd.toStdString());
    auto newRef = pdf.makeIndirectObject(newStream);

    if (!pageObj.hasKey("/Contents")) {
        pageObj.replaceKey("/Contents", newRef);
        return;
    }
    auto cur = pageObj.getKey("/Contents");
    if (cur.isArray()) {
        cur.appendItem(newRef);
    } else {
        auto arr = QPDFObjectHandle::newArray();
        arr.appendItem(cur);
        arr.appendItem(newRef);
        pageObj.replaceKey("/Contents", arr);
    }
}

} // namespace

Result<QVector<FormFieldInfo>> PdfFormEngine::readFormFields(const QString& inputPath) {
    const auto check = FileSafety::validateInputPdfPath(inputPath);
    if (check.isErr()) {
        return Result<QVector<FormFieldInfo>>::err(check.error());
    }

    QVector<FormFieldInfo> fields;
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        const auto pages = helper.getAllPages();
        QSet<QString> seenIds;
        for (size_t i = 0; i < pages.size(); ++i) {
            collectFieldWidgets(pages[i].getObjectHandle(), static_cast<int>(i), fields, seenIds);
        }
    } catch (const std::exception& ex) {
        return Result<QVector<FormFieldInfo>>::err("FORM_READ_FAILED", QString::fromUtf8(ex.what()));
    }
    return Result<QVector<FormFieldInfo>>::ok(std::move(fields));
}

Result<void> PdfFormEngine::writeFormFields(const QString& inputPath,
                                            const QString& outputPath,
                                            const QVector<FormFieldInfo>& fields,
                                            bool flatten,
                                            bool allowInPlace) {
    const auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    const QStringList protectedSources = allowInPlace ? QStringList{} : QStringList{inputPath};
    const auto outCheck = FileSafety::validateOutputPath(outputPath, protectedSources, true);
    if (outCheck.isErr()) return outCheck;

    QMap<QString, FormFieldInfo> byId;
    for (const auto& f : fields) {
        byId.insert(f.id, f);
    }

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        const auto pages = helper.getAllPages();

        QSet<QString> seenIds;
        for (size_t pIdx = 0; pIdx < pages.size(); ++pIdx) {
            QPDFObjectHandle pageObj = pages[pIdx].getObjectHandle();
            if (!pageObj.hasKey("/Annots") || !pageObj.getKey("/Annots").isArray()) continue;
            auto annots = pageObj.getKey("/Annots");
            auto keepAnnots = QPDFObjectHandle::newArray();
            QByteArray flattenStream;

            const int n = annots.getArrayNItems();
            for (int i = 0; i < n; ++i) {
                auto w = annots.getArrayItem(i);
                const bool isWidget = w.isDictionary()
                    && w.hasKey("/Subtype") && w.getKey("/Subtype").isName()
                    && w.getKey("/Subtype").getName() == "/Widget";
                if (!isWidget) {
                    keepAnnots.appendItem(w);
                    continue;
                }

                QString baseId = fullFieldName(w);
                if (baseId.isEmpty()) {
                    baseId = QString("field_p%1_%2").arg(pIdx + 1).arg(i + 1);
                }
                QString uniqueId = baseId;
                int dup = 2;
                while (seenIds.contains(uniqueId)) {
                    uniqueId = QString("%1#%2").arg(baseId).arg(dup++);
                }
                seenIds.insert(uniqueId);

                if (byId.contains(uniqueId)) {
                    const FormFieldInfo& info = byId[uniqueId];
                    const QRectF rect = w.hasKey("/Rect") ? parsePdfRect(w.getKey("/Rect")) : info.rectPdf;

                    if (info.type == FormFieldType::Text || info.type == FormFieldType::Choice) {
                        const QString val = info.value;
                        const auto apStream = buildTextApStream(rect, val, info.multiline);
                        if (flatten) {
                            flattenStream += "q 1 0 0 1 "
                                + QByteArray::number(rect.left(), 'f', 2) + " "
                                + QByteArray::number(rect.top(), 'f', 2) + " cm\n";
                            flattenStream += apStream + "Q\n";
                        } else {
                            w.replaceKey("/V", QPDFObjectHandle::newUnicodeString(val.toStdString()));
                            if (w.hasKey("/Parent") && w.getKey("/Parent").isDictionary()) {
                                w.getKey("/Parent").replaceKey("/V", QPDFObjectHandle::newUnicodeString(val.toStdString()));
                            }
                            auto apDict = QPDFObjectHandle::newDictionary();
                            apDict.replaceKey("/N", makeFormXObject(pdf, rect, apStream));
                            w.replaceKey("/AP", apDict);
                        }
                    } else if (info.type == FormFieldType::Checkbox) {
                        const bool checked = (info.value.compare("Yes", Qt::CaseInsensitive) == 0
                                              || info.value.compare("true", Qt::CaseInsensitive) == 0
                                              || info.value == "1");
                        const QString onName = checkboxOnName(w);
                        if (flatten) {
                            flattenStream += "q 1 0 0 1 "
                                + QByteArray::number(rect.left(), 'f', 2) + " "
                                + QByteArray::number(rect.top(), 'f', 2) + " cm\n";
                            flattenStream += buildCheckboxApStream(rect, checked) + "Q\n";
                        } else {
                            auto nameObj = QPDFObjectHandle::newName((checked ? onName : QStringLiteral("/Off")).toStdString());
                            w.replaceKey("/V", nameObj);
                            w.replaceKey("/AS", nameObj);
                            auto apN = QPDFObjectHandle::newDictionary();
                            apN.replaceKey(onName.toStdString(), makeFormXObject(pdf, rect, buildCheckboxApStream(rect, true)));
                            apN.replaceKey("/Off", makeFormXObject(pdf, rect, buildCheckboxApStream(rect, false)));
                            auto apDict = QPDFObjectHandle::newDictionary();
                            apDict.replaceKey("/N", apN);
                            w.replaceKey("/AP", apDict);
                        }
                    } else if (info.type == FormFieldType::Radio) {
                        if (!flatten && !info.value.isEmpty()) {
                            auto nameObj = QPDFObjectHandle::newName(("/" + info.value).toStdString());
                            w.replaceKey("/AS", nameObj);
                            if (w.hasKey("/Parent") && w.getKey("/Parent").isDictionary()) {
                                w.getKey("/Parent").replaceKey("/V", nameObj);
                            }
                        }
                    }
                }

                if (!flatten) {
                    keepAnnots.appendItem(w);
                }
            }

            if (flatten) {
                pageObj.replaceKey("/Annots", keepAnnots);
                if (!flattenStream.isEmpty()) {
                    // Ensure Helvetica font resource exists for flattened text
                    auto res = pageObj.hasKey("/Resources") && pageObj.getKey("/Resources").isDictionary()
                        ? pageObj.getKey("/Resources")
                        : QPDFObjectHandle::newDictionary();
                    auto fonts = res.hasKey("/Font") && res.getKey("/Font").isDictionary()
                        ? res.getKey("/Font")
                        : QPDFObjectHandle::newDictionary();
                    if (!fonts.hasKey("/Helv")) {
                        auto helv = QPDFObjectHandle::newDictionary();
                        helv.replaceKey("/Type", QPDFObjectHandle::newName("/Font"));
                        helv.replaceKey("/Subtype", QPDFObjectHandle::newName("/Type1"));
                        helv.replaceKey("/BaseFont", QPDFObjectHandle::newName("/Helvetica"));
                        fonts.replaceKey("/Helv", pdf.makeIndirectObject(helv));
                    }
                    res.replaceKey("/Font", fonts);
                    pageObj.replaceKey("/Resources", res);
                    appendContentToPage(pdf, pageObj, flattenStream);
                }
            }
        }

        if (!flatten && pdf.getRoot().hasKey("/AcroForm") && pdf.getRoot().getKey("/AcroForm").isDictionary()) {
            pdf.getRoot().getKey("/AcroForm").replaceKey("/NeedAppearances", QPDFObjectHandle::newBool(true));
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("FORM_WRITE_FAILED", QString::fromUtf8(ex.what()));
    }
    return FileSafety::atomicReplace(tempPath, outputPath);
}

Result<void> PdfFormEngine::embedSignatures(const QString& inputPath,
                                            const QString& outputPath,
                                            const QVector<SignaturePlacement>& signatures,
                                            bool allowInPlace) {
    const auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    if (signatures.isEmpty()) {
        return Result<void>::err("NO_SIGNATURES", "No signatures to embed.");
    }
    const QStringList protectedSources = allowInPlace ? QStringList{} : QStringList{inputPath};
    const auto outCheck = FileSafety::validateOutputPath(outputPath, protectedSources, true);
    if (outCheck.isErr()) return outCheck;

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        const auto pages = helper.getAllPages();

        for (int sIdx = 0; sIdx < signatures.size(); ++sIdx) {
            const auto& sig = signatures[sIdx];
            if (sig.image.isNull() || sig.pageIndex < 0 || static_cast<size_t>(sig.pageIndex) >= pages.size()) {
                continue;
            }
            const QImage rgba = sig.image.convertToFormat(QImage::Format_RGBA8888);
            const int w = rgba.width();
            const int h = rgba.height();
            if (w <= 0 || h <= 0) continue;

            std::string rgbData;
            std::string alphaData;
            rgbData.reserve(static_cast<size_t>(w) * static_cast<size_t>(h) * 3);
            alphaData.reserve(static_cast<size_t>(w) * static_cast<size_t>(h));

            for (int y = 0; y < h; ++y) {
                const uchar* row = rgba.constScanLine(y);
                for (int x = 0; x < w; ++x) {
                    rgbData.push_back(static_cast<char>(row[x * 4 + 0]));
                    rgbData.push_back(static_cast<char>(row[x * 4 + 1]));
                    rgbData.push_back(static_cast<char>(row[x * 4 + 2]));
                    alphaData.push_back(static_cast<char>(row[x * 4 + 3]));
                }
            }

            // Soft mask (alpha channel) for crisp transparent signatures
            auto maskDict = QPDFObjectHandle::newDictionary();
            maskDict.replaceKey("/Type", QPDFObjectHandle::newName("/XObject"));
            maskDict.replaceKey("/Subtype", QPDFObjectHandle::newName("/Image"));
            maskDict.replaceKey("/Width", QPDFObjectHandle::newInteger(w));
            maskDict.replaceKey("/Height", QPDFObjectHandle::newInteger(h));
            maskDict.replaceKey("/ColorSpace", QPDFObjectHandle::newName("/DeviceGray"));
            maskDict.replaceKey("/BitsPerComponent", QPDFObjectHandle::newInteger(8));
            auto maskStream = QPDFObjectHandle::newStream(&pdf, alphaData);
            maskStream.replaceDict(maskDict);
            auto maskRef = pdf.makeIndirectObject(maskStream);

            // RGB Image XObject
            auto imgDict = QPDFObjectHandle::newDictionary();
            imgDict.replaceKey("/Type", QPDFObjectHandle::newName("/XObject"));
            imgDict.replaceKey("/Subtype", QPDFObjectHandle::newName("/Image"));
            imgDict.replaceKey("/Width", QPDFObjectHandle::newInteger(w));
            imgDict.replaceKey("/Height", QPDFObjectHandle::newInteger(h));
            imgDict.replaceKey("/ColorSpace", QPDFObjectHandle::newName("/DeviceRGB"));
            imgDict.replaceKey("/BitsPerComponent", QPDFObjectHandle::newInteger(8));
            imgDict.replaceKey("/SMask", maskRef);
            auto imgStream = QPDFObjectHandle::newStream(&pdf, rgbData);
            imgStream.replaceDict(imgDict);
            auto imgRef = pdf.makeIndirectObject(imgStream);

            const std::string resName = "/PdfStudioSig" + std::to_string(sIdx + 1);
            QPDFObjectHandle pageObj = pages[static_cast<size_t>(sig.pageIndex)].getObjectHandle();
            auto res = pageObj.hasKey("/Resources") && pageObj.getKey("/Resources").isDictionary()
                ? pageObj.getKey("/Resources")
                : QPDFObjectHandle::newDictionary();
            auto xobjs = res.hasKey("/XObject") && res.getKey("/XObject").isDictionary()
                ? res.getKey("/XObject")
                : QPDFObjectHandle::newDictionary();
            xobjs.replaceKey(resName, imgRef);
            res.replaceKey("/XObject", xobjs);
            pageObj.replaceKey("/Resources", res);

            const QRectF r = sig.rectPdf;
            const QByteArray drawCmd = QByteArray("q\n")
                + QByteArray::number(r.width(), 'f', 2) + " 0 0 "
                + QByteArray::number(r.height(), 'f', 2) + " "
                + QByteArray::number(r.left(), 'f', 2) + " "
                + QByteArray::number(r.top(), 'f', 2) + " cm\n"
                + QByteArray::fromStdString(resName) + " Do\nQ\n";
            appendContentToPage(pdf, pageObj, drawCmd);
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("SIGN_FAILED", QString::fromUtf8(ex.what()));
    }
    return FileSafety::atomicReplace(tempPath, outputPath);
}

Result<QVector<PdfLinkInfo>> PdfFormEngine::readLinks(const QString& inputPath) {
    const auto check = FileSafety::validateInputPdfPath(inputPath);
    if (check.isErr()) return Result<QVector<PdfLinkInfo>>::err(check.error());

    QVector<PdfLinkInfo> out;
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        const auto pages = helper.getAllPages();

        // Build ObjGen -> 0-based page index map for internal GoTo/Dest links
        QMap<QString, int> pageRefMap;
        for (size_t i = 0; i < pages.size(); ++i) {
            const auto og = pages[i].getObjectHandle().getObjGen();
            pageRefMap.insert(QString("%1_%2").arg(og.getObj()).arg(og.getGen()), static_cast<int>(i));
        }

        int linkSeq = 1;
        for (size_t pIdx = 0; pIdx < pages.size(); ++pIdx) {
            QPDFObjectHandle pageObj = pages[pIdx].getObjectHandle();
            if (!pageObj.hasKey("/Annots") || !pageObj.getKey("/Annots").isArray()) continue;
            auto annots = pageObj.getKey("/Annots");
            for (int i = 0; i < annots.getArrayNItems(); ++i) {
                auto a = annots.getArrayItem(i);
                if (!a.isDictionary()) continue;
                if (!a.hasKey("/Subtype") || !a.getKey("/Subtype").isName() ||
                    a.getKey("/Subtype").getName() != "/Link") {
                    continue;
                }

                PdfLinkInfo info;
                info.id = QString("link_%1").arg(linkSeq++);
                info.pageIndex = static_cast<int>(pIdx);
                info.rectPdf = a.hasKey("/Rect") ? parsePdfRect(a.getKey("/Rect")) : QRectF();

                if (a.hasKey("/A") && a.getKey("/A").isDictionary()) {
                    auto act = a.getKey("/A");
                    const std::string s = (act.hasKey("/S") && act.getKey("/S").isName())
                        ? act.getKey("/S").getName()
                        : std::string();
                    if (s == "/URI" && act.hasKey("/URI") && act.getKey("/URI").isString()) {
                        info.kind = PdfLinkKind::Uri;
                        info.uri = pdfStringToQString(act.getKey("/URI"));
                        out.append(info);
                        continue;
                    }
                    if (s == "/GoTo" && act.hasKey("/D") && act.getKey("/D").isArray()) {
                        auto d = act.getKey("/D");
                        if (d.getArrayNItems() > 0) {
                            const auto og = d.getArrayItem(0).getObjGen();
                            const QString key = QString("%1_%2").arg(og.getObj()).arg(og.getGen());
                            if (pageRefMap.contains(key)) {
                                info.kind = PdfLinkKind::InternalPage;
                                info.targetPageIndex = pageRefMap.value(key);
                                out.append(info);
                                continue;
                            }
                        }
                    }
                }
                if (a.hasKey("/Dest") && a.getKey("/Dest").isArray()) {
                    auto d = a.getKey("/Dest");
                    if (d.getArrayNItems() > 0) {
                        const auto og = d.getArrayItem(0).getObjGen();
                        const QString key = QString("%1_%2").arg(og.getObj()).arg(og.getGen());
                        if (pageRefMap.contains(key)) {
                            info.kind = PdfLinkKind::InternalPage;
                            info.targetPageIndex = pageRefMap.value(key);
                            out.append(info);
                        }
                    }
                }
            }
        }
    } catch (const std::exception& ex) {
        return Result<QVector<PdfLinkInfo>>::err("LINK_READ_FAILED", QString::fromUtf8(ex.what()));
    }
    return Result<QVector<PdfLinkInfo>>::ok(std::move(out));
}

Result<void> PdfFormEngine::writeLinks(const QString& inputPath,
                                       const QString& outputPath,
                                       const QVector<PdfLinkInfo>& links,
                                       bool allowInPlace) {
    const auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;
    const QStringList protectedSources = allowInPlace ? QStringList{} : QStringList{inputPath};
    const auto outCheck = FileSafety::validateOutputPath(outputPath, protectedSources, true);
    if (outCheck.isErr()) return outCheck;

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper helper(pdf);
        const auto pages = helper.getAllPages();

        // Remove all existing /Link annotations while preserving non-link annotations
        for (size_t pIdx = 0; pIdx < pages.size(); ++pIdx) {
            QPDFObjectHandle pageObj = pages[pIdx].getObjectHandle();
            if (!pageObj.hasKey("/Annots") || !pageObj.getKey("/Annots").isArray()) continue;
            auto oldAnnots = pageObj.getKey("/Annots");
            auto keepAnnots = QPDFObjectHandle::newArray();
            for (int i = 0; i < oldAnnots.getArrayNItems(); ++i) {
                auto a = oldAnnots.getArrayItem(i);
                const bool isLink = a.isDictionary()
                    && a.hasKey("/Subtype") && a.getKey("/Subtype").isName()
                    && a.getKey("/Subtype").getName() == "/Link";
                if (!isLink) keepAnnots.appendItem(a);
            }
            pageObj.replaceKey("/Annots", keepAnnots);
        }

        // Track per-page horizontal cursor for newly added visible links placed in the top-left corner
        struct LinkCursor {
            double x = 18.0;
            double y = -1.0;
        };
        QMap<int, LinkCursor> newLinkCursorPerPage;

        // Helper: accurate Helvetica glyph width estimate (in ems) without requiring QGuiApplication
        auto estimateHelveticaWidth = [](const QString& text, double fontSize) -> double {
            double units = 0.0;
            for (QChar ch : text) {
                const ushort u = ch.unicode();
                if (u == 'i' || u == 'l' || u == 'I' || u == '!' || u == '.' || u == ',' || u == ':' || u == ';' || u == '|') {
                    units += 0.27;
                } else if (u == 'j' || u == 'f' || u == 't' || u == 'r' || u == ' ' || u == '-' || u == '(' || u == ')' || u == '/') {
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
            return units * fontSize;
        };

        // Write updated /Link annotations cleanly
        for (const auto& info : links) {
            if (info.pageIndex < 0 || static_cast<size_t>(info.pageIndex) >= pages.size()) continue;
            QPDFObjectHandle pageObj = pages[static_cast<size_t>(info.pageIndex)].getObjectHandle();
            auto annots = (pageObj.hasKey("/Annots") && pageObj.getKey("/Annots").isArray())
                ? pageObj.getKey("/Annots")
                : QPDFObjectHandle::newArray();

            auto linkDict = QPDFObjectHandle::newDictionary();
            linkDict.replaceKey("/Type", QPDFObjectHandle::newName("/Annot"));
            linkDict.replaceKey("/Subtype", QPDFObjectHandle::newName("/Link"));

            double boxW = 612.0;
            double boxH = 792.0;
            auto pageHelper = pages[static_cast<size_t>(info.pageIndex)];
            auto mb = pageHelper.getMediaBox();
            if (mb.isRectangle()) {
                const auto rect = mb.getArrayAsRectangle();
                if (rect.urx - rect.llx > 20.0) boxW = rect.urx - rect.llx;
                if (rect.ury - rect.lly > 20.0) boxH = rect.ury - rect.lly;
            }

            const QString labelText = info.displayText.trimmed();
            QRectF r = info.rectPdf;
            constexpr double kFontSize = 11.0;
            constexpr double kLinkHeight = 16.0;
            double textWidth = 0.0;

            if (!labelText.isEmpty()) {
                textWidth = estimateHelveticaWidth(labelText, kFontSize);
                const double tightW = std::min(textWidth + 6.0, boxW - 36.0);
                if (info.id.startsWith("new_") || r.isEmpty() || r.width() <= 1.0) {
                    auto& cur = newLinkCursorPerPage[info.pageIndex];
                    if (cur.y < 0.0) {
                        cur.x = 18.0;
                        cur.y = std::max(12.0, boxH - 18.0 - kLinkHeight);
                    } else if (cur.x + tightW > boxW - 18.0 && cur.x > 18.0) {
                        // Wrap cleanly to the next horizontal row when reaching the right margin
                        cur.x = 18.0;
                        cur.y = std::max(12.0, cur.y - 20.0);
                    }
                    r = QRectF(cur.x, cur.y, tightW, kLinkHeight);
                    cur.x += tightW + 14.0; // Clean horizontal gap between adjacent links
                } else {
                    const double rx = std::clamp(r.left(), 12.0, std::max(12.0, boxW - tightW - 12.0));
                    const double ry = std::clamp(r.top(), 12.0, std::max(12.0, boxH - kLinkHeight - 12.0));
                    r = QRectF(rx, ry, tightW, kLinkHeight);
                }
            }

            linkDict.replaceKey("/Rect", QPDFObjectHandle::parse(
                QString("[%1 %2 %3 %4]")
                    .arg(r.left(), 0, 'f', 2)
                    .arg(r.top(), 0, 'f', 2)
                    .arg(r.right(), 0, 'f', 2)
                    .arg(r.bottom(), 0, 'f', 2)
                    .toStdString()));
            // Clean invisible border (subtle highlight on click in viewers)
            linkDict.replaceKey("/Border", QPDFObjectHandle::parse("[0 0 0]"));
            linkDict.replaceKey("/H", QPDFObjectHandle::newName("/I"));

            auto act = QPDFObjectHandle::newDictionary();
            if (info.kind == PdfLinkKind::Uri && !info.uri.trimmed().isEmpty()) {
                act.replaceKey("/S", QPDFObjectHandle::newName("/URI"));
                act.replaceKey("/URI", QPDFObjectHandle::newString(info.uri.trimmed().toUtf8().toStdString()));
                linkDict.replaceKey("/A", act);
            } else if (info.kind == PdfLinkKind::InternalPage &&
                       info.targetPageIndex >= 0 &&
                       static_cast<size_t>(info.targetPageIndex) < pages.size()) {
                act.replaceKey("/S", QPDFObjectHandle::newName("/GoTo"));
                auto dest = QPDFObjectHandle::newArray();
                dest.appendItem(pages[static_cast<size_t>(info.targetPageIndex)].getObjectHandle());
                dest.appendItem(QPDFObjectHandle::newName("/Fit"));
                act.replaceKey("/D", dest);
                linkDict.replaceKey("/A", act);
            } else {
                continue;
            }

            annots.appendItem(pdf.makeIndirectObject(linkDict));
            pageObj.replaceKey("/Annots", annots);

            // If displayText is set (newly added link), draw a crisp blue underlined label on the page
            // matched tightly to the link's clickable /Rect bounds.
            if (!labelText.isEmpty()) {
                auto res = pageObj.hasKey("/Resources") && pageObj.getKey("/Resources").isDictionary()
                    ? pageObj.getKey("/Resources")
                    : QPDFObjectHandle::newDictionary();
                auto fonts = res.hasKey("/Font") && res.getKey("/Font").isDictionary()
                    ? res.getKey("/Font")
                    : QPDFObjectHandle::newDictionary();
                if (!fonts.hasKey("/Helv")) {
                    auto helv = QPDFObjectHandle::newDictionary();
                    helv.replaceKey("/Type", QPDFObjectHandle::newName("/Font"));
                    helv.replaceKey("/Subtype", QPDFObjectHandle::newName("/Type1"));
                    helv.replaceKey("/BaseFont", QPDFObjectHandle::newName("/Helvetica"));
                    fonts.replaceKey("/Helv", pdf.makeIndirectObject(helv));
                }
                res.replaceKey("/Font", fonts);
                pageObj.replaceKey("/Resources", res);

                const double textX = r.left() + 3.0;
                const double textY = r.top() + (r.height() - kFontSize) * 0.5 + 1.5;
                const double lineY = textY - 1.8;
                const double lineEnd = textX + std::min(r.width() - 6.0, std::max(8.0, textWidth));
                const QByteArray drawCmd = QByteArray("q\n")
                    + "0.145 0.388 0.922 rg 0.145 0.388 0.922 RG 0.85 w\n"
                    + "BT /Helv " + QByteArray::number(kFontSize, 'f', 2) + " Tf "
                    + QByteArray::number(textX, 'f', 2) + " " + QByteArray::number(textY, 'f', 2) + " Td "
                    + "(" + escapePdfLiteral(labelText).toLatin1() + ") Tj ET\n"
                    + QByteArray::number(textX, 'f', 2) + " " + QByteArray::number(lineY, 'f', 2) + " m "
                    + QByteArray::number(lineEnd, 'f', 2) + " " + QByteArray::number(lineY, 'f', 2) + " l S\n"
                    + "Q\n";
                appendContentToPage(pdf, pageObj, drawCmd);
            }
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("LINK_WRITE_FAILED", QString::fromUtf8(ex.what()));
    }
    return FileSafety::atomicReplace(tempPath, outputPath);
}

} // namespace pdfstudio
