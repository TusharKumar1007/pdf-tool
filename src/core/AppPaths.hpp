#pragma once

#include <QString>

namespace pdfstudio {

class AppPaths {
public:
    static QString appDataDir();
    static QString logsDir();
    static QString cacheDir();
    static QString configFilePath();
};

} // namespace pdfstudio
