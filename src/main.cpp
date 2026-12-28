#include "core/Logger.hpp"
#include "settings/SettingsService.hpp"
#include "settings/ThemeService.hpp"
#include "ui/MainWindow.hpp"

#include <QApplication>
#include <QFileInfo>
#include <QIcon>

int main(int argc, char* argv[]) {
    QCoreApplication::setOrganizationName("PDFStudio");
    QCoreApplication::setApplicationName("PDF Studio");
    QCoreApplication::setApplicationVersion("2.0.0");

    QApplication app(argc, argv);
    app.setWindowIcon(QIcon(":/icons/app.ico"));

    pdfstudio::Logger::init();

    pdfstudio::SettingsService settings;
    pdfstudio::MainWindow window(&settings);
    pdfstudio::ThemeService::apply(app, &window, settings.theme());

    window.show();

    // Open any PDF paths passed on the command line (e.g., "Open With" or drag onto exe)
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg.endsWith(".pdf", Qt::CaseInsensitive) && QFileInfo::exists(arg)) {
            window.openPdfFile(arg);
        }
    }

    const int exitCode = app.exec();
    pdfstudio::Logger::shutdown();
    return exitCode;
}
