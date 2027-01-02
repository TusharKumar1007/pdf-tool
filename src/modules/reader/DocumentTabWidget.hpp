#pragma once

#include "engines/pdf/IPdfRenderEngine.hpp"
#include "engines/pdf/PdfAnnotationEngine.hpp"
#include "engines/pdf/PdfFormEngine.hpp"
#include "modules/reader/AnnotationToolbar.hpp"
#include "modules/reader/AnnotationsPanel.hpp"
#include "modules/reader/FormsPanel.hpp"
#include "modules/reader/OutlinePanel.hpp"
#include "modules/reader/PdfViewport.hpp"
#include "modules/reader/ReaderToolsPanel.hpp"
#include "modules/reader/SearchBar.hpp"
#include "modules/reader/ThumbnailPanel.hpp"
#include "services/DocumentManager.hpp"
#include "services/SearchService.hpp"
#include "settings/SettingsService.hpp"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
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
    void undoAnnotation();
    void redoAnnotation();
    void copySelectedText();
    void saveAnnotations(bool inPlace);
    void handlePageRendered(uint64_t docId, int pageIndex, int scaleKey, ReadingMode mode, bool isThumbnail);
    void handleTableOfContentsLoaded(uint64_t docId, const QVector<TocItem>& items);
    void handleSearchCompleted(uint64_t docId, const QString& query, const QVector<SearchMatch>& matches);
    void setSidebarVisibleState(bool visible);
    void applyTheme(AppTheme theme);
    void setReleaseExternalHandlesFn(std::function<void(const QString&)> fn) {
        m_releaseExternalHandles = std::move(fn);
    }

signals:
    void sidebarToggleRequested();
    void openInToolRequested(int toolId, const QString& filePath);
    void notifyRequested(const QString& message, int level);
    void fileExported(const QString& filePath, const QString& subtitle);
    void reloadTabRequested(const QString& filePath);

private:
    void refreshAnnotationsUi();
    void saveFilledForm(bool flatten);
    void signCurrentPage();
    void insertImageOnCurrentPage();
    void editDocumentLinks();

    DocumentInfo m_info;
    DocumentManager* m_docManager = nullptr;
    std::function<void(const QString&)> m_releaseExternalHandles;
    SearchService* m_searchService = nullptr;

    QWidget* m_leftPanelHost = nullptr;
    QToolButton* m_leftThumbsBtn = nullptr;
    QToolButton* m_leftOutlineBtn = nullptr;
    QToolButton* m_leftNotesBtn = nullptr;
    QToolButton* m_leftFormsBtn = nullptr;
    QStackedWidget* m_leftPanelStack = nullptr;
    AnnotationToolbar* m_annotToolbar = nullptr;
    PdfViewport* m_viewport = nullptr;
    ThumbnailPanel* m_thumbs = nullptr;
    OutlinePanel* m_outline = nullptr;
    AnnotationsPanel* m_notesPanel = nullptr;
    FormsPanel* m_formsPanel = nullptr;
    ReaderToolsPanel* m_toolsPanel = nullptr;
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
    QPushButton* m_annotateBtn = nullptr;
    QPushButton* m_printBtn = nullptr;
    QPushButton* m_toolsBtn = nullptr;
    QPushButton* m_infoBtn = nullptr;
    AppTheme m_theme = AppTheme::Light;

    // Annotation state & compact undo/redo stack
    QVector<PdfAnnotation> m_annotations;
    QSet<QString> m_savedAnnotIds;
    QVector<QVector<PdfAnnotation>> m_annotUndo;
    QVector<QVector<PdfAnnotation>> m_annotRedo;
    bool m_annotDirty = false;

    QSpinBox* m_pageSpin = nullptr;
    QLabel* m_pageTotalLabel = nullptr;
    QLabel* m_zoomLabel = nullptr;
    QComboBox* m_layoutCombo = nullptr;
    QComboBox* m_modeCombo = nullptr;

    QVector<SearchMatch> m_matches;
    int m_activeMatch = -1;
};

} // namespace pdfstudio
