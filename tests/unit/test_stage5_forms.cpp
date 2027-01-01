#include "engines/pdf/PdfFormEngine.hpp"

#include <QColor>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>

using namespace pdfstudio;

namespace {

QString createTestFormPdf(const QString& path) {
    QPDF pdf;
    pdf.emptyPDF();
    QPDFPageDocumentHelper helper(pdf);

    auto pageDict = QPDFObjectHandle::parse(
        "<</Type /Page /MediaBox [0 0 612 792] /Resources <<>> /Contents null>>");
    auto pageRef = pdf.makeIndirectObject(pageDict);
    pageRef.replaceKey("/Contents", pdf.makeIndirectObject(QPDFObjectHandle::newStream(&pdf, "")));

    auto txField = QPDFObjectHandle::parse(
        "<</Type /Annot /Subtype /Widget /FT /Tx /T (FullName) /TU (Full Name) "
        "/Rect [72 680 300 704] /V ()>>");
    auto txRef = pdf.makeIndirectObject(txField);

    auto chkField = QPDFObjectHandle::parse(
        "<</Type /Annot /Subtype /Widget /FT /Btn /T (AgreeTerms) /TU (Agree to terms) "
        "/Rect [72 640 90 658] /V /Off /AS /Off>>");
    auto chkRef = pdf.makeIndirectObject(chkField);

    auto annots = QPDFObjectHandle::newArray();
    annots.appendItem(txRef);
    annots.appendItem(chkRef);
    pageRef.replaceKey("/Annots", annots);

    auto fields = QPDFObjectHandle::newArray();
    fields.appendItem(txRef);
    fields.appendItem(chkRef);
    auto acro = QPDFObjectHandle::newDictionary();
    acro.replaceKey("/Fields", fields);
    pdf.getRoot().replaceKey("/AcroForm", acro);

    helper.addPage(pageRef, false);
    QPDFWriter writer(pdf, path.toUtf8().constData());
    writer.write();
    return path;
}

QImage createTestSignatureImage() {
    QImage img(160, 60, QImage::Format_ARGB32);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setPen(QPen(QColor("#1E3A8A"), 4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(12, 42, 60, 18);
    p.drawLine(60, 18, 105, 44);
    p.drawLine(105, 44, 148, 20);
    return img;
}

} // namespace

TEST(Stage5Forms, ReadsWritesAndFlattensAcroFormFields) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString src = createTestFormPdf(dir.filePath("form.pdf"));
    const QString filled = dir.filePath("form_filled.pdf");
    const QString flattened = dir.filePath("form_flat.pdf");

    auto readRes = PdfFormEngine::readFormFields(src);
    ASSERT_TRUE(readRes.isOk()) << readRes.error().message.toStdString();
    auto fields = readRes.value();
    ASSERT_EQ(fields.size(), 2);
    EXPECT_EQ(fields[0].type, FormFieldType::Text);
    EXPECT_EQ(fields[0].id, "FullName");
    EXPECT_EQ(fields[1].type, FormFieldType::Checkbox);
    EXPECT_EQ(fields[1].id, "AgreeTerms");

    fields[0].value = "Tushar Kumar";
    fields[1].value = "Yes";

    auto writeRes = PdfFormEngine::writeFormFields(src, filled, fields, false, false);
    ASSERT_TRUE(writeRes.isOk()) << writeRes.error().message.toStdString();

    auto reRead = PdfFormEngine::readFormFields(filled);
    ASSERT_TRUE(reRead.isOk());
    ASSERT_EQ(reRead.value().size(), 2);
    EXPECT_EQ(reRead.value()[0].value, "Tushar Kumar");
    EXPECT_EQ(reRead.value()[1].value, "Yes");

    auto flatRes = PdfFormEngine::writeFormFields(filled, flattened, reRead.value(), true, false);
    ASSERT_TRUE(flatRes.isOk()) << flatRes.error().message.toStdString();

    auto afterFlat = PdfFormEngine::readFormFields(flattened);
    ASSERT_TRUE(afterFlat.isOk());
    EXPECT_TRUE(afterFlat.value().isEmpty());
}

TEST(Stage5Forms, EmbedsTransparentSignatureImageLosslessly) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString src = createTestFormPdf(dir.filePath("unsigned.pdf"));
    const QString out = dir.filePath("signed.pdf");

