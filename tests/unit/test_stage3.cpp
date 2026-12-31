#include "engines/image/ImageToPdfWriter.hpp"
#include "engines/pdf/PdfAnnotationEngine.hpp"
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

TEST(Stage3Test, AnnotationsRoundTripAllNineTypes) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString srcPath = createMultiPagePdf(tmp.path(), "annot_src.pdf", 2);
    const QString dstPath = QDir(tmp.path()).filePath("annot_dst.pdf");

    QVector<pdfstudio::PdfAnnotation> input;

    auto makeBase = [](pdfstudio::AnnotationType t, int page, const QString& id, const QColor& c) {
        pdfstudio::PdfAnnotation a;
        a.id = id;
        a.type = t;
        a.pageIndex = page;
        a.color = c;
        return a;
    };

    // 1. Highlight
    {
        auto a = makeBase(pdfstudio::AnnotationType::Highlight, 0, "hl_1", QColor("#FFE066"));
        a.opacity = 0.4;
        a.quadRects = {QRectF(QPointF(50, 700), QPointF(260, 718)),
                       QRectF(QPointF(50, 678), QPointF(190, 696))};
        a.contents = "Important passage";
        input.append(a);
    }
    // 2. Underline
    {
        auto a = makeBase(pdfstudio::AnnotationType::Underline, 0, "ul_1", QColor("#2563EB"));
        a.quadRects = {QRectF(QPointF(50, 640), QPointF(220, 655))};
        input.append(a);
    }
    // 3. Strikethrough
    {
        auto a = makeBase(pdfstudio::AnnotationType::Strikethrough, 0, "st_1", QColor("#DC2626"));
        a.quadRects = {QRectF(QPointF(50, 610), QPointF(200, 624))};
        input.append(a);
    }
    // 4. StickyNote
    {
        auto a = makeBase(pdfstudio::AnnotationType::StickyNote, 0, "note_1", QColor("#FBBF24"));
        a.rect = QRectF(320, 680, 22, 22);
        a.contents = "Remember to verify this quote";
        a.author = "Reviewer";
        input.append(a);
    }
    // 5. FreeText
    {
        auto a = makeBase(pdfstudio::AnnotationType::FreeText, 0, "ft_1", QColor("#111827"));
        a.rect = QRectF(50, 500, 220, 60);
        a.fontSize = 14.0;
        a.contents = "Added heading note";
        input.append(a);
    }
    // 6. Ink
    {
        auto a = makeBase(pdfstudio::AnnotationType::Ink, 1, "ink_1", QColor("#10B981"));
        a.borderWidth = 2.5;
        a.inkPaths = {{QPointF(60, 700), QPointF(90, 720), QPointF(140, 690)}};
        input.append(a);
    }
    // 7. Rectangle
    {
        auto a = makeBase(pdfstudio::AnnotationType::Rectangle, 1, "rect_1", QColor("#E11D48"));
        a.rect = QRectF(60, 560, 180, 90);
        a.borderWidth = 2.0;
        input.append(a);
    }
    // 8. Ellipse
    {
        auto a = makeBase(pdfstudio::AnnotationType::Ellipse, 1, "ell_1", QColor("#7C3AED"));
        a.rect = QRectF(280, 560, 120, 80);
        a.borderWidth = 2.0;
        input.append(a);
    }
    // 9. Line
    {
        auto a = makeBase(pdfstudio::AnnotationType::Line, 1, "line_1", QColor("#0EA5E9"));
        a.lineStart = QPointF(60, 480);
        a.lineEnd = QPointF(300, 520);
        a.borderWidth = 2.2;
        input.append(a);
    }

    const auto saveRes = pdfstudio::PdfAnnotationEngine::saveAnnotations(srcPath, dstPath, input, false);
    ASSERT_TRUE(saveRes.isOk()) << saveRes.error().message.toStdString();

    const auto readRes = pdfstudio::PdfAnnotationEngine::readAnnotations(dstPath);
    ASSERT_TRUE(readRes.isOk()) << readRes.error().message.toStdString();
    const auto& loaded = readRes.value();
    ASSERT_EQ(loaded.size(), input.size());

    EXPECT_EQ(loaded[0].id, "hl_1");
    EXPECT_EQ(loaded[0].type, pdfstudio::AnnotationType::Highlight);
    EXPECT_EQ(loaded[0].quadRects.size(), 2);
    EXPECT_EQ(loaded[0].contents, "Important passage");

    EXPECT_EQ(loaded[3].type, pdfstudio::AnnotationType::StickyNote);
    EXPECT_EQ(loaded[3].author, "Reviewer");

    EXPECT_EQ(loaded[5].type, pdfstudio::AnnotationType::Ink);
    ASSERT_EQ(loaded[5].inkPaths.size(), 1);
    EXPECT_EQ(loaded[5].inkPaths[0].size(), 3);

    EXPECT_EQ(loaded[8].type, pdfstudio::AnnotationType::Line);
    EXPECT_NEAR(loaded[8].lineEnd.x(), 300.0, 0.01);

    // Ensure PDFium opens and renders both annotated pages cleanly
    pdfstudio::PdfiumEngine engine;
    const auto openRes = engine.openDocument(dstPath);
    ASSERT_TRUE(openRes.isOk());
    const auto r0 = engine.renderPage(openRes.value().docId, 0, 1.0, pdfstudio::ReadingMode::Light);
    const auto r1 = engine.renderPage(openRes.value().docId, 1, 1.0, pdfstudio::ReadingMode::Light);
    EXPECT_TRUE(r0.isOk() && !r0.value().isNull());
    EXPECT_TRUE(r1.isOk() && !r1.value().isNull());
    engine.closeDocument(openRes.value().docId);
}

