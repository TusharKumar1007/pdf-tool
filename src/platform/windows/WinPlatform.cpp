#include "platform/Platform.hpp"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QWidget>

#ifdef Q_OS_WIN
#include <windows.h>
#include <dwmapi.h>
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#endif

namespace pdfstudio {

void Platform::applyWindowTheme(QWidget* window, bool dark) {
#ifdef Q_OS_WIN
    if (!window) {
        return;
    }
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) {
        return;
    }
    BOOL value = dark ? TRUE : FALSE;
    // Supported on Windows 10 20H1+ and Windows 11; harmlessly ignored on older builds.
    DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &value, sizeof(value));
#else
    Q_UNUSED(window);
    Q_UNUSED(dark);
#endif
}

void Platform::revealInFileManager(const QString& filePath) {
#ifdef Q_OS_WIN
    const QString nativePath = QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath());
    QProcess::startDetached("explorer.exe", {"/select,", nativePath});
#else
    Q_UNUSED(filePath);
#endif
}

} // namespace pdfstudio
