#include "engines/convert/PdfDocumentConvertEngine.hpp"
#include "engines/convert/PdfTextAndLayoutExtractor.hpp"
#include "engines/convert/ZipArchive.hpp"
#include "engines/image/ImageToPdfWriter.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace {

bool ensureGuiAppForStage4() {
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        return true;
    }
    if (QCoreApplication::instance()) {
        return false; // Another test suite already initialized a non-GUI QCoreApplication
    }
    static int argc = 1;
    static char arg0[] = "PdfStudioTests";
    static char* argv[] = {arg0, nullptr};
    static QGuiApplication app(argc, argv);
    Q_UNUSED(app);
    return true;
}

QString createTestImagePdf(const QString& dir, const QString& name) {
    QImage img(160, 220, QImage::Format_RGB32);
    img.fill(QColor(235, 240, 250));
    const QString imgPath = QDir(dir).filePath("s4_blank.png");
    EXPECT_TRUE(img.save(imgPath, "PNG"));
    pdfstudio::ImageItemInput item;
    item.filePath = imgPath;
    const QString outPath = QDir(dir).filePath(name);
    pdfstudio::ImageToPdfOptions opts;
    opts.pageSize = pdfstudio::PageSizePreset::A4;
    const auto res = pdfstudio::ImageToPdfWriter::convert({item}, outPath, opts);
    EXPECT_TRUE(res.isOk()) << res.error().message.toStdString();
    return outPath;
}

} // namespace

TEST(Stage4Convert, ZipArchiveRoundTripAndInvalid) {
    pdfstudio::ZipArchive zip;
    zip.setEntry("word/document.xml", "<w:document><w:body>Hello</w:body></w:document>");
    zip.setEntry("[Content_Types].xml", "<Types/>");

    const QByteArray bytes = zip.toBytes();
    ASSERT_GT(bytes.size(), 50);

    pdfstudio::ZipArchive loaded;
    auto res = loaded.loadFromBytes(bytes);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();
    EXPECT_TRUE(loaded.contains("word/document.xml"));
    EXPECT_TRUE(loaded.contains("[Content_Types].xml"));
    EXPECT_EQ(loaded.readEntry("word/document.xml"),
              QByteArray("<w:document><w:body>Hello</w:body></w:document>"));

    // Invalid archive must fail gracefully
    pdfstudio::ZipArchive bad;
    EXPECT_TRUE(bad.loadFromBytes(QByteArray("not a zip")).isErr());
}

TEST(Stage4Convert, PdfTextExtractorHandlesImagePdf) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString pdfPath = createTestImagePdf(tmp.path(), "blank.pdf");

    // Ensure PDFium is initialized in this test
    pdfstudio::PdfiumEngine engine;
    auto countRes = pdfstudio::PdfTextAndLayoutExtractor::getPageCount(pdfPath);
    ASSERT_TRUE(countRes.isOk()) << countRes.error().message.toStdString();
    EXPECT_EQ(countRes.value(), 1);

    auto pagesRes = pdfstudio::PdfTextAndLayoutExtractor::extractPages(pdfPath);
    ASSERT_TRUE(pagesRes.isOk()) << pagesRes.error().message.toStdString();
    ASSERT_EQ(pagesRes.value().size(), 1);
    EXPECT_TRUE(pagesRes.value()[0].toPlainText().isEmpty());
}

