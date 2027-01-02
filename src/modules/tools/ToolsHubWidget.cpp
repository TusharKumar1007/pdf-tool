#include "modules/tools/ToolsHubWidget.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QVBoxLayout>

namespace pdfstudio {

ToolsHubWidget::ToolsHubWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    m_stack = new QStackedWidget(this);
    m_stack->setMinimumSize(0, 0);
    QWidget* hubPage = buildHubPage();

    m_imageToPdf = new ImageToPdfWidget(settings, m_stack);
    m_mergePdf = new MergePdfWidget(docManager, settings, m_stack);
    m_splitPdf = new SplitPdfWidget(docManager, settings, m_stack);
    m_pageOrganizer = new PageOrganizerWidget(docManager, settings, m_stack);
    m_pdfToImages = new PdfToImagesWidget(docManager, settings, m_stack);
    m_compressPdf = new CompressPdfWidget(docManager, settings, m_stack);
    m_rotateCrop = new RotateCropWidget(docManager, settings, m_stack);
    m_metadata = new MetadataWidget(docManager, settings, m_stack);
    m_stampPdf = new StampPdfWidget(docManager, settings, m_stack);
    m_protectPdf = new ProtectPdfWidget(docManager, settings, m_stack);
    m_convertDoc = new ConvertDocumentWidget(settings, m_stack);
    m_ocrPdf = new OcrPdfWidget(docManager, settings, m_stack);
    m_editText = new EditTextWidget(docManager, settings, m_stack);

    for (QWidget* page : {hubPage,
                          static_cast<QWidget*>(m_imageToPdf),
                          static_cast<QWidget*>(m_mergePdf),
                          static_cast<QWidget*>(m_splitPdf),
                          static_cast<QWidget*>(m_pageOrganizer),
                          static_cast<QWidget*>(m_pdfToImages),
                          static_cast<QWidget*>(m_compressPdf),
                          static_cast<QWidget*>(m_rotateCrop),
                          static_cast<QWidget*>(m_metadata),
                          static_cast<QWidget*>(m_stampPdf),
                          static_cast<QWidget*>(m_protectPdf),
                          static_cast<QWidget*>(m_convertDoc),
                          static_cast<QWidget*>(m_ocrPdf),
                          static_cast<QWidget*>(m_editText)}) {
        page->setMinimumSize(0, 0);
        page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        m_stack->addWidget(page);
    }

    root->addWidget(m_stack);

    auto wireTool = [this](auto* w) {
        connect(w, &std::remove_pointer_t<decltype(w)>::backRequested, this, [this] { openTool(PdfToolId::Hub); });
        connect(w, &std::remove_pointer_t<decltype(w)>::openGeneratedPdfRequested,
                this, &ToolsHubWidget::openGeneratedPdfRequested);
        connect(w, &std::remove_pointer_t<decltype(w)>::notifyRequested,
                this, &ToolsHubWidget::notifyRequested);
    };
    wireTool(m_imageToPdf);
    wireTool(m_mergePdf);
    wireTool(m_splitPdf);
    wireTool(m_pageOrganizer);
    wireTool(m_pdfToImages);
    wireTool(m_compressPdf);
    wireTool(m_rotateCrop);
    wireTool(m_metadata);
    wireTool(m_stampPdf);
    wireTool(m_protectPdf);
    wireTool(m_convertDoc);
    wireTool(m_ocrPdf);
    wireTool(m_editText);
    connect(m_convertDoc, &ConvertDocumentWidget::outputFileCreated,
            this, &ToolsHubWidget::outputFileCreated);
    connect(m_ocrPdf, &OcrPdfWidget::outputFileCreated,
            this, &ToolsHubWidget::outputFileCreated);
    connect(m_editText, &EditTextWidget::outputFileCreated,
            this, &ToolsHubWidget::outputFileCreated);

    applyTheme(settings->theme());
}

