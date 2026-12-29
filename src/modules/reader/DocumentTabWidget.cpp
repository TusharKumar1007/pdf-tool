#include "modules/reader/DocumentTabWidget.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QMessageBox>
#include <QScrollArea>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>

namespace pdfstudio {

namespace {
QFrame* makeDivider(QWidget* parent) {
    auto* div = new QFrame(parent);
    div->setObjectName("VDivider");
    div->setFixedHeight(22);
    return div;
}
} // namespace

DocumentTabWidget::DocumentTabWidget(const DocumentInfo& info,
                                     DocumentManager* docManager,
                                     SearchService* searchService,
                                     SettingsService* settings,
                                     QWidget* parent)
    : QWidget(parent),
      m_info(info),
      m_docManager(docManager),
      m_searchService(searchService) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Modern grouped reader toolbar
    auto* toolbar = new QWidget(this);
    toolbar->setObjectName("Toolbar");
    toolbar->setFixedHeight(48);
    auto* tb = new QHBoxLayout(toolbar);
    tb->setContentsMargins(10, 6, 12, 6);
    tb->setSpacing(4);

    // Panel toggles
    m_sidebarToggleBtn = new QPushButton(toolbar);
    m_sidebarToggleBtn->setObjectName("IconButton");
    m_sidebarToggleBtn->setIconSize(QSize(17, 17));
    m_sidebarToggleBtn->setCheckable(true);
    m_sidebarToggleBtn->setChecked(true);
    m_sidebarToggleBtn->setToolTip("Show/hide sidebar (Ctrl+B)");
    m_sidebarToggleBtn->setCursor(Qt::PointingHandCursor);

    m_thumbToggleBtn = new QPushButton(toolbar);
    m_thumbToggleBtn->setObjectName("IconButton");
    m_thumbToggleBtn->setIconSize(QSize(16, 16));
    m_thumbToggleBtn->setCheckable(true);
    m_thumbToggleBtn->setChecked(true);
    m_thumbToggleBtn->setToolTip("Show/hide page thumbnails");
    m_thumbToggleBtn->setCursor(Qt::PointingHandCursor);

    // Page navigation group
    m_prevBtn = new QPushButton(toolbar);
    m_prevBtn->setObjectName("IconButton");
    m_prevBtn->setIconSize(QSize(16, 16));
    m_prevBtn->setToolTip("Previous page");
    m_prevBtn->setCursor(Qt::PointingHandCursor);

