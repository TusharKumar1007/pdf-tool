#pragma once

#include "modules/reader/DocumentTabWidget.hpp"
#include "services/DocumentManager.hpp"
#include "services/SearchService.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QTabWidget>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class ReaderWidget : public QWidget {
    Q_OBJECT
public:
    ReaderWidget(DocumentManager* docManager,
                 SearchService* searchService,
                 SettingsService* settings,
                 QWidget* parent = nullptr);

    void addDocumentTab(const DocumentInfo& info);
    DocumentTabWidget* currentTab() const;
    int tabCount() const;
    bool focusIfAlreadyOpen(const QString& filePath);
    bool isFileOpen(const QString& filePath) const;
    bool closeFileIfOpen(const QString& filePath);
    void closeCurrentTab();
    void setSidebarVisibleState(bool visible);
    void applyTheme(AppTheme theme);
    void setReleaseExternalHandlesFn(std::function<void(const QString&)> fn) {
        m_releaseExternalHandles = std::move(fn);
    }

signals:
    void sidebarToggleRequested();
    void openInToolRequested(int toolId, const QString& filePath);
    void tabCountChanged(int count);
    void currentDocumentChanged(const QString& filePath);
    void notifyRequested(const QString& message, int level);
    void fileExported(const QString& filePath, const QString& subtitle);

private:
    DocumentManager* m_docManager = nullptr;
    std::function<void(const QString&)> m_releaseExternalHandles;
    SearchService* m_searchService = nullptr;
    SettingsService* m_settings = nullptr;
    QTabWidget* m_tabs = nullptr;
    QLabel* m_emptyState = nullptr;
    AppTheme m_theme = AppTheme::Light;
    bool m_sidebarVisible = true;
};

} // namespace pdfstudio
