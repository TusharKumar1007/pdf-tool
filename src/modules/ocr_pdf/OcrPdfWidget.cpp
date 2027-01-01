#include "modules/ocr_pdf/OcrPdfWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/ocr/OcrEngine.hpp"
#include "ui/Icons.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QListView>
#include <QLocale>
#include <QMimeData>
#include <QPalette>
#include <QPixmap>
#include <QRegularExpression>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextStream>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent>
#include <algorithm>
#include <cmath>

namespace pdfstudio {

namespace {

QString joinWrappedLines(const QString& text) {
    // Smoothly joins single line-breaks inside OCR paragraphs while keeping blank lines & headings
    const QStringList lines = text.split('\n');
    QStringList out;
    QString para;
    auto flush = [&] {
        if (!para.isEmpty()) {
            out.append(para.trimmed());
            para.clear();
        }
    };
    for (const QString& raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty()) {
            flush();
            continue;
        }
        if (line.startsWith("--- Page ") && line.endsWith(" ---")) {
            flush();
            out.append(line);
            continue;
        }
        if (para.isEmpty()) {
            para = line;
        } else if (para.endsWith('-') && !para.endsWith(" -")) {
            para.chop(1);
            para += line;
        } else {
            para += ' ' + line;
        }
    }
    flush();
    return out.join("\n\n");
}

} // namespace

