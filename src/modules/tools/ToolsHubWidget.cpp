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
                          static_cast<QWidget*>(m_convertDoc)}) {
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
    connect(m_convertDoc, &ConvertDocumentWidget::outputFileCreated,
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
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(36, 30, 36, 30);
    root->setSpacing(18);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(6);
    auto* title = new QLabel("PDF Tools", page);
    title->setObjectName("TitleText");
    auto* subtitle = new QLabel(
        "Essential offline PDF utilities powered by Qt ImageIO, PDFium, and lossless QPDF.",
        page);
    subtitle->setObjectName("SecondaryText");
    subtitle->setWordWrap(true);
    headerCol->addWidget(title);
    headerCol->addWidget(subtitle);
    root->addLayout(headerCol);

    // Search bar to instantly find any tool
    auto* searchRow = new QHBoxLayout();
    m_searchEdit = new QLineEdit(page);
    m_searchEdit->setPlaceholderText("Search tools (e.g. convert, word, excel, html, merge, compress, password)...");
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setMinimumHeight(38);
    m_searchEdit->setMaximumWidth(520);
    connect(m_searchEdit, &QLineEdit::textChanged, this, &ToolsHubWidget::filterTools);
    searchRow->addWidget(m_searchEdit, 1);
    searchRow->addStretch(1);
    root->addLayout(searchRow);

    m_noResultsLabel = new QLabel("No tools match your search. Try a different keyword.", page);
    m_noResultsLabel->setObjectName("SecondaryText");
    m_noResultsLabel->setStyleSheet("padding: 18px 4px; font-size: 13.5px;");
    m_noResultsLabel->setVisible(false);

    m_hubGrid = new QGridLayout();
    m_hubGrid->setSpacing(16);
    m_hubCards.clear();

    auto makeCard = [&](QLabel** iconOut, const QString& heading, const QString& desc, const QString& btnText, PdfToolId toolId, const QString& keywords = {}) {
        auto* card = new QFrame(page);
        card->setObjectName("Card");
        card->setMinimumHeight(168);
        card->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(20, 18, 20, 18);
        cl->setSpacing(10);

        auto* top = new QHBoxLayout();
        auto* ic = new QLabel(card);
        ic->setFixedSize(26, 26);
        ic->setStyleSheet("background: transparent;");
        *iconOut = ic;
        auto* h = new QLabel(heading, card);
        h->setObjectName("SectionTitle");
        h->setStyleSheet("font-size: 15.5px; font-weight: 600;");
        top->addWidget(ic);
        top->addSpacing(6);
        top->addWidget(h, 1);

        auto* d = new QLabel(desc, card);
        d->setObjectName("SecondaryText");
        d->setWordWrap(true);
        d->setStyleSheet("font-size: 12.5px;");
        d->setAlignment(Qt::AlignTop | Qt::AlignLeft);

        auto* btn = new QPushButton(btnText, card);
        btn->setObjectName("PrimaryButton");
        btn->setMinimumHeight(36);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, toolId] { openTool(toolId); });

        cl->addLayout(top);
        cl->addWidget(d, 1);
        cl->addSpacing(4);
        cl->addWidget(btn);
        ToolCardEntry entry;
        entry.card = card;
        entry.searchText = (heading + " " + desc + " " + keywords).toLower();
        return entry;
    };

    m_hubCards.append(makeCard(&m_imgIcon,
                               "Image to PDF",
                               "Convert JPG, PNG, BMP, TIFF, and WEBP images into a PDF with preview, rotation, drag-and-drop reorder, page sizes, margins, and quality control.",
                               "Open Image to PDF",
                               PdfToolId::ImageToPdf));

    m_hubCards.append(makeCard(&m_mergeIcon,
                               "Merge PDFs",
                               "Combine multiple PDF files losslessly into one document. Preview pages, see page counts, reorder by drag-and-drop, and preserve original files.",
                               "Open Merge PDFs",
                               PdfToolId::MergePdf));

    m_hubCards.append(makeCard(&m_splitIcon,
                               "Split PDF",
                               "Extract selected pages, split by custom page ranges (e.g. 1-3, 5, 8-10), or split every N pages into a chosen output folder.",
                               "Open Split PDF",
                               PdfToolId::SplitPdf));

    m_hubCards.append(makeCard(&m_orgIcon,
                               "Page Organizer",
                               "Visual thumbnail grid with multi-select, drag-and-drop reordering, rotation, page deletion, extraction, and safe Save As New PDF.",
                               "Open Page Organizer",
                               PdfToolId::PageOrganizer));

    m_hubCards.append(makeCard(&m_pdfToImgIcon,
                               "PDF to Images",
                               "Export PDF pages to PNG or JPG at 96/150/300 DPI with page ranges, or extract embedded original images losslessly.",
                               "Open PDF to Images",
                               PdfToolId::PdfToImages));

    m_hubCards.append(makeCard(&m_compressIcon,
                               "Compress PDF",
                               "Reduce PDF file size with lossless stream compression or balanced image optimization, showing exact before/after savings.",
                               "Open Compress PDF",
                               PdfToolId::CompressPdf));

    m_hubCards.append(makeCard(&m_rotateCropIcon,
                               "Rotate & Crop",
                               "Losslessly rotate pages (90°/180°/270°) or crop margins in mm with a live preview overlay and page range selection.",
                               "Open Rotate && Crop",
                               PdfToolId::RotateCrop));

    m_hubCards.append(makeCard(&m_metadataIcon,
                               "Metadata Editor",
                               "View and edit PDF document properties including Title, Author, Subject, Keywords, Creator, and Producer.",
                               "Open Metadata Editor",
                               PdfToolId::Metadata));

    m_hubCards.append(makeCard(&m_stampIcon,
                               "Watermark & Page Numbers",
                               "Add customizable diagonal text watermarks or formatted page numbers with opacity, color, position, and live preview.",
                               "Open Watermark && Numbers",
                               PdfToolId::StampPdf));

    m_hubCards.append(makeCard(&m_protectIcon,
                               "Protect & Unlock",
                               "Encrypt PDFs with AES-256 passwords and print/copy/edit permissions, or unlock password-protected PDFs safely offline.",
                               "Open Protect && Unlock",
                               PdfToolId::ProtectPdf,
                               "encrypt decrypt security lock password permission aes"));

    m_hubCards.append(makeCard(&m_convertIcon,
                               "Document Converter",
                               "Batch convert PDF ↔ TXT, DOCX, XLSX, CSV, plus PPTX → PDF and HTML → PDF completely offline with clear layout notices.",
                               "Open Document Converter",
                               PdfToolId::ConvertDocument,
                               "convert word doc docx excel xls xlsx csv powerpoint ppt pptx html web txt text batch"));

    root->addLayout(m_hubGrid);
    root->addWidget(m_noResultsLabel);
    root->addStretch(1);

    scroll->setWidget(page);
    reflowHubGrid();
    return scroll;
}

