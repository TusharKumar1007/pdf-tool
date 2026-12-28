#include "engines/image/ImageToPdfWriter.hpp"
#include "engines/image/PdfImageExporter.hpp"
#include "engines/pdf/PdfOptimizeEngine.hpp"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <atomic>
#include <gtest/gtest.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>

namespace {

void ensureQtAppForStage2() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "PdfStudioTests";
        static char* argv[] = {arg0, nullptr};
        static QCoreApplication app(argc, argv);
        Q_UNUSED(app);
    }
}

QString createImageBackedPdf(const QString& dir, int count) {
    ensureQtAppForStage2();
    QVector<pdfstudio::ImageItemInput> entries;
    for (int i = 0; i < count; ++i) {
        QImage img(240, 180, QImage::Format_RGB32);
        img.fill(QColor((i * 70) % 255, (i * 120 + 40) % 255, 180));
        const QString imgPath = QDir(dir).filePath(QString("src_%1.jpg").arg(i));
        EXPECT_TRUE(img.save(imgPath, "JPG", 92));
        pdfstudio::ImageItemInput e;
        e.filePath = imgPath;
        e.rotationDegrees = 0;
        entries.append(e);
    }
    const QString outPdf = QDir(dir).filePath("images_doc.pdf");
    pdfstudio::ImageToPdfOptions opts;
    opts.pageSize = pdfstudio::PageSizePreset::Original;
    opts.marginMm = 0.0;
    opts.jpegQuality = 90;
    const auto res = pdfstudio::ImageToPdfWriter::convert(entries, outPdf, opts);
    EXPECT_TRUE(res.isOk()) << (res.isErr() ? res.error().message.toStdString() : "");
    return outPdf;
}

TEST(PdfImageExporterTest, ExportsSelectedPagesToPng) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString pdf = createImageBackedPdf(temp.path(), 3);
    const QString outDir = QDir(temp.path()).filePath("png_out");

    pdfstudio::PdfToImagesOptions opts;
    opts.inputPath = pdf;
    opts.outputDir = outDir;
    opts.filenamePrefix = "doc";
    opts.zeroBasedPages = {0, 2};
    opts.format = pdfstudio::ExportImageFormat::Png;
    opts.dpi = 96;

    const auto res = pdfstudio::PdfImageExporter::exportPagesToImages(opts);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();
    EXPECT_FALSE(res.value().cancelled);
    EXPECT_EQ(res.value().outputFiles.size(), 2);
    EXPECT_EQ(res.value().skippedCount, 0);
    for (const QString& f : res.value().outputFiles) {
        EXPECT_TRUE(f.endsWith(".png"));
        EXPECT_TRUE(QFileInfo::exists(f));
        EXPECT_FALSE(QImage(f).isNull());
    }
}

TEST(PdfImageExporterTest, ExportsPagesToJpgAndRespectsCancellation) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString pdf = createImageBackedPdf(temp.path(), 2);
    const QString outDir = QDir(temp.path()).filePath("jpg_out");

    pdfstudio::PdfToImagesOptions opts;
    opts.inputPath = pdf;
    opts.outputDir = outDir;
    opts.filenamePrefix = "snap";
    opts.format = pdfstudio::ExportImageFormat::Jpg;
    opts.dpi = 96;
    opts.jpegQuality = 80;

    const auto res = pdfstudio::PdfImageExporter::exportPagesToImages(opts);
    ASSERT_TRUE(res.isOk());
    EXPECT_EQ(res.value().outputFiles.size(), 2);
    for (const QString& f : res.value().outputFiles) {
        EXPECT_TRUE(f.endsWith(".jpg"));
        EXPECT_FALSE(QImage(f).isNull());
    }

    std::atomic<bool> cancelNow{true};
    const auto cancelledRes = pdfstudio::PdfImageExporter::exportPagesToImages(opts, &cancelNow);
    ASSERT_TRUE(cancelledRes.isOk());
    EXPECT_TRUE(cancelledRes.value().cancelled);
    EXPECT_EQ(cancelledRes.value().outputFiles.size(), 0);
}