OcrPdfWidget::OcrPdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("OcrPdfScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 14, 20, 18);
    root->setSpacing(12);

    m_header = new ToolHeaderBar("OCR & Scanned Docs", IconId::Search, "Choose file…", this);
    connect(m_header, &ToolHeaderBar::backClicked, this, &OcrPdfWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, [this] { openPrompt(); });
    root->addWidget(m_header);

    auto* body = new QHBoxLayout();
    body->setSpacing(16);

    // --- Left main glass card ---
    m_mainCard = new QFrame(this);
    m_mainCard->setObjectName("ToolGlassPanel");
    auto* mainLay = new QVBoxLayout(m_mainCard);
    mainLay->setContentsMargins(16, 12, 16, 14);
    mainLay->setSpacing(10);

    // Unified Row 1 inside the glass card: [Preview | Text] [words]  ...  [PreviewBar OR Side by side | Copy all | Save .txt…]
    m_cardTopBar = new QWidget(m_mainCard);
    m_cardTopBar->setObjectName("OcrTopBar");
    auto* tb = new QHBoxLayout(m_cardTopBar);
    tb->setContentsMargins(0, 0, 0, 2);
    tb->setSpacing(10);

    m_viewSeg = new ToolSegmentedControl({"Preview", "Text"}, m_cardTopBar);
    m_viewSeg->setFixedWidth(180);
    m_viewSeg->setFixedHeight(44);
    tb->addWidget(m_viewSeg, 0, Qt::AlignVCenter);

    m_wordsPill = new QLabel("0 words", m_cardTopBar);
    m_wordsPill->setObjectName("OcrWordsPill");
    m_wordsPill->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_wordsPill->hide();
    tb->addWidget(m_wordsPill, 0, Qt::AlignVCenter);

    tb->addStretch(1);

    // Preview controls (right side when on Preview tab)
    m_previewBar = new ToolPreviewBar(m_cardTopBar);
    m_previewBar->hide();
    tb->addWidget(m_previewBar, 0, Qt::AlignVCenter);

    // Clean, non-truncating text action buttons (right side when on Text tab)
    m_textActionsBar = new QWidget(m_cardTopBar);
    m_textActionsBar->setObjectName("OcrTextTools");
    auto* tal = new QHBoxLayout(m_textActionsBar);
    tal->setContentsMargins(0, 0, 0, 0);
    tal->setSpacing(8);

    m_sideBySideBtn = new QPushButton("Side by side", m_textActionsBar);
    m_sideBySideBtn->setObjectName("OcrSubtleBtn");
    m_sideBySideBtn->setCheckable(true);
    m_sideBySideBtn->setFixedHeight(32);
    m_sideBySideBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_sideBySideBtn->setCursor(Qt::PointingHandCursor);

    m_copyTextBtn = new QPushButton("Copy all", m_textActionsBar);
    m_copyTextBtn->setObjectName("OcrSubtleBtn");
    m_copyTextBtn->setFixedHeight(32);
    m_copyTextBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_copyTextBtn->setCursor(Qt::PointingHandCursor);

    m_saveTxtBtn = new QPushButton("Save .txt…", m_textActionsBar);
    m_saveTxtBtn->setObjectName("OcrAccentBtn");
    m_saveTxtBtn->setFixedHeight(32);
    m_saveTxtBtn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_saveTxtBtn->setCursor(Qt::PointingHandCursor);

    tal->addWidget(m_sideBySideBtn, 0, Qt::AlignVCenter);
    tal->addWidget(m_copyTextBtn, 0, Qt::AlignVCenter);
    tal->addWidget(m_saveTxtBtn, 0, Qt::AlignVCenter);
    m_textActionsBar->hide();
    tb->addWidget(m_textActionsBar, 0, Qt::AlignVCenter);

    m_cardTopBar->hide();
    mainLay->addWidget(m_cardTopBar);

    // Slim Row 2 (visible on Text tab): [Side-by-side page bar]  ...  [Find in text… | 1 of 2 | ‹ ›]
    m_textSubBar = new QWidget(m_mainCard);
    m_textSubBar->setObjectName("OcrTextTools");
    auto* sb = new QHBoxLayout(m_textSubBar);
    sb->setContentsMargins(0, 0, 0, 2);
    sb->setSpacing(8);

    m_sidePreviewBar = new ToolPreviewBar(m_textSubBar);
    m_sidePreviewBar->hide();
    sb->addWidget(m_sidePreviewBar, 0, Qt::AlignVCenter);
    sb->addStretch(1);

    m_findEdit = new QLineEdit(m_textSubBar);
    m_findEdit->setObjectName("OcrFindInput");
    m_findEdit->setPlaceholderText("Find in text… (Enter / Shift+Enter)");
    m_findEdit->setFixedWidth(220);
    m_findEdit->setFixedHeight(32);
    m_findEdit->setClearButtonEnabled(true);
    m_findEdit->installEventFilter(this);

    m_findCountLbl = new QLabel("", m_textSubBar);
    m_findCountLbl->setObjectName("OcrFindCount");
    m_findPrevBtn = new QPushButton("‹", m_textSubBar);
    m_findPrevBtn->setObjectName("OcrMiniBtn");
    m_findPrevBtn->setFixedSize(26, 28);
    m_findPrevBtn->setToolTip("Previous match (Shift+Enter)");
    m_findPrevBtn->setCursor(Qt::PointingHandCursor);
    m_findPrevBtn->hide();
    m_findNextBtn = new QPushButton("›", m_textSubBar);
    m_findNextBtn->setObjectName("OcrMiniBtn");
    m_findNextBtn->setFixedSize(26, 28);
    m_findNextBtn->setToolTip("Next match (Enter)");
    m_findNextBtn->setCursor(Qt::PointingHandCursor);
    m_findNextBtn->hide();

    sb->addWidget(m_findEdit, 0, Qt::AlignVCenter);
    sb->addWidget(m_findCountLbl, 0, Qt::AlignVCenter);
    sb->addWidget(m_findPrevBtn, 0, Qt::AlignVCenter);
    sb->addWidget(m_findNextBtn, 0, Qt::AlignVCenter);
    m_textSubBar->hide();
    mainLay->addWidget(m_textSubBar);

    // Center content stack: 0 = Drop zone, 1 = Preview / Text / Side-by-side splitter
    m_centerStack = new QStackedWidget(m_mainCard);

    m_dropZone = new QPushButton(
        "Drop a scanned PDF or image here\n\nClick to browse · Supports PDF, PNG, JPG, BMP, TIFF, WEBP\n100% offline processing",
        m_centerStack);
    m_dropZone->setObjectName("OcrDropZone");
    m_dropZone->setCursor(Qt::PointingHandCursor);
    m_dropZone->setMinimumHeight(300);
    connect(m_dropZone, &QPushButton::clicked, this, [this] { openPrompt(); });
    m_centerStack->addWidget(m_dropZone);

    m_contentSplitter = new QSplitter(Qt::Horizontal, m_centerStack);
    m_contentSplitter->setObjectName("OcrSplitter");
    m_contentSplitter->setHandleWidth(6);
    m_contentSplitter->setChildrenCollapsible(false);

    // Visual preview pane
    m_previewScroll = new QScrollArea(m_contentSplitter);
    m_previewScroll->setObjectName("OcrPreviewScroll");
    m_previewScroll->setWidgetResizable(true);
    m_previewScroll->setFrameShape(QFrame::NoFrame);
    m_previewScroll->setAlignment(Qt::AlignCenter);
    m_previewScroll->viewport()->installEventFilter(this);

    m_previewLabel = new QLabel(m_previewScroll);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setStyleSheet("background: transparent; padding: 14px;");
    m_previewScroll->setWidget(m_previewLabel);

    // Centered editorial text pane wrapped in a rounded QFrame so corners never clip square
    m_textContainer = new QWidget(m_contentSplitter);
    m_textContainer->setObjectName("OcrTextWrap");
    auto* tWrapLay = new QVBoxLayout(m_textContainer);
    tWrapLay->setContentsMargins(0, 0, 0, 0);

    auto* textFrame = new QFrame(m_textContainer);
    textFrame->setObjectName("OcrTextFrame");
    auto* tfLay = new QVBoxLayout(textFrame);
    tfLay->setContentsMargins(18, 14, 10, 14);

    m_textBrowser = new QTextBrowser(textFrame);
    m_textBrowser->setObjectName("OcrTextBrowser");
    m_textBrowser->setOpenLinks(false);
    m_textBrowser->setFrameShape(QFrame::NoFrame);
    m_textBrowser->viewport()->setAutoFillBackground(false);
    m_textBrowser->setPlaceholderText("Run Extract text to view recognized text here…");
    tfLay->addWidget(m_textBrowser, 1);
    tWrapLay->addWidget(textFrame, 1);

    m_contentSplitter->addWidget(m_previewScroll);
    m_contentSplitter->addWidget(m_textContainer);
    m_contentSplitter->setSizes({460, 520});
    m_textContainer->hide();
    m_centerStack->addWidget(m_contentSplitter);

    mainLay->addWidget(m_centerStack, 1);
    body->addWidget(m_mainCard, 1);

    // --- Right settings panel ---
    m_settingsCard = new QFrame(this);
    m_settingsCard->setObjectName("ToolGlassPanel");
    m_settingsCard->setFixedWidth(318);
    auto* sRoot = new QVBoxLayout(m_settingsCard);
    sRoot->setContentsMargins(0, 0, 0, 0);
    sRoot->setSpacing(0);

    auto* scroll = new QScrollArea(m_settingsCard);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* sInner = new QWidget(scroll);
    sInner->setObjectName("ToolScrollInner");
    auto* sl = new QVBoxLayout(sInner);
    sl->setContentsMargins(18, 18, 18, 12);
    sl->setSpacing(14);

    auto* modeLbl = new QLabel("Output mode", sInner);
    modeLbl->setObjectName("ToolFieldLabel");
    m_modeSeg = new ToolSegmentedControl({"Searchable PDF", "Extract text"}, sInner);
    sl->addWidget(modeLbl);
    sl->addWidget(m_modeSeg);

    auto* langLbl = new QLabel("OCR language", sInner);
    langLbl->setObjectName("ToolFieldLabel");
    m_langCombo = new QComboBox(sInner);
    m_langCombo->setObjectName("ToolInput");
    m_langCombo->setMinimumHeight(40);
    auto* langView = new QListView(m_langCombo);
    langView->setFrameShape(QFrame::NoFrame);
    langView->setUniformItemSizes(true);
    m_langCombo->setView(langView);
    const auto langs = OcrEngine::availableLanguages();
    if (langs.isEmpty()) {
        m_langCombo->addItem("No Windows OCR language found", QString());
    } else {
        for (const auto& l : langs) {
            m_langCombo->addItem(l.displayName, l.tag);
        }
    }
    sl->addWidget(langLbl);
    sl->addWidget(m_langCombo);

    m_pagesGroup = new QWidget(sInner);
    m_pagesGroup->setObjectName("OcrPagesGroup");
    auto* pgl = new QVBoxLayout(m_pagesGroup);
    pgl->setContentsMargins(0, 0, 0, 0);
    pgl->setSpacing(6);
    auto* pgLbl = new QLabel("Pages", m_pagesGroup);
    pgLbl->setObjectName("ToolFieldLabel");
    m_pagesEdit = new QLineEdit(m_pagesGroup);
    m_pagesEdit->setObjectName("ToolInput");
    m_pagesEdit->setPlaceholderText("e.g. 1-3, 5 (empty = all)");
    m_pagesSummaryLbl = new QLabel("", m_pagesGroup);
    m_pagesSummaryLbl->setObjectName("OcrPagesHint");
    pgl->addWidget(pgLbl);
    pgl->addWidget(m_pagesEdit);
    pgl->addWidget(m_pagesSummaryLbl);
    sl->addWidget(m_pagesGroup);

    auto* dpiLbl = new QLabel("Scan quality", sInner);
    dpiLbl->setObjectName("ToolFieldLabel");
    m_dpiSeg = new ToolSegmentedControl({"150 DPI", "200 DPI", "300 DPI"}, sInner);
    m_dpiSeg->setCurrentIndex(1);
    sl->addWidget(dpiLbl);
    sl->addWidget(m_dpiSeg);

    m_lineBreaksRow = new QWidget(sInner);
    m_lineBreaksRow->setObjectName("OcrLineBreaksRow");
    auto* lblRow = new QHBoxLayout(m_lineBreaksRow);
    lblRow->setContentsMargins(0, 2, 0, 2);
    m_keepLineBreaksCheck = new QCheckBox("Keep original line breaks", m_lineBreaksRow);
    m_keepLineBreaksCheck->setChecked(false);
    m_keepLineBreaksCheck->setCursor(Qt::PointingHandCursor);
    lblRow->addWidget(m_keepLineBreaksCheck);
    sl->addWidget(m_lineBreaksRow);

    m_availNote = new QLabel(sInner);
    m_availNote->setObjectName("OcrSubtleNote");
    m_availNote->setWordWrap(true);
    m_availNote->setText(OcrEngine::isAvailable()
        ? "Windows OCR · runs offline on your PC"
        : "Offline Windows OCR requires Windows 10/11 (64-bit).");
    sl->addWidget(m_availNote);
    sl->addStretch(1);

    scroll->setWidget(sInner);
    sRoot->addWidget(scroll, 1);

    // Pinned footer: either primary action button OR clean progress + Cancel
    auto* foot = new QWidget(m_settingsCard);
    foot->setObjectName("OcrFooter");
    auto* fl = new QVBoxLayout(foot);
    fl->setContentsMargins(18, 10, 18, 18);
    fl->setSpacing(10);

    m_busyBox = new QWidget(foot);
    m_busyBox->setObjectName("OcrBusyBox");
    auto* bbl = new QVBoxLayout(m_busyBox);
    bbl->setContentsMargins(0, 0, 0, 0);
    bbl->setSpacing(8);
    auto* statRow = new QHBoxLayout();
    m_statusLabel = new QLabel("Preparing…", m_busyBox);
    m_statusLabel->setObjectName("OcrBusyStatus");
    m_percentLabel = new QLabel("0%", m_busyBox);
    m_percentLabel->setObjectName("OcrBusyPct");
    statRow->addWidget(m_statusLabel, 1);
    statRow->addWidget(m_percentLabel);
    m_progressBar = new QProgressBar(m_busyBox);
    m_progressBar->setObjectName("OcrProgress");
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(false);
    m_progressBar->setFixedHeight(6);
    m_cancelBtn = new QPushButton("Cancel", m_busyBox);
    m_cancelBtn->setObjectName("ToolGhostBtn");
    m_cancelBtn->setMinimumHeight(40);
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    bbl->addLayout(statRow);
    bbl->addWidget(m_progressBar);
    bbl->addWidget(m_cancelBtn);
    m_busyBox->hide();

    m_runBtn = new QPushButton("Run OCR && Save…", foot);
    m_runBtn->setObjectName("ToolPrimaryBtn");
    m_runBtn->setMinimumHeight(44);
    m_runBtn->setCursor(Qt::PointingHandCursor);
    m_runBtn->setEnabled(false);

    fl->addWidget(m_busyBox);
    fl->addWidget(m_runBtn);
    sRoot->addWidget(foot);

    body->addWidget(m_settingsCard, 0);
    root->addLayout(body, 1);

    // Signals
    connect(m_viewSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int) { updateViewBarUi(); });
    auto connectPreviewBar = [this](ToolPreviewBar* bar) {
        connect(bar, &ToolPreviewBar::prevPageRequested, this, [this] {
            if (m_previewPage > 0) { --m_previewPage; updatePreview(); }
        });
        connect(bar, &ToolPreviewBar::nextPageRequested, this, [this] {
            if (m_previewPage + 1 < m_pageCount) { ++m_previewPage; updatePreview(); }
        });
        connect(bar, &ToolPreviewBar::zoomOutRequested, this, [this] {
            m_previewZoom = std::max(50, m_previewZoom - 15);
            updatePreview();
        });
        connect(bar, &ToolPreviewBar::zoomInRequested, this, [this] {
            m_previewZoom = std::min(250, m_previewZoom + 15);
            updatePreview();
        });
    };
    connectPreviewBar(m_previewBar);
    connectPreviewBar(m_sidePreviewBar);

    connect(m_sideBySideBtn, &QPushButton::toggled, this, [this](bool on) {
        m_sideBySide = on;
        updateViewBarUi();
    });
    connect(m_findEdit, &QLineEdit::textChanged, this, [this] { updateSearchHighlights(0); });
    connect(m_findPrevBtn, &QPushButton::clicked, this, [this] { updateSearchHighlights(-1); });
    connect(m_findNextBtn, &QPushButton::clicked, this, [this] { updateSearchHighlights(1); });

    connect(m_modeSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int) { updateModeUi(); });
    connect(m_pagesEdit, &QLineEdit::textChanged, this, [this] { updatePagesSummary(); });
    connect(m_keepLineBreaksCheck, &QCheckBox::toggled, this, [this] {
        if (!m_rawExtractedText.isEmpty()) renderFormattedText();
    });
    connect(m_runBtn, &QPushButton::clicked, this, &OcrPdfWidget::startOcr);
    connect(m_cancelBtn, &QPushButton::clicked, this, &OcrPdfWidget::cancelOcr);

    connect(m_copyTextBtn, &QPushButton::clicked, this, [this] {
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->setText(m_textBrowser->toPlainText());
            emit notifyRequested("Copied extracted text to clipboard.", 1);
        }
    });
    connect(m_saveTxtBtn, &QPushButton::clicked, this, [this] {
        const QFileInfo fi(m_displayPath.isEmpty() ? m_inputPath : m_displayPath);
        const QString defPath = fi.absolutePath() + "/" + fi.completeBaseName() + "_ocr.txt";
        QString out = QFileDialog::getSaveFileName(this, "Save Extracted Text", defPath, "Text Files (*.txt)");
        if (out.isEmpty()) return;
        QFile f(out);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            emit notifyRequested("Could not save text file.", 3);
            return;
        }
        QTextStream ts(&f);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        ts.setEncoding(QStringConverter::Utf8);
#else
        ts.setCodec("UTF-8");
#endif
        ts << m_textBrowser->toPlainText();
        f.close();
        emit outputFileCreated(out, "OCR Text Saved");
    });

    setFocusPolicy(Qt::StrongFocus);
    m_mainCard->installEventFilter(this);
    m_previewScroll->installEventFilter(this);
    this->installEventFilter(this);
    applyTheme(m_settings ? m_settings->theme() : AppTheme::Dark);
    updateModeUi();
}

