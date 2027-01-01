#include "engines/image/ImageToPdfWriter.hpp"
#include "engines/ocr/OcrEngine.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using namespace pdfstudio;

namespace {
bool ensureGuiAppForOcr() {
    if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) return true;
    if (QCoreApplication::instance()) return false;
    static int argc = 1;
    static char arg0[] = "PdfStudioTests";
    static char* argv[] = {arg0, nullptr};
    static QGuiApplication app(argc, argv);
    Q_UNUSED(app);
    return true;
}
} // namespace

TEST(Stage5Ocr, RecognizesRenderedTextAndBuildsSearchablePdf) {
    if (!ensureGuiAppForOcr()) {
        GTEST_SKIP() << "QGuiApplication not available in this process.";
    }
    if (!OcrEngine::isAvailable()) {
        GTEST_SKIP() << "Windows OCR is not available in this environment.";
    }

    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    // Render crisp high-contrast synthetic text image to simulate a scanned document page
    QImage img(1000, 320, QImage::Format_ARGB32);
    img.fill(Qt::white);
    {
        QPainter p(&img);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.setFont(QFont("Arial", 42, QFont::Bold));
        p.setPen(Qt::black);
        p.drawText(img.rect().adjusted(40, 40, -40, -40), Qt::AlignCenter, "HELLO PDF STUDIO");
    }

    // 1. Direct image OCR
    auto imgOcr = OcrEngine::recognizeImage(img);
    ASSERT_TRUE(imgOcr.isOk()) << imgOcr.error().message.toStdString();
    EXPECT_TRUE(imgOcr.value().fullText.contains("HELLO", Qt::CaseInsensitive))
        << "Got: " << imgOcr.value().fullText.toStdString();
    EXPECT_FALSE(imgOcr.value().words.isEmpty());

    // 2. Convert image to an image-only PDF, then add invisible searchable OCR layer
    const QString imgPath = dir.filePath("scan.png");
    ASSERT_TRUE(img.save(imgPath));
    const QString scanPdf = dir.filePath("scan.pdf");
    const QString searchablePdf = dir.filePath("scan_searchable.pdf");

    ImageToPdfOptions iopts;
    iopts.pageSize = PageSizePreset::A4;
    auto created = ImageToPdfWriter::convert({ImageItemInput{imgPath, 0}}, scanPdf, iopts);
    ASSERT_TRUE(created.isOk()) << created.error().message.toStdString();

    OcrOptions oopts;
    oopts.renderDpi = 200.0;
    auto ocrPdf = OcrEngine::createSearchablePdf(scanPdf, searchablePdf, oopts);
    ASSERT_TRUE(ocrPdf.isOk()) << ocrPdf.error().message.toStdString();
    EXPECT_GT(ocrPdf.value(), 0);

    // 3. Verify the resulting PDF now contains selectable/searchable text via PDFium!
    PdfiumEngine eng;
    auto openRes = eng.openDocument(searchablePdf);
    ASSERT_TRUE(openRes.isOk()) << openRes.error().message.toStdString();
    auto txtRes = eng.extractPageText(openRes.value().docId, 0);
    ASSERT_TRUE(txtRes.isOk());
    EXPECT_TRUE(txtRes.value().contains("STUDIO", Qt::CaseInsensitive))
        << "Extracted: " << txtRes.value().toStdString();
    eng.closeDocument(openRes.value().docId);
}
