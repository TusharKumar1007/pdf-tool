#pragma once

#include "engines/pdf/IPdfRenderEngine.hpp"
#include "modules/reader/OutlinePanel.hpp"
#include "modules/reader/PdfViewport.hpp"
#include "modules/reader/SearchBar.hpp"
#include "modules/reader/ThumbnailPanel.hpp"
#include "services/DocumentManager.hpp"
#include "services/SearchService.hpp"
#include "settings/SettingsService.hpp"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QWidget>

namespace pdfstudio {

class DocumentTabWidget : public QWidget {
    Q_OBJECT
public:
    DocumentTabWidget(const DocumentInfo& info,
                      DocumentManager* docManager,
                      SearchService* searchService,
                      SettingsService* settings,
                      QWidget* parent = nullptr);

    [[nodiscard]] uint64_t docId() const noexcept { return m_info.docId; }
    [[nodiscard]] const DocumentInfo& info() const noexcept { return m_info; }

    void activateSearch();
    void zoomIn();
    void zoomOut();
    void nextPage();
    void prevPage();
    void showDocumentInfoDialog();
    void printDocument();
    void handlePageRendered(uint64_t docId, int pageIndex, int scaleKey, ReadingMode mode, bool isThumbnail);
    void handleTableOfContentsLoaded(uint64_t docId, const QVector<TocItem>& items);
    void handleSearchCompleted(uint64_t docId, const QString& query, const QVector<SearchMatch>& matches);
    void setSidebarVisibleState(bool visible);
    void applyTheme(AppTheme theme);

signals:
    void sidebarToggleRequested();
    void openInToolRequested(int toolId, const QString& filePath);
    void notifyRequested(const QString& message, int level);

private:
    DocumentInfo m_info;
    DocumentManager* m_docManager = nullptr;
    SearchService* m_searchService = nullptr;

    QWidget* m_leftPanelHost = nullptr;
    QPushButton* m_leftThumbsBtn = nullptr;
    QPushButton* m_leftOutlineBtn = nullptr;
    QStackedWidget* m_leftPanelStack = nullptr;
    PdfViewport* m_viewport = nullptr;
    ThumbnailPanel* m_thumbs = nullptr;
    OutlinePanel* m_outline = nullptr;
    SearchBar* m_searchBar = nullptr;

    QPushButton* m_sidebarToggleBtn = nullptr;
    QPushButton* m_thumbToggleBtn = nullptr;
    QPushButton* m_prevBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;
    QPushButton* m_zoomOutBtn = nullptr;
    QPushButton* m_zoomInBtn = nullptr;
    QPushButton* m_fitWidthBtn = nullptr;
    QPushButton* m_fitPageBtn = nullptr;
    QPushButton* m_findBtn = nullptr;
    QPushButton* m_printBtn = nullptr;
    QPushButton* m_toolsBtn = nullptr;
    QPushButton* m_infoBtn = nullptr;
    AppTheme m_theme = AppTheme::Light;

    QSpinBox* m_pageSpin = nullptr;
    QLabel* m_pageTotalLabel = nullptr;
    QLabel* m_zoomLabel = nullptr;
    QComboBox* m_layoutCombo = nullptr;
    QComboBox* m_modeCombo = nullptr;

    QVector<SearchMatch> m_matches;
    int m_activeMatch = -1;
};

} // namespace pdfstudio
