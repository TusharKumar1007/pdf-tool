#include "core/AppPaths.hpp"

#include <QDir>
#include <QStandardPaths>

namespace pdfstudio {

namespace {
QString ensureDir(const QString& path) {
    QDir dir(path);
    if (!dir.exists()) {
        dir.mkpath(".");
    }
    return path;
}
} // namespace

QString AppPaths::appDataDir() {
    return ensureDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
}

QString AppPaths::logsDir() {
    return ensureDir(appDataDir() + "/logs");
}

QString AppPaths::cacheDir() {
    return ensureDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation));
}

QString AppPaths::configFilePath() {
    return appDataDir() + "/settings.ini";
}

} // namespace pdfstudio