TEST(Stage3Test, AnnotationsPreserveExistingLinkAndRejectOverwrite) {
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const QString rawPath = createMultiPagePdf(tmp.path(), "link_raw.pdf", 1);
    const QString withLink = QDir(tmp.path()).filePath("with_link.pdf");
    const QString outPath = QDir(tmp.path()).filePath("with_link_and_note.pdf");

    // Inject a /Link annotation onto page 0
    {
        QPDF pdf;
        pdf.processFile(rawPath.toUtf8().constData());
        QPDFPageDocumentHelper dh(pdf);
        auto pageDict = dh.getAllPages()[0].getObjectHandle();
        auto link = pdf.makeIndirectObject(QPDFObjectHandle::newDictionary());
        link.replaceKey("/Type", QPDFObjectHandle::newName("/Annot"));
        link.replaceKey("/Subtype", QPDFObjectHandle::newName("/Link"));
        auto rect = QPDFObjectHandle::newArray();
        rect.appendItem(QPDFObjectHandle::newReal(20));
        rect.appendItem(QPDFObjectHandle::newReal(20));
        rect.appendItem(QPDFObjectHandle::newReal(120));
        rect.appendItem(QPDFObjectHandle::newReal(40));
        link.replaceKey("/Rect", rect);
        auto arr = QPDFObjectHandle::newArray();
        arr.appendItem(link);
        pageDict.replaceKey("/Annots", arr);
        QPDFWriter writer(pdf, withLink.toUtf8().constData());
        writer.write();
    }

    pdfstudio::PdfAnnotation note;
    note.id = "note_keep_link";
    note.pageIndex = 0;
    note.type = pdfstudio::AnnotationType::StickyNote;
    note.rect = QRectF(200, 200, 22, 22);
    note.contents = "Check link";

    // Refuse overwriting source when allowOverwriteInPlace is false
    const auto blocked = pdfstudio::PdfAnnotationEngine::saveAnnotations(withLink, withLink, {note}, false);
    EXPECT_TRUE(blocked.isErr());

    const auto ok = pdfstudio::PdfAnnotationEngine::saveAnnotations(withLink, outPath, {note}, false);
    ASSERT_TRUE(ok.isOk()) << ok.error().message.toStdString();

    // Verify both /Link and /Text exist in output /Annots
    QPDF check;
    check.processFile(outPath.toUtf8().constData());
    QPDFPageDocumentHelper dh(check);
    auto annots = dh.getAllPages()[0].getObjectHandle().getKey("/Annots");
    ASSERT_TRUE(annots.isArray());
    EXPECT_EQ(annots.getArrayNItems(), 2);
}
