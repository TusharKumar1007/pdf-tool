#pragma once

#include "modules/home/HomeWidget.hpp"
#include "modules/reader/ReaderWidget.hpp"
#include "modules/settings/SettingsWidget.hpp"
#include "modules/tools/ToolsHubWidget.hpp"
#include "services/DocumentManager.hpp"
#include "services/SearchService.hpp"
#include "settings/SettingsService.hpp"
#include "ui/OutputPopup.hpp"
#include "ui/SidebarWidget.hpp"
#include "ui/ToastBanner.hpp"

#include <QHash>
#include <QMainWindow>
#include <QPushButton>
#include <QSet>
#include <QStackedWidget>
#include <QVector>

namespace pdfstudio {

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(SettingsService* settings, QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPdfFile(const QString& filePath);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct NavEntry {
        NavPage page = NavPage::Home;
        int toolId = 0;
        QString docPath;
        bool operator==(const NavEntry& other) const {
            return page == other.page && toolId == other.toolId && docPath == other.docPath;
        }
    };

    void setupShortcuts();
    void promptOpenPdf();
    void navigateTo(NavPage page);
    void recordNavHistory();
    void navigateHistoryBack();
    void navigateHistoryForward();
    void applyNavEntry(const NavEntry& entry);
    void setSidebarVisible(bool visible);
    void toggleSidebar();
    void toggleFullScreen();
    QString resolvePdfForTool(const QString& filePath);
    QString saveBackProtectedTemp(const QString& tempPath);
    void cleanupTempUnlockedFiles();

    SettingsService* m_settings = nullptr;
    DocumentManager* m_docManager = nullptr;
    SearchService* m_searchService = nullptr;

    SidebarWidget* m_sidebar = nullptr;
    QPushButton* m_floatingSidebarBtn = nullptr;
    QStackedWidget* m_stack = nullptr;
    HomeWidget* m_homeWidget = nullptr;
    ReaderWidget* m_readerWidget = nullptr;
    ToolsHubWidget* m_toolsWidget = nullptr;
    SettingsWidget* m_settingsWidget = nullptr;
    ToastBanner* m_toast = nullptr;
    OutputPopup* m_outputPopup = nullptr;
    QSet<QString> m_openingPaths;
    QHash<QString, QString> m_sessionPasswords;   // normalized path -> verified password (RAM only)
    QHash<QString, QString> m_pendingPasswords;   // normalized path -> password awaiting open result
    QHash<QString, QString> m_tempUnlockedMap;    // normalized orig path -> temp decrypted PDF path
    QHash<QString, QString> m_tempToOriginal;     // normalized temp path -> real original PDF path
    QVector<NavEntry> m_navHistory;
    int m_navIndex = -1;
    bool m_restoringHistory = false;
    bool m_sidebarVisibleBeforeFullScreen = true;
};

} // namespace pdfstudio
