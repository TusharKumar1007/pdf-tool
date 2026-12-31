#pragma once

#include "settings/SettingsService.hpp"

#include <QFrame>
#include <QLabel>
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

    QFrame* m_welcomeBanner = nullptr;
    QFrame* m_openCard = nullptr;
    QFrame* m_proTipCard = nullptr;
    QLabel* m_openIconBadge = nullptr;
    QPushButton* m_openBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QLineEdit* m_recentSearchEdit = nullptr;
    QListWidget* m_recentList = nullptr;

    QLabel* m_quickImgIcon = nullptr;
    QLabel* m_quickMergeIcon = nullptr;
    QLabel* m_quickOrgIcon = nullptr;
};

} // namespace pdfstudio
