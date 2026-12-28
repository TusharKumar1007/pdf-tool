#pragma once

#include "settings/SettingsService.hpp"

#include <QColor>
#include <QString>

class QApplication;
class QWidget;

namespace pdfstudio {

struct ThemePalette {
    QColor windowBg;
    QColor surfaceBg;
    QColor surfaceAltBg;
    QColor sidebarBg;
    QColor border;
    QColor textPrimary;
    QColor textSecondary;
    QColor accent;
    QColor accentHover;
    QColor accentText;
    QColor canvasBg;
    QColor danger;
    bool isDark = false;
};

class ThemeService {
public:
    static ThemePalette paletteFor(AppTheme theme);
    static QString buildStylesheet(AppTheme theme);
    static void apply(QApplication& app, QWidget* mainWindow, AppTheme theme);
};

} // namespace pdfstudio