OcrPdfWidget::~OcrPdfWidget() {
    m_cancelFlag.store(true);
    if (m_watcher && m_watcher->isRunning()) {
        m_watcher->waitForFinished();
    }
    closePreviewDoc();
}

void OcrPdfWidget::closePreviewDoc() {
    if (m_previewDocId != 0) {
        m_previewEngine.closeDocument(m_previewDocId);
        m_previewDocId = 0;
    }
    m_cachedPageIdx = -1;
    m_cachedScaleKey = -1;
    m_cachedImage = QImage();
}

void OcrPdfWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ToolTokens t = ToolTokens::forTheme(theme, QColor("#06B6D4"), QColor("#3B82F6"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.12)" : t.border.name();
    const QString popupBg = t.isDark ? "#141A33" : t.panel.name();
    const QString popupHover = t.isDark ? "#1F294D" : t.panelHover.name();
    const QString subtleBtnBg = t.isDark ? "rgba(255,255,255,0.06)" : "rgba(15,23,42,0.05)";
    const QString subtleBtnHover = t.isDark ? "rgba(255,255,255,0.12)" : "rgba(15,23,42,0.10)";
    const QString accentBtnBg = t.isDark ? "rgba(6,182,212,0.16)" : "rgba(6,182,212,0.12)";
    const QString accentBtnHover = t.isDark ? "rgba(6,182,212,0.28)" : "rgba(6,182,212,0.22)";
    const QString accentText = t.isDark ? "#38BDF8" : "#0284C7";
    const QString canvasBg = t.isDark ? "#0D1229" : t.inputBg.name();

    setStyleSheet(buildToolScreenQss("OcrPdfScreen", t) + QString(
        "QWidget#OcrTopBar, QWidget#OcrTextTools, QWidget#OcrFooter, QWidget#OcrBusyBox, QWidget#OcrTextWrap, QWidget#OcrPagesGroup, QWidget#OcrLineBreaksRow {"
        "  background: transparent; border: none;"
        "}"
        "QScrollArea#OcrPreviewScroll { background: %10; border: 1px solid %3; border-radius: 14px; }"
        "QSplitter#OcrSplitter::handle:horizontal { background: transparent; }"
        "QPushButton#OcrDropZone {"
        "  background: %1; color: %2; border: 2px dashed %3; border-radius: 16px;"
        "  font-size: 13.5px; font-weight: 500; padding: 32px;"
        "}"
        "QPushButton#OcrDropZone:hover { border-color: #06B6D4; background: rgba(6,182,212,0.08); }"
        "QLabel#OcrWordsPill {"
        "  color: %2; background: %5; border: 1px solid %3; border-radius: 12px;"
        "  padding: 4px 10px; font-size: 11.5px; font-weight: 500; max-height: 22px;"
        "}"
        "QLineEdit#OcrFindInput {"
        "  background: %1; color: %4; border: 1px solid %3; border-radius: 8px;"
        "  padding: 0 8px; font-size: 12px;"
        "}"
        "QLineEdit#OcrFindInput:focus { border: 1.5px solid #06B6D4; }"
        "QLabel#OcrFindCount { color: %2; font-size: 11.5px; background: transparent; }"
        "QPushButton#OcrMiniBtn {"
        "  background: transparent; color: %2; border: none; border-radius: 6px; font-size: 15px;"
        "}"
        "QPushButton#OcrMiniBtn:hover { background: %6; color: %4; }"
        "QPushButton#OcrSubtleBtn {"
        "  background: %5; color: %4; border: 1px solid %3; border-radius: 8px;"
        "  padding: 0 11px; font-size: 12px; font-weight: 500;"
        "}"
        "QPushButton#OcrSubtleBtn:hover { background: %6; border-color: #06B6D4; }"
        "QPushButton#OcrSubtleBtn:checked { background: %7; color: %8; border-color: rgba(56,189,248,0.45); }"
        "QPushButton#OcrAccentBtn {"
        "  background: %7; color: %8; border: 1px solid rgba(56,189,248,0.38); border-radius: 8px;"
        "  padding: 0 12px; font-size: 12px; font-weight: 600;"
        "}"
        "QPushButton#OcrAccentBtn:hover { background: %9; border-color: #38BDF8; }"
        "QFrame#OcrTextFrame {"
        "  background: %10; border: 1px solid %3; border-radius: 14px;"
        "}"
        "QTextBrowser#OcrTextBrowser {"
        "  background: transparent; color: %4; border: none;"
        "  padding: 4px 12px 4px 4px; font-size: 14px; selection-background-color: #0284C7; selection-color: #FFFFFF;"
        "}"
        "QLabel#OcrPagesHint { font-size: 11.5px; background: transparent; color: %8; }"
        "QLabel#OcrSubtleNote { font-size: 11.5px; background: transparent; color: %2; padding-top: 2px; }"
        "QLabel#OcrBusyStatus { font-size: 12.5px; font-weight: 600; color: %4; background: transparent; }"
        "QLabel#OcrBusyPct { font-size: 12px; font-weight: 500; color: %2; background: transparent; }"
        "QProgressBar#OcrProgress {"
        "  background: rgba(255,255,255,0.08); border: none; border-radius: 3px;"
        "}"
        "QProgressBar#OcrProgress::chunk {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #06B6D4, stop:1 #3B82F6);"
        "  border-radius: 3px;"
        "}"
    ).arg(t.inputBg.name(), t.textSecondary.name(), borderCss, t.textPrimary.name(),
          subtleBtnBg, subtleBtnHover, accentBtnBg, accentText, accentBtnHover, canvasBg));

    // Opaque rounded popup for Windows QComboBox
    if (m_langCombo && m_langCombo->view()) {
        auto* view = m_langCombo->view();
        view->setAutoFillBackground(true);
        view->setStyleSheet(QString(
            "QListView { background-color: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 4px; outline: none; }"
            "QListView::item { background-color: %1; color: %2; padding: 8px 12px; border-radius: 6px; min-height: 22px; }"
            "QListView::item:hover { background-color: %4; color: %2; }"
            "QListView::item:selected { background-color: #06B6D4; color: #FFFFFF; }"
        ).arg(popupBg, t.textPrimary.name(), borderCss, popupHover));
        if (QWidget* container = view->parentWidget()) {
            container->setAutoFillBackground(true);
            QPalette cp = container->palette();
            cp.setColor(QPalette::Window, QColor(popupBg));
            cp.setColor(QPalette::Base, QColor(popupBg));
            container->setPalette(cp);
            container->setStyleSheet(QString(
                "QFrame { background-color: %1; border: 1px solid %2; border-radius: 10px; }")
                .arg(popupBg, borderCss));
        }
    }

    m_header->applyTokens(t);
    m_viewSeg->applyTokens(t);
    m_modeSeg->applyTokens(t);
    m_dpiSeg->applyTokens(t);
    m_previewBar->applyTokens(t);
    m_sidePreviewBar->applyTokens(t);

    if (!m_rawExtractedText.isEmpty()) renderFormattedText();
    updatePagesSummary();
}

