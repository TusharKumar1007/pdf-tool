#include "core/Logger.hpp"
#include "core/SingleInstance.hpp"
#include "settings/SettingsService.hpp"
#include "settings/ThemeService.hpp"
#include "ui/MainWindow.hpp"

#include <QApplication>
#include <QFileInfo>
#include <QIcon>
#include <QStringList>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

void bringWindowToFront(QWidget* window) {
    if (!window) {
        return;
    }
    if (window->windowState() & Qt::WindowMinimized) {
        window->setWindowState((window->windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    }
    if (!window->isVisible()) {
        window->show();
    }
#ifdef Q_OS_WIN
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (hwnd) {
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        } else {
            ShowWindow(hwnd, SW_SHOW);
        }
        SetForegroundWindow(hwnd);
    }
#endif
    window->raise();
    window->activateWindow();
}

} // namespace

int main(int argc, char* argv[]) {
    QCoreApplication::setOrganizationName("PDFStudio");
    QCoreApplication::setApplicationName("PDF Studio");
    QCoreApplication::setApplicationVersion("2.2.0");

    QApplication app(argc, argv);
    app.setWindowIcon(QIcon(":/icons/app.ico"));

    // Collect absolute paths for any PDF arguments (e.g. "Open With" or Explorer double-click)
    QStringList pdfArgs;
    for (int i = 1; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg.endsWith(".pdf", Qt::CaseInsensitive) && QFileInfo::exists(arg)) {
            pdfArgs.append(QFileInfo(arg).absoluteFilePath());
        }
    }

    // If PDF Studio is already running, grant it foreground permission, forward the files, and exit
#ifdef Q_OS_WIN
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    pdfstudio::SingleInstance singleInstance;
    if (singleInstance.notifyExistingInstance(pdfArgs)) {
        return 0;
    }
    if (!singleInstance.startServer()) {
        // Handle rare race when multiple PDFs are opened at the exact same instant
        if (singleInstance.notifyExistingInstance(pdfArgs, 1200)) {
            return 0;
        }
    }

    pdfstudio::Logger::init();

    pdfstudio::SettingsService settings;
    pdfstudio::MainWindow window(&settings);
    pdfstudio::ThemeService::apply(app, &window, settings.theme());

    QObject::connect(&singleInstance, &pdfstudio::SingleInstance::filesReceived,
                     &window, [&window](const QStringList& paths) {
        for (const QString& path : paths) {
            if (path.endsWith(".pdf", Qt::CaseInsensitive) && QFileInfo::exists(path)) {
                window.openPdfFile(QFileInfo(path).absoluteFilePath());
            }
        }
        bringWindowToFront(&window);
    });

    QObject::connect(&singleInstance, &pdfstudio::SingleInstance::activateRequested,
                     &window, [&window]() {
        bringWindowToFront(&window);
    });

    window.show();

    for (const QString& path : pdfArgs) {
        window.openPdfFile(path);
    }

    const int exitCode = app.exec();
    pdfstudio::Logger::shutdown();
    return exitCode;
}