    m_pageSpin = new QSpinBox(toolbar);
    m_pageSpin->setObjectName("PageSpin");
    m_pageSpin->setRange(1, std::max(1, info.pageCount));
    m_pageSpin->setValue(1);
    m_pageSpin->setFixedWidth(52);
    m_pageSpin->setAlignment(Qt::AlignCenter);
    m_pageSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);

    m_pageTotalLabel = new QLabel(QString(" / %1").arg(info.pageCount), toolbar);
    m_pageTotalLabel->setObjectName("SecondaryText");
    m_pageTotalLabel->setStyleSheet("font-size: 12.5px; padding-right: 4px;");

    m_nextBtn = new QPushButton(toolbar);
    m_nextBtn->setObjectName("IconButton");
    m_nextBtn->setIconSize(QSize(16, 16));
    m_nextBtn->setToolTip("Next page");
    m_nextBtn->setCursor(Qt::PointingHandCursor);

    // Zoom group
    m_zoomOutBtn = new QPushButton(toolbar);
    m_zoomOutBtn->setObjectName("IconButton");
    m_zoomOutBtn->setIconSize(QSize(16, 16));
    m_zoomOutBtn->setToolTip("Zoom out (Ctrl+−)");
    m_zoomOutBtn->setCursor(Qt::PointingHandCursor);

    m_zoomLabel = new QLabel("100%", toolbar);
    m_zoomLabel->setObjectName("ZoomLabel");
    m_zoomLabel->setFixedWidth(48);
    m_zoomLabel->setAlignment(Qt::AlignCenter);

    m_zoomInBtn = new QPushButton(toolbar);
    m_zoomInBtn->setObjectName("IconButton");
    m_zoomInBtn->setIconSize(QSize(16, 16));
    m_zoomInBtn->setToolTip("Zoom in (Ctrl++)");
    m_zoomInBtn->setCursor(Qt::PointingHandCursor);

    m_fitWidthBtn = new QPushButton(toolbar);
    m_fitWidthBtn->setObjectName("IconButton");
    m_fitWidthBtn->setIconSize(QSize(16, 16));
    m_fitWidthBtn->setCheckable(true);
    m_fitWidthBtn->setToolTip("Fit every page to width");
    m_fitWidthBtn->setCursor(Qt::PointingHandCursor);

    m_fitPageBtn = new QPushButton(toolbar);
    m_fitPageBtn->setObjectName("IconButton");
    m_fitPageBtn->setIconSize(QSize(16, 16));
    m_fitPageBtn->setCheckable(true);
    m_fitPageBtn->setToolTip("Fit whole page");
    m_fitPageBtn->setCursor(Qt::PointingHandCursor);

    // Layout & reading mode selectors
    m_layoutCombo = new QComboBox(toolbar);
    m_layoutCombo->addItems({"Continuous", "Single Page", "Two Page"});
    m_layoutCombo->setMinimumWidth(148);
    m_layoutCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_layoutCombo->setToolTip("Page layout");

    m_modeCombo = new QComboBox(toolbar);
    m_modeCombo->addItems({"Light", "Dark", "Eye Comfort"});
    m_modeCombo->setMinimumWidth(152);
    m_modeCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_modeCombo->setCurrentIndex(static_cast<int>(settings->defaultReadingMode()));
    m_modeCombo->setToolTip("Non-destructive reading mode");

    // Utility actions (right-aligned)
    m_findBtn = new QPushButton("  Find", toolbar);
    m_findBtn->setObjectName("ToolbarChip");
    m_findBtn->setIconSize(QSize(15, 15));
    m_findBtn->setToolTip("Search text (Ctrl+F)");
    m_findBtn->setCursor(Qt::PointingHandCursor);

    m_toolsBtn = new QPushButton("  Tools", toolbar);
    m_toolsBtn->setObjectName("ToolbarChip");
    m_toolsBtn->setIconSize(QSize(15, 15));
    m_toolsBtn->setToolTip("Open this PDF in PDF Tools");
    m_toolsBtn->setCursor(Qt::PointingHandCursor);

    m_infoBtn = new QPushButton(toolbar);
    m_infoBtn->setObjectName("IconButton");
    m_infoBtn->setIconSize(QSize(17, 17));
    m_infoBtn->setToolTip("Document properties");
    m_infoBtn->setCursor(Qt::PointingHandCursor);

    tb->addWidget(m_sidebarToggleBtn);
    tb->addWidget(m_thumbToggleBtn);
    tb->addWidget(makeDivider(toolbar));
    tb->addWidget(m_prevBtn);
    tb->addSpacing(2);
    tb->addWidget(m_pageSpin);
    tb->addWidget(m_pageTotalLabel);
    tb->addWidget(m_nextBtn);
    tb->addWidget(makeDivider(toolbar));
    tb->addWidget(m_zoomOutBtn);
    tb->addWidget(m_zoomLabel);
    tb->addWidget(m_zoomInBtn);
    tb->addSpacing(2);
    tb->addWidget(m_fitWidthBtn);
    tb->addWidget(m_fitPageBtn);
    tb->addWidget(makeDivider(toolbar));
    tb->addWidget(m_layoutCombo);
    tb->addSpacing(4);
    tb->addWidget(m_modeCombo);
    tb->addStretch(1);
    tb->addWidget(m_findBtn);
    tb->addWidget(m_toolsBtn);
    tb->addWidget(m_infoBtn);

    auto* toolbarScroll = new QScrollArea(this);
    toolbarScroll->setWidgetResizable(true);
    toolbarScroll->setFrameShape(QFrame::NoFrame);
    toolbarScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    toolbarScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    toolbarScroll->setFixedHeight(48);
    toolbarScroll->setWidget(toolbar);
    root->addWidget(toolbarScroll);

    m_searchBar = new SearchBar(this);
    root->addWidget(m_searchBar);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setHandleWidth(1);
    splitter->setChildrenCollapsible(true);
    m_thumbs = new ThumbnailPanel(docManager, splitter);
    m_viewport = new PdfViewport(docManager, splitter);
    splitter->addWidget(m_thumbs);
    splitter->addWidget(m_viewport);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);

    // Initialize viewport & thumbnails
    m_viewport->setReadingMode(settings->defaultReadingMode());
    m_viewport->setZoom(settings->defaultZoom());
    m_zoomLabel->setText(QString("%1%").arg(qRound(settings->defaultZoom() * 100.0)));
    m_viewport->setDocument(info);
    m_thumbs->setDocument(info);

    applyTheme(settings->theme());

    // Connections
    connect(m_sidebarToggleBtn, &QPushButton::clicked, this, &DocumentTabWidget::sidebarToggleRequested);
    connect(m_thumbToggleBtn, &QPushButton::toggled, m_thumbs, &QWidget::setVisible);
    connect(m_prevBtn, &QPushButton::clicked, this, &DocumentTabWidget::prevPage);
    connect(m_nextBtn, &QPushButton::clicked, this, &DocumentTabWidget::nextPage);
    connect(m_pageSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int val) {
        m_viewport->goToPage(val - 1);
    });
    connect(m_viewport, &PdfViewport::currentPageChanged, this, [this](int page) {
        m_pageSpin->blockSignals(true);
        m_pageSpin->setValue(page + 1);
        m_pageSpin->blockSignals(false);
        m_thumbs->setCurrentPage(page);
    });
    connect(m_thumbs, &ThumbnailPanel::pageSelected, m_viewport, &PdfViewport::goToPage);

    connect(m_zoomOutBtn, &QPushButton::clicked, this, &DocumentTabWidget::zoomOut);
    connect(m_zoomInBtn, &QPushButton::clicked, this, &DocumentTabWidget::zoomIn);
    connect(m_fitWidthBtn, &QPushButton::clicked, m_viewport, &PdfViewport::fitWidth);
    connect(m_fitPageBtn, &QPushButton::clicked, m_viewport, &PdfViewport::fitPage);
    connect(m_viewport, &PdfViewport::fitModeChanged, this, [this](FitMode mode) {
        m_fitWidthBtn->setChecked(mode == FitMode::FitWidth);
        m_fitPageBtn->setChecked(mode == FitMode::FitPage);
    });
    connect(m_viewport, &PdfViewport::zoomChanged, this, [this](double z) {
        m_zoomLabel->setText(QString("%1%").arg(qRound(z * 100.0)));
    });

    connect(m_layoutCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_viewport->setViewLayout(static_cast<ViewLayout>(idx));
    });
    connect(m_modeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_viewport->setReadingMode(static_cast<ReadingMode>(idx));
    });

    connect(m_findBtn, &QPushButton::clicked, this, &DocumentTabWidget::activateSearch);
    connect(m_toolsBtn, &QPushButton::clicked, this, [this] {
        const ThemePalette p = ThemeService::paletteFor(m_theme);
        QMenu menu(this);
        menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        menu.setAttribute(Qt::WA_TranslucentBackground);
        QAction* mergeAct = menu.addAction(Icons::get(IconId::Merge, p.accent, 16), "Merge PDFs");
        QAction* splitAct = menu.addAction(Icons::get(IconId::Split, p.accent, 16), "Split PDF");
        QAction* orgAct = menu.addAction(Icons::get(IconId::Layers, p.accent, 16), "Page Organizer");
        QAction* imgAct = menu.addAction(Icons::get(IconId::Image, p.accent, 16), "PDF to Images");
        QAction* compAct = menu.addAction(Icons::get(IconId::FitPage, p.accent, 16), "Compress PDF");
        QAction* rotAct = menu.addAction(Icons::get(IconId::RotateCw, p.accent, 16), "Rotate && Crop");
        QAction* metaAct = menu.addAction(Icons::get(IconId::Info, p.accent, 16), "Metadata Editor");
        QAction* stampAct = menu.addAction(Icons::get(IconId::Palette, p.accent, 16), "Watermark && Numbers");
        QAction* protAct = menu.addAction(Icons::get(IconId::FilePdf, p.accent, 16), "Protect && Unlock");
        QAction* chosen = menu.exec(m_toolsBtn->mapToGlobal(QPoint(0, m_toolsBtn->height() + 4)));
        if (chosen == mergeAct) {
            emit openInToolRequested(2, m_info.filePath);
        } else if (chosen == splitAct) {
            emit openInToolRequested(3, m_info.filePath);
        } else if (chosen == orgAct) {
            emit openInToolRequested(4, m_info.filePath);
        } else if (chosen == imgAct) {
            emit openInToolRequested(5, m_info.filePath);
        } else if (chosen == compAct) {
            emit openInToolRequested(6, m_info.filePath);
        } else if (chosen == rotAct) {
            emit openInToolRequested(7, m_info.filePath);
        } else if (chosen == metaAct) {
            emit openInToolRequested(8, m_info.filePath);
        } else if (chosen == stampAct) {
            emit openInToolRequested(9, m_info.filePath);
        } else if (chosen == protAct) {
            emit openInToolRequested(10, m_info.filePath);
        }
    });
    connect(m_infoBtn, &QPushButton::clicked, this, &DocumentTabWidget::showDocumentInfoDialog);

    connect(m_searchBar, &SearchBar::searchRequested, this, [this](const QString& q, SearchOptions opts) {
        if (q.trimmed().isEmpty()) {
            m_matches.clear();
            m_activeMatch = -1;
            m_viewport->setSearchMatches({}, -1);
            return;
        }
        m_searchBar->setSearching(true);
        m_searchService->searchAsync(m_info.docId, q, opts);
    });
    connect(m_searchBar, &SearchBar::nextRequested, this, [this] {
        if (m_matches.isEmpty()) return;
        m_activeMatch = (m_activeMatch + 1) % m_matches.size();
        m_searchBar->setResultSummary(m_activeMatch, static_cast<int>(m_matches.size()));
        m_viewport->setSearchMatches(m_matches, m_activeMatch);
    });
    connect(m_searchBar, &SearchBar::prevRequested, this, [this] {
        if (m_matches.isEmpty()) return;
        m_activeMatch = (m_activeMatch - 1 + static_cast<int>(m_matches.size())) % static_cast<int>(m_matches.size());
        m_searchBar->setResultSummary(m_activeMatch, static_cast<int>(m_matches.size()));
        m_viewport->setSearchMatches(m_matches, m_activeMatch);
    });
    connect(m_searchBar, &SearchBar::closed, this, [this] {
        m_matches.clear();
        m_activeMatch = -1;
        m_viewport->setSearchMatches({}, -1);
    });
}

void DocumentTabWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_sidebarToggleBtn->setIcon(Icons::getDual(IconId::PanelLeft, p.textSecondary, p.accent, 17));
    m_thumbToggleBtn->setIcon(Icons::getDual(IconId::LayoutGrid, p.textSecondary, p.accent, 16));
    m_prevBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_nextBtn->setIcon(Icons::get(IconId::ChevronRight, p.textPrimary, 16));
    m_zoomOutBtn->setIcon(Icons::get(IconId::ZoomOut, p.textPrimary, 16));
    m_zoomInBtn->setIcon(Icons::get(IconId::ZoomIn, p.textPrimary, 16));
    m_fitWidthBtn->setIcon(Icons::get(IconId::FitWidth, p.textPrimary, 16));
    m_fitPageBtn->setIcon(Icons::get(IconId::FitPage, p.textPrimary, 16));
    m_findBtn->setIcon(Icons::get(IconId::Search, p.textPrimary, 15));
    m_toolsBtn->setIcon(Icons::get(IconId::Wrench, p.textPrimary, 15));
    m_infoBtn->setIcon(Icons::get(IconId::Info, p.textSecondary, 17));
    m_searchBar->applyTheme(theme);
}

void DocumentTabWidget::activateSearch() {
    m_searchBar->activate();
}

