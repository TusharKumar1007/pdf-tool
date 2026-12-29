#include "engines/image/ImageToPdfWriter.hpp"
#include "engines/image/PdfImageExporter.hpp"
#include "engines/pdf/PdfMetadataAndStampEngine.hpp"
#include "engines/pdf/PdfOptimizeEngine.hpp"
#include "engines/pdf/PdfSecurityEngine.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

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

TEST(PdfMetadataAndStampTest, ReadsAndWritesMetadata) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString inPdf = createImageBackedPdf(temp.path(), 2);
    const QString outPdf = QDir(temp.path()).filePath("meta.pdf");

    pdfstudio::PdfDocumentInfoData meta;
    meta.title = "Quarterly Report";
    meta.author = "PDF Studio Tester";
    meta.subject = "Unit Testing";
    meta.keywords = "pdf, qt, c++";
    meta.creator = "PDF Studio";
    meta.producer = "QPDF";

    ASSERT_TRUE(pdfstudio::PdfMetadataAndStampEngine::writeMetadata(inPdf, outPdf, meta).isOk());

    const auto readRes = pdfstudio::PdfMetadataAndStampEngine::readMetadata(outPdf);
    ASSERT_TRUE(readRes.isOk()) << readRes.error().message.toStdString();
    EXPECT_EQ(readRes.value().title, "Quarterly Report");
    EXPECT_EQ(readRes.value().author, "PDF Studio Tester");
    EXPECT_EQ(readRes.value().subject, "Unit Testing");
    EXPECT_EQ(readRes.value().keywords, "pdf, qt, c++");
    EXPECT_EQ(readRes.value().pageCount, 2);
}

TEST(PdfMetadataAndStampTest, StampsWatermarkAndPageNumbers) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString inPdf = createImageBackedPdf(temp.path(), 2);
    const QString wmPdf = QDir(temp.path()).filePath("wm.pdf");
    const QString numPdf = QDir(temp.path()).filePath("num.pdf");

    pdfstudio::WatermarkOptions wm;
    wm.text = "DRAFT";
    wm.angleDeg = 45.0;
    wm.opacity = 0.30;
    ASSERT_TRUE(pdfstudio::PdfMetadataAndStampEngine::addWatermark(inPdf, wmPdf, wm).isOk());

    pdfstudio::PdfiumEngine pdfium;
    auto openWm = pdfium.openDocument(wmPdf);
    ASSERT_TRUE(openWm.isOk());
    auto wmText = pdfium.extractPageText(openWm.value().docId, 0);
    ASSERT_TRUE(wmText.isOk());
    EXPECT_TRUE(wmText.value().contains("DRAFT"));
    pdfium.closeDocument(openWm.value().docId);

    pdfstudio::PageNumberOptions num;
    num.format = pdfstudio::PageNumberFormat::PageNOfTotal;
    num.position = pdfstudio::PageNumberPosition::BottomCenter;
    num.startNumber = 1;
    ASSERT_TRUE(pdfstudio::PdfMetadataAndStampEngine::addPageNumbers(inPdf, numPdf, num).isOk());

    auto openNum = pdfium.openDocument(numPdf);
    ASSERT_TRUE(openNum.isOk());
    auto numText0 = pdfium.extractPageText(openNum.value().docId, 0);
    auto numText1 = pdfium.extractPageText(openNum.value().docId, 1);
    ASSERT_TRUE(numText0.isOk());
    ASSERT_TRUE(numText1.isOk());
    EXPECT_TRUE(numText0.value().contains("Page 1 of 2"));
    EXPECT_TRUE(numText1.value().contains("Page 2 of 2"));
    pdfium.closeDocument(openNum.value().docId);
}

TEST(PdfSecurityEngineTest, EncryptsRejectsWrongPasswordAndUnlocks) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString inPdf = createImageBackedPdf(temp.path(), 1);
    const QString encPdf = QDir(temp.path()).filePath("secret.pdf");
    const QString decPdf = QDir(temp.path()).filePath("unlocked.pdf");

    auto beforeEnc = pdfstudio::PdfSecurityEngine::isEncrypted(inPdf);
    ASSERT_TRUE(beforeEnc.isOk());
    EXPECT_FALSE(beforeEnc.value());

    pdfstudio::EncryptionOptions opts;
    opts.userPassword = "open-me-123";
    opts.allowPrint = true;
    opts.allowCopy = false;
    opts.allowModify = false;

    ASSERT_TRUE(pdfstudio::PdfSecurityEngine::encryptPdf(inPdf, encPdf, opts).isOk());

    auto isEnc = pdfstudio::PdfSecurityEngine::isEncrypted(encPdf);
    ASSERT_TRUE(isEnc.isOk());
    EXPECT_TRUE(isEnc.value());

    auto wrongRes = pdfstudio::PdfSecurityEngine::unlockPdf(encPdf, decPdf, "wrong-password");
    EXPECT_TRUE(wrongRes.isErr());
    EXPECT_EQ(wrongRes.error().code, "INVALID_PASSWORD");

    auto verifyWrong = pdfstudio::PdfSecurityEngine::verifyPassword(encPdf, "wrong-password");
    ASSERT_TRUE(verifyWrong.isOk());
    EXPECT_FALSE(verifyWrong.value());

    auto verifyRight = pdfstudio::PdfSecurityEngine::verifyPassword(encPdf, "open-me-123");
    ASSERT_TRUE(verifyRight.isOk());
    EXPECT_TRUE(verifyRight.value());

    ASSERT_TRUE(pdfstudio::PdfSecurityEngine::unlockPdf(encPdf, decPdf, "open-me-123").isOk());
    auto afterDec = pdfstudio::PdfSecurityEngine::isEncrypted(decPdf);
    ASSERT_TRUE(afterDec.isOk());
    EXPECT_FALSE(afterDec.value());
}

} // namespace
