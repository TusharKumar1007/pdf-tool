#include "engines/image/ImageToPdfWriter.hpp"
#include "core/FileSafety.hpp"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <exception>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>

namespace pdfstudio {

namespace {

constexpr double kMmToPt = 72.0 / 25.4;

QByteArray encodeAsJpeg(const QImage& img, int quality, const QColor& bg) {
    QImage rgb(img.size(), QImage::Format_RGB888);
    rgb.fill(bg);
    QPainter painter(&rgb);
    painter.drawImage(0, 0, img);
    painter.end();

    QByteArray jpegBytes;
    QBuffer buffer(&jpegBytes);
    buffer.open(QIODevice::WriteOnly);
    rgb.save(&buffer, "JPEG", std::clamp(quality, 30, 100));
    return jpegBytes;
}

QRectF computeImageDrawRect(const QSizeF& imgSize,
                            const QRectF& contentRect,
                            ImageFitMode fitMode) {
    if (imgSize.width() <= 0.0 || imgSize.height() <= 0.0 ||
        contentRect.width() <= 0.0 || contentRect.height() <= 0.0) {
        return contentRect;
    }
    if (fitMode == ImageFitMode::Stretch) {
        return contentRect;
    }
    const double sx = contentRect.width() / imgSize.width();
    const double sy = contentRect.height() / imgSize.height();
    const double scale = (fitMode == ImageFitMode::FillPage) ? std::max(sx, sy) : std::min(sx, sy);
    const double drawW = imgSize.width() * scale;
    const double drawH = imgSize.height() * scale;
    const double x = contentRect.left() + (contentRect.width() - drawW) * 0.5;
    const double y = contentRect.bottom() - (contentRect.height() - drawH) * 0.5; // PDF origin note handled separately
    Q_UNUSED(y);
    return QRectF(x, contentRect.top() + (contentRect.height() - drawH) * 0.5, drawW, drawH);
}

QString formatNumber(double v) {
    return QString::number(v, 'f', 3);
}

} // namespace

ImageMetadata ImageToPdfWriter::inspectImage(const QString& filePath) {
    ImageMetadata meta;
    meta.filePath = filePath;
    QFileInfo fi(filePath);
    if (!fi.exists() || !fi.isFile()) {
        meta.error = "File not found.";
        return meta;
    }
    meta.fileSizeBytes = fi.size();

    QImageReader reader(filePath);
    reader.setAutoTransform(true);
    meta.format = QString::fromLatin1(reader.format()).toUpper();
    QSize sz = reader.size();
    if (!sz.isValid()) {
        meta.error = reader.errorString().isEmpty() ? "Unsupported or damaged image." : reader.errorString();
        return meta;
    }
    // Account for EXIF transpose orientations (90/270 deg)
    const QImageIOHandler::Transformations tr = reader.transformation();
    if (tr & QImageIOHandler::TransformationRotate90) {
        sz.transpose();
    }
    meta.pixelSize = sz;
    meta.valid = true;
    return meta;
}

QSizeF ImageToPdfWriter::pageSizePoints(PageSizePreset preset,
                                        PageOrientation orientation,
                                        const QSize& imagePx,
                                        double imageDpi) {
    if (preset == PageSizePreset::Original) {
        const double dpi = (imageDpi >= 36.0 && imageDpi <= 1200.0) ? imageDpi : 96.0;
        const double w = std::max(36.0, imagePx.width() * (72.0 / dpi));
        const double h = std::max(36.0, imagePx.height() * (72.0 / dpi));
        return QSizeF(w, h);
    }

    QSizeF pts;
    switch (preset) {
    case PageSizePreset::A3:     pts = QSizeF(841.89, 1190.55); break;
    case PageSizePreset::Letter: pts = QSizeF(612.0, 792.0);    break;
    case PageSizePreset::Legal:  pts = QSizeF(612.0, 1008.0);   break;
    case PageSizePreset::A4:
    default:                     pts = QSizeF(595.28, 841.89);  break;
    }

    const bool imgIsLandscape = imagePx.width() > imagePx.height();
    const bool wantLandscape =
        orientation == PageOrientation::Landscape ||
        (orientation == PageOrientation::Auto && imgIsLandscape);
    if (wantLandscape && pts.width() < pts.height()) {
        pts.transpose();
    } else if (!wantLandscape && pts.width() > pts.height()) {
        pts.transpose();
    }
    return pts;
}

Result<void> ImageToPdfWriter::convert(const QVector<ImageItemInput>& images,
                                       const QString& outputPath,
                                       const ImageToPdfOptions& options,
                                       ProgressCallback onProgress,
                                       std::atomic<bool>* cancelFlag) {
    if (images.isEmpty()) {
        return Result<void>::err("NO_IMAGES", "Add at least one image to convert.");
    }
    const auto outCheck = FileSafety::validateOutputPath(outputPath, {}, true);
    if (outCheck.isErr()) {
        return outCheck;
    }

    const QString tempPath = FileSafety::createTempSiblingPath(outputPath);
    try {
        QPDF pdf;
        pdf.emptyPDF();
        QPDFPageDocumentHelper docHelper(pdf);

        const int total = static_cast<int>(images.size());
        const double marginPt = options.pageSize == PageSizePreset::Original
            ? 0.0
            : std::clamp(options.marginMm, 0.0, 60.0) * kMmToPt;

        auto appendImagePage = [&](const QImage& loadedImg,
                                   const QByteArray& rawJpegOrEmpty,
                                   int pageIndexTag,
                                   const QSizeF& pageSize,
                                   const QRectF& drawRect) {
            const int iw = loadedImg.width();
            const int ih = loadedImg.height();
            const QByteArray jpegBytes = rawJpegOrEmpty.isEmpty()
                ? encodeAsJpeg(loadedImg, options.jpegQuality, options.backgroundColor)
                : rawJpegOrEmpty;

            std::string rawStream(jpegBytes.constData(), static_cast<size_t>(jpegBytes.size()));
            QPDFObjectHandle imgStream = QPDFObjectHandle::newStream(&pdf, rawStream);
            QPDFObjectHandle imgDict = imgStream.getDict();
            imgDict.replaceKey("/Type", QPDFObjectHandle::newName("/XObject"));
            imgDict.replaceKey("/Subtype", QPDFObjectHandle::newName("/Image"));
            imgDict.replaceKey("/Width", QPDFObjectHandle::newInteger(iw));
            imgDict.replaceKey("/Height", QPDFObjectHandle::newInteger(ih));
            imgDict.replaceKey("/ColorSpace", QPDFObjectHandle::newName("/DeviceRGB"));
            imgDict.replaceKey("/BitsPerComponent", QPDFObjectHandle::newInteger(8));
            imgDict.replaceKey("/Filter", QPDFObjectHandle::newName("/DCTDecode"));

            const QString imgName = QString("/Im%1").arg(pageIndexTag);
            QPDFObjectHandle xobjDict = QPDFObjectHandle::newDictionary();
            xobjDict.replaceKey(imgName.toStdString(), imgStream);

            QPDFObjectHandle resources = QPDFObjectHandle::newDictionary();
            resources.replaceKey("/XObject", xobjDict);

            const double r = options.backgroundColor.redF();
            const double g = options.backgroundColor.greenF();
            const double b = options.backgroundColor.blueF();

            // Background fill + clipped draw rect for FillPage mode
            QString content = QString("q %1 %2 %3 rg 0 0 %4 %5 re f Q\n")
                                  .arg(formatNumber(r), formatNumber(g), formatNumber(b),
                                       formatNumber(pageSize.width()), formatNumber(pageSize.height()));
            const double clipW = std::max(1.0, pageSize.width() - 2.0 * marginPt);
            const double clipH = std::max(1.0, pageSize.height() - 2.0 * marginPt);
            content += QString("q %1 %2 %3 %4 re W n %5 0 0 %6 %7 %8 cm %9 Do Q\n")
                           .arg(formatNumber(marginPt), formatNumber(marginPt),
                                formatNumber(clipW), formatNumber(clipH),
                                formatNumber(drawRect.width()), formatNumber(drawRect.height()),
                                formatNumber(drawRect.left()), formatNumber(drawRect.top()),
                                imgName);

            QPDFObjectHandle contentStream = QPDFObjectHandle::newStream(&pdf, content.toStdString());
            QPDFObjectHandle mediaBox = QPDFObjectHandle::newArray({
                QPDFObjectHandle::newReal(0.0),
                QPDFObjectHandle::newReal(0.0),
                QPDFObjectHandle::newReal(pageSize.width()),
                QPDFObjectHandle::newReal(pageSize.height())
            });

            QPDFObjectHandle page = QPDFObjectHandle::newDictionary();
            page.replaceKey("/Type", QPDFObjectHandle::newName("/Page"));
            page.replaceKey("/MediaBox", mediaBox);
            page.replaceKey("/Resources", resources);
            page.replaceKey("/Contents", contentStream);
            docHelper.addPage(pdf.makeIndirectObject(page), false);
        };

        auto loadRotated = [&](const ImageItemInput& item, QByteArray& passthroughJpeg) -> Result<QImage> {
            passthroughJpeg.clear();
            QImageReader reader(item.filePath);
            reader.setAutoTransform(true);
            const QByteArray fmt = reader.format().toLower();
            const QImageIOHandler::Transformations exifTr = reader.transformation();
            QImage img = reader.read();
            if (img.isNull()) {
                return Result<QImage>::err(
                    "IMAGE_LOAD_FAILED",
                    QString("Failed to read %1: %2").arg(QFileInfo(item.filePath).fileName(), reader.errorString()));
            }
            const int rot = ((item.rotationDegrees % 360) + 360) % 360;
            if (rot != 0) {
                QTransform tr;
                tr.rotate(rot);
                img = img.transformed(tr, Qt::SmoothTransformation);
            } else if ((fmt == "jpeg" || fmt == "jpg") &&
                       exifTr == QImageIOHandler::TransformationNone &&
                       img.format() != QImage::Format_Grayscale8 &&
                       !img.hasAlphaChannel()) {
                // Fast lossless JPEG pass-through when unmodified and RGB
                QFile f(item.filePath);
                if (f.open(QIODevice::ReadOnly)) {
                    const QByteArray raw = f.readAll();
                    // Only bypass re-encode when quality request is high (>= 85) and size reasonable
                    if (!raw.isEmpty() && options.jpegQuality >= 85) {
                        passthroughJpeg = raw;
                    }
                }
            }
            return Result<QImage>::ok(std::move(img));
        };

        if (options.oneImagePerPage) {
            for (int i = 0; i < total; ++i) {
                if (cancelFlag && cancelFlag->load()) {
                    QFile::remove(tempPath);
                    return Result<void>::err("CANCELLED", "Conversion cancelled.");
                }
                const auto& item = images[i];
                if (onProgress) {
                    onProgress(i + 1, total, QFileInfo(item.filePath).fileName());
                }
                QByteArray passthrough;
                auto imgRes = loadRotated(item, passthrough);
                if (imgRes.isErr()) {
                    QFile::remove(tempPath);
                    return Result<void>::err(imgRes.error());
                }
                const QImage& img = imgRes.value();
                const double dpi = img.dotsPerMeterX() > 0 ? img.dotsPerMeterX() * 0.0254 : 96.0;
                const QSizeF pagePts = pageSizePoints(options.pageSize, options.orientation, img.size(), dpi);
                const QRectF contentRect(marginPt, marginPt,
                                         std::max(1.0, pagePts.width() - 2.0 * marginPt),
                                         std::max(1.0, pagePts.height() - 2.0 * marginPt));
                const QRectF drawRect = computeImageDrawRect(QSizeF(img.size()), contentRect, options.fitMode);
                appendImagePage(img, passthrough, i, pagePts, drawRect);
            }
        } else {
            // Contact-sheet mode: place all images neatly in a 2-column grid on page(s)
            const QSizeF pagePts = pageSizePoints(
                options.pageSize == PageSizePreset::Original ? PageSizePreset::A4 : options.pageSize,
                options.orientation,
                QSize(600, 800));
            const int cols = 2;
            const int rows = 2;
            const int perPage = cols * rows;
            const double gap = 12.0;
            const double cellW = std::max(20.0, (pagePts.width() - 2.0 * marginPt - gap * (cols - 1)) / cols);
            const double cellH = std::max(20.0, (pagePts.height() - 2.0 * marginPt - gap * (rows - 1)) / rows);

            for (int start = 0; start < total; start += perPage) {
                if (cancelFlag && cancelFlag->load()) {
                    QFile::remove(tempPath);
                    return Result<void>::err("CANCELLED", "Conversion cancelled.");
                }
                QPDFObjectHandle xobjDict = QPDFObjectHandle::newDictionary();
                const double br = options.backgroundColor.redF();
                const double bg = options.backgroundColor.greenF();
                const double bb = options.backgroundColor.blueF();
                QString content = QString("q %1 %2 %3 rg 0 0 %4 %5 re f Q\n")
                                      .arg(formatNumber(br), formatNumber(bg), formatNumber(bb),
                                           formatNumber(pagePts.width()), formatNumber(pagePts.height()));

                const int countOnPage = std::min(perPage, total - start);
                for (int k = 0; k < countOnPage; ++k) {
                    const int idx = start + k;
                    if (onProgress) {
                        onProgress(idx + 1, total, QFileInfo(images[idx].filePath).fileName());
                    }
                    QByteArray passthrough;
                    auto imgRes = loadRotated(images[idx], passthrough);
                    if (imgRes.isErr()) {
                        QFile::remove(tempPath);
                        return Result<void>::err(imgRes.error());
                    }
                    const QImage& img = imgRes.value();
                    const QByteArray jpegBytes = passthrough.isEmpty()
                        ? encodeAsJpeg(img, options.jpegQuality, options.backgroundColor)
                        : passthrough;

                    std::string rawStream(jpegBytes.constData(), static_cast<size_t>(jpegBytes.size()));
                    QPDFObjectHandle imgStream = QPDFObjectHandle::newStream(&pdf, rawStream);
                    QPDFObjectHandle imgDict = imgStream.getDict();
                    imgDict.replaceKey("/Type", QPDFObjectHandle::newName("/XObject"));
                    imgDict.replaceKey("/Subtype", QPDFObjectHandle::newName("/Image"));
                    imgDict.replaceKey("/Width", QPDFObjectHandle::newInteger(img.width()));
                    imgDict.replaceKey("/Height", QPDFObjectHandle::newInteger(img.height()));
                    imgDict.replaceKey("/ColorSpace", QPDFObjectHandle::newName("/DeviceRGB"));
                    imgDict.replaceKey("/BitsPerComponent", QPDFObjectHandle::newInteger(8));
                    imgDict.replaceKey("/Filter", QPDFObjectHandle::newName("/DCTDecode"));

                    const QString imgName = QString("/Im%1").arg(idx);
                    xobjDict.replaceKey(imgName.toStdString(), imgStream);

                    const int r = k / cols;
                    const int c = k % cols;
                    const double cellLeft = marginPt + c * (cellW + gap);
                    // PDF Y origin is bottom-left
                    const double cellBottom = pagePts.height() - marginPt - (r + 1) * cellH - r * gap;
                    const QRectF cellRect(cellLeft, cellBottom, cellW, cellH);
                    const QRectF drawRect = computeImageDrawRect(QSizeF(img.size()), cellRect, options.fitMode);
                    content += QString("q %1 %2 %3 %4 re W n %5 0 0 %6 %7 %8 cm %9 Do Q\n")
                                   .arg(formatNumber(cellLeft), formatNumber(cellBottom),
                                        formatNumber(cellW), formatNumber(cellH),
                                        formatNumber(drawRect.width()), formatNumber(drawRect.height()),
                                        formatNumber(drawRect.left()), formatNumber(drawRect.top()),
                                        imgName);
                }

                QPDFObjectHandle resources = QPDFObjectHandle::newDictionary();
                resources.replaceKey("/XObject", xobjDict);
                QPDFObjectHandle contentStream = QPDFObjectHandle::newStream(&pdf, content.toStdString());
                QPDFObjectHandle mediaBox = QPDFObjectHandle::newArray({
                    QPDFObjectHandle::newReal(0.0), QPDFObjectHandle::newReal(0.0),
                    QPDFObjectHandle::newReal(pagePts.width()), QPDFObjectHandle::newReal(pagePts.height())
                });
                QPDFObjectHandle page = QPDFObjectHandle::newDictionary();
                page.replaceKey("/Type", QPDFObjectHandle::newName("/Page"));
                page.replaceKey("/MediaBox", mediaBox);
                page.replaceKey("/Resources", resources);
                page.replaceKey("/Contents", contentStream);
                docHelper.addPage(pdf.makeIndirectObject(page), false);
            }
        }

        QPDFWriter writer(pdf, tempPath.toUtf8().constData());
        writer.write();
    } catch (const std::exception& ex) {
        QFile::remove(tempPath);
        return Result<void>::err("IMG2PDF_FAILED", QString::fromUtf8(ex.what()));
    }
    return FileSafety::atomicReplace(tempPath, outputPath);
}

} // namespace pdfstudio