void DocumentTabWidget::zoomIn() {
    m_viewport->setZoom(m_viewport->zoom() * 1.15);
}

void DocumentTabWidget::zoomOut() {
    m_viewport->setZoom(m_viewport->zoom() / 1.15);
}

void DocumentTabWidget::nextPage() {
    m_viewport->goToPage(m_viewport->currentPage() + 1);
}

void DocumentTabWidget::prevPage() {
    m_viewport->goToPage(m_viewport->currentPage() - 1);
}

void DocumentTabWidget::showDocumentInfoDialog() {
    const auto& m = m_info.metadata;
    const QFileInfo fi(m_info.filePath);
    const QString text = QString(
        "File: %1\n"
        "Path: %2\n"
        "Size: %3 KB\n"
        "Pages: %4\n"
        "PDF Version: %5\n"
        "Title: %6\n"
        "Author: %7\n"
        "Subject: %8\n"
        "Creator: %9\n"
        "Producer: %10")
        .arg(fi.fileName())
        .arg(fi.absoluteFilePath())
        .arg(QString::number(fi.size() / 1024.0, 'f', 1))
        .arg(m.pageCount)
        .arg(m.pdfVersion > 0 ? QString::number(m.pdfVersion / 10.0, 'f', 1) : "Unknown")
        .arg(m.title.isEmpty() ? "—" : m.title)
        .arg(m.author.isEmpty() ? "—" : m.author)
        .arg(m.subject.isEmpty() ? "—" : m.subject)
        .arg(m.creator.isEmpty() ? "—" : m.creator)
        .arg(m.producer.isEmpty() ? "—" : m.producer);
    QMessageBox::information(this, "Document Information", text);
}

