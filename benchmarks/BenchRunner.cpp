#include "engines/image/ImageToPdfWriter.hpp"
#include "engines/pdf/PdfiumEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QImage>
#include <QTemporaryDir>
#include <chrono>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace {

using Clock = std::chrono::steady_clock;

double msSince(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

double peakMemoryMB() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
    }
#endif
    return -1.0;
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication app(argc, argv);
    Q_UNUSED(app);
    QTemporaryDir temp;
    if (!temp.isValid()) {
        std::cerr << "Failed to create temporary directory.\n";
        return 1;
    }

    // Create 10 synthetic 1200x1600 JPEG images
    QVector<pdfstudio::ImageItemInput> imgs;
    for (int i = 0; i < 10; ++i) {
        QImage im(1200, 1600, QImage::Format_RGB888);
        im.fill(QColor((i * 23) % 255, (i * 57) % 255, (i * 91) % 255));
        const QString p = QDir(temp.path()).filePath(QString("img_%1.jpg").arg(i));
        if (!im.save(p, "JPG", 90)) {
            std::cerr << "Failed to save synthetic JPEG (check imageformats/qjpeg.dll).\n";
            return 1;
        }
        imgs.append({p, 0});
    }

    const QString pdf1 = QDir(temp.path()).filePath("bench1.pdf");
    const QString pdf2 = QDir(temp.path()).filePath("bench2.pdf");
    const QString merged = QDir(temp.path()).filePath("merged.pdf");
    const QString split = QDir(temp.path()).filePath("split.pdf");

    auto t0 = Clock::now();
    pdfstudio::ImageToPdfOptions opts;
    auto imgRes = pdfstudio::ImageToPdfWriter::convert(imgs, pdf1, opts);
    const double img2PdfMs = msSince(t0);
    if (imgRes.isErr()) {
        std::cerr << "ImageToPdf failed: " << imgRes.error().message.toStdString() << "\n";
        return 1;
    }
    pdfstudio::ImageToPdfWriter::convert(imgs, pdf2, opts);

    pdfstudio::QpdfEngine qpdf;
    t0 = Clock::now();
    qpdf.mergePdfs({pdf1, pdf2}, merged);
    const double mergeMs = msSince(t0);

    t0 = Clock::now();
    QVector<pdfstudio::PageSpec> subset{{0, 0}, {5, 90}, {10, 0}, {19, 180}};
    qpdf.extractPages(merged, subset, split);
    const double splitMs = msSince(t0);

    pdfstudio::PdfiumEngine pdfium;
    t0 = Clock::now();
    auto openRes = pdfium.openDocument(merged);
    const double openMs = msSince(t0);
    if (openRes.isErr()) {
        std::cerr << "PDFium open failed: " << openRes.error().message.toStdString() << "\n";
        return 1;
    }

    t0 = Clock::now();
    pdfium.renderPage(openRes.value().docId, 0, 1.33, pdfstudio::ReadingMode::Light);
    const double firstRenderMs = msSince(t0);

    t0 = Clock::now();
    for (int i = 0; i < 10; ++i) {
        pdfium.renderPage(openRes.value().docId, i, 0.22, pdfstudio::ReadingMode::Light);
    }
    const double thumbs10Ms = msSince(t0);
    pdfium.closeDocument(openRes.value().docId);

    std::cout << "=== PdfStudioBench Results ===\n";
    std::cout << "Image-to-PDF (10x 1200x1600 JPG): " << img2PdfMs << " ms\n";
    std::cout << "QPDF Merge (20 pages total)     : " << mergeMs << " ms\n";
    std::cout << "QPDF Split/Rotate (4 pages)     : " << splitMs << " ms\n";
    std::cout << "PDFium Open (20-page PDF)       : " << openMs << " ms\n";
    std::cout << "PDFium First Page Render (100%) : " << firstRenderMs << " ms\n";
    std::cout << "PDFium 10 Thumbnails (0.22x)    : " << thumbs10Ms << " ms\n";
    std::cout << "Peak Process Working Set        : " << peakMemoryMB() << " MB\n";
    return 0;
}