QWidget* ToolsHubWidget::buildHubPage() {
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_hubScroll = scroll;

    auto* page = new QWidget(scroll);
    page->setObjectName("ToolsHubPage");
    m_hubPage = page;
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(32, 24, 32, 28);
    root->setSpacing(18);

    // 1. Lightweight pure-CSS gradient hero banner with prominent search bar
    m_heroCard = new QFrame(page);
    m_heroCard->setObjectName("ToolsHeroCard");
    auto* heroLay = new QVBoxLayout(m_heroCard);
    heroLay->setContentsMargins(26, 22, 26, 22);
    heroLay->setSpacing(8);

    auto* title = new QLabel("PDF Tools", m_heroCard);
    title->setObjectName("ToolsHeroTitle");
    auto* subtitle = new QLabel(
        "Fast, private offline utilities powered by Qt ImageIO, PDFium, and lossless QPDF.",
        m_heroCard);
    subtitle->setObjectName("ToolsHeroSubtitle");
    subtitle->setWordWrap(true);

    m_searchEdit = new QLineEdit(m_heroCard);
    m_searchEdit->setObjectName("ToolsSearchBar");
    m_searchEdit->setPlaceholderText("Search tools (e.g. convert, word, excel, merge, compress, password)...");
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumHeight(42);
    m_searchEdit->setMaximumWidth(560);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString&) { applyFilters(); });

    heroLay->addWidget(title);
    heroLay->addWidget(subtitle);
    heroLay->addSpacing(6);
    heroLay->addWidget(m_searchEdit);
    root->addWidget(m_heroCard);

    // 2. Category filter pills + Grid/List view toggle
    auto* filterBar = new QHBoxLayout();
    filterBar->setSpacing(8);

    m_catGroup = new QButtonGroup(this);
    m_catGroup->setExclusive(true);

    const QVector<QPair<ToolCategory, QString>> categories = {
        {ToolCategory::All,      "All Tools"},
        {ToolCategory::Convert,  "Convert"},
        {ToolCategory::Organize, "Organize"},
        {ToolCategory::Edit,     "Edit"},
        {ToolCategory::Enhance,  "Enhance"},
        {ToolCategory::Security, "Security"},
        {ToolCategory::Create,   "Create"}
    };

    for (const auto& [cat, label] : categories) {
        auto* pill = new QPushButton("  " + label, page);
        pill->setObjectName("CategoryPill");
        pill->setCheckable(true);
        pill->setIconSize(QSize(15, 15));
        pill->setCursor(Qt::PointingHandCursor);
        pill->setFixedHeight(34);
        if (cat == ToolCategory::All) pill->setChecked(true);
        m_catGroup->addButton(pill, static_cast<int>(cat));
        filterBar->addWidget(pill);
    }
    connect(m_catGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_activeCategory = static_cast<ToolCategory>(id);
        applyFilters();
    });

    filterBar->addStretch(1);

    // Compact Grid / List segmented toggle
    auto* toggleWrap = new QFrame(page);
    toggleWrap->setObjectName("ViewToggleWrap");
    auto* twLay = new QHBoxLayout(toggleWrap);
    twLay->setContentsMargins(3, 3, 3, 3);
    twLay->setSpacing(2);

    m_gridToggleBtn = new QPushButton(" Grid", toggleWrap);
    m_gridToggleBtn->setObjectName("ViewToggleBtn");
    m_gridToggleBtn->setCheckable(true);
    m_gridToggleBtn->setChecked(true);
    m_gridToggleBtn->setIconSize(QSize(14, 14));
    m_gridToggleBtn->setFixedHeight(28);
    m_gridToggleBtn->setCursor(Qt::PointingHandCursor);

    m_listToggleBtn = new QPushButton(" List", toggleWrap);
    m_listToggleBtn->setObjectName("ViewToggleBtn");
    m_listToggleBtn->setCheckable(true);
    m_listToggleBtn->setIconSize(QSize(14, 14));
    m_listToggleBtn->setFixedHeight(28);
    m_listToggleBtn->setCursor(Qt::PointingHandCursor);

    connect(m_gridToggleBtn, &QPushButton::clicked, this, [this] { setViewMode(false); });
    connect(m_listToggleBtn, &QPushButton::clicked, this, [this] { setViewMode(true); });

    twLay->addWidget(m_gridToggleBtn);
    twLay->addWidget(m_listToggleBtn);
    filterBar->addWidget(toggleWrap);
    root->addLayout(filterBar);

    // 3. No results state
    m_noResultsLabel = new QLabel("No tools match your filter. Try another category or keyword.", page);
    m_noResultsLabel->setObjectName("SecondaryText");
    m_noResultsLabel->setStyleSheet("padding: 20px 6px; font-size: 13.5px;");
    m_noResultsLabel->setVisible(false);

    // 4. Grid & List hosts
    m_gridHost = new QWidget(page);
    m_hubGrid = new QGridLayout(m_gridHost);
    m_hubGrid->setContentsMargins(0, 0, 0, 0);
    m_hubGrid->setSpacing(16);

    m_listHost = new QWidget(page);
    m_hubList = new QVBoxLayout(m_listHost);
    m_hubList->setContentsMargins(0, 0, 0, 0);
    m_hubList->setSpacing(10);
    m_listHost->hide();

    m_hubCards.clear();

    auto addToolEntry = [&](PdfToolId toolId,
                            ToolCategory category,
                            IconId iconId,
                            const QString& badgeColor,
                            const QString& heading,
                            const QString& shortDesc,
                            const QString& btnText,
                            const QString& keywords = {}) {
        // --- Grid Card ---
        auto* card = new QFrame(m_gridHost);
        card->setObjectName("ToolCard");
        card->setFixedHeight(168);
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(18, 16, 18, 16);
        cl->setSpacing(10);

        auto* top = new QHBoxLayout();
        top->setSpacing(12);

        auto* badge = new QLabel(card);
        badge->setFixedSize(44, 44);
        badge->setAlignment(Qt::AlignCenter);
        badge->setStyleSheet(QString("background: %1; border-radius: 12px;").arg(badgeColor));

        auto* textCol = new QVBoxLayout();
        textCol->setSpacing(3);
        auto* h = new QLabel(heading, card);
        h->setObjectName("ToolCardTitle");
        auto* d = new QLabel(shortDesc, card);
        d->setObjectName("ToolCardDesc");
        d->setWordWrap(true);
        textCol->addWidget(h);
        textCol->addWidget(d);

        auto* chev = new QLabel("›", card);
        chev->setObjectName("ToolCardChev");
        chev->setAlignment(Qt::AlignTop | Qt::AlignRight);

        top->addWidget(badge, 0, Qt::AlignTop);
        top->addLayout(textCol, 1);
        top->addWidget(chev, 0, Qt::AlignTop);

        auto* btn = new QPushButton(btnText, card);
        btn->setObjectName("PrimaryButton");
        btn->setFixedHeight(34);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, toolId] { openTool(toolId); });

        cl->addLayout(top, 1);
        cl->addWidget(btn);

        // --- Compact List Row ---
        auto* row = new QFrame(m_listHost);
        row->setObjectName("ToolListRow");
        row->setFixedHeight(66);
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(14, 10, 14, 10);
        rl->setSpacing(14);

        auto* lBadge = new QLabel(row);
        lBadge->setFixedSize(40, 40);
        lBadge->setAlignment(Qt::AlignCenter);
        lBadge->setStyleSheet(QString("background: %1; border-radius: 10px;").arg(badgeColor));

        auto* lTextCol = new QVBoxLayout();
        lTextCol->setSpacing(2);
        auto* lh = new QLabel(heading, row);
        lh->setObjectName("ToolCardTitle");
        auto* ld = new QLabel(shortDesc, row);
        ld->setObjectName("ToolCardDesc");
        lTextCol->addWidget(lh);
        lTextCol->addWidget(ld);

        auto* lBtn = new QPushButton("Open", row);
        lBtn->setObjectName("PrimaryButton");
        lBtn->setFixedSize(88, 32);
        lBtn->setCursor(Qt::PointingHandCursor);
        connect(lBtn, &QPushButton::clicked, this, [this, toolId] { openTool(toolId); });

        rl->addWidget(lBadge);
        rl->addLayout(lTextCol, 1);
        rl->addWidget(lBtn);

        m_hubList->addWidget(row);

        ToolCardEntry entry;
        entry.toolId = toolId;
        entry.category = category;
        entry.iconId = iconId;
        entry.badgeColor = badgeColor;
        entry.searchText = (heading + " " + shortDesc + " " + keywords).toLower();
        entry.gridCard = card;
        entry.listRow = row;
        entry.gridIconLbl = badge;
        entry.listIconLbl = lBadge;
        m_hubCards.append(entry);
    };

    addToolEntry(PdfToolId::ConvertDocument, ToolCategory::Convert, IconId::ConvertSwap, "#0D9488",
                 "Document Converter",
                 "Batch convert PDF ↔ TXT, DOCX, XLSX, CSV, PPTX → PDF, and HTML → PDF offline.",
                 "Open Converter",
                 "convert word doc docx excel xls xlsx csv powerpoint ppt pptx html web txt text batch");

    addToolEntry(PdfToolId::OcrPdf, ToolCategory::Enhance, IconId::Search, "#06B6D4",
                 "OCR & Scanned Docs",
                 "Make scanned PDFs searchable or extract text from PDFs and images offline.",
                 "Open OCR Tool",
                 "ocr scan scanned text recognize searchable extract image txt windows");

    addToolEntry(PdfToolId::EditText, ToolCategory::Edit, IconId::TypeText, "#8B5CF6",
                 "Edit PDF Text",
                 "Click any existing text line to edit, move, restyle, or delete it natively.",
                 "Open Text Editor",
                 "edit text replace modify delete font native content stream");

    addToolEntry(PdfToolId::ImageToPdf, ToolCategory::Create, IconId::Image, "#2563EB",
                 "Image to PDF",
                 "Turn JPG, PNG, BMP, TIFF, and WEBP images into clean PDFs with layout control.",
                 "Open Image to PDF",
                 "create jpg jpeg png bmp tiff webp photos");

    addToolEntry(PdfToolId::MergePdf, ToolCategory::Organize, IconId::Merge, "#7C3AED",
                 "Merge PDFs",
                 "Combine multiple PDFs losslessly with preview, page counts, and drag-and-drop.",
                 "Open Merge PDFs",
                 "combine join append");

    addToolEntry(PdfToolId::SplitPdf, ToolCategory::Organize, IconId::Split, "#10B981",
                 "Split PDF",
                 "Extract selected pages, custom ranges (1-3, 5), or split every N pages.",
                 "Open Split PDF",
                 "extract separate divide");

    addToolEntry(PdfToolId::PageOrganizer, ToolCategory::Organize, IconId::Layers, "#0891B2",
                 "Page Organizer",
                 "Reorder, rotate, delete, preview, and extract pages in a visual thumbnail grid.",
                 "Open Page Organizer",
                 "reorder rearrange sort delete rotate thumbnail");

    addToolEntry(PdfToolId::PdfToImages, ToolCategory::Convert, IconId::Image, "#6366F1",
                 "PDF to Images",
                 "Export pages to PNG/JPG at 96/150/300 DPI or extract embedded images.",
                 "Open PDF to Images",
                 "export png jpg jpeg extract pictures");

    addToolEntry(PdfToolId::CompressPdf, ToolCategory::Enhance, IconId::FitPage, "#16A34A",
                 "Compress PDF",
                 "Reduce PDF file size with lossless or balanced profiles and exact savings.",
                 "Open Compress PDF",
                 "shrink optimize reduce size");

    addToolEntry(PdfToolId::RotateCrop, ToolCategory::Edit, IconId::RotateCw, "#D97706",
                 "Rotate & Crop",
                 "Losslessly rotate (90°/180°/270°) or crop margins with a live preview overlay.",
                 "Open Rotate && Crop",
                 "turn trim margins orientation");

    addToolEntry(PdfToolId::Metadata, ToolCategory::Edit, IconId::Info, "#0284C7",
                 "Metadata Editor",
                 "View and edit Title, Author, Subject, Keywords, Creator, and Producer.",
                 "Open Metadata Editor",
                 "properties info tags author title");

    addToolEntry(PdfToolId::StampPdf, ToolCategory::Enhance, IconId::Palette, "#9333EA",
                 "Watermark & Numbers",
                 "Add diagonal text watermarks or formatted page numbers with live preview.",
                 "Open Watermark && Numbers",
                 "stamp header footer page numbers");

    addToolEntry(PdfToolId::ProtectPdf, ToolCategory::Security, IconId::FilePdf, "#E11D48",
                 "Protect & Unlock",
                 "Encrypt PDFs with AES-256 passwords or unlock protected documents offline.",
                 "Open Protect && Unlock",
                 "encrypt decrypt security lock password permission aes");

    root->addWidget(m_gridHost);
    root->addWidget(m_listHost);
    root->addWidget(m_noResultsLabel);

    // 5. Compact Quick Tips strip at the bottom
    m_tipsCard = new QFrame(page);
    m_tipsCard->setObjectName("QuickTipsCard");
    auto* tipsLay = new QHBoxLayout(m_tipsCard);
    tipsLay->setContentsMargins(18, 12, 18, 12);
    tipsLay->setSpacing(12);
    auto* tipBolt = new QLabel("⚡", m_tipsCard);
    tipBolt->setStyleSheet("font-size: 16px; background: transparent;");
    auto* tipTextCol = new QVBoxLayout();
    tipTextCol->setSpacing(2);
    auto* tipTitle = new QLabel("Quick Tips", m_tipsCard);
    tipTitle->setStyleSheet("font-size: 12.5px; font-weight: 600; background: transparent;");
    auto* tipBody = new QLabel(
        "Use Ctrl+F to search · Ctrl+P to print · Ctrl+B to toggle sidebar · Mouse Back/Forward to navigate history · All processing stays 100% offline.",
        m_tipsCard);
    tipBody->setObjectName("SecondaryText");
    tipBody->setStyleSheet("font-size: 12px; background: transparent;");
    tipBody->setWordWrap(true);
    tipTextCol->addWidget(tipTitle);
    tipTextCol->addWidget(tipBody);
    tipsLay->addWidget(tipBolt);
    tipsLay->addLayout(tipTextCol, 1);
    root->addWidget(m_tipsCard);

    root->addStretch(1);

    scroll->setWidget(page);
    applyFilters();
    return scroll;
}