void DocumentTabWidget::handlePageRendered(uint64_t docId, int pageIndex, int scaleKey, ReadingMode mode, bool isThumbnail) {
    m_viewport->onPageRendered(docId, pageIndex, scaleKey, mode, isThumbnail);
    m_thumbs->onPageRendered(docId, pageIndex, scaleKey, mode, isThumbnail);
}

void DocumentTabWidget::setSidebarVisibleState(bool visible) {
    if (!m_sidebarToggleBtn) {
        return;
    }
    m_sidebarToggleBtn->blockSignals(true);
    m_sidebarToggleBtn->setChecked(visible);
    m_sidebarToggleBtn->setToolTip(visible ? "Hide sidebar (Ctrl+B)" : "Show sidebar (Ctrl+B)");
    m_sidebarToggleBtn->blockSignals(false);
}

void DocumentTabWidget::handleSearchCompleted(uint64_t docId, const QString& /*query*/, const QVector<SearchMatch>& matches) {
    if (docId != m_info.docId) {
        return;
    }
    m_matches = matches;
    m_activeMatch = matches.isEmpty() ? -1 : 0;
    m_searchBar->setResultSummary(m_activeMatch, static_cast<int>(matches.size()));
    m_viewport->setSearchMatches(m_matches, m_activeMatch);
}

} // namespace pdfstudio