void ToolsHubWidget::filterTools(const QString& query) {
    const QString needle = query.trimmed().toLower();
    QStringList terms = needle.split(' ', Qt::SkipEmptyParts);
    int visibleCount = 0;
    for (auto& entry : m_hubCards) {
        bool match = true;
        for (const QString& t : terms) {
            if (!entry.searchText.contains(t)) {
                match = false;
                break;
            }
        }
        entry.card->setVisible(match);
        if (match) ++visibleCount;
    }
    if (m_noResultsLabel) {
        m_noResultsLabel->setVisible(visibleCount == 0);
    }
    m_hubCols = 0; // force reflow of visible cards
    reflowHubGrid();
}

void ToolsHubWidget::reflowHubGrid() {
    if (!m_hubGrid || m_hubCards.isEmpty()) return;
    const int availW = m_hubScroll ? m_hubScroll->viewport()->width() : width();
    if (availW <= 0) return;
    int cols = 2;
    if (availW < 560) {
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
        if (!entry.card->isVisibleTo(m_hubScroll ? m_hubScroll->widget() : this) &&
            m_searchEdit && !m_searchEdit->text().trimmed().isEmpty()) {
            continue;
        }
        if (entry.card->isHidden()) continue;
        m_hubGrid->addWidget(entry.card, slot / cols, slot % cols);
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
    m_stack->setCurrentIndex(static_cast<int>(tool));
    if (tool == PdfToolId::Hub) {
        reflowHubGrid();
    }
    emit currentToolChanged(static_cast<int>(tool));
}

void ToolsHubWidget::openToolWithPdf(PdfToolId tool, const QString& pdfPath) {
    if (pdfPath.isEmpty()) {
        m_stack->setCurrentIndex(static_cast<int>(tool));
        emit currentToolChanged(static_cast<int>(tool));
        return;
    }

    // Protect & Unlock intentionally receives the original encrypted file
    QString effectivePath = pdfPath;
    if (tool != PdfToolId::ProtectPdf && m_resolvePdfFn) {
        effectivePath = m_resolvePdfFn(pdfPath);
        if (effectivePath.isEmpty()) {
            return; // User cancelled password prompt
        }
    }

    m_stack->setCurrentIndex(static_cast<int>(tool));
    emit currentToolChanged(static_cast<int>(tool));
    switch (tool) {
    case PdfToolId::MergePdf:
        m_mergePdf->addPdfFiles({effectivePath});
        break;
    case PdfToolId::SplitPdf:
        m_splitPdf->loadSourcePdf(effectivePath);
        break;
    case PdfToolId::PageOrganizer:
        m_pageOrganizer->loadPdfPath(effectivePath);
        break;
    case PdfToolId::PdfToImages:
        m_pdfToImages->loadSourcePdf(effectivePath);
        break;
    case PdfToolId::CompressPdf:
        m_compressPdf->loadSourcePdf(effectivePath);
        break;
    case PdfToolId::RotateCrop:
        m_rotateCrop->loadSourcePdf(effectivePath);
        break;
    case PdfToolId::Metadata:
        m_metadata->loadSourcePdf(effectivePath);
        break;
    case PdfToolId::StampPdf:
        m_stampPdf->loadSourcePdf(effectivePath);
        break;
    case PdfToolId::ProtectPdf:
        m_protectPdf->loadSourcePdf(effectivePath);
        break;
    case PdfToolId::ConvertDocument:
        m_convertDoc->loadSourcePdf(effectivePath);
        break;
    default:
        break;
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
    m_metadata->setCloseOpenFileFn(std::move(fn));
}

bool ToolsHubWidget::handleSaveShortcut() {
    switch (static_cast<PdfToolId>(m_stack->currentIndex())) {
    case PdfToolId::PageOrganizer:
        m_pageOrganizer->saveInPlace();
        return true;
    case PdfToolId::Metadata:
        m_metadata->saveInPlace();
        return true;
    default:
        return false;
    }
}

bool ToolsHubWidget::handleUndoShortcut() {
    switch (static_cast<PdfToolId>(m_stack->currentIndex())) {
    case PdfToolId::ImageToPdf:
        m_imageToPdf->undo();
        return true;
    case PdfToolId::MergePdf:
        m_mergePdf->undo();
        return true;
    case PdfToolId::PageOrganizer:
        m_pageOrganizer->undo();
        return true;
    default:
        return false;
    }
}

bool ToolsHubWidget::handleRedoShortcut() {
    switch (static_cast<PdfToolId>(m_stack->currentIndex())) {
    case PdfToolId::ImageToPdf:
        m_imageToPdf->redo();
        return true;
    case PdfToolId::MergePdf:
        m_mergePdf->redo();
        return true;
    case PdfToolId::PageOrganizer:
        m_pageOrganizer->redo();
        return true;
    default:
        return false;
    }
}

bool ToolsHubWidget::handleOpenShortcut() {
    switch (static_cast<PdfToolId>(m_stack->currentIndex())) {
    case PdfToolId::ImageToPdf:
        m_imageToPdf->promptAddImages();
        return true;
    case PdfToolId::MergePdf:
        m_mergePdf->promptAddPdfs();
        return true;
    case PdfToolId::SplitPdf:
        m_splitPdf->chooseSourcePdf();
        return true;
    case PdfToolId::PageOrganizer:
        m_pageOrganizer->openSourcePdf();
        return true;
    case PdfToolId::PdfToImages:
        m_pdfToImages->chooseSourcePdf();
        return true;
    case PdfToolId::CompressPdf:
        m_compressPdf->chooseSourcePdf();
        return true;
    case PdfToolId::RotateCrop:
        m_rotateCrop->chooseSourcePdf();
        return true;
    case PdfToolId::Metadata:
        m_metadata->chooseSourcePdf();
        return true;
    case PdfToolId::StampPdf:
        m_stampPdf->chooseSourcePdf();
        return true;
    case PdfToolId::ProtectPdf:
        m_protectPdf->chooseSourcePdf();
        return true;
    case PdfToolId::ConvertDocument:
        m_convertDoc->promptAddFiles();
        return true;
    case PdfToolId::Hub:
    default:
        return false;
    }
}

void ToolsHubWidget::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    if (m_imgIcon)   m_imgIcon->setPixmap(Icons::get(IconId::Image, p.accent, 24).pixmap(24, 24));
    if (m_mergeIcon) m_mergeIcon->setPixmap(Icons::get(IconId::Merge, p.accent, 24).pixmap(24, 24));
    if (m_splitIcon) m_splitIcon->setPixmap(Icons::get(IconId::Split, p.accent, 24).pixmap(24, 24));
    if (m_orgIcon)      m_orgIcon->setPixmap(Icons::get(IconId::Layers, p.accent, 24).pixmap(24, 24));
    if (m_pdfToImgIcon)   m_pdfToImgIcon->setPixmap(Icons::get(IconId::Image, p.accent, 24).pixmap(24, 24));
    if (m_compressIcon)   m_compressIcon->setPixmap(Icons::get(IconId::FitPage, p.accent, 24).pixmap(24, 24));
    if (m_rotateCropIcon) m_rotateCropIcon->setPixmap(Icons::get(IconId::RotateCw, p.accent, 24).pixmap(24, 24));
    if (m_metadataIcon)   m_metadataIcon->setPixmap(Icons::get(IconId::Info, p.accent, 24).pixmap(24, 24));
    if (m_stampIcon)      m_stampIcon->setPixmap(Icons::get(IconId::Palette, p.accent, 24).pixmap(24, 24));
    if (m_protectIcon)    m_protectIcon->setPixmap(Icons::get(IconId::FilePdf, p.accent, 24).pixmap(24, 24));
    if (m_convertIcon)    m_convertIcon->setPixmap(Icons::get(IconId::ConvertSwap, p.accent, 24).pixmap(24, 24));
    if (m_searchEdit) {
        m_searchEdit->setProperty("searchThemed", true);
    }

    m_imageToPdf->applyTheme(theme);
    m_mergePdf->applyTheme(theme);
    m_splitPdf->applyTheme(theme);
    m_pageOrganizer->applyTheme(theme);
    m_pdfToImages->applyTheme(theme);
    m_compressPdf->applyTheme(theme);
    m_rotateCrop->applyTheme(theme);
    m_metadata->applyTheme(theme);
    m_stampPdf->applyTheme(theme);
    m_protectPdf->applyTheme(theme);
    m_convertDoc->applyTheme(theme);
}

} // namespace pdfstudio