void ToolsHubWidget::setViewMode(bool listMode) {
    m_listMode = listMode;
    m_gridToggleBtn->setChecked(!listMode);
    m_listToggleBtn->setChecked(listMode);
    m_gridHost->setVisible(!listMode);
    m_listHost->setVisible(listMode);
    applyFilters();
}

void ToolsHubWidget::applyFilters() {
    const QString needle = m_searchEdit ? m_searchEdit->text().trimmed().toLower() : QString();
    const QStringList terms = needle.split(' ', Qt::SkipEmptyParts);
    int visibleCount = 0;

    for (auto& entry : m_hubCards) {
        bool catMatch = (m_activeCategory == ToolCategory::All) || (entry.category == m_activeCategory);
        bool textMatch = true;
        for (const QString& t : terms) {
            if (!entry.searchText.contains(t)) {
                textMatch = false;
                break;
            }
        }
        const bool show = catMatch && textMatch;
        entry.gridCard->setVisible(show);
        entry.listRow->setVisible(show);
        if (show) ++visibleCount;
    }

    if (m_noResultsLabel) {
        m_noResultsLabel->setVisible(visibleCount == 0);
    }
    if (!m_listMode) {
        m_hubCols = 0;
        reflowHubGrid();
    }
}

void ToolsHubWidget::reflowHubGrid() {
    if (!m_hubGrid || m_hubCards.isEmpty()) return;
    const int availW = m_hubScroll ? m_hubScroll->viewport()->width() : width();
    if (availW <= 0) return;

    int cols = 2;
    if (availW < 620) {
        cols = 1;
    } else if (availW >= 960) {
        cols = 3;
    }
    if (cols == m_hubCols) return;
    m_hubCols = cols;

    while (m_hubGrid->count() > 0) {
        m_hubGrid->takeAt(0);
    }
    for (int c = 0; c < 3; ++c) {
        m_hubGrid->setColumnStretch(c, c < cols ? 1 : 0);
    }
    int slot = 0;
    for (const auto& entry : m_hubCards) {
        if (entry.gridCard->isHidden()) continue;
        m_hubGrid->addWidget(entry.gridCard, slot / cols, slot % cols);
        ++slot;
    }
}

void ToolsHubWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    reflowHubGrid();
}

void ToolsHubWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    reflowHubGrid();
}

void ToolsHubWidget::openTool(PdfToolId tool) {
    ensureToolThemed(tool);
    m_stack->setCurrentIndex(static_cast<int>(tool));
    if (tool == PdfToolId::Hub) {
        reflowHubGrid();
    }
    emit currentToolChanged(static_cast<int>(tool));
}

void ToolsHubWidget::openToolWithPdf(PdfToolId tool, const QString& pdfPath) {
    ensureToolThemed(tool);
    if (pdfPath.isEmpty()) {
        m_stack->setCurrentIndex(static_cast<int>(tool));
        emit currentToolChanged(static_cast<int>(tool));
        return;
    }

    QString effectivePath = pdfPath;
    if (tool != PdfToolId::ProtectPdf && m_resolvePdfFn) {
        effectivePath = m_resolvePdfFn(pdfPath);
        if (effectivePath.isEmpty()) {
            return;
        }
    }

    m_stack->setCurrentIndex(static_cast<int>(tool));
    emit currentToolChanged(static_cast<int>(tool));
    switch (tool) {
    case PdfToolId::MergePdf:        m_mergePdf->addPdfFiles({effectivePath}); break;
    case PdfToolId::SplitPdf:        m_splitPdf->loadSourcePdf(effectivePath); break;
    case PdfToolId::PageOrganizer:   m_pageOrganizer->loadPdfPath(effectivePath); break;
    case PdfToolId::PdfToImages:     m_pdfToImages->loadSourcePdf(effectivePath); break;
    case PdfToolId::CompressPdf:     m_compressPdf->loadSourcePdf(effectivePath); break;
    case PdfToolId::RotateCrop:      m_rotateCrop->loadSourcePdf(effectivePath); break;
    case PdfToolId::Metadata:        m_metadata->loadSourcePdf(effectivePath); break;
    case PdfToolId::StampPdf:        m_stampPdf->loadSourcePdf(effectivePath); break;
    case PdfToolId::ProtectPdf:      m_protectPdf->loadSourcePdf(effectivePath); break;
    case PdfToolId::ConvertDocument: m_convertDoc->loadSourcePdf(effectivePath); break;
    case PdfToolId::OcrPdf:          m_ocrPdf->setPdfPath(effectivePath); break;
    case PdfToolId::EditText:        m_editText->setPdfPath(effectivePath); break;
    default: break;
    }
}

void ToolsHubWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = fn;
    m_splitPdf->setPdfResolverFn(fn);
    m_pageOrganizer->setPdfResolverFn(fn);
    m_pdfToImages->setPdfResolverFn(fn);
    m_compressPdf->setPdfResolverFn(fn);
    m_rotateCrop->setPdfResolverFn(fn);
    m_metadata->setPdfResolverFn(fn);
    m_stampPdf->setPdfResolverFn(fn);
    m_ocrPdf->setPdfResolverFn(fn);
    m_editText->setPdfResolverFn(fn);
    m_convertDoc->setPdfResolverFn(std::move(fn));
}

void ToolsHubWidget::setSaveBackFn(std::function<QString(const QString&)> fn) {
    m_pageOrganizer->setSaveBackFn(fn);
    m_metadata->setSaveBackFn(std::move(fn));
}

void ToolsHubWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_imageToPdf->setFileOpenChecker(fn);
    m_mergePdf->setFileOpenChecker(fn);
    m_splitPdf->setFileOpenChecker(fn);
    m_pageOrganizer->setFileOpenChecker(fn);
    m_pdfToImages->setFileOpenChecker(fn);
    m_compressPdf->setFileOpenChecker(fn);
    m_rotateCrop->setFileOpenChecker(fn);
    m_metadata->setFileOpenChecker(fn);
    m_stampPdf->setFileOpenChecker(fn);
    m_protectPdf->setFileOpenChecker(fn);
    m_convertDoc->setFileOpenChecker(fn);
}

