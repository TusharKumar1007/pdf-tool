#include "engines/pdf/PdfAnnotationEngine.hpp"
#include "core/FileSafety.hpp"

#include <QFile>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>
#include <sstream>
#include <string>
#include <unordered_map>

namespace pdfstudio {

namespace {

std::string fmtNum(double v) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return buf;
}

bool isManagedSubtype(const std::string& subtype) {
    return subtype == "/Highlight" ||
           subtype == "/Underline" ||
           subtype == "/StrikeOut" ||
           subtype == "/Text" ||
           subtype == "/FreeText" ||
           subtype == "/Ink" ||
           subtype == "/Square" ||
           subtype == "/Circle" ||
           subtype == "/Line";
}

AnnotationType subtypeToType(const std::string& subtype) {
    if (subtype == "/Highlight") return AnnotationType::Highlight;
    if (subtype == "/Underline") return AnnotationType::Underline;
    if (subtype == "/StrikeOut") return AnnotationType::Strikethrough;
    if (subtype == "/Text") return AnnotationType::StickyNote;
    if (subtype == "/FreeText") return AnnotationType::FreeText;
    if (subtype == "/Ink") return AnnotationType::Ink;
    if (subtype == "/Square") return AnnotationType::Rectangle;
    if (subtype == "/Circle") return AnnotationType::Ellipse;
    if (subtype == "/Line") return AnnotationType::Line;
    return AnnotationType::StickyNote;
}

QRectF normalizeRect(const QRectF& r) {
    const double l = std::min(r.left(), r.right());
    const double ri = std::max(r.left(), r.right());
    const double b = std::min(r.top(), r.bottom());
    const double t = std::max(r.top(), r.bottom());
    return QRectF(QPointF(l, b), QPointF(ri, t));
}

QRectF computeBoundingRect(const PdfAnnotation& ann) {
    QRectF box = normalizeRect(ann.rect);
    const double pad = std::max(2.0, ann.borderWidth * 1.5);

    if (ann.type == AnnotationType::Highlight ||
        ann.type == AnnotationType::Underline ||
        ann.type == AnnotationType::Strikethrough) {
        if (!ann.quadRects.isEmpty()) {
            double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
            for (const QRectF& qr : ann.quadRects) {
                const QRectF nr = normalizeRect(qr);
                minX = std::min(minX, nr.left());
                minY = std::min(minY, nr.top());
                maxX = std::max(maxX, nr.right());
                maxY = std::max(maxY, nr.bottom());
            }
            if (maxX > minX && maxY > minY) {
                box = QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
            }
        }
    } else if (ann.type == AnnotationType::Ink) {
        double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
        bool hasPt = false;
        for (const auto& path : ann.inkPaths) {
            for (const QPointF& pt : path) {
                hasPt = true;
                minX = std::min(minX, pt.x());
                minY = std::min(minY, pt.y());
                maxX = std::max(maxX, pt.x());
                maxY = std::max(maxY, pt.y());
            }
        }
        if (hasPt) {
            box = QRectF(QPointF(minX - pad, minY - pad), QPointF(maxX + pad, maxY + pad));
        }
    } else if (ann.type == AnnotationType::Line) {
        const double minX = std::min(ann.lineStart.x(), ann.lineEnd.x()) - pad;
        const double minY = std::min(ann.lineStart.y(), ann.lineEnd.y()) - pad;
        const double maxX = std::max(ann.lineStart.x(), ann.lineEnd.x()) + pad;
        const double maxY = std::max(ann.lineStart.y(), ann.lineEnd.y()) + pad;
        box = QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
    } else if (ann.type == AnnotationType::StickyNote) {
        if (box.width() < 12.0 || box.height() < 12.0) {
            box = QRectF(box.left(), box.top(), 22.0, 22.0);
        }
    }

    if (box.width() < 1.0) box.setWidth(1.0);
    if (box.height() < 1.0) box.setHeight(1.0);
    return box;
}

std::string escapePdfText(const QString& text) {
    QByteArray latin = text.toLatin1();
    std::string out;
    out.reserve(static_cast<size_t>(latin.size()) + 8);
    for (char c : latin) {
        if (c == '\\' || c == '(' || c == ')') {
            out.push_back('\\');
        }
        if (c == '\r') continue;
        out.push_back(c);
    }
    return out;
}

QPDFObjectHandle makeRectArray(const QRectF& r) {
    const QRectF nr = normalizeRect(r);
    auto arr = QPDFObjectHandle::newArray();
    arr.appendItem(QPDFObjectHandle::newReal(nr.left(), 3));
    arr.appendItem(QPDFObjectHandle::newReal(nr.top(), 3));
    arr.appendItem(QPDFObjectHandle::newReal(nr.right(), 3));
    arr.appendItem(QPDFObjectHandle::newReal(nr.bottom(), 3));
    return arr;
}

QPDFObjectHandle makeColorArray(const QColor& c) {
    auto arr = QPDFObjectHandle::newArray();
    arr.appendItem(QPDFObjectHandle::newReal(c.redF(), 4));
    arr.appendItem(QPDFObjectHandle::newReal(c.greenF(), 4));
    arr.appendItem(QPDFObjectHandle::newReal(c.blueF(), 4));
    return arr;
}

/**
 * Builds an ISO 32000-1 Form XObject appearance stream (/AP /N) so PDFium, Chrome,
 * Edge, Preview, and Adobe Acrobat all render annotations identically.
 */
QPDFObjectHandle buildAppearanceStream(QPDF& pdf, const PdfAnnotation& ann, const QRectF& bbox) {
    const double r = ann.color.redF();
    const double g = ann.color.greenF();
    const double b = ann.color.blueF();
    const double opacity = std::clamp(ann.opacity, 0.05, 1.0);
    const double lw = std::max(0.5, ann.borderWidth);

    std::ostringstream ss;
    ss << "q\n";

    auto resources = QPDFObjectHandle::newDictionary();
    if (opacity < 0.999) {
        auto gs = pdf.makeIndirectObject(QPDFObjectHandle::newDictionary());
        gs.replaceKey("/Type", QPDFObjectHandle::newName("/ExtGState"));
        gs.replaceKey("/ca", QPDFObjectHandle::newReal(opacity, 3));
        gs.replaceKey("/CA", QPDFObjectHandle::newReal(opacity, 3));
        auto extGsDict = QPDFObjectHandle::newDictionary();
        extGsDict.replaceKey("/GS1", gs);
        resources.replaceKey("/ExtGState", extGsDict);
        ss << "/GS1 gs\n";
    }

    const QVector<QRectF> quads = !ann.quadRects.isEmpty()
        ? ann.quadRects
        : QVector<QRectF>{bbox};

    switch (ann.type) {
    case AnnotationType::Highlight: {
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " rg\n";
        for (const QRectF& qr : quads) {
            const QRectF nr = normalizeRect(qr);
            ss << fmtNum(nr.left()) << " " << fmtNum(nr.top()) << " "
               << fmtNum(nr.width()) << " " << fmtNum(nr.height()) << " re f\n";
        }
        break;
    }
    case AnnotationType::Underline: {
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " RG\n";
        ss << fmtNum(std::max(1.0, lw)) << " w 1 J\n";
        for (const QRectF& qr : quads) {
            const QRectF nr = normalizeRect(qr);
            const double y = nr.top() - 1.8; // Crisp breathing gap below text baseline
            ss << fmtNum(nr.left()) << " " << fmtNum(y) << " m "
               << fmtNum(nr.right()) << " " << fmtNum(y) << " l S\n";
        }
        break;
    }
    case AnnotationType::Strikethrough: {
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " RG\n";
        ss << fmtNum(std::max(1.0, lw)) << " w 1 J\n";
        for (const QRectF& qr : quads) {
            const QRectF nr = normalizeRect(qr);
            const double y = nr.top() + nr.height() * 0.5;
            ss << fmtNum(nr.left()) << " " << fmtNum(y) << " m "
               << fmtNum(nr.right()) << " " << fmtNum(y) << " l S\n";
        }
        break;
    }
    case AnnotationType::Rectangle: {
        const double inset = lw * 0.5;
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " RG\n";
        ss << fmtNum(lw) << " w\n";
        ss << fmtNum(bbox.left() + inset) << " " << fmtNum(bbox.top() + inset) << " "
           << fmtNum(std::max(0.5, bbox.width() - lw)) << " "
           << fmtNum(std::max(0.5, bbox.height() - lw)) << " re S\n";
        break;
    }
    case AnnotationType::Ellipse: {
        // 4-segment cubic Bezier approximation of an ellipse
        constexpr double kKappa = 0.5522847498;
        const double cx = bbox.left() + bbox.width() * 0.5;
        const double cy = bbox.top() + bbox.height() * 0.5;
        const double rx = std::max(0.5, (bbox.width() - lw) * 0.5);
        const double ry = std::max(0.5, (bbox.height() - lw) * 0.5);
        const double ox = rx * kKappa;
        const double oy = ry * kKappa;
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " RG\n";
        ss << fmtNum(lw) << " w\n";
        ss << fmtNum(cx - rx) << " " << fmtNum(cy) << " m\n"
           << fmtNum(cx - rx) << " " << fmtNum(cy + oy) << " "
           << fmtNum(cx - ox) << " " << fmtNum(cy + ry) << " "
           << fmtNum(cx) << " " << fmtNum(cy + ry) << " c\n"
           << fmtNum(cx + ox) << " " << fmtNum(cy + ry) << " "
           << fmtNum(cx + rx) << " " << fmtNum(cy + oy) << " "
           << fmtNum(cx + rx) << " " << fmtNum(cy) << " c\n"
           << fmtNum(cx + rx) << " " << fmtNum(cy - oy) << " "
           << fmtNum(cx + ox) << " " << fmtNum(cy - ry) << " "
           << fmtNum(cx) << " " << fmtNum(cy - ry) << " c\n"
           << fmtNum(cx - ox) << " " << fmtNum(cy - ry) << " "
           << fmtNum(cx - rx) << " " << fmtNum(cy - oy) << " "
           << fmtNum(cx - rx) << " " << fmtNum(cy) << " c S\n";
        break;
    }
    case AnnotationType::Line: {
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " RG\n";
        ss << fmtNum(lw) << " w 1 J\n";
        ss << fmtNum(ann.lineStart.x()) << " " << fmtNum(ann.lineStart.y()) << " m "
           << fmtNum(ann.lineEnd.x()) << " " << fmtNum(ann.lineEnd.y()) << " l S\n";
        break;
    }
    case AnnotationType::Ink: {
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " RG\n";
        ss << fmtNum(lw) << " w 1 J 1 j\n";
        for (const auto& path : ann.inkPaths) {
            if (path.size() < 2) continue;
            ss << fmtNum(path.first().x()) << " " << fmtNum(path.first().y()) << " m ";
            for (int i = 1; i < path.size(); ++i) {
                ss << fmtNum(path[i].x()) << " " << fmtNum(path[i].y()) << " l ";
            }
            ss << "S\n";
        }
        break;
    }
    case AnnotationType::StickyNote: {
        const double x = bbox.left();
        const double y = bbox.top();
        const double w = bbox.width();
        const double h = bbox.height();
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " rg\n";
        ss << "0.35 0.25 0.05 RG 0.8 w\n";
        ss << fmtNum(x + 1.0) << " " << fmtNum(y + 1.0) << " "
           << fmtNum(std::max(1.0, w - 2.0)) << " "
           << fmtNum(std::max(1.0, h - 2.0)) << " re B\n";
        ss << fmtNum(x + w * 0.22) << " " << fmtNum(y + h * 0.65) << " m "
           << fmtNum(x + w * 0.78) << " " << fmtNum(y + h * 0.65) << " l S\n";
        ss << fmtNum(x + w * 0.22) << " " << fmtNum(y + h * 0.45) << " m "
           << fmtNum(x + w * 0.78) << " " << fmtNum(y + h * 0.45) << " l S\n";
        ss << fmtNum(x + w * 0.22) << " " << fmtNum(y + h * 0.28) << " m "
           << fmtNum(x + w * 0.58) << " " << fmtNum(y + h * 0.28) << " l S\n";
        break;
    }
    case AnnotationType::FreeText: {
        const char* baseFont = "/Helvetica";
        if (ann.bold && ann.italic) baseFont = "/Helvetica-BoldOblique";
        else if (ann.bold) baseFont = "/Helvetica-Bold";
        else if (ann.italic) baseFont = "/Helvetica-Oblique";

        auto fontDict = pdf.makeIndirectObject(QPDFObjectHandle::newDictionary());
        fontDict.replaceKey("/Type", QPDFObjectHandle::newName("/Font"));
        fontDict.replaceKey("/Subtype", QPDFObjectHandle::newName("/Type1"));
        fontDict.replaceKey("/BaseFont", QPDFObjectHandle::newName(baseFont));
        auto fonts = QPDFObjectHandle::newDictionary();
        fonts.replaceKey("/F1", fontDict);
        resources.replaceKey("/Font", fonts);

        const double fs = std::clamp(ann.fontSize, 6.0, 72.0);
        const double lineH = fs * 1.25;
        const QStringList lines = ann.contents.split('\n');
        ss << "BT\n";
        ss << "/F1 " << fmtNum(fs) << " Tf\n";
        ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " rg\n";
        double curY = bbox.bottom() - fs - 2.0;
        for (const QString& line : lines) {
            if (curY < bbox.top() - fs) break;
            const double approxW = line.size() * fs * (ann.bold ? 0.56 : 0.52);
            double x = bbox.left() + 2.0;
            if (ann.textAlign == 1) {
                x = bbox.left() + std::max(2.0, (bbox.width() - approxW) * 0.5);
            } else if (ann.textAlign == 2) {
                x = bbox.right() - approxW - 2.0;
            }
            ss << "1 0 0 1 " << fmtNum(x) << " " << fmtNum(curY) << " Tm\n";
            ss << "(" << escapePdfText(line) << ") Tj\n";
            curY -= lineH;
        }
        ss << "ET\n";
        if (ann.underline) {
            ss << fmtNum(r) << " " << fmtNum(g) << " " << fmtNum(b) << " RG 1 w\n";
            double uy = bbox.bottom() - fs - 4.0;
            for (const QString& line : lines) {
                if (uy < bbox.top() - fs) break;
                const double approxW = line.size() * fs * (ann.bold ? 0.56 : 0.52);
                double x = bbox.left() + 2.0;
                if (ann.textAlign == 1) x = bbox.left() + std::max(2.0, (bbox.width() - approxW) * 0.5);
                else if (ann.textAlign == 2) x = bbox.right() - approxW - 2.0;
                ss << fmtNum(x) << " " << fmtNum(uy) << " m "
                   << fmtNum(x + approxW) << " " << fmtNum(uy) << " l S\n";
                uy -= lineH;
            }
        }
        break;
    }
    }

    ss << "Q\n";

    auto stream = QPDFObjectHandle::newStream(&pdf, ss.str());
    auto dict = stream.getDict();
    dict.replaceKey("/Type", QPDFObjectHandle::newName("/XObject"));
    dict.replaceKey("/Subtype", QPDFObjectHandle::newName("/Form"));
    dict.replaceKey("/FormType", QPDFObjectHandle::newInteger(1));
    dict.replaceKey("/BBox", makeRectArray(bbox));
    dict.replaceKey("/Resources", resources);
    return stream;
}

} // namespace