TEST(PdfImageExporterTest, ExtractsEmbeddedJpegImagesLosslessly) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString pdf = createImageBackedPdf(temp.path(), 2);
    const QString outDir = QDir(temp.path()).filePath("extracted");

    const auto res = pdfstudio::PdfImageExporter::extractEmbeddedImages(pdf, outDir, "emb");
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();
    EXPECT_EQ(res.value().outputFiles.size(), 2);
    EXPECT_EQ(res.value().skippedCount, 0);
    for (const QString& f : res.value().outputFiles) {
        EXPECT_TRUE(f.endsWith(".jpg"));
        const QImage loaded(f);
        EXPECT_FALSE(loaded.isNull());
        EXPECT_EQ(loaded.width(), 240);
        EXPECT_EQ(loaded.height(), 180);
    }
}

TEST(PdfOptimizeEngineTest, CompressesLargeImagePdf) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    ensureQtAppForStage2();

    // Create a large noisy PNG image so compression has meaningful savings
    QImage big(2000, 1400, QImage::Format_RGB32);
    for (int y = 0; y < big.height(); ++y) {
        QRgb* line = reinterpret_cast<QRgb*>(big.scanLine(y));
        for (int x = 0; x < big.width(); ++x) {
            line[x] = qRgb((x * 13 + y * 7) % 256, (x * 5 + y * 19) % 256, (x * 29 + y * 3) % 256);
        }
    }
    const QString pngPath = QDir(temp.path()).filePath("big.png");
    ASSERT_TRUE(big.save(pngPath, "PNG"));

    pdfstudio::ImageItemInput entry{pngPath, 0};
    pdfstudio::ImageToPdfOptions opts;
    opts.pageSize = pdfstudio::PageSizePreset::Original;
    opts.marginMm = 0.0;
    opts.jpegQuality = 95;
    const QString inPdf = QDir(temp.path()).filePath("big.pdf");
    ASSERT_TRUE(pdfstudio::ImageToPdfWriter::convert({entry}, inPdf, opts).isOk());

    const QString outPdf = QDir(temp.path()).filePath("big_compressed.pdf");
    const auto res = pdfstudio::PdfOptimizeEngine::compressPdf(
        inPdf, outPdf, pdfstudio::CompressionLevel::Smallest);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();
    EXPECT_TRUE(QFileInfo::exists(outPdf));
    EXPECT_GT(res.value().originalBytes, 0);
    EXPECT_GT(res.value().outputBytes, 0);
    EXPECT_LT(res.value().outputBytes, res.value().originalBytes);
}

TEST(PdfOptimizeEngineTest, RotatesAndCropsSelectedPages) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString inPdf = createImageBackedPdf(temp.path(), 2);
    const QString rotPdf = QDir(temp.path()).filePath("rotated.pdf");
    const QString cropPdf = QDir(temp.path()).filePath("cropped.pdf");

    ASSERT_TRUE(pdfstudio::PdfOptimizeEngine::rotatePdf(inPdf, rotPdf, {1}, 90).isOk());
    {
        QPDF pdf;
        pdf.processFile(rotPdf.toUtf8().constData());
        auto pages = QPDFPageDocumentHelper(pdf).getAllPages();
        ASSERT_EQ(pages.size(), 2u);
        int r0 = pages[0].getObjectHandle().hasKey("/Rotate") ? pages[0].getObjectHandle().getKey("/Rotate").getIntValueAsInt() : 0;
        int r1 = pages[1].getObjectHandle().hasKey("/Rotate") ? pages[1].getObjectHandle().getKey("/Rotate").getIntValueAsInt() : 0;
        EXPECT_EQ(r0, 0);
        EXPECT_EQ(r1, 90);
    }

    ASSERT_TRUE(pdfstudio::PdfOptimizeEngine::cropPdf(inPdf, cropPdf, {}, {10.0, 10.0, 10.0, 10.0}).isOk());
    {
        QPDF pdf;
        pdf.processFile(cropPdf.toUtf8().constData());
        auto pages = QPDFPageDocumentHelper(pdf).getAllPages();
        ASSERT_EQ(pages.size(), 2u);
        EXPECT_TRUE(pages[0].getObjectHandle().hasKey("/CropBox"));
    }

    const QString badCrop = QDir(temp.path()).filePath("bad_crop.pdf");
    const auto badRes = pdfstudio::PdfOptimizeEngine::cropPdf(inPdf, badCrop, {}, {500.0, 500.0, 500.0, 500.0});
    EXPECT_TRUE(badRes.isErr());
    EXPECT_EQ(badRes.error().code, "CROP_TOO_LARGE");
}

} // namespace
