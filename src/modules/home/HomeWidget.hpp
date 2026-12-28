#pragma once

#include "settings/SettingsService.hpp"

#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QWidget>

namespace pdfstudio {

class HomeWidget : public QWidget {
    Q_OBJECT
public:
    explicit HomeWidget(SettingsService* settings, QWidget* parent = nullptr);

    void refreshRecentDocuments();
    void applyTheme(AppTheme theme);

signals:
    void openPdfRequested();
    void openRecentRequested(const QString& filePath);
    void openToolRequested(int toolId);

private:
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Light;
    QPushButton* m_openBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QPushButton* m_quickImgBtn = nullptr;
    QPushButton* m_quickMergeBtn = nullptr;
    QPushButton* m_quickSplitBtn = nullptr;
    QPushButton* m_quickOrgBtn = nullptr;
    QLineEdit* m_recentSearchEdit = nullptr;
    QListWidget* m_recentList = nullptr;
};

} // namespace pdfstudio