void OcrPdfWidget::setPdfPath(const QString& path) {
    loadInputFile(path);
}

bool OcrPdfWidget::openPrompt() {
    const QString path = QFileDialog::getOpenFileName(
        this,
        "Select Scanned PDF or Image",
        {},
        "PDF & Images (*.pdf *.png *.jpg *.jpeg *.bmp *.tif *.tiff *.webp)");
    if (path.isEmpty()) return false;
    loadInputFile(path);
    return true;
}

void OcrPdfWidget::loadInputFile(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    QString effective = path;
    const bool isPdf = QFileInfo(path).suffix().compare("pdf", Qt::CaseInsensitive) == 0;
    if (isPdf && m_resolvePdf) {
        const QString resolved = m_resolvePdf(path);
        if (resolved.isEmpty()) return;
        effective = resolved;
    }

    closePreviewDoc();

    m_displayPath = path;
    m_inputPath = effective;
    m_isPdf = isPdf;
    m_pageCount = 0;
    m_previewPage = 0;
    m_previewZoom = 100;
    m_rawExtractedText.clear();
    m_hasExtractedOnce = false;
    m_textBrowser->clear();
    m_wordsPill->setText("0 words");
    m_findEdit->clear();

    if (m_isPdf) {
        auto res = m_previewEngine.openDocument(m_inputPath);
        if (res.isErr()) {
            emit notifyRequested(res.error().message, 3);
            return;
        }
        m_previewDocId = res.value().docId;
        m_pageCount = res.value().pageCount;
        m_header->setFileChip(QString("%1 · %2 pages").arg(QFileInfo(path).fileName()).arg(m_pageCount));
    } else {
        m_pageCount = 1;
        m_header->setFileChip(QFileInfo(path).fileName());
        m_modeSeg->setCurrentIndex(1);
    }

    m_cardTopBar->show();
    m_centerStack->setCurrentIndex(1);
    m_viewSeg->setCurrentIndex(0);
    updatePagesSummary();
    updatePreview(true);
    updateModeUi();
    updateViewBarUi();
}

