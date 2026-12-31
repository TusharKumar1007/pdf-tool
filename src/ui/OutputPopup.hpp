#pragma once

#include "settings/SettingsService.hpp"

#include <QCheckBox>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

namespace pdfstudio {

/**
 * Lightweight bottom-right notification card shown after saving/exporting a PDF.
 * Includes Open, Show in Explorer, and "Don't show this message again" (re-enabled in Settings).
 */
class OutputPopup : public QFrame {
    Q_OBJECT
public:
    explicit OutputPopup(SettingsService* settings, QWidget* parent = nullptr);

    void showForFile(const QString& filePath, const QString& subtitle = "File saved");
    void repositionInParent();
    void applyTheme(AppTheme theme);

signals:
    void openFileRequested(const QString& filePath);

private:
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Light;
    QString m_filePath;

    QLabel* m_titleLbl = nullptr;
    QLabel* m_fileLbl = nullptr;
    QPushButton* m_openBtn = nullptr;
    QPushButton* m_explorerBtn = nullptr;
    QPushButton* m_closeBtn = nullptr;
    QCheckBox* m_dontShowCheck = nullptr;
    QTimer m_timer;
};

} // namespace pdfstudio
