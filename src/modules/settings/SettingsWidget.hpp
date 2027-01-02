#pragma once

#include "settings/SettingsService.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QWidget>

namespace pdfstudio {

class SettingsWidget : public QWidget {
    Q_OBJECT
public:
    explicit SettingsWidget(SettingsService* settings, QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);

signals:
    void cacheLimitChanged(int maxMB);

private:
    SettingsService* m_settings = nullptr;
    QComboBox* m_themeCombo = nullptr;
    QComboBox* m_readingModeCombo = nullptr;
    QComboBox* m_defaultZoomCombo = nullptr;
    QCheckBox* m_rememberLastDocCheck = nullptr;
    QLineEdit* m_outputFolderEdit = nullptr;
    QSpinBox* m_cacheMBSpin = nullptr;
    QSpinBox* m_editorCacheSpin = nullptr;
    QLabel* m_renderCacheBadge = nullptr;
    QLabel* m_editorCacheBadge = nullptr;
    QCheckBox* m_showPopupCheck = nullptr;
};

} // namespace pdfstudio
