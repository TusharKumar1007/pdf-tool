#include "core/FileSafety.hpp"
#include "core/SingleInstance.hpp"
#include "engines/pdf/PdfiumEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <atomic>
#include <thread>
#include <gtest/gtest.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>
#include <qpdf/QPDFWriter.hh>

namespace {

QString createSamplePdf(const QString& dir, const QString& name, int pages) {
    const QString path = QDir(dir).filePath(name);
    QPDF pdf;
    pdf.emptyPDF();
    QPDFPageDocumentHelper helper(pdf);
    for (int i = 0; i < pages; ++i) {
        QPDFObjectHandle page = pdf.makeIndirectObject(QPDFObjectHandle::parse(
            "<< /Type /Page /MediaBox [0 0 612 792] /Resources << >> >>"));
        helper.addPage(page, false);
    }
    QPDFWriter writer(pdf, path.toUtf8().constData());
    writer.write();
    return path;
}

TEST(FileSafetyTest, RejectsMissingInputFile) {
    const auto res = pdfstudio::FileSafety::validateInputPdfPath("Z:/nonexistent/does_not_exist.pdf");
    EXPECT_TRUE(res.isErr());
    EXPECT_EQ(res.error().code, "NOT_FOUND");
}

TEST(FileSafetyTest, ProtectsOriginalSourceFromOverwrite) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString src = createSamplePdf(temp.path(), "source.pdf", 1);

    const auto res = pdfstudio::FileSafety::validateOutputPath(src, {src}, true);
    EXPECT_TRUE(res.isErr());
    EXPECT_EQ(res.error().code, "SOURCE_PROTECTED");
}

TEST(PdfEnginesTest, PdfiumOpensAndRendersGeneratedPdf) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString src = createSamplePdf(temp.path(), "sample.pdf", 2);

    pdfstudio::PdfiumEngine pdfium;
    auto openRes = pdfium.openDocument(src);
    ASSERT_TRUE(openRes.isOk()) << openRes.error().message.toStdString();
    EXPECT_EQ(openRes.value().pageCount, 2);

    auto renderRes = pdfium.renderPage(openRes.value().docId, 0, 0.5, pdfstudio::ReadingMode::Light);
    ASSERT_TRUE(renderRes.isOk());
    EXPECT_FALSE(renderRes.value().isNull());

    auto darkRes = pdfium.renderPage(openRes.value().docId, 0, 0.5, pdfstudio::ReadingMode::Dark);
    ASSERT_TRUE(darkRes.isOk());
    EXPECT_FALSE(darkRes.value().isNull());

    pdfium.closeDocument(openRes.value().docId);
}

TEST(PdfEnginesTest, PdfiumRejectsCorruptFileGracefully) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString bad = QDir(temp.path()).filePath("corrupt.pdf");
    QFile f(bad);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("NOT A REAL PDF FILE");
    f.close();

    pdfstudio::PdfiumEngine pdfium;
    auto res = pdfium.openDocument(bad);
    EXPECT_TRUE(res.isErr());
}

TEST(PdfEnginesTest, QpdfMergesAndExtractsPagesLosslessly) {
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const QString a = createSamplePdf(temp.path(), "a.pdf", 2);
    const QString b = createSamplePdf(temp.path(), "b.pdf", 3);
    const QString merged = QDir(temp.path()).filePath("merged.pdf");
    const QString extracted = QDir(temp.path()).filePath("extracted.pdf");

    pdfstudio::QpdfEngine qpdf;
    auto mergeRes = qpdf.mergePdfs({a, b}, merged);
    ASSERT_TRUE(mergeRes.isOk()) << mergeRes.error().message.toStdString();
    auto countRes = qpdf.getPageCount(merged);
    ASSERT_TRUE(countRes.isOk());
    EXPECT_EQ(countRes.value(), 5);

    auto extRes = qpdf.extractPages(merged, {{0, 0}, {4, 90}}, extracted);
    ASSERT_TRUE(extRes.isOk()) << extRes.error().message.toStdString();
    auto extCount = qpdf.getPageCount(extracted);
    ASSERT_TRUE(extCount.isOk());
    EXPECT_EQ(extCount.value(), 2);
}

TEST(SingleInstanceTest, ForwardsFilePathsAndActivation) {
    const QString serverName =
        QStringLiteral("PdfStudio_Test_%1").arg(QUuid::createUuid().toString(QUuid::Id128));

    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "PdfStudioTests";
        static char* argv[] = {arg0, nullptr};
        static QCoreApplication app(argc, argv);
        Q_UNUSED(app);
    }

    pdfstudio::SingleInstance server(serverName);
    ASSERT_TRUE(server.startServer()) << server.lastError().toStdString();

    QStringList receivedFiles;
    int activateCount = 0;
    QObject::connect(&server, &pdfstudio::SingleInstance::filesReceived,
                     &server, [&](const QStringList& paths) { receivedFiles = paths; });
    QObject::connect(&server, &pdfstudio::SingleInstance::activateRequested,
                     &server, [&]() { ++activateCount; });

    pdfstudio::SingleInstance client(serverName);
    const QStringList expected = {QStringLiteral("C:/Docs/first.pdf"),
                                  QStringLiteral("C:/Docs/second.pdf")};

    std::atomic<bool> sentFirst{false};
    std::thread sender1([&]() {
        sentFirst.store(client.notifyExistingInstance(expected));
    });

    QElapsedTimer timer;
    timer.start();
    while (receivedFiles.isEmpty() && timer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    sender1.join();
    ASSERT_TRUE(sentFirst.load());
    EXPECT_EQ(receivedFiles, expected);

    std::atomic<bool> sentSecond{false};
    std::thread sender2([&]() {
        sentSecond.store(client.notifyExistingInstance({}));
    });

    timer.restart();
    while (activateCount == 0 && timer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
    sender2.join();
    ASSERT_TRUE(sentSecond.load());
    EXPECT_EQ(activateCount, 1);
}

} // namespace