TEST(Stage4Convert, PdfToTxtDocxXlsxCsvOutputsValidPackages) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString pdfPath = createTestImagePdf(tmp.path(), "sample.pdf");

    pdfstudio::PdfiumEngine engine;
    pdfstudio::ConvertOptions opts;
    opts.fromPdf = true;

    const QString txtOut = QDir(tmp.path()).filePath("out.txt");
    auto txtRes = pdfstudio::PdfDocumentConvertEngine::pdfToTxt(pdfPath, txtOut, opts);
    ASSERT_TRUE(txtRes.isOk()) << txtRes.error().message.toStdString();
    EXPECT_TRUE(QFile::exists(txtOut));

    const QString docxOut = QDir(tmp.path()).filePath("out.docx");
    auto docxRes = pdfstudio::PdfDocumentConvertEngine::pdfToDocx(pdfPath, docxOut, opts);
    ASSERT_TRUE(docxRes.isOk()) << docxRes.error().message.toStdString();
    pdfstudio::ZipArchive docxZip;
    ASSERT_TRUE(docxZip.loadFromFile(docxOut).isOk());
    EXPECT_TRUE(docxZip.contains("word/document.xml"));
    EXPECT_TRUE(docxZip.contains("[Content_Types].xml"));

    const QString xlsxOut = QDir(tmp.path()).filePath("out.xlsx");
    auto xlsxRes = pdfstudio::PdfDocumentConvertEngine::pdfToXlsx(pdfPath, xlsxOut, opts);
    ASSERT_TRUE(xlsxRes.isOk()) << xlsxRes.error().message.toStdString();
    pdfstudio::ZipArchive xlsxZip;
    ASSERT_TRUE(xlsxZip.loadFromFile(xlsxOut).isOk());
    EXPECT_TRUE(xlsxZip.contains("xl/workbook.xml"));
    EXPECT_TRUE(xlsxZip.contains("xl/worksheets/sheet1.xml"));

    const QString csvOut = QDir(tmp.path()).filePath("out.csv");
    auto csvRes = pdfstudio::PdfDocumentConvertEngine::pdfToCsv(pdfPath, csvOut, opts);
    ASSERT_TRUE(csvRes.isOk()) << csvRes.error().message.toStdString();
    EXPECT_TRUE(QFile::exists(csvOut));
}

TEST(Stage4Convert, ToPdfConversionsWhenGuiAvailable) {
    if (!ensureGuiAppForStage4()) {
        GTEST_SKIP() << "QGuiApplication not available (QCoreApplication already created in this process).";
    }
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    pdfstudio::PdfiumEngine engine;

    // TXT -> PDF -> TXT round-trip
    const QString txtPath = QDir(tmp.path()).filePath("hello.txt");
    QFile tf(txtPath);
    ASSERT_TRUE(tf.open(QIODevice::WriteOnly));
    tf.write("Hello PDF Studio Stage 4\nLine two content");
    tf.close();

    const QString txtPdf = QDir(tmp.path()).filePath("hello.pdf");
    auto r1 = pdfstudio::PdfDocumentConvertEngine::txtToPdf(txtPath, txtPdf);
    ASSERT_TRUE(r1.isOk()) << r1.error().message.toStdString();
    EXPECT_GT(r1.value().outputBytes, 0);

    auto extracted = pdfstudio::PdfTextAndLayoutExtractor::extractPages(txtPdf);
    ASSERT_TRUE(extracted.isOk());
    ASSERT_FALSE(extracted.value().isEmpty());
    EXPECT_TRUE(extracted.value()[0].toPlainText().contains("Hello PDF Studio"))
        << "Actual text: [" << extracted.value()[0].toPlainText().toStdString() << "]";

    // HTML -> PDF
    const QString htmlPath = QDir(tmp.path()).filePath("page.html");
    QFile hf(htmlPath);
    ASSERT_TRUE(hf.open(QIODevice::WriteOnly));
    hf.write("<html><body><h1>Title</h1><p>Paragraph text</p></body></html>");
    hf.close();
    const QString htmlPdf = QDir(tmp.path()).filePath("page.pdf");
    auto r2 = pdfstudio::PdfDocumentConvertEngine::htmlToPdf(htmlPath, htmlPdf);
    ASSERT_TRUE(r2.isOk()) << r2.error().message.toStdString();

    // CSV -> PDF
    const QString csvPath = QDir(tmp.path()).filePath("data.csv");
    QFile cf(csvPath);
    ASSERT_TRUE(cf.open(QIODevice::WriteOnly));
    cf.write("Name,Score\nAlice,95\nBob,88\n");
    cf.close();
    const QString csvPdf = QDir(tmp.path()).filePath("data.pdf");
    auto r3 = pdfstudio::PdfDocumentConvertEngine::csvToPdf(csvPath, csvPdf);
    ASSERT_TRUE(r3.isOk()) << r3.error().message.toStdString();
}
