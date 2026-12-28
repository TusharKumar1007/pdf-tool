#pragma once

#include <QString>

class QWidget;

namespace pdfstudio {

class Platform {
public:
    static void applyWindowTheme(QWidget* window, bool dark);
    static void revealInFileManager(const QString& filePath);
};

} // namespace pdfstudio
