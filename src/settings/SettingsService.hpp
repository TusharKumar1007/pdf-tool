#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>

namespace pdfstudio {

enum class AppTheme {
    Light = 0,
    Dark = 1,
    EyeComfort = 2
};

enum class ReadingMode {
    Light = 0,
    Dark = 1,
    EyeComfort = 2
};

class SettingsService : public QObject {
    Q_OBJECT
public:
    explicit SettingsService(QObject* parent = nullptr);

    AppTheme theme() const;
    void setTheme(AppTheme theme);

    ReadingMode defaultReadingMode() const;
    void setDefaultReadingMode(ReadingMode mode);

    double defaultZoom() const;
    void setDefaultZoom(double zoom);

    bool rememberLastDocument() const;
    void setRememberLastDocument(bool enabled);

    QString lastOpenedDocument() const;
    void setLastOpenedDocument(const QString& path);

    QString defaultOutputFolder() const;
    void setDefaultOutputFolder(const QString& folder);

    int maxCacheMB() const;
    void setMaxCacheMB(int mb);

    int editorCacheMB() const;
    void setEditorCacheMB(int mb);

    bool showOutputPopup() const;
    void setShowOutputPopup(bool enabled);

    QStringList recentDocuments() const;
    void addRecentDocument(const QString& path);
    void removeRecentDocument(const QString& path);
    void clearRecentDocuments();

    void sync();

signals:
    void themeChanged(pdfstudio::AppTheme theme);
    void readingModeChanged(pdfstudio::ReadingMode mode);
    void recentDocumentsChanged();
    void outputPopupSettingChanged(bool enabled);
    void editorCacheLimitChanged(int mb);

private:
    QSettings m_settings;
    static constexpr int kMaxRecentDocs = 15;
};

} // namespace pdfstudio