QString PdfAnnotationEngine::subtypeName(AnnotationType type) {
    switch (type) {
    case AnnotationType::Highlight:     return QStringLiteral("/Highlight");
    case AnnotationType::Underline:     return QStringLiteral("/Underline");
    case AnnotationType::Strikethrough: return QStringLiteral("/StrikeOut");
    case AnnotationType::StickyNote:    return QStringLiteral("/Text");
    case AnnotationType::FreeText:      return QStringLiteral("/FreeText");
    case AnnotationType::Ink:           return QStringLiteral("/Ink");
    case AnnotationType::Rectangle:     return QStringLiteral("/Square");
    case AnnotationType::Ellipse:       return QStringLiteral("/Circle");
    case AnnotationType::Line:          return QStringLiteral("/Line");
    }
    return QStringLiteral("/Text");
}

QString PdfAnnotationEngine::displayName(AnnotationType type) {
    switch (type) {
    case AnnotationType::Highlight:     return QStringLiteral("Highlight");
    case AnnotationType::Underline:     return QStringLiteral("Underline");
    case AnnotationType::Strikethrough: return QStringLiteral("Strikethrough");
    case AnnotationType::StickyNote:    return QStringLiteral("Sticky Note");
    case AnnotationType::FreeText:      return QStringLiteral("Text Box");
    case AnnotationType::Ink:           return QStringLiteral("Freehand Ink");
    case AnnotationType::Rectangle:     return QStringLiteral("Rectangle");
    case AnnotationType::Ellipse:       return QStringLiteral("Ellipse");
    case AnnotationType::Line:          return QStringLiteral("Line");
    }
    return QStringLiteral("Annotation");
}

