#include "engines/pdf/PdfTextEditEngine.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

#include <QColor>
#include <QFile>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>

using namespace pdfstudio;

namespace {
QString createNativeTextPdf(const QString& path) {
    QPDF pdf;
    pdf.emptyPDF();
    auto helv = QPDFObjectHandle::newDictionary();
    helv.replaceKey("/Type", QPDFObjectHandle::newName("/Font"));
    helv.replaceKey("/Subtype", QPDFObjectHandle::newName("/Type1"));
    helv.replaceKey("/BaseFont", QPDFObjectHandle::newName("/Helvetica"));
    auto fontRef = pdf.makeIndirectObject(helv);

    auto fonts = QPDFObjectHandle::newDictionary();
    fonts.replaceKey("/F1", fontRef);
    auto res = QPDFObjectHandle::newDictionary();
    res.replaceKey("/Font", fonts);

    auto content = QPDFObjectHandle::newStream(&pdf,
        "BT /F1 18 Tf 72 700 Td (Original Title) Tj ET\n"
        "BT /F1 12 Tf 72 660 Td (Remove This Line) Tj ET\n");

    auto page = QPDFObjectHandle::newDictionary();
    page.replaceKey("/Type", QPDFObjectHandle::newName("/Page"));
    page.replaceKey("/MediaBox", QPDFObjectHandle::parse("[0 0 612 792]"));
    page.replaceKey("/Resources", res);
    page.replaceKey("/Contents", pdf.makeIndirectObject(content));
    QPDFPageDocumentHelper(pdf).addPage(pdf.makeIndirectObject(page), true);

    QPDFWriter writer(pdf, path.toUtf8().constData());
    writer.write();
    return path;
}
} // namespace

TEST(Stage7TextEdit, ReadsReplacesDeletesAndAddsNativeTextObjects) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString src = createNativeTextPdf(dir.filePath("src.pdf"));
    const QString out = dir.filePath("edited.pdf");

    // 1. Read native text objects
    auto objs = PdfTextEditEngine::readTextObjects(src, 0);
    ASSERT_TRUE(objs.isOk()) << objs.error().message.toStdString();
    ASSERT_EQ(objs.value().size(), 2);

    int titleIdx = -1;
    int removeIdx = -1;
    for (const auto& o : objs.value()) {
        if (o.text.contains("Original Title")) titleIdx = o.objectIndex;
        if (o.text.contains("Remove This")) removeIdx = o.objectIndex;
    }
    ASSERT_GE(titleIdx, 0);
    ASSERT_GE(removeIdx, 0);

    // 2. Replace, delete, and add native text objects
    PdfTextEditOp repOp;
    repOp.kind = TextEditKind::Replace;
    repOp.pageIndex = 0;
    repOp.objectIndex = titleIdx;
    repOp.newText = "Updated Heading";
    repOp.stdFont = "Helvetica-Bold";
    repOp.fontSize = 20.0;
    repOp.color = QColor("#1D4ED8");
    repOp.originX = 72.0;
    repOp.originY = 700.0;

    PdfTextEditOp delOp;
    delOp.kind = TextEditKind::Delete;
    delOp.pageIndex = 0;
    delOp.objectIndex = removeIdx;

    PdfTextEditOp addOp;
    addOp.kind = TextEditKind::Add;
    addOp.pageIndex = 0;
    addOp.newText = "Brand New Footer";
    addOp.stdFont = "Times-Roman";
    addOp.fontSize = 11.0;
    addOp.color = QColor("#111827");
    addOp.originX = 72.0;
    addOp.originY = 60.0;

    auto res = PdfTextEditEngine::applyEdits(src, out, {repOp, delOp, addOp}, false);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();
    EXPECT_EQ(res.value(), 3);

    // 3. Verify edited PDF text via PDFium
    PdfiumEngine eng;
    auto openRes = eng.openDocument(out);
    ASSERT_TRUE(openRes.isOk()) << openRes.error().message.toStdString();
    auto txtRes = eng.extractPageText(openRes.value().docId, 0);
    ASSERT_TRUE(txtRes.isOk());
    const QString txt = txtRes.value();
    EXPECT_TRUE(txt.contains("Updated Heading")) << "Got: " << txt.toStdString();
    EXPECT_TRUE(txt.contains("Brand New Footer")) << "Got: " << txt.toStdString();
    EXPECT_FALSE(txt.contains("Original Title")) << "Got: " << txt.toStdString();
    EXPECT_FALSE(txt.contains("Remove This Line")) << "Got: " << txt.toStdString();
    eng.closeDocument(openRes.value().docId);
}
