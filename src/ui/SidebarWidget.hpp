#pragma once

#include "settings/SettingsService.hpp"

#include <QButtonGroup>
#include <QLabel>
#include <QPushButton>
#include <QWidget>

namespace pdfstudio {

enum class NavPage : int {
    Home = 0,
    Reader = 1,
    Tools = 2,
    Settings = 3
};

class SidebarWidget : public QWidget {
    Q_OBJECT
public:
    explicit SidebarWidget(QWidget* parent = nullptr);

    void setActivePage(NavPage page);
    void applyTheme(AppTheme theme);

signals:
    void pageSelected(pdfstudio::NavPage page);
    void openPdfRequested();
    void collapseRequested();

private:
    QButtonGroup* m_group = nullptr;
    QLabel* m_brandIcon = nullptr;
    QPushButton* m_collapseBtn = nullptr;
    QPushButton* m_openBtn = nullptr;
    QPushButton* m_homeBtn = nullptr;
    QPushButton* m_readerBtn = nullptr;
    QPushButton* m_toolsBtn = nullptr;
    QPushButton* m_settingsBtn = nullptr;
};

} // namespace pdfstudio