Result<QVector<PdfAnnotation>> PdfAnnotationEngine::readAnnotations(const QString& pdfPath) {
    const auto check = FileSafety::validateInputPdfPath(pdfPath);
    if (check.isErr()) {
        return Result<QVector<PdfAnnotation>>::err(check.error());
    }

    try {
        QPDF pdf;
        pdf.processFile(pdfPath.toUtf8().constData());
        QPDFPageDocumentHelper dh(pdf);
        auto pages = dh.getAllPages();

        QVector<PdfAnnotation> out;
        for (size_t p = 0; p < pages.size(); ++p) {
            auto pageDict = pages[p].getObjectHandle();
            if (!pageDict.hasKey("/Annots")) continue;
            auto annots = pageDict.getKey("/Annots");
            if (!annots.isArray()) continue;

            for (int i = 0; i < annots.getArrayNItems(); ++i) {
                auto a = annots.getArrayItem(i);
                if (!a.isDictionary() || !a.hasKey("/Subtype")) continue;
                const std::string sub = a.getKey("/Subtype").getName();
                if (!isManagedSubtype(sub)) continue;

                PdfAnnotation item;
                item.pageIndex = static_cast<int>(p);
                item.type = subtypeToType(sub);

                if (a.hasKey("/NM") && a.getKey("/NM").isString()) {
                    item.id = QString::fromUtf8(a.getKey("/NM").getUTF8Value().c_str());
                } else {
                    item.id = QString("annot_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(10));
                }

                if (a.hasKey("/Rect") && a.getKey("/Rect").isArray() &&
                    a.getKey("/Rect").getArrayNItems() == 4) {
                    const auto r = a.getKey("/Rect").getArrayAsRectangle();
                    item.rect = normalizeRect(QRectF(QPointF(r.llx, r.lly), QPointF(r.urx, r.ury)));
                }

                if (a.hasKey("/C") && a.getKey("/C").isArray() &&
                    a.getKey("/C").getArrayNItems() >= 3) {
                    auto c = a.getKey("/C");
                    item.color = QColor::fromRgbF(
                        static_cast<float>(std::clamp(c.getArrayItem(0).getNumericValue(), 0.0, 1.0)),
                        static_cast<float>(std::clamp(c.getArrayItem(1).getNumericValue(), 0.0, 1.0)),
                        static_cast<float>(std::clamp(c.getArrayItem(2).getNumericValue(), 0.0, 1.0)));
                }

                if (a.hasKey("/CA") && a.getKey("/CA").isNumber()) {
                    item.opacity = std::clamp(a.getKey("/CA").getNumericValue(), 0.0, 1.0);
                }

                if (a.hasKey("/BS") && a.getKey("/BS").isDictionary() &&
                    a.getKey("/BS").hasKey("/W") && a.getKey("/BS").getKey("/W").isNumber()) {
                    item.borderWidth = std::max(0.25, a.getKey("/BS").getKey("/W").getNumericValue());
                }

                if (a.hasKey("/Contents") && a.getKey("/Contents").isString()) {
                    item.contents = QString::fromUtf8(a.getKey("/Contents").getUTF8Value().c_str());
                }
                if (a.hasKey("/T") && a.getKey("/T").isString()) {
                    item.author = QString::fromUtf8(a.getKey("/T").getUTF8Value().c_str());
                }

                if (a.hasKey("/QuadPoints") && a.getKey("/QuadPoints").isArray()) {
                    auto qp = a.getKey("/QuadPoints");
                    const int n = qp.getArrayNItems();
                    for (int k = 0; k + 7 < n; k += 8) {
                        double minX = 1e9, minY = 1e9, maxX = -1e9, maxY = -1e9;
                        for (int q = 0; q < 4; ++q) {
                            const double x = qp.getArrayItem(k + q * 2).getNumericValue();
                            const double y = qp.getArrayItem(k + q * 2 + 1).getNumericValue();
                            minX = std::min(minX, x);
                            minY = std::min(minY, y);
                            maxX = std::max(maxX, x);
                            maxY = std::max(maxY, y);
                        }
                        item.quadRects.append(QRectF(QPointF(minX, minY), QPointF(maxX, maxY)));
                    }
                }

                if (a.hasKey("/InkList") && a.getKey("/InkList").isArray()) {
                    auto inkList = a.getKey("/InkList");
                    for (int s = 0; s < inkList.getArrayNItems(); ++s) {
                        auto stroke = inkList.getArrayItem(s);
                        if (!stroke.isArray()) continue;
                        QVector<QPointF> pts;
                        for (int k = 0; k + 1 < stroke.getArrayNItems(); k += 2) {
                            pts.append(QPointF(stroke.getArrayItem(k).getNumericValue(),
                                               stroke.getArrayItem(k + 1).getNumericValue()));
                        }
                        if (!pts.isEmpty()) item.inkPaths.append(std::move(pts));
                    }
                }

                if (a.hasKey("/L") && a.getKey("/L").isArray() &&
                    a.getKey("/L").getArrayNItems() == 4) {
                    auto l = a.getKey("/L");
                    item.lineStart = QPointF(l.getArrayItem(0).getNumericValue(),
                                             l.getArrayItem(1).getNumericValue());
                    item.lineEnd = QPointF(l.getArrayItem(2).getNumericValue(),
                                           l.getArrayItem(3).getNumericValue());
                }

                out.append(std::move(item));
            }
        }
        return Result<QVector<PdfAnnotation>>::ok(std::move(out));
    } catch (const std::exception& ex) {
        return Result<QVector<PdfAnnotation>>::err(
            "ANNOT_READ_FAILED",
            QString("Could not read PDF annotations: %1").arg(ex.what()));
    }
}

Result<void> PdfAnnotationEngine::saveAnnotations(const QString& inputPath,
                                                  const QString& outputPath,
                                                  const QVector<PdfAnnotation>& annotations,
                                                  bool allowOverwriteInPlace) {
    const auto inCheck = FileSafety::validateInputPdfPath(inputPath);
    if (inCheck.isErr()) return inCheck;

    const QStringList protectedSources = allowOverwriteInPlace ? QStringList{} : QStringList{inputPath};
    const auto outCheck = FileSafety::validateOutputPath(
        outputPath, protectedSources, allowOverwriteInPlace);
    if (outCheck.isErr()) return outCheck;

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);

    try {
        QPDF pdf;
        pdf.processFile(inputPath.toUtf8().constData());
        QPDFPageDocumentHelper dh(pdf);
        auto pages = dh.getAllPages();

        // Group new annotations by 0-based page index
        std::unordered_map<int, QVector<const PdfAnnotation*>> byPage;
        for (const auto& ann : annotations) {
            if (ann.pageIndex >= 0 && ann.pageIndex < static_cast<int>(pages.size())) {
                byPage[ann.pageIndex].append(&ann);
            }
        }

        for (size_t p = 0; p < pages.size(); ++p) {
            auto pageDict = pages[p].getObjectHandle();
            auto newAnnots = QPDFObjectHandle::newArray();

            // Preserve non-managed annotations (e.g. /Link hyperlinks, /Widget form fields)
            if (pageDict.hasKey("/Annots") && pageDict.getKey("/Annots").isArray()) {
                auto oldAnnots = pageDict.getKey("/Annots");
                for (int i = 0; i < oldAnnots.getArrayNItems(); ++i) {
                    auto existing = oldAnnots.getArrayItem(i);
                    if (existing.isDictionary() && existing.hasKey("/Subtype")) {
                        const std::string sub = existing.getKey("/Subtype").getName();
                        if (isManagedSubtype(sub)) {
                            continue; // Replaced by current annotation list
                        }
                    }
                    newAnnots.appendItem(existing);
                }
            }

            const auto it = byPage.find(static_cast<int>(p));
            if (it != byPage.end()) {
                for (const PdfAnnotation* ann : it->second) {
                    const QRectF bbox = computeBoundingRect(*ann);
                    auto dict = pdf.makeIndirectObject(QPDFObjectHandle::newDictionary());
                    dict.replaceKey("/Type", QPDFObjectHandle::newName("/Annot"));
                    dict.replaceKey("/Subtype", QPDFObjectHandle::newName(subtypeName(ann->type).toStdString()));
                    dict.replaceKey("/Rect", makeRectArray(bbox));
                    dict.replaceKey("/P", pageDict);
                    dict.replaceKey("/C", makeColorArray(ann->color));
                    dict.replaceKey("/CA", QPDFObjectHandle::newReal(std::clamp(ann->opacity, 0.05, 1.0), 3));
                    dict.replaceKey("/F", QPDFObjectHandle::newInteger(4)); // Print flag

                    const QString nm = ann->id.isEmpty()
                        ? QString("pdfstudio_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(12))
                        : ann->id;
                    dict.replaceKey("/NM", QPDFObjectHandle::newUnicodeString(nm.toUtf8().constData()));

                    if (!ann->contents.isEmpty()) {
                        dict.replaceKey("/Contents",
                                        QPDFObjectHandle::newUnicodeString(ann->contents.toUtf8().constData()));
                    }
                    if (!ann->author.isEmpty()) {
                        dict.replaceKey("/T",
                                        QPDFObjectHandle::newUnicodeString(ann->author.toUtf8().constData()));
                    }

                    auto bs = QPDFObjectHandle::newDictionary();
                    bs.replaceKey("/W", QPDFObjectHandle::newReal(std::max(0.5, ann->borderWidth), 2));
                    dict.replaceKey("/BS", bs);

                    if (ann->type == AnnotationType::Highlight ||
                        ann->type == AnnotationType::Underline ||
                        ann->type == AnnotationType::Strikethrough) {
                        const QVector<QRectF> quads = !ann->quadRects.isEmpty()
                            ? ann->quadRects
                            : QVector<QRectF>{bbox};
                        auto qp = QPDFObjectHandle::newArray();
                        for (const QRectF& qr : quads) {
                            const QRectF nr = normalizeRect(qr);
                            // PDF spec order: top-left, top-right, bottom-left, bottom-right
                            qp.appendItem(QPDFObjectHandle::newReal(nr.left(), 3));
                            qp.appendItem(QPDFObjectHandle::newReal(nr.bottom(), 3));
                            qp.appendItem(QPDFObjectHandle::newReal(nr.right(), 3));
                            qp.appendItem(QPDFObjectHandle::newReal(nr.bottom(), 3));
                            qp.appendItem(QPDFObjectHandle::newReal(nr.left(), 3));
                            qp.appendItem(QPDFObjectHandle::newReal(nr.top(), 3));
                            qp.appendItem(QPDFObjectHandle::newReal(nr.right(), 3));
                            qp.appendItem(QPDFObjectHandle::newReal(nr.top(), 3));
                        }
                        dict.replaceKey("/QuadPoints", qp);
                    } else if (ann->type == AnnotationType::Ink) {
                        auto inkList = QPDFObjectHandle::newArray();
                        for (const auto& path : ann->inkPaths) {
                            if (path.isEmpty()) continue;
                            auto stroke = QPDFObjectHandle::newArray();
                            for (const QPointF& pt : path) {
                                stroke.appendItem(QPDFObjectHandle::newReal(pt.x(), 3));
                                stroke.appendItem(QPDFObjectHandle::newReal(pt.y(), 3));
                            }
                            inkList.appendItem(stroke);
                        }
                        dict.replaceKey("/InkList", inkList);
                    } else if (ann->type == AnnotationType::Line) {
                        auto l = QPDFObjectHandle::newArray();
                        l.appendItem(QPDFObjectHandle::newReal(ann->lineStart.x(), 3));
                        l.appendItem(QPDFObjectHandle::newReal(ann->lineStart.y(), 3));
                        l.appendItem(QPDFObjectHandle::newReal(ann->lineEnd.x(), 3));
                        l.appendItem(QPDFObjectHandle::newReal(ann->lineEnd.y(), 3));
                        dict.replaceKey("/L", l);
                    } else if (ann->type == AnnotationType::StickyNote) {
                        dict.replaceKey("/Name", QPDFObjectHandle::newName("/Comment"));
                    } else if (ann->type == AnnotationType::FreeText) {
                        const double fs = std::clamp(ann->fontSize, 6.0, 72.0);
                        std::ostringstream da;
                        da << fmtNum(ann->color.redF()) << " "
                           << fmtNum(ann->color.greenF()) << " "
                           << fmtNum(ann->color.blueF()) << " rg /Helv "
                           << fmtNum(fs) << " Tf";
                        dict.replaceKey("/DA", QPDFObjectHandle::newString(da.str()));
                    }

                    auto ap = QPDFObjectHandle::newDictionary();
                    ap.replaceKey("/N", buildAppearanceStream(pdf, *ann, bbox));
                    dict.replaceKey("/AP", ap);

                    newAnnots.appendItem(dict);
                }
            }

            if (newAnnots.getArrayNItems() > 0) {
                pageDict.replaceKey("/Annots", newAnnots);
            } else if (pageDict.hasKey("/Annots")) {
                pageDict.removeKey("/Annots");
            }
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.setStaticID(false);
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err(
            "ANNOT_SAVE_FAILED",
            QString("Could not save PDF annotations: %1").arg(ex.what()));
    }

    const auto replaceRes = FileSafety::atomicReplace(tempPath, outputPath);
    if (replaceRes.isErr()) {
        QFile::remove(tempPath);
    }
    return replaceRes;
}

} // namespace pdfstudio
