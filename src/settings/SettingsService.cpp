#include "settings/SettingsService.hpp"
#include "core/AppPaths.hpp"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <algorithm>

namespace pdfstudio {

SettingsService::SettingsService(QObject* parent)
    : QObject(parent),
      m_settings(AppPaths::configFilePath(), QSettings::IniFormat) {}

AppTheme SettingsService::theme() const {
    const int val = m_settings.value("appearance/theme", static_cast<int>(AppTheme::Light)).toInt();
    return static_cast<AppTheme>(std::clamp(val, 0, 2));
}

void SettingsService::setTheme(AppTheme theme) {
    if (this->theme() == theme) {
        return;
    }
    m_settings.setValue("appearance/theme", static_cast<int>(theme));
    m_settings.sync();
    emit themeChanged(theme);
}

ReadingMode SettingsService::defaultReadingMode() const {
    const int val = m_settings.value("reader/readingMode", static_cast<int>(ReadingMode::Light)).toInt();
    return static_cast<ReadingMode>(std::clamp(val, 0, 2));
}

void SettingsService::setDefaultReadingMode(ReadingMode mode) {
    if (defaultReadingMode() == mode) {
        return;
    }
    m_settings.setValue("reader/readingMode", static_cast<int>(mode));
    m_settings.sync();
    emit readingModeChanged(mode);
}

double SettingsService::defaultZoom() const {
    return std::clamp(m_settings.value("reader/defaultZoom", 1.0).toDouble(), 0.25, 4.0);
}

void SettingsService::setDefaultZoom(double zoom) {
    m_settings.setValue("reader/defaultZoom", std::clamp(zoom, 0.25, 4.0));
}

bool SettingsService::rememberLastDocument() const {
    return m_settings.value("reader/rememberLastDocument", false).toBool();
}

void SettingsService::setRememberLastDocument(bool enabled) {
    m_settings.setValue("reader/rememberLastDocument", enabled);
}

QString SettingsService::lastOpenedDocument() const {
    return m_settings.value("reader/lastOpenedDocument").toString();
}

void SettingsService::setLastOpenedDocument(const QString& path) {
    m_settings.setValue("reader/lastOpenedDocument", path);
}

QString SettingsService::defaultOutputFolder() const {
    const QString fallback = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return m_settings.value("files/defaultOutputFolder", fallback).toString();
}

void SettingsService::setDefaultOutputFolder(const QString& folder) {
    m_settings.setValue("files/defaultOutputFolder", folder);
}

int SettingsService::maxCacheMB() const {
    return std::clamp(m_settings.value("performance/maxCacheMB_v2", 64).toInt(), 32, 512);
}

void SettingsService::setMaxCacheMB(int mb) {
    m_settings.setValue("performance/maxCacheMB_v2", std::clamp(mb, 32, 512));
}

int SettingsService::editorCacheMB() const {
    return std::clamp(m_settings.value("performance/editorCacheMB", 128).toInt(), 32, 1024);
}

void SettingsService::setEditorCacheMB(int mb) {
    const int clamped = std::clamp(mb, 32, 1024);
    m_settings.setValue("performance/editorCacheMB", clamped);
    emit editorCacheLimitChanged(clamped);
}

bool SettingsService::showOutputPopup() const {
    return m_settings.value("notifications/showOutputPopup", true).toBool();
}

void SettingsService::setShowOutputPopup(bool enabled) {
    m_settings.setValue("notifications/showOutputPopup", enabled);
    emit outputPopupSettingChanged(enabled);
}

QStringList SettingsService::recentDocuments() const {
    return m_settings.value("history/recentDocuments").toStringList();
}

void SettingsService::addRecentDocument(const QString& path) {
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (clean.isEmpty()) {
        return;
    }
    QStringList list = recentDocuments();
    list.removeAll(clean);
    list.prepend(clean);
    while (list.size() > kMaxRecentDocs) {
        list.removeLast();
    }
    m_settings.setValue("history/recentDocuments", list);
    m_settings.sync();
    emit recentDocumentsChanged();
}

void SettingsService::removeRecentDocument(const QString& path) {
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    QStringList list = recentDocuments();
    const int before = list.size();
    list.removeAll(path);
    if (!clean.isEmpty()) {
        list.removeAll(clean);
    }
    if (list.size() != before) {
        m_settings.setValue("history/recentDocuments", list);
        m_settings.sync();
        emit recentDocumentsChanged();
    }
}

void SettingsService::clearRecentDocuments() {
    m_settings.setValue("history/recentDocuments", QStringList{});
    m_settings.sync();
    emit recentDocumentsChanged();
}

void SettingsService::sync() {
    m_settings.sync();
}

} // namespace pdfstudio
