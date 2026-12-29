#pragma once

#include "settings/SettingsService.hpp"

#include <QString>

class QWidget;

namespace pdfstudio {

/**
 * Modern theme-aware modal password dialog used by both PDF Reader and PDF Tools.
 * Displays an inline error banner when errorMessage is non-empty.
 */
QString promptForPdfPassword(QWidget* parent,
                             const QString& fileName,
                             AppTheme theme,
                             const QString& errorMessage = {},
                             bool* accepted = nullptr,
                             const QString& subtitleText = {});

} // namespace pdfstudio