void ToolsHubWidget::setCloseOpenFileFn(std::function<bool(const QString&)> fn) {
    m_pageOrganizer->setCloseOpenFileFn(fn);
    m_ocrPdf->setCloseOpenFileFn(fn);
    m_editText->setCloseOpenFileFn(fn);
    m_metadata->setCloseOpenFileFn(std::move(fn));
}

void ToolsHubWidget::releaseFileIfOpen(const QString& path) {
    if (m_editText) {
        m_editText->closeFileIfOpen(path);
    }
}

bool ToolsHubWidget::handleSaveShortcut() {
    switch (static_cast<PdfToolId>(m_stack->currentIndex())) {
    case PdfToolId::PageOrganizer: m_pageOrganizer->saveInPlace(); return true;
    case PdfToolId::Metadata:      m_metadata->saveInPlace(); return true;
    case PdfToolId::EditText:      m_editText->saveInPlace(); return true;
    default: return false;
    }
}

bool ToolsHubWidget::handleUndoShortcut() {
    switch (static_cast<PdfToolId>(m_stack->currentIndex())) {
    case PdfToolId::ImageToPdf:    m_imageToPdf->undo(); return true;
    case PdfToolId::MergePdf:      m_mergePdf->undo(); return true;
    case PdfToolId::PageOrganizer: m_pageOrganizer->undo(); return true;
    case PdfToolId::EditText:      m_editText->undo(); return true;
    default: return false;
    }
}

bool ToolsHubWidget::handleRedoShortcut() {
    switch (static_cast<PdfToolId>(m_stack->currentIndex())) {
    case PdfToolId::ImageToPdf:    m_imageToPdf->redo(); return true;
    case PdfToolId::MergePdf:      m_mergePdf->redo(); return true;
    case PdfToolId::PageOrganizer: m_pageOrganizer->redo(); return true;
    case PdfToolId::EditText:      m_editText->redo(); return true;
    default: return false;
    }
}

