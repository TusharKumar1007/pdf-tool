#include "modules/tools/ToolsHubWidget.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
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

    for (QWidget* page : {hubPage,
                          static_cast<QWidget*>(m_imageToPdf),
                          static_cast<QWidget*>(m_mergePdf),
                          static_cast<QWidget*>(m_splitPdf),
                          static_cast<QWidget*>(m_pageOrganizer)}) {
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

    applyTheme(settings->theme());
}

QWidget* ToolsHubWidget::buildHubPage() {
    auto* page = new QWidget(this);
    auto* root = new QVBoxLayout(page);
    root->setContentsMargins(40, 36, 40, 36);
    root->setSpacing(22);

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

    auto* grid = new QGridLayout();
    grid->setSpacing(18);

    auto makeCard = [&](QLabel** iconOut, const QString& heading, const QString& desc, const QString& btnText, PdfToolId toolId) {
        auto* card = new QFrame(page);
        card->setObjectName("Card");
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(24, 22, 24, 22);
        cl->setSpacing(10);

        auto* top = new QHBoxLayout();
        auto* ic = new QLabel(card);
        ic->setFixedSize(28, 28);
        ic->setStyleSheet("background: transparent;");
        *iconOut = ic;
        auto* h = new QLabel(heading, card);
        h->setObjectName("SectionTitle");
        h->setStyleSheet("font-size: 16px; font-weight: 600;");
        top->addWidget(ic);
        top->addSpacing(6);
        top->addWidget(h, 1);

        auto* d = new QLabel(desc, card);
        d->setObjectName("SecondaryText");
        d->setWordWrap(true);

        auto* btn = new QPushButton(btnText, card);
        btn->setObjectName("PrimaryButton");
        btn->setMinimumHeight(36);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, toolId] { openTool(toolId); });

        cl->addLayout(top);
        cl->addWidget(d, 1);
        cl->addSpacing(6);
        cl->addWidget(btn);
        return card;
    };

    grid->addWidget(makeCard(&m_imgIcon,
                             "Image to PDF",
                             "Convert JPG, PNG, BMP, TIFF, and WEBP images into a PDF with preview, rotation, drag-and-drop reorder, page sizes, margins, and quality control.",
                             "Open Image to PDF",
                             PdfToolId::ImageToPdf), 0, 0);

    grid->addWidget(makeCard(&m_mergeIcon,
                             "Merge PDFs",
                             "Combine multiple PDF files losslessly into one document. Preview pages, see page counts, reorder by drag-and-drop, and preserve original files.",
                             "Open Merge PDFs",
                             PdfToolId::MergePdf), 0, 1);

    grid->addWidget(makeCard(&m_splitIcon,
                             "Split PDF",
                             "Extract selected pages, split by custom page ranges (e.g. 1-3, 5, 8-10), or split every N pages into a chosen output folder.",
                             "Open Split PDF",
                             PdfToolId::SplitPdf), 1, 0);

    grid->addWidget(makeCard(&m_orgIcon,
                             "Page Organizer",
                             "Visual thumbnail grid with multi-select, drag-and-drop reordering, rotation, page deletion, extraction, and safe Save As New PDF.",
                             "Open Page Organizer",
                             PdfToolId::PageOrganizer), 1, 1);

    root->addLayout(grid);
    root->addStretch(1);
    return page;
}

void ToolsHubWidget::openTool(PdfToolId tool) {
    m_stack->setCurrentIndex(static_cast<int>(tool));
}

void ToolsHubWidget::openToolWithPdf(PdfToolId tool, const QString& pdfPath) {
    m_stack->setCurrentIndex(static_cast<int>(tool));
    if (pdfPath.isEmpty()) {
        return;
    }
    switch (tool) {
    case PdfToolId::MergePdf:
        m_mergePdf->addPdfFiles({pdfPath});
        break;
    case PdfToolId::SplitPdf:
        m_splitPdf->loadSourcePdf(pdfPath);
        break;
    case PdfToolId::PageOrganizer:
        m_pageOrganizer->loadPdfPath(pdfPath);
        break;
    default:
        break;
    }
}

void ToolsHubWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_imageToPdf->setFileOpenChecker(fn);
    m_mergePdf->setFileOpenChecker(fn);
    m_splitPdf->setFileOpenChecker(fn);
    m_pageOrganizer->setFileOpenChecker(fn);
}

void ToolsHubWidget::setCloseOpenFileFn(std::function<bool(const QString&)> fn) {
    m_pageOrganizer->setCloseOpenFileFn(std::move(fn));
}

bool ToolsHubWidget::handleSaveShortcut() {
    if (static_cast<PdfToolId>(m_stack->currentIndex()) == PdfToolId::PageOrganizer) {
        m_pageOrganizer->saveInPlace();
        return true;
    }
    return false;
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
    if (m_orgIcon)   m_orgIcon->setPixmap(Icons::get(IconId::Layers, p.accent, 24).pixmap(24, 24));

    m_imageToPdf->applyTheme(theme);
    m_mergePdf->applyTheme(theme);
    m_splitPdf->applyTheme(theme);
    m_pageOrganizer->applyTheme(theme);
}

} // namespace pdfstudio