void OcrPdfWidget::updatePagesSummary() {
    if (!m_isPdf || m_pageCount <= 0) {
        m_pagesSummaryLbl->clear();
        return;
    }
    const QString txt = m_pagesEdit->text().trimmed();
    if (txt.isEmpty()) {
        m_pagesSummaryLbl->setStyleSheet("color: #38BDF8; font-size: 11.5px; background: transparent;");
        m_pagesSummaryLbl->setText(QString("✓ All %1 pages selected").arg(m_pageCount));
        return;
    }
    auto parsed = PageRangeParser::parsePageList(txt, m_pageCount);
    if (parsed.isErr()) {
        m_pagesSummaryLbl->setStyleSheet("color: #F87171; font-size: 11.5px; background: transparent;");
        m_pagesSummaryLbl->setText(parsed.error().message);
    } else {
        m_pagesSummaryLbl->setStyleSheet("color: #38BDF8; font-size: 11.5px; background: transparent;");
        m_pagesSummaryLbl->setText(QString("✓ %1 of %2 pages selected").arg(parsed.value().size()).arg(m_pageCount));
    }
}

void OcrPdfWidget::updateModeUi() {
    const bool searchableMode = (m_modeSeg->currentIndex() == 0);
    m_pagesGroup->setVisible(m_isPdf);
    m_lineBreaksRow->setVisible(!searchableMode);

    if (searchableMode) {
        m_runBtn->setText("Run OCR && Save…");
    } else {
        m_runBtn->setText(m_hasExtractedOnce ? "Extract text again" : "Extract text");
    }
    m_runBtn->setEnabled(!m_busy && !m_inputPath.isEmpty() && OcrEngine::isAvailable() &&
                         (!searchableMode || m_isPdf));

    if (!m_inputPath.isEmpty()) {
        if (searchableMode) {
            m_viewSeg->setCurrentIndex(0);
        } else {
            m_viewSeg->setCurrentIndex(m_rawExtractedText.isEmpty() ? 0 : 1);
        }
        updateViewBarUi();
    }
}