bool ToolsHubWidget::handleOpenShortcut() {
    switch (static_cast<PdfToolId>(m_stack->currentIndex())) {
    case PdfToolId::ImageToPdf:      m_imageToPdf->promptAddImages(); return true;
    case PdfToolId::MergePdf:        m_mergePdf->promptAddPdfs(); return true;
    case PdfToolId::SplitPdf:        m_splitPdf->chooseSourcePdf(); return true;
    case PdfToolId::PageOrganizer:   m_pageOrganizer->openSourcePdf(); return true;
    case PdfToolId::PdfToImages:     m_pdfToImages->chooseSourcePdf(); return true;
    case PdfToolId::CompressPdf:     m_compressPdf->chooseSourcePdf(); return true;
    case PdfToolId::RotateCrop:      m_rotateCrop->chooseSourcePdf(); return true;
    case PdfToolId::Metadata:        m_metadata->chooseSourcePdf(); return true;
    case PdfToolId::StampPdf:        m_stampPdf->chooseSourcePdf(); return true;
    case PdfToolId::ProtectPdf:      m_protectPdf->chooseSourcePdf(); return true;
    case PdfToolId::ConvertDocument: m_convertDoc->promptAddFiles(); return true;
    case PdfToolId::OcrPdf:          m_ocrPdf->openPrompt(); return true;
    case PdfToolId::EditText:        m_editText->openPrompt(); return true;
    default: return false;
    }
}

void ToolsHubWidget::applyThemeToTool(PdfToolId tool, AppTheme theme) {
    switch (tool) {
    case PdfToolId::ImageToPdf:      m_imageToPdf->applyTheme(theme); break;
    case PdfToolId::MergePdf:        m_mergePdf->applyTheme(theme); break;
    case PdfToolId::SplitPdf:        m_splitPdf->applyTheme(theme); break;
    case PdfToolId::PageOrganizer:   m_pageOrganizer->applyTheme(theme); break;
    case PdfToolId::PdfToImages:     m_pdfToImages->applyTheme(theme); break;
    case PdfToolId::CompressPdf:     m_compressPdf->applyTheme(theme); break;
    case PdfToolId::RotateCrop:      m_rotateCrop->applyTheme(theme); break;
    case PdfToolId::Metadata:        m_metadata->applyTheme(theme); break;
    case PdfToolId::StampPdf:        m_stampPdf->applyTheme(theme); break;
    case PdfToolId::ProtectPdf:      m_protectPdf->applyTheme(theme); break;
    case PdfToolId::ConvertDocument: m_convertDoc->applyTheme(theme); break;
    case PdfToolId::OcrPdf:          m_ocrPdf->applyTheme(theme); break;
    case PdfToolId::EditText:        m_editText->applyTheme(theme); break;
    default: break;
    }
}

void ToolsHubWidget::ensureToolThemed(PdfToolId tool) {
    const int idx = static_cast<int>(tool);
    if (idx > 0 && idx < 14 && m_toolThemeDirty[idx]) {
        m_toolThemeDirty[idx] = false;
        applyThemeToTool(tool, m_activeTheme);
    }
}

