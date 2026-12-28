#pragma once

#include "settings/SettingsService.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QWidget>

namespace pdfstudio {

class SettingsWidget : public QWidget {
    Q_OBJECT
public:
    explicit SettingsWidget(SettingsService* settings, QWidget* parent = nullptr);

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
};

} // namespace pdfstudio