    SignaturePlacement sig;
    sig.pageIndex = 0;
    sig.rectPdf = QRectF(72, 100, 160, 60);
    sig.image = createTestSignatureImage();

    auto res = PdfFormEngine::embedSignatures(src, out, {sig}, false);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();
    EXPECT_TRUE(QFile::exists(out));
    EXPECT_GT(QFile(out).size(), QFile(src).size());
}

TEST(Stage6Links, ReadsWritesAndRemovesLinksLosslessly) {
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString src = createTestFormPdf(dir.filePath("nolinks.pdf"));
    const QString withLinks = dir.filePath("with_links.pdf");
    const QString cleared = dir.filePath("cleared_links.pdf");

    PdfLinkInfo uriLink;
    uriLink.id = "1";
    uriLink.pageIndex = 0;
    uriLink.rectPdf = QRectF(72, 700, 200, 24);
    uriLink.kind = PdfLinkKind::Uri;
    uriLink.uri = "https://example.com";

    PdfLinkInfo jumpLink;
    jumpLink.id = "2";
    jumpLink.pageIndex = 0;
    jumpLink.rectPdf = QRectF(72, 650, 180, 24);
    jumpLink.kind = PdfLinkKind::InternalPage;
    jumpLink.targetPageIndex = 0;

    auto w1 = PdfFormEngine::writeLinks(src, withLinks, {uriLink, jumpLink}, false);
    ASSERT_TRUE(w1.isOk()) << w1.error().message.toStdString();

    auto r1 = PdfFormEngine::readLinks(withLinks);
    ASSERT_TRUE(r1.isOk()) << r1.error().message.toStdString();
    ASSERT_EQ(r1.value().size(), 2);
    EXPECT_EQ(r1.value()[0].kind, PdfLinkKind::Uri);
    EXPECT_EQ(r1.value()[0].uri, "https://example.com");
    EXPECT_EQ(r1.value()[1].kind, PdfLinkKind::InternalPage);
    EXPECT_EQ(r1.value()[1].targetPageIndex, 0);

    auto w2 = PdfFormEngine::writeLinks(withLinks, cleared, {}, false);
    ASSERT_TRUE(w2.isOk());
    auto r2 = PdfFormEngine::readLinks(cleared);
    ASSERT_TRUE(r2.isOk());
    EXPECT_TRUE(r2.value().isEmpty());

    // Newly added visible links sit side-by-side horizontally at the top-left corner with tight hitboxes
    PdfLinkInfo shortLink;
    shortLink.id = "new_1";
    shortLink.pageIndex = 0;
    shortLink.kind = PdfLinkKind::Uri;
    shortLink.uri = "https://github.com";
    shortLink.displayText = "github";
    PdfLinkInfo secondLink;
    secondLink.id = "new_2";
    secondLink.pageIndex = 0;
    secondLink.kind = PdfLinkKind::InternalPage;
    secondLink.targetPageIndex = 0;
    secondLink.displayText = "goto page 1";
    const QString tightOut = dir.filePath("with_tight_link.pdf");
    auto w3 = PdfFormEngine::writeLinks(src, tightOut, {shortLink, secondLink}, false);
    ASSERT_TRUE(w3.isOk());
    auto r3 = PdfFormEngine::readLinks(tightOut);
    ASSERT_TRUE(r3.isOk());
    ASSERT_EQ(r3.value().size(), 2);
    EXPECT_DOUBLE_EQ(r3.value()[0].rectPdf.left(), 18.0);
    EXPECT_LT(r3.value()[0].rectPdf.width(), 55.0);
    EXPECT_DOUBLE_EQ(r3.value()[1].rectPdf.top(), r3.value()[0].rectPdf.top());
    EXPECT_GT(r3.value()[1].rectPdf.left(), r3.value()[0].rectPdf.right() + 10.0);
}
