#include "engines/pdf/PdfTextEditEngine.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

#include <QColor>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <cmath>
#include <gtest/gtest.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>

using namespace pdfstudio;

namespace {

QString createVectorShapesPdf(const QString& path) {
    QPDF pdf;
    pdf.emptyPDF();
    auto content = QPDFObjectHandle::newStream(&pdf,
        // Horizontal underline stroke
        "1 w 0 0 1 RG 72 700 m 220 700 l S\n"
        // Filled shape rectangle
        "0.2 0.4 0.8 rg 100 500 120 40 re f\n");

    auto page = QPDFObjectHandle::newDictionary();
    page.replaceKey("/Type", QPDFObjectHandle::newName("/Page"));
    page.replaceKey("/MediaBox", QPDFObjectHandle::parse("[0 0 612 792]"));
    page.replaceKey("/Resources", QPDFObjectHandle::newDictionary());
    page.replaceKey("/Contents", pdf.makeIndirectObject(content));
    QPDFPageDocumentHelper(pdf).addPage(pdf.makeIndirectObject(page), true);

    QPDFWriter writer(pdf, path.toUtf8().constData());
    writer.write();
    return path;
}

} // namespace

TEST(Stage8Editor, ReadsMovesAndDeletesVectorPathObjects) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString src = createVectorShapesPdf(dir.filePath("shapes.pdf"));
    const QString out = dir.filePath("shapes_edited.pdf");

    auto paths = PdfTextEditEngine::readPathObjects(src, 0);
    ASSERT_TRUE(paths.isOk()) << paths.error().message.toStdString();
    ASSERT_EQ(paths.value().size(), 2);

    int lineIdx = -1;
    int rectIdx = -1;
    for (const auto& p : paths.value()) {
        if (p.isHorizontalLine) lineIdx = p.objectIndex;
        else rectIdx = p.objectIndex;
    }
    ASSERT_GE(lineIdx, 0);
    ASSERT_GE(rectIdx, 0);

    PdfTextEditOp delOp;
    delOp.kind = TextEditKind::PathDelete;
    delOp.pageIndex = 0;
    delOp.objectIndex = lineIdx;

    PdfTextEditOp moveOp;
    moveOp.kind = TextEditKind::PathMove;
    moveOp.pageIndex = 0;
    moveOp.objectIndex = rectIdx;
    moveOp.originX = 200.0;
    moveOp.originY = 420.0;

    auto res = PdfTextEditEngine::applyEdits(src, out, {delOp, moveOp}, false);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();
    EXPECT_EQ(res.value(), 2);

    auto after = PdfTextEditEngine::readPathObjects(out, 0);
    ASSERT_TRUE(after.isOk());
    ASSERT_EQ(after.value().size(), 1);
    EXPECT_FALSE(after.value()[0].isHorizontalLine);
    EXPECT_NEAR(after.value()[0].boundsPdf.left(), 200.0, 2.0);
    // In Qt, QRectF(left, pdfBottom, width, height) stores pdfBottom in top()
    EXPECT_NEAR(after.value()[0].boundsPdf.top(), 420.0, 2.0);
}

TEST(Stage8Editor, SamplesCreamPaperBackgroundAndDarkInk) {
    QImage img(400, 200, QImage::Format_ARGB32);
    const QColor paper("#F5ECD7");
    const QColor ink("#1E293B");
    img.fill(paper);
    {
        QPainter p(&img);
        p.fillRect(QRect(120, 70, 160, 40), ink);
    }

    const QSizeF pagePts(400.0, 200.0);
    // PDF bottom-left rect matching QRect(120, 70, 160, 40)
    const QRectF rectPdf(120.0, 90.0, 160.0, 40.0);
    const ScannedRegionColors sampled = PdfTextEditEngine::sampleRegionColors(img, pagePts, rectPdf);

    EXPECT_LE(std::abs(sampled.background.red() - paper.red()), 5);
    EXPECT_LE(std::abs(sampled.background.green() - paper.green()), 5);
    EXPECT_LE(std::abs(sampled.background.blue() - paper.blue()), 5);

    EXPECT_LE(std::abs(sampled.foreground.red() - ink.red()), 10);
    EXPECT_LE(std::abs(sampled.foreground.green() - ink.green()), 10);
    EXPECT_LE(std::abs(sampled.foreground.blue() - ink.blue()), 10);
}

TEST(Stage8Editor, ScanReplaceCoversOriginalAndAddsVectorText) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString src = createVectorShapesPdf(dir.filePath("scan_base.pdf"));
    const QString out = dir.filePath("scan_edited.pdf");

    PdfTextEditOp op;
    op.kind = TextEditKind::ScanReplace;
    op.pageIndex = 0;
    op.newText = "Replaced Scan Word";
    op.stdFont = "Times-Roman";
    op.fontSize = 14.0;
    op.color = QColor("#1F2937");
    op.bgColor = QColor("#F5ECD7");
    op.maskRectPdf = QRectF(72.0, 620.0, 130.0, 18.0);
    op.originX = 72.0;
    op.originY = 623.0;

    auto res = PdfTextEditEngine::applyEdits(src, out, {op}, false);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();
    EXPECT_EQ(res.value(), 1);

    PdfiumEngine eng;
    auto openRes = eng.openDocument(out);
    ASSERT_TRUE(openRes.isOk());
    auto txtRes = eng.extractPageText(openRes.value().docId, 0);
    ASSERT_TRUE(txtRes.isOk());
    EXPECT_TRUE(txtRes.value().contains("Replaced Scan Word")) << "Got: " << txtRes.value().toStdString();
    eng.closeDocument(openRes.value().docId);

    // Mask rectangle should exist as a filled vector path matching cream paper
    auto paths = PdfTextEditEngine::readPathObjects(out, 0);
    ASSERT_TRUE(paths.isOk());
    bool foundMask = false;
    for (const auto& p : paths.value()) {
        if (p.hasFill && std::abs(p.fillColor.red() - 0xF5) <= 2 &&
            std::abs(p.fillColor.green() - 0xEC) <= 2 &&
            std::abs(p.fillColor.blue() - 0xD7) <= 2) {
            EXPECT_NEAR(p.boundsPdf.left(), 72.0 - 0.75, 1.0);
            EXPECT_NEAR(p.boundsPdf.top(), 620.0 - 0.75, 1.0);
            foundMask = true;
            break;
        }
    }
    EXPECT_TRUE(foundMask);
}
