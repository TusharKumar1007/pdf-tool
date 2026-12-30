#include "engines/image/ImageToPdfWriter.hpp"
#include "engines/pdf/PdfiumEngine.hpp"

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QImage>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>

namespace {

void ensureQtAppForStage3() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "PdfStudioTests";
        static char* argv[] = {arg0, nullptr};
        static QCoreApplication app(argc, argv);
        Q_UNUSED(app);
    }
}

QString createMultiPagePdf(const QString& dir, const QString& fileName, int pageCount) {
    ensureQtAppForStage3();
    QVector<pdfstudio::ImageItemInput> items;
    for (int i = 0; i < pageCount; ++i) {
        QImage img(160, 220, QImage::Format_RGB32);
        img.fill(QColor(240, 240, 245));
        const QString imgPath = QDir(dir).filePath(QString("s3_p_%1.png").arg(i));
        EXPECT_TRUE(img.save(imgPath, "PNG"));
        pdfstudio::ImageItemInput item;
        item.filePath = imgPath;
        items.append(item);
    }
    const QString outPath = QDir(dir).filePath(fileName);
    pdfstudio::ImageToPdfOptions opts;
    opts.pageSize = pdfstudio::PageSizePreset::A4;
    const auto res = pdfstudio::ImageToPdfWriter::convert(items, outPath, opts);
    EXPECT_TRUE(res.isOk()) << res.error().message.toStdString();
    return outPath;
}

void attachSampleOutlines(const QString& inPath, const QString& outPath) {
    QPDF pdf;
    pdf.processFile(inPath.toUtf8().constData());
    QPDFPageDocumentHelper dh(pdf);
    auto pages = dh.getAllPages();
    ASSERT_GE(pages.size(), 3);

    auto makeDest = [&](size_t idx) {
        auto arr = QPDFObjectHandle::newArray();
        arr.appendItem(pages[idx].getObjectHandle());
        arr.appendItem(QPDFObjectHandle::newName("/Fit"));
        return arr;
    };

    auto outlines = pdf.makeIndirectObject(QPDFObjectHandle::newDictionary());
    auto ch1 = pdf.makeIndirectObject(QPDFObjectHandle::newDictionary());
    auto ch1_1 = pdf.makeIndirectObject(QPDFObjectHandle::newDictionary());
    auto ch2 = pdf.makeIndirectObject(QPDFObjectHandle::newDictionary());

    ch1_1.replaceKey("/Title", QPDFObjectHandle::newUnicodeString("Section 1.1"));
    ch1_1.replaceKey("/Parent", ch1);
    ch1_1.replaceKey("/Dest", makeDest(1));

    ch1.replaceKey("/Title", QPDFObjectHandle::newUnicodeString("Chapter 1"));
    ch1.replaceKey("/Parent", outlines);
    ch1.replaceKey("/First", ch1_1);
    ch1.replaceKey("/Last", ch1_1);
    ch1.replaceKey("/Count", QPDFObjectHandle::newInteger(1));
    ch1.replaceKey("/Next", ch2);
    ch1.replaceKey("/Dest", makeDest(0));

    ch2.replaceKey("/Title", QPDFObjectHandle::newUnicodeString("Chapter 2"));
    ch2.replaceKey("/Parent", outlines);
    ch2.replaceKey("/Prev", ch1);
    ch2.replaceKey("/Dest", makeDest(2));

    outlines.replaceKey("/Type", QPDFObjectHandle::newName("/Outlines"));
    outlines.replaceKey("/First", ch1);
    outlines.replaceKey("/Last", ch2);
    outlines.replaceKey("/Count", QPDFObjectHandle::newInteger(3));

    pdf.getRoot().replaceKey("/Outlines", outlines);

    QPDFWriter writer(pdf, outPath.toUtf8().constData());
    writer.write();
}

} // namespace

TEST(Stage3Test, TocOnClosedDocumentReturnsError) {
    pdfstudio::PdfiumEngine engine;
    const auto res = engine.getTableOfContents(99999);
    EXPECT_TRUE(res.isErr());
    EXPECT_EQ(res.error().code, "DOC_CLOSED");
}

TEST(Stage3Test, TocOnPdfWithoutBookmarksReturnsEmpty) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString pdfPath = createMultiPagePdf(tmp.path(), "no_toc.pdf", 2);

    pdfstudio::PdfiumEngine engine;
    const auto openRes = engine.openDocument(pdfPath);
    ASSERT_TRUE(openRes.isOk());

    const auto tocRes = engine.getTableOfContents(openRes.value().docId);
    ASSERT_TRUE(tocRes.isOk());
    EXPECT_TRUE(tocRes.value().isEmpty());

    engine.closeDocument(openRes.value().docId);
}

TEST(Stage3Test, TocParsesNestedBookmarksAndDestinations) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString rawPath = createMultiPagePdf(tmp.path(), "raw_toc.pdf", 3);
    const QString outPath = QDir(tmp.path()).filePath("with_toc.pdf");
    attachSampleOutlines(rawPath, outPath);

    pdfstudio::PdfiumEngine engine;
    const auto openRes = engine.openDocument(outPath);
    ASSERT_TRUE(openRes.isOk());

    const auto tocRes = engine.getTableOfContents(openRes.value().docId);
    ASSERT_TRUE(tocRes.isOk());
    const auto& items = tocRes.value();
    ASSERT_EQ(items.size(), 2);

    EXPECT_EQ(items[0].title, "Chapter 1");
    EXPECT_EQ(items[0].pageIndex, 0);
    ASSERT_EQ(items[0].children.size(), 1);
    EXPECT_EQ(items[0].children[0].title, "Section 1.1");
    EXPECT_EQ(items[0].children[0].pageIndex, 1);

    EXPECT_EQ(items[1].title, "Chapter 2");
    EXPECT_EQ(items[1].pageIndex, 2);
    EXPECT_TRUE(items[1].children.isEmpty());

    engine.closeDocument(openRes.value().docId);
}