void ToolsHubWidget::applyTheme(AppTheme theme) {
    m_activeTheme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);

    // Crisp white SVG icons inside colorful rounded-square badges
    for (const auto& entry : m_hubCards) {
        if (entry.gridIconLbl) {
            entry.gridIconLbl->setPixmap(Icons::get(entry.iconId, Qt::white, 22).pixmap(22, 22));
        }
        if (entry.listIconLbl) {
            entry.listIconLbl->setPixmap(Icons::get(entry.iconId, Qt::white, 20).pixmap(20, 20));
        }
    }

    // Category pill icons (white when checked, secondary when idle)
    if (m_catGroup) {
        auto catIcon = [](ToolCategory c) -> IconId {
            switch (c) {
            case ToolCategory::All:      return IconId::LayoutGrid;
            case ToolCategory::Convert:  return IconId::ConvertSwap;
            case ToolCategory::Organize: return IconId::Layers;
            case ToolCategory::Edit:     return IconId::Pen;
            case ToolCategory::Enhance:  return IconId::Sparkles;
            case ToolCategory::Security: return IconId::Shield;
            case ToolCategory::Create:   return IconId::FilePlus;
            }
            return IconId::LayoutGrid;
        };
        for (int i = 0; i <= static_cast<int>(ToolCategory::Create); ++i) {
            if (auto* btn = qobject_cast<QPushButton*>(m_catGroup->button(i))) {
                btn->setIcon(Icons::getDual(catIcon(static_cast<ToolCategory>(i)),
                                            p.textSecondary, Qt::white, 15));
            }
        }
    }

    // Grid / List toggle icons
    if (m_gridToggleBtn) {
        m_gridToggleBtn->setIcon(Icons::getDual(IconId::LayoutGrid, p.textSecondary, Qt::white, 14));
    }
    if (m_listToggleBtn) {
        m_listToggleBtn->setIcon(Icons::getDual(IconId::ListView, p.textSecondary, Qt::white, 14));
    }

    // Search bar leading magnifying glass icon (added once, updated on theme change)
    if (m_searchEdit) {
        const auto existing = m_searchEdit->findChildren<QAction*>("ToolsSearchIconAction");
        for (QAction* act : existing) {
            m_searchEdit->removeAction(act);
            act->deleteLater();
        }
        auto* searchAct = m_searchEdit->addAction(
            Icons::get(IconId::Search, p.textSecondary, 16), QLineEdit::LeadingPosition);
        searchAct->setObjectName("ToolsSearchIconAction");
    }

    QString heroBg;
    QString heroTitleColor;
    QString heroSubColor;
    QString tipBg;
    if (theme == AppTheme::Dark) {
        heroBg = "qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #172038, stop:0.6 #1E294D, stop:1 #2B1F54)";
        heroTitleColor = "#F8FAFC";
        heroSubColor = "#CBD5E1";
        tipBg = "qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #1A1F2C, stop:1 #1E243B)";
    } else if (theme == AppTheme::EyeComfort) {
        heroBg = "qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #EFE2CE, stop:1 #E3CFAF)";
        heroTitleColor = "#2E251B";
        heroSubColor = "#5C4D3B";
        tipBg = "#EDE0CA";
    } else {
        heroBg = "qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #EFF4FF, stop:0.65 #E0E9FF, stop:1 #EDE9FE)";
        heroTitleColor = "#0F172A";
        heroSubColor = "#475569";
        tipBg = "#F1F5F9";
    }

    if (m_hubPage) {
        m_hubPage->setStyleSheet(QString(
            "QFrame#ToolsHeroCard { background: %1; border: 1px solid %2; border-radius: 14px; }"
            "QLabel#ToolsHeroTitle { font-size: 24px; font-weight: 700; color: %3; background: transparent; }"
            "QLabel#ToolsHeroSubtitle { font-size: 13px; color: %4; background: transparent; }"
            "QLineEdit#ToolsSearchBar {"
            "  background: %11; color: %6; border: 1px solid %2; border-radius: 12px;"
            "  padding: 0 12px 0 6px; font-size: 13px;"
            "}"
            "QLineEdit#ToolsSearchBar:focus { border: 1.5px solid %7; background: %5; }"
            "QPushButton#CategoryPill {"
            "  background: %8; color: %9; border: 1px solid %2; border-radius: 16px;"
            "  padding: 0 16px; font-size: 12.5px; font-weight: 500;"
            "}"
            "QPushButton#CategoryPill:hover { border-color: %7; color: %7; }"
            "QPushButton#CategoryPill:checked { background: %7; color: #FFFFFF; border-color: %7; font-weight: 600; }"
            "QFrame#ViewToggleWrap { background: %8; border: 1px solid %2; border-radius: 9px; }"
            "QPushButton#ViewToggleBtn {"
            "  background: transparent; color: %9; border: none; border-radius: 6px;"
            "  padding: 0 12px; font-size: 12px; font-weight: 500;"
            "}"
            "QPushButton#ViewToggleBtn:checked { background: %7; color: #FFFFFF; font-weight: 600; }"
            "QFrame#ToolCard, QFrame#ToolListRow {"
            "  background: %8; border: 1px solid %2; border-radius: 12px;"
            "}"
            "QFrame#ToolCard:hover, QFrame#ToolListRow:hover { border-color: %7; }"
            "QLabel#ToolCardTitle { font-size: 14.5px; font-weight: 600; color: %6; background: transparent; }"
            "QLabel#ToolCardDesc { font-size: 12px; color: %9; background: transparent; }"
            "QLabel#ToolCardChev { font-size: 18px; color: %9; background: transparent; padding-left: 4px; }"
            "QFrame#QuickTipsCard { background: %10; border: 1px solid %2; border-radius: 12px; }"
        ).arg(heroBg,
              p.border.name(),
              heroTitleColor,
              heroSubColor,
              p.surfaceBg.name(),
              p.textPrimary.name(),
              p.accent.name(),
              p.surfaceBg.name(),
              p.textSecondary.name(),
              tipBg,
              theme == AppTheme::Dark ? "rgba(15, 23, 42, 0.72)" : p.surfaceBg.name()));
    }

    // Lazy-theme hidden tool screens so switching themes in Settings is instant (<100 ms)!
    const int activeIdx = m_stack ? m_stack->currentIndex() : 0;
    for (int i = 1; i < 14; ++i) {
        m_toolThemeDirty[i] = (i != activeIdx);
    }
    if (activeIdx > 0 && activeIdx < 14) {
        applyThemeToTool(static_cast<PdfToolId>(activeIdx), theme);
    }
}

} // namespace pdfstudio