void OcrPdfWidget::updateViewBarUi() {
    const bool onText = (m_viewSeg->currentIndex() == 1);
    m_previewBar->setVisible(!onText);
    m_wordsPill->setVisible(onText);
    m_textActionsBar->setVisible(onText);
    m_textSubBar->setVisible(onText);
    m_sidePreviewBar->setVisible(onText && m_sideBySide);

    if (onText && m_sideBySide) {
        m_previewScroll->show();
        m_textContainer->show();
    } else if (onText) {
        m_previewScroll->hide();
        m_textContainer->show();
    } else {
        m_previewScroll->show();
        m_textContainer->hide();
    }
}

void OcrPdfWidget::updatePreview(bool forceRender) {
    if (m_inputPath.isEmpty()) return;

    const int clampedScaleKey = (m_previewZoom <= 100) ? 100 : (m_previewZoom <= 160 ? 150 : 220);
    if (m_isPdf && m_previewDocId != 0) {
        m_previewPage = std::clamp(m_previewPage, 0, std::max(0, m_pageCount - 1));
        if (forceRender || m_cachedPageIdx != m_previewPage || m_cachedScaleKey != clampedScaleKey) {
            auto r = m_previewEngine.renderPage(
                m_previewDocId, m_previewPage, clampedScaleKey / 100.0, ReadingMode::Light);
            if (r.isOk()) {
                m_cachedImage = r.value();
                m_cachedPageIdx = m_previewPage;
                m_cachedScaleKey = clampedScaleKey;
            }
        }
        m_previewBar->setPageState(m_previewPage + 1, std::max(1, m_pageCount));
        m_previewBar->setZoomPercent(m_previewZoom);
        m_sidePreviewBar->setPageState(m_previewPage + 1, std::max(1, m_pageCount));
        m_sidePreviewBar->setZoomPercent(m_previewZoom);
    } else if (!m_isPdf) {
        if (forceRender || m_cachedImage.isNull()) {
            m_cachedImage.load(m_inputPath);
        }
        m_previewBar->setPageState(1, 1);
        m_previewBar->setZoomPercent(m_previewZoom);
        m_sidePreviewBar->setPageState(1, 1);
        m_sidePreviewBar->setZoomPercent(m_previewZoom);
    }

    if (!m_cachedImage.isNull()) {
        const QSize baseAvail = (m_previewScroll->viewport()->size() - QSize(36, 36)).expandedTo(QSize(260, 320));
        const QSize target(
            std::max(180, static_cast<int>(baseAvail.width() * (m_previewZoom / 100.0))),
            std::max(180, static_cast<int>(baseAvail.height() * (m_previewZoom / 100.0))));
        m_previewLabel->setPixmap(QPixmap::fromImage(m_cachedImage).scaled(
            target, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}

void OcrPdfWidget::renderFormattedText() {
    const QString source = m_keepLineBreaksCheck->isChecked()
        ? m_rawExtractedText
        : joinWrappedLines(m_rawExtractedText);

    const bool isDark = (m_theme == AppTheme::Dark);
    const QString bodyColor = isDark ? "#E2E8F0" : (m_theme == AppTheme::EyeComfort ? "#2E251B" : "#1E293B");
    const QString pageHdrColor = isDark ? "#38BDF8" : "#0284C7";
    const QString ruleColor = isDark ? "rgba(255,255,255,0.10)" : "rgba(15,23,42,0.12)";

    QString html;
    html += QString("<div style='font-family:Inter,Segoe UI,sans-serif;"
                    " font-size:14px; line-height:1.65; color:%1;'>").arg(bodyColor);

    static const QRegularExpression kPageRe("^--- Page (\\d+) ---$");
    const QStringList lines = source.split('\n');
    QStringList paraBuf;
    auto flushPara = [&] {
        if (!paraBuf.isEmpty()) {
            html += QString("<p style='margin:0 0 12px 0;'>%1</p>")
                .arg(paraBuf.join("<br/>"));
            paraBuf.clear();
        }
    };
    for (const QString& rawLine : lines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty()) {
            flushPara();
            continue;
        }
        const auto m = kPageRe.match(trimmed);
        if (m.hasMatch()) {
            flushPara();
            html += QString(
                "<table width='100%%' style='margin:16px 0 12px 0; border-collapse:collapse;'>"
                "<tr>"
                "<td style='border-bottom:1px solid %2;'></td>"
                "<td width='88' align='center' style='color:%1; font-size:11px; font-weight:700; letter-spacing:1px;'>PAGE %3</td>"
                "<td style='border-bottom:1px solid %2;'></td>"
                "</tr></table>")
                .arg(pageHdrColor, ruleColor, m.captured(1));
        } else {
            paraBuf.append(trimmed.toHtmlEscaped());
        }
    }
    flushPara();
    html += "</div>";

    m_textBrowser->setHtml(html);

    const int wc = source.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts).size();
    m_wordsPill->setText(QString("%1 words").arg(QLocale().toString(wc)));
    updateSearchHighlights(0);
}

void OcrPdfWidget::updateSearchHighlights(int delta) {
    const QString query = m_findEdit->text().trimmed();
    QList<QTextEdit::ExtraSelection> extras;
    if (query.isEmpty()) {
        m_textBrowser->setExtraSelections({});
        m_findCountLbl->clear();
        m_findPrevBtn->hide();
        m_findNextBtn->hide();
        m_searchMatchCount = 0;
        m_searchCurrentIdx = -1;
        return;
    }

    QList<QTextCursor> matches;
    QTextDocument* doc = m_textBrowser->document();
    QTextCursor cur(doc);
    while (!(cur = doc->find(query, cur)).isNull()) {
        matches.append(cur);
    }

    m_searchMatchCount = static_cast<int>(matches.size());
    if (m_searchMatchCount == 0) {
        m_searchCurrentIdx = -1;
        m_findCountLbl->setText("0 of 0");
        m_findPrevBtn->hide();
        m_findNextBtn->hide();
        m_textBrowser->setExtraSelections({});
        return;
    }

    if (delta == 0 || m_searchCurrentIdx < 0 || m_searchCurrentIdx >= m_searchMatchCount) {
        m_searchCurrentIdx = 0;
    } else {
        m_searchCurrentIdx = (m_searchCurrentIdx + delta + m_searchMatchCount) % m_searchMatchCount;
    }

    for (int i = 0; i < matches.size(); ++i) {
        QTextEdit::ExtraSelection sel;
        sel.cursor = matches[i];
        sel.format.setBackground(i == m_searchCurrentIdx ? QColor("#0284C7") : QColor(56, 189, 248, 85));
        sel.format.setForeground(i == m_searchCurrentIdx ? Qt::white : m_textBrowser->palette().text().color());
        extras.append(sel);
    }
    m_textBrowser->setExtraSelections(extras);
    m_textBrowser->setTextCursor(matches[m_searchCurrentIdx]);
    m_findCountLbl->setText(QString("%1 of %2").arg(m_searchCurrentIdx + 1).arg(m_searchMatchCount));
    m_findPrevBtn->setVisible(m_searchMatchCount > 1);
    m_findNextBtn->setVisible(m_searchMatchCount > 1);
}

void OcrPdfWidget::setBusy(bool busy) {
    m_busy = busy;
    m_modeSeg->setEnabled(!busy);
    m_langCombo->setEnabled(!busy);
    m_pagesEdit->setEnabled(!busy);
    m_dpiSeg->setEnabled(!busy);
    m_keepLineBreaksCheck->setEnabled(!busy);
    m_busyBox->setVisible(busy);
    m_runBtn->setVisible(!busy);
    updateModeUi();
}

void OcrPdfWidget::cancelOcr() {
    m_cancelFlag.store(true);
    m_statusLabel->setText("Cancelling…");
}

void OcrPdfWidget::startOcr() {
    if (m_busy || m_inputPath.isEmpty() || !OcrEngine::isAvailable()) return;

    const bool searchableMode = (m_modeSeg->currentIndex() == 0);
    OcrOptions opts;
    opts.languageTag = m_langCombo->currentData().toString();
    const int dpiIdx = m_dpiSeg->currentIndex();
    opts.renderDpi = (dpiIdx == 0) ? 150.0 : ((dpiIdx == 2) ? 300.0 : 200.0);

    if (m_isPdf && !m_pagesEdit->text().trimmed().isEmpty()) {
        auto parsed = PageRangeParser::parsePageList(m_pagesEdit->text().trimmed(), m_pageCount);
        if (parsed.isErr()) {
            emit notifyRequested(parsed.error().message, 2);
            return;
        }
        opts.pageIndices = parsed.value();
    }

    QString outPath;
    if (searchableMode) {
        const QFileInfo fi(m_displayPath.isEmpty() ? m_inputPath : m_displayPath);
        const QString suggested = fi.absolutePath() + "/" + fi.completeBaseName() + "_ocr.pdf";
        outPath = QFileDialog::getSaveFileName(this, "Save Searchable PDF As", suggested, "PDF Files (*.pdf)");
        if (outPath.isEmpty()) return;
        if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";
        if (m_closeOpenFile) {
            m_closeOpenFile(outPath);
        }
    }

    m_cancelFlag.store(false);
    m_progressBar->setValue(0);
    m_percentLabel->setText("0%");
    m_statusLabel->setText("Starting OCR…");
    setBusy(true);

    const QString inputCopy = m_inputPath;
    auto onProgress = [this](int done, int total, const QString& status) {
        const int pct = (total > 0) ? static_cast<int>((done * 100.0) / total) : 0;
        const QString concise = (total > 0 && done < total)
            ? QString("Reading page %1 of %2").arg(done + 1).arg(total)
            : status;
        QMetaObject::invokeMethod(this, [this, pct, concise] {
            m_progressBar->setValue(pct);
            m_percentLabel->setText(QString("%1%").arg(pct));
            m_statusLabel->setText(concise);
        }, Qt::QueuedConnection);
    };

    if (m_watcher) {
        m_watcher->deleteLater();
    }
    m_watcher = new QFutureWatcher<void>(this);

    auto future = QtConcurrent::run([this, searchableMode, inputCopy, outPath, opts, onProgress] {
        if (searchableMode) {
            auto res = OcrEngine::createSearchablePdf(inputCopy, outPath, opts, onProgress, &m_cancelFlag, false);
            QMetaObject::invokeMethod(this, [this, res, outPath] {
                setBusy(false);
                if (res.isErr()) {
                    emit notifyRequested(res.error().message, res.error().code == "CANCELLED" ? 2 : 3);
                    return;
                }
                emit notifyRequested(
                    QString("OCR complete: %1 words embedded → %2").arg(res.value()).arg(QFileInfo(outPath).fileName()), 1);
                emit outputFileCreated(outPath, "Searchable PDF Ready");
                emit openGeneratedPdfRequested(outPath);
            }, Qt::QueuedConnection);
        } else {
            auto res = OcrEngine::extractText(inputCopy, {}, opts, onProgress, &m_cancelFlag);
            QMetaObject::invokeMethod(this, [this, res] {
                setBusy(false);
                if (res.isErr()) {
                    emit notifyRequested(res.error().message, res.error().code == "CANCELLED" ? 2 : 3);
                    return;
                }
                m_rawExtractedText = res.value();
                m_hasExtractedOnce = true;
                renderFormattedText();
                m_viewSeg->setCurrentIndex(1);
                updateViewBarUi();
                updateModeUi();
                emit notifyRequested("Text extracted from document.", 1);
            }, Qt::QueuedConnection);
        }
    });
    m_watcher->setFuture(future);
}

void OcrPdfWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void OcrPdfWidget::dropEvent(QDropEvent* event) {
    const auto urls = event->mimeData()->urls();
    if (!urls.isEmpty()) {
        loadInputFile(urls.first().toLocalFile());
    }
}

bool OcrPdfWidget::eventFilter(QObject* watched, QEvent* event) {
    // Enter / Shift+Enter navigation inside Find in text…
    if (watched == m_findEdit && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            const int dir = (ke->modifiers() & Qt::ShiftModifier) ? -1 : 1;
            updateSearchHighlights(dir);
            return true;
        }
    }

    // Intercept Left / Right / PageUp / PageDown before QScrollArea swallows them
    if (m_isPdf && m_pageCount > 1 && m_centerStack->currentIndex() == 1 &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        QWidget* fw = QApplication::focusWidget();
        const bool typingInField = fw && (qobject_cast<QLineEdit*>(fw) != nullptr);
        const bool previewVisible = m_previewScroll && m_previewScroll->isVisible();
        if (!typingInField && previewVisible) {
            auto* ke = static_cast<QKeyEvent*>(event);
            const int k = ke->key();
            if (k == Qt::Key_Left || k == Qt::Key_PageUp || k == Qt::Key_Right || k == Qt::Key_PageDown) {
                if (event->type() == QEvent::ShortcutOverride) {
                    event->accept();
                    return true;
                }
                const int next = (k == Qt::Key_Left || k == Qt::Key_PageUp)
                    ? std::max(0, m_previewPage - 1)
                    : std::min(m_pageCount - 1, m_previewPage + 1);
                if (next != m_previewPage) {
                    m_previewPage = next;
                    updatePreview();
                }
                return true;
            }
        }
    }

    if (m_previewScroll && watched == m_previewScroll->viewport() &&
        event->type() == QEvent::Wheel && m_centerStack->currentIndex() == 1) {
        auto* we = static_cast<QWheelEvent*>(event);
        if (we->modifiers() & Qt::ControlModifier) {
            m_previewZoom = std::clamp(m_previewZoom + (we->angleDelta().y() > 0 ? 15 : -15), 50, 250);
            updatePreview();
            return true;
        }
    }
    if (watched == m_mainCard && event->type() == QEvent::Resize && m_centerStack->currentIndex() == 1) {
        updatePreview();
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace pdfstudio
