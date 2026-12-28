#include "core/PageRangeParser.hpp"
#include "core/UndoStack.hpp"
#include "engines/image/ImageToPdfWriter.hpp"
#include "engines/pdf/PdfiumEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QImage>
#include <QTemporaryDir>
#include <gtest/gtest.h>

namespace {

void ensureQtImagePlugins() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "PdfStudioTests";
        static char* argv[] = {arg0, nullptr};
        static QCoreApplication app(argc, argv);
        Q_UNUSED(app);
    }
}

QString createTestImage(const QString& dir, const QString& name, int w, int h, const QColor& color, const char* fmt) {
    ensureQtImagePlugins();
    QImage img(w, h, QImage::Format_ARGB32);
    img.fill(color);
    const QString path = QDir(dir).filePath(name);
    EXPECT_TRUE(img.save(path, fmt)) << "Failed saving test image: " << path.toStdString();
    return path;
}

TEST(PageRangeParserTest, ParsesSingleRangesAndMixed) {
    auto res = pdfstudio::PageRangeParser::parsePageList("1-3, 5, 8-9", 10);
    ASSERT_TRUE(res.isOk());
    EXPECT_EQ(res.value(), (QVector<int>{0, 1, 2, 4, 7, 8}));
}

TEST(PageRangeParserTest, RejectsInvalidAndOutOfRange) {
    EXPECT_TRUE(pdfstudio::PageRangeParser::parseRanges("", 10).isErr());
    EXPECT_TRUE(pdfstudio::PageRangeParser::parseRanges("0-3", 10).isErr());
    EXPECT_TRUE(pdfstudio::PageRangeParser::parseRanges("5-12", 10).isErr());
    EXPECT_TRUE(pdfstudio::PageRangeParser::parseRanges("7-4", 10).isErr());
    EXPECT_TRUE(pdfstudio::PageRangeParser::parseRanges("abc", 10).isErr());
}

TEST(PageRangeParserTest, SplitsEveryNPages) {
    const auto chunks = pdfstudio::PageRangeParser::splitEveryN(7, 3);
    ASSERT_EQ(chunks.size(), 3);
    EXPECT_EQ(chunks[0].startZeroBased, 0);
    EXPECT_EQ(chunks[0].endZeroBased, 2);
    EXPECT_EQ(chunks[1].startZeroBased, 3);
    EXPECT_EQ(chunks[1].endZeroBased, 5);
    EXPECT_EQ(chunks[2].startZeroBased, 6);
    EXPECT_EQ(chunks[2].endZeroBased, 6);
}

TEST(ImageToPdfTest, ConvertsPortraitAndLandscapeImagesToValidPdf) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString portrait = createTestImage(temp.path(), "portrait.png", 400, 600, QColor(40, 120, 220, 200), "PNG");
    const QString landscape = createTestImage(temp.path(), "landscape.jpg", 800, 500, QColor(220, 90, 60), "JPG");
    const QString outPdf = QDir(temp.path()).filePath("out.pdf");

    pdfstudio::ImageToPdfOptions opts;
    opts.pageSize = pdfstudio::PageSizePreset::A4;
    opts.orientation = pdfstudio::PageOrientation::Auto;
    opts.fitMode = pdfstudio::ImageFitMode::FitToPage;
    opts.marginMm = 10.0;
    opts.oneImagePerPage = true;

    const auto res = pdfstudio::ImageToPdfWriter::convert(
        {{portrait, 0}, {landscape, 90}}, outPdf, opts);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();

    pdfstudio::PdfiumEngine pdfium;
    auto openRes = pdfium.openDocument(outPdf);
    ASSERT_TRUE(openRes.isOk());
    EXPECT_EQ(openRes.value().pageCount, 2);

    auto r0 = pdfium.renderPage(openRes.value().docId, 0, 0.5, pdfstudio::ReadingMode::Light);
    ASSERT_TRUE(r0.isOk());
    EXPECT_FALSE(r0.value().isNull());
    pdfium.closeDocument(openRes.value().docId);
}

TEST(ImageToPdfTest, SupportsGridContactSheetMode) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString i1 = createTestImage(temp.path(), "i1.png", 200, 200, Qt::red, "PNG");
    const QString i2 = createTestImage(temp.path(), "i2.png", 200, 200, Qt::green, "PNG");
    const QString i3 = createTestImage(temp.path(), "i3.png", 200, 200, Qt::blue, "PNG");
    const QString outPdf = QDir(temp.path()).filePath("grid.pdf");

    pdfstudio::ImageToPdfOptions opts;
    opts.oneImagePerPage = false;

    const auto res = pdfstudio::ImageToPdfWriter::convert({{i1, 0}, {i2, 0}, {i3, 0}}, outPdf, opts);
    ASSERT_TRUE(res.isOk()) << res.error().message.toStdString();

    pdfstudio::QpdfEngine qpdf;
    auto countRes = qpdf.getPageCount(outPdf);
    ASSERT_TRUE(countRes.isOk());
    EXPECT_EQ(countRes.value(), 1);
}

TEST(ImageToPdfTest, RejectsEmptyInputList) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const auto res = pdfstudio::ImageToPdfWriter::convert(
        {}, QDir(temp.path()).filePath("empty.pdf"), {});
    EXPECT_TRUE(res.isErr());
    EXPECT_EQ(res.error().code, "NO_IMAGES");
}

TEST(UndoStackTest, SupportsUndoRedoBranchResetAndMaxDepth) {
    pdfstudio::UndoStack<int> stack(3);
    EXPECT_FALSE(stack.canUndo());
    EXPECT_FALSE(stack.canRedo());

    stack.push(1);
    stack.push(2);
    stack.push(3);
    stack.push(4); // evicts 1 (maxDepth = 3)
    EXPECT_TRUE(stack.canUndo());

    auto u1 = stack.undo(5);
    ASSERT_TRUE(u1.has_value());
    EXPECT_EQ(*u1, 4);
    EXPECT_TRUE(stack.canRedo());

    auto r1 = stack.redo(*u1);
    ASSERT_TRUE(r1.has_value());
    EXPECT_EQ(*r1, 5);

    auto u2 = stack.undo(5);
    ASSERT_TRUE(u2.has_value());
    stack.push(99); // clears redo branch
    EXPECT_FALSE(stack.canRedo());
}

} // namespace
