#include "modules/convert_pdf/ConvertDocumentWidget.hpp"
#include "ui/Icons.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

namespace {

struct FormatMeta {
    QString badge;
    QColor badgeColor;
    QString subtitle;
};

FormatMeta metaForFormat(ConvertFormat fmt) {
    switch (fmt) {
    case ConvertFormat::Docx: return {"W", QColor("#3B82F6"), "Editable Word document"};
    case ConvertFormat::Xlsx: return {"X", QColor("#10B981"), "Excel spreadsheet"};
    case ConvertFormat::Txt:  return {"T", QColor("#8B5CF6"), "Plain text content"};
    case ConvertFormat::Csv:  return {"CSV", QColor("#06B6D4"), "Table data"};
    case ConvertFormat::Pptx: return {"P", QColor("#F59E0B"), "PowerPoint slides"};
    case ConvertFormat::Html: return {"H", QColor("#EC4899"), "Web page document"};
    }
    return {"?", QColor("#3B82F6"), "Document"};
}

QString formatSize(qint64 bytes) {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
}

QString fileDialogFilterFor(bool fromPdf, ConvertFormat fmt) {
    if (fromPdf) {
        return "PDF Files (*.pdf)";
    }
    switch (fmt) {
    case ConvertFormat::Txt:  return "Text Files (*.txt *.md *.log);;All Files (*.*)";
    case ConvertFormat::Docx: return "Word Documents (*.docx);;All Files (*.*)";
    case ConvertFormat::Xlsx: return "Excel Workbooks (*.xlsx);;All Files (*.*)";
    case ConvertFormat::Csv:  return "CSV Files (*.csv);;All Files (*.*)";
    case ConvertFormat::Pptx: return "PowerPoint Presentations (*.pptx);;All Files (*.*)";
    case ConvertFormat::Html: return "HTML Files (*.html *.htm);;All Files (*.*)";
    }
    return "All Files (*.*)";
}

class ClickableFormatCard : public QFrame {
public:
    ClickableFormatCard(const std::function<void()>& onClick, QWidget* parent = nullptr)
        : QFrame(parent), m_onClick(onClick) {
        setCursor(Qt::PointingHandCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && m_onClick) {
            m_onClick();
            return;
        }
        QFrame::mousePressEvent(event);
    }

private:
    std::function<void()> m_onClick;
};

} // namespace

ConvertDocumentWidget::ConvertDocumentWidget(SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_settings(settings) {
    setObjectName("ConvertToolScreen");
    setAcceptDrops(true);

    m_watcher = new QFutureWatcher<Result<ConvertSummary>>(this);
    connect(m_watcher, &QFutureWatcher<Result<ConvertSummary>>::finished, this, [this] {
        if (m_activeIndex < 0 || m_activeIndex >= m_items.size()) {
            setBusy(false);
            return;
        }
        const auto res = m_watcher->result();
        QueueItem& item = m_items[m_activeIndex];
        if (res.isOk()) {
            item.isDone = true;
            item.isError = false;
            item.outputPath = res.value().outputPath;
            item.statusText = QString("Done (%1)").arg(formatSize(res.value().outputBytes));
            m_lastOutputPath = item.outputPath;
        } else {
            item.isDone = false;
            item.isError = true;
            item.statusText = QString("Error: %1").arg(res.error().message);
        }
        refreshQueueList();

        if (m_cancelFlag.load()) {
            m_statusLabel->setText("Batch conversion cancelled.");
            setBusy(false);
            return;
        }

        ++m_activeIndex;
        const int total = m_items.size();
        m_progressBar->setValue(std::min(m_activeIndex, total));

        if (m_activeIndex >= total) {
            int okCount = 0;
            int errCount = 0;
            for (const auto& it : m_items) {
                if (it.isDone) ++okCount;
                else if (it.isError) ++errCount;
            }
            const QString msg = errCount == 0
                ? QString("Converted %1 file(s) successfully.").arg(okCount)
                : QString("Converted %1 file(s), %2 failed.").arg(okCount).arg(errCount);
            m_statusLabel->setText(msg);
            setBusy(false);
            emit notifyRequested(msg, (okCount == 0 && errCount > 0) ? 3 : 1);
            if (!m_fromPdf && okCount == 1 && !m_lastOutputPath.isEmpty()) {
                emit openGeneratedPdfRequested(m_lastOutputPath);
            } else if (okCount >= 1 && !m_lastOutputPath.isEmpty()) {
                emit outputFileCreated(m_lastOutputPath, m_fromPdf ? "Conversion Complete" : "PDF Created");
            }
            return;
        }

        QueueItem& next = m_items[m_activeIndex];
        next.statusText = "Converting...";
        refreshQueueList();
        m_statusLabel->setText(QString("Converting %1 of %2: %3")
                                   .arg(m_activeIndex + 1)
                                   .arg(total)
                                   .arg(QFileInfo(next.inputPath).fileName()));

        const QString outDir = m_outputDirEdit->text().trimmed();
        const QString base = QFileInfo(next.inputPath).completeBaseName();
        const QString ext = m_fromPdf ? PdfDocumentConvertEngine::formatExtension(m_format) : "pdf";
        QString outPath = QDir(outDir).filePath(QString("%1.%2").arg(base, ext));
        if (QFileInfo(outPath) == QFileInfo(next.inputPath)) {
            outPath = QDir(outDir).filePath(QString("%1_converted.%2").arg(base, ext));
        }

        ConvertOptions opts;
        opts.fromPdf = m_fromPdf;
        opts.format = m_format;
        opts.pageRangeExpr = m_pageRangeEdit->text().trimmed();
        opts.includePageMarkers = m_pageMarkersCheck->isChecked();
        opts.separateSheetsPerPage = m_separateSheetsCheck->isChecked();
        opts.pageSize = static_cast<ConvertPageSize>(m_pageSizeCombo->currentIndex());
        opts.landscape = (m_orientCombo->currentIndex() == 1);
        opts.marginMm = m_marginSpin->value();
        opts.fontSizePt = m_fontSizeSpin->value();
        opts.monospaceTxt = m_monospaceCheck->isChecked();

        const QString inPath = next.effectivePath.isEmpty() ? next.inputPath : next.effectivePath;
        m_watcher->setFuture(QtConcurrent::run([inPath, outPath, opts] {
            return PdfDocumentConvertEngine::convert(inPath, outPath, opts);
        }));
    });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header with From PDF / To PDF segmented control on right
    m_header = new ToolHeaderBar("Document Converter", IconId::ConvertSwap, "", this);
    m_dirSeg = new ToolSegmentedControl({"From PDF", "To PDF"}, m_header);
    m_dirSeg->setFixedWidth(210);
    m_header->addRightWidget(m_dirSeg);
    root->addWidget(m_header);

    auto* body = new QVBoxLayout();
    body->setContentsMargins(24, 12, 24, 24);
    body->setSpacing(16);

    m_formatPrompt = new QLabel("Choose an output format, then add your files.", this);
    m_formatPrompt->setObjectName("ToolFieldLabel");
    body->addWidget(m_formatPrompt);

    // Format cards strip
    m_formatRow = new QHBoxLayout();
    m_formatRow->setSpacing(14);
    body->addLayout(m_formatRow);

    // Empty state large dashed drop zone (matches mockup)
    m_dropZone = new QFrame(this);
    m_dropZone->setObjectName("ConvertDropZone");
    auto* dl = new QVBoxLayout(m_dropZone);
    dl->setAlignment(Qt::AlignCenter);
    dl->setSpacing(12);

    m_dropIconTile = new QLabel(m_dropZone);
    m_dropIconTile->setFixedSize(56, 56);
    m_dropIconTile->setAlignment(Qt::AlignCenter);

    m_dropTitle = new QLabel("Drop your PDF here", m_dropZone);
    m_dropTitle->setObjectName("ConvertDropTitle");
    m_dropTitle->setAlignment(Qt::AlignCenter);

    auto* dropSub = new QLabel("Files stay on your computer", m_dropZone);
    dropSub->setObjectName("ToolFieldLabel");
    dropSub->setAlignment(Qt::AlignCenter);

    m_browseBtn = new QPushButton("  Browse files", m_dropZone);
    m_browseBtn->setObjectName("ToolPrimaryBtn");
    m_browseBtn->setMinimumHeight(40);
    m_browseBtn->setMinimumWidth(148);
    m_browseBtn->setCursor(Qt::PointingHandCursor);

    dl->addStretch(1);
    dl->addWidget(m_dropIconTile, 0, Qt::AlignCenter);
    dl->addSpacing(4);
    dl->addWidget(m_dropTitle, 0, Qt::AlignCenter);
    dl->addWidget(dropSub, 0, Qt::AlignCenter);
    dl->addSpacing(6);
    dl->addWidget(m_browseBtn, 0, Qt::AlignCenter);
    dl->addStretch(1);
    body->addWidget(m_dropZone, 1);

    // Queue + Options split body (shown once files are added)
    m_queueBody = new QWidget(this);
    m_queueBody->setObjectName("ToolScrollInner");
    auto* qb = new QHBoxLayout(m_queueBody);
    qb->setContentsMargins(0, 0, 0, 0);
    qb->setSpacing(20);

    auto* queueCard = new QFrame(m_queueBody);
    queueCard->setObjectName("ToolGlassPanel");
    auto* ql = new QVBoxLayout(queueCard);
    ql->setContentsMargins(20, 18, 20, 18);
    ql->setSpacing(12);

    auto* qHeader = new QHBoxLayout();
    auto* qTitle = new QLabel("Files to convert", queueCard);
    qTitle->setObjectName("ConvertSectionTitle");
    m_addBtn = new QPushButton("  Add files", queueCard);
    m_addBtn->setObjectName("ToolPrimaryBtn");
    m_addBtn->setMinimumHeight(34);
    m_addBtn->setMaximumHeight(36);
    m_addBtn->setCursor(Qt::PointingHandCursor);
    m_removeBtn = new QPushButton("Remove", queueCard);
    m_removeBtn->setObjectName("ToolGhostBtn");
    m_removeBtn->setCursor(Qt::PointingHandCursor);
    m_clearBtn = new QPushButton("Clear", queueCard);
    m_clearBtn->setObjectName("ToolGhostBtn");
    m_clearBtn->setCursor(Qt::PointingHandCursor);
    qHeader->addWidget(qTitle, 1);
    qHeader->addWidget(m_addBtn);
    qHeader->addWidget(m_removeBtn);
    qHeader->addWidget(m_clearBtn);
    ql->addLayout(qHeader);

    m_queueList = new QListWidget(queueCard);
    m_queueList->setObjectName("ConvertQueueList");
    m_queueList->setFrameShape(QFrame::NoFrame);
    m_queueList->setSpacing(4);
    ql->addWidget(m_queueList, 1);
    qb->addWidget(queueCard, 3);

    // Right options glass panel
    m_optsPanel = new QFrame(m_queueBody);
    m_optsPanel->setObjectName("ToolGlassPanel");
    m_optsPanel->setMinimumWidth(310);
    m_optsPanel->setMaximumWidth(370);
    auto* opOuter = new QVBoxLayout(m_optsPanel);
    opOuter->setContentsMargins(0, 0, 0, 0);
    opOuter->setSpacing(0);

    auto* scroll = new QScrollArea(m_optsPanel);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* inner = new QWidget(scroll);
    inner->setObjectName("ToolScrollInner");
    auto* ol = new QVBoxLayout(inner);
    ol->setContentsMargins(18, 14, 18, 10);
    ol->setSpacing(8);

    auto* optsTitle = new QLabel("Conversion options", inner);
    optsTitle->setObjectName("ConvertSectionTitle");
    ol->addWidget(optsTitle);

    m_noticeLabel = new QLabel(inner);
    m_noticeLabel->setWordWrap(true);
    m_noticeLabel->setObjectName("ConvertNoticeBox");
    ol->addWidget(m_noticeLabel);

    // From-PDF options
    m_fromPdfOptsWidget = new QWidget(inner);
    m_fromPdfOptsWidget->setObjectName("ToolScrollInner");
    auto* fpo = new QVBoxLayout(m_fromPdfOptsWidget);
    fpo->setContentsMargins(0, 2, 0, 0);
    fpo->setSpacing(8);
    auto* prLbl = new QLabel("Page range (blank = all pages)", m_fromPdfOptsWidget);
    prLbl->setObjectName("ToolFieldLabel");
    m_pageRangeEdit = new QLineEdit(m_fromPdfOptsWidget);
    m_pageRangeEdit->setObjectName("ToolInput");
    m_pageRangeEdit->setPlaceholderText("e.g. 1-3, 5");
    m_pageMarkersCheck = new QCheckBox("Include '--- Page N ---' markers (TXT)", m_fromPdfOptsWidget);
    m_pageMarkersCheck->setChecked(true);
    m_separateSheetsCheck = new QCheckBox("One worksheet per PDF page (XLSX)", m_fromPdfOptsWidget);
    m_separateSheetsCheck->setChecked(true);
    fpo->addWidget(prLbl);
    fpo->addWidget(m_pageRangeEdit);
    fpo->addWidget(m_pageMarkersCheck);
    fpo->addWidget(m_separateSheetsCheck);
    ol->addWidget(m_fromPdfOptsWidget);

    // To-PDF options
    m_toPdfOptsWidget = new QWidget(inner);
    m_toPdfOptsWidget->setObjectName("ToolScrollInner");
    auto* tpo = new QVBoxLayout(m_toPdfOptsWidget);
    tpo->setContentsMargins(0, 2, 0, 0);
    tpo->setSpacing(8);

    auto addRowCombo = [&](const QString& label, const QStringList& items) {
        auto* l = new QLabel(label, m_toPdfOptsWidget);
        l->setObjectName("ToolFieldLabel");
        auto* c = new QComboBox(m_toPdfOptsWidget);
        c->setObjectName("ToolInput");
        c->addItems(items);
        tpo->addWidget(l);
        tpo->addWidget(c);
        return c;
    };
    m_pageSizeCombo = addRowCombo("Page size", {"A4", "Letter", "Legal"});
    m_orientCombo = addRowCombo("Orientation", {"Portrait", "Landscape"});

    auto* spinRow = new QHBoxLayout();
    spinRow->setSpacing(8);
    auto* mgCol = new QVBoxLayout();
    auto* mgLbl = new QLabel("Margins (mm)", m_toPdfOptsWidget);
    mgLbl->setObjectName("ToolFieldLabel");
    m_marginSpin = new QDoubleSpinBox(m_toPdfOptsWidget);
    m_marginSpin->setObjectName("ToolInput");
    m_marginSpin->setRange(0.0, 40.0);
    m_marginSpin->setValue(14.0);
    mgCol->addWidget(mgLbl);
    mgCol->addWidget(m_marginSpin);

    auto* fsCol = new QVBoxLayout();
    auto* fsLbl = new QLabel("Font size (pt)", m_toPdfOptsWidget);
    fsLbl->setObjectName("ToolFieldLabel");
    m_fontSizeSpin = new QSpinBox(m_toPdfOptsWidget);
    m_fontSizeSpin->setObjectName("ToolInput");
    m_fontSizeSpin->setRange(6, 28);
    m_fontSizeSpin->setValue(10);
    fsCol->addWidget(fsLbl);
    fsCol->addWidget(m_fontSizeSpin);
    spinRow->addLayout(mgCol, 1);
    spinRow->addLayout(fsCol, 1);
    tpo->addLayout(spinRow);

    m_monospaceCheck = new QCheckBox("Use monospace font for TXT", m_toPdfOptsWidget);
    m_monospaceCheck->setChecked(true);
    tpo->addWidget(m_monospaceCheck);
    ol->addWidget(m_toPdfOptsWidget);

    // Output directory
    auto* outLbl = new QLabel("Output folder", inner);
    outLbl->setObjectName("ToolFieldLabel");
    ol->addWidget(outLbl);
    auto* outRow = new QHBoxLayout();
    outRow->setSpacing(8);
    m_outputDirEdit = new QLineEdit(inner);
    m_outputDirEdit->setObjectName("ToolInput");
    const QString defaultOut = settings ? settings->defaultOutputFolder() : QDir::homePath();
    m_outputDirEdit->setText(defaultOut.isEmpty() ? QDir::homePath() : defaultOut);
    m_browseOutBtn = new QPushButton(inner);
    m_browseOutBtn->setObjectName("ToolGhostBtn");
    m_browseOutBtn->setFixedSize(40, 40);
    m_browseOutBtn->setIconSize(QSize(16, 16));
    m_browseOutBtn->setToolTip("Choose output folder");
    m_browseOutBtn->setStyleSheet("padding: 0px; min-width: 40px; max-width: 40px;");
    m_browseOutBtn->setCursor(Qt::PointingHandCursor);
    outRow->addWidget(m_outputDirEdit, 1);
    outRow->addWidget(m_browseOutBtn);
    ol->addLayout(outRow);

    ol->addStretch(1);
    scroll->setWidget(inner);
    opOuter->addWidget(scroll, 1);

    // Pinned footer inside options panel
    auto* footer = new QWidget(m_optsPanel);
    footer->setObjectName("ToolScrollInner");
    auto* fl = new QVBoxLayout(footer);
    fl->setContentsMargins(20, 10, 20, 18);
    fl->setSpacing(8);

    m_progressBar = new QProgressBar(footer);
    m_progressBar->setVisible(false);
    fl->addWidget(m_progressBar);

    m_statusLabel = new QLabel("Ready to convert.", footer);
    m_statusLabel->setObjectName("ToolFieldLabel");
    m_statusLabel->setWordWrap(true);
    fl->addWidget(m_statusLabel);

    m_convertBtn = new QPushButton("Convert All", footer);
    m_convertBtn->setObjectName("ToolPrimaryBtn");
    m_convertBtn->setCursor(Qt::PointingHandCursor);
    fl->addWidget(m_convertBtn);

    m_cancelBtn = new QPushButton("Cancel", footer);
    m_cancelBtn->setObjectName("ToolGhostBtn");
    m_cancelBtn->setVisible(false);
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    fl->addWidget(m_cancelBtn);

    opOuter->addWidget(footer);
    qb->addWidget(m_optsPanel);
    body->addWidget(m_queueBody, 1);

    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &ConvertDocumentWidget::backRequested);
    connect(m_dirSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int idx) {
        setDirection(idx == 0);
    });
    connect(m_browseBtn, &QPushButton::clicked, this, &ConvertDocumentWidget::promptAddFiles);
    connect(m_addBtn, &QPushButton::clicked, this, &ConvertDocumentWidget::promptAddFiles);
    connect(m_removeBtn, &QPushButton::clicked, this, [this] {
        const int row = m_queueList->currentRow();
        if (row >= 0 && row < m_items.size() && !m_running) {
            m_items.removeAt(row);
            refreshQueueList();
            updateEmptyOrQueueState();
        }
    });
    connect(m_clearBtn, &QPushButton::clicked, this, [this] {
        if (!m_running) {
            m_items.clear();
            refreshQueueList();
            updateEmptyOrQueueState();
        }
    });
    connect(m_browseOutBtn, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, "Choose Output Folder", m_outputDirEdit->text());
        if (!dir.isEmpty()) m_outputDirEdit->setText(dir);
    });
    connect(m_convertBtn, &QPushButton::clicked, this, &ConvertDocumentWidget::startBatchConvert);
    connect(m_cancelBtn, &QPushButton::clicked, this, &ConvertDocumentWidget::cancelBatchConvert);

    setDirection(true);
    updateEmptyOrQueueState();
    applyTheme(settings ? settings->theme() : AppTheme::Dark);
}

ConvertDocumentWidget::~ConvertDocumentWidget() {
    m_cancelFlag.store(true);
    if (m_watcher && m_watcher->isRunning()) {
        m_watcher->waitForFinished();
    }
}

void ConvertDocumentWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void ConvertDocumentWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void ConvertDocumentWidget::setDirection(bool fromPdf) {
    m_fromPdf = fromPdf;
    if (m_dirSeg) m_dirSeg->setCurrentIndex(fromPdf ? 0 : 1, false);
    m_formatPrompt->setText(fromPdf
        ? "Choose an output format, then add your files."
        : "Choose an input format, then add your files.");
    m_dropTitle->setText(fromPdf ? "Drop your PDF here" : "Drop your files here");

    if (fromPdf && (m_format == ConvertFormat::Pptx || m_format == ConvertFormat::Html)) {
        m_format = ConvertFormat::Docx;
    }
    rebuildFormatCards();
    updateOptionsVisibility();
}

void ConvertDocumentWidget::setFormat(ConvertFormat fmt) {
    m_format = fmt;
    refreshFormatCardStyles();
    updateOptionsVisibility();
}

void ConvertDocumentWidget::refreshFormatCardStyles() {
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#3B82F6"), QColor("#2563EB"));
    const QString borderInactive = t.isDark ? "rgba(255,255,255,0.09)" : t.border.name();
    for (const auto& info : m_formatCards) {
        if (!info.card) continue;
        const FormatMeta meta = metaForFormat(info.format);
        const bool active = (info.format == m_format);
        const QString cardBg = active
            ? (t.isDark
                ? QString("qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 rgba(%1,%2,%3,0.22), stop:1 %4)")
                      .arg(meta.badgeColor.red()).arg(meta.badgeColor.green()).arg(meta.badgeColor.blue())
                      .arg(t.panel.name())
                : QString("rgba(%1,%2,%3,0.10)")
                      .arg(meta.badgeColor.red()).arg(meta.badgeColor.green()).arg(meta.badgeColor.blue()))
            : (t.isDark
                ? QString("qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 rgba(%1,%2,%3,0.10), stop:1 %4)")
                      .arg(meta.badgeColor.red()).arg(meta.badgeColor.green()).arg(meta.badgeColor.blue())
                      .arg(t.panel.name())
                : t.panel.name());

        info.card->setStyleSheet(QString(
            "QFrame#ConvertFormatCard { background: %1; border: %2 solid %3; border-radius: 16px; }"
            "QFrame#ConvertFormatCard:hover { border-color: %4; }"
        ).arg(cardBg, active ? "1.8px" : "1px", active ? t.accent.name() : borderInactive, meta.badgeColor.name()));
    }
}

void ConvertDocumentWidget::rebuildFormatCards() {
    setUpdatesEnabled(false);
    while (m_formatRow->count() > 0) {
        QLayoutItem* item = m_formatRow->takeAt(0);
        if (QWidget* w = item->widget()) {
            w->hide();
            delete w;
        }
        delete item;
    }
    m_formatCards.clear();

    const QVector<ConvertFormat> fmts = m_fromPdf
        ? QVector<ConvertFormat>{ConvertFormat::Docx, ConvertFormat::Xlsx, ConvertFormat::Txt, ConvertFormat::Csv}
        : QVector<ConvertFormat>{ConvertFormat::Docx, ConvertFormat::Xlsx, ConvertFormat::Pptx,
                                 ConvertFormat::Html, ConvertFormat::Txt, ConvertFormat::Csv};

    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#3B82F6"), QColor("#2563EB"));

    for (ConvertFormat fmt : fmts) {
        const FormatMeta meta = metaForFormat(fmt);
        auto* card = new ClickableFormatCard([this, fmt] {
            if (!m_running) setFormat(fmt);
        }, this);
        card->setObjectName("ConvertFormatCard");
        card->setMinimumHeight(112);

        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(18, 16, 18, 16);
        cl->setSpacing(6);

        auto* badge = new QLabel(meta.badge, card);
        badge->setFixedSize(36, 36);
        badge->setAlignment(Qt::AlignCenter);
        badge->setStyleSheet(QString(
            "background: %1; color: #FFFFFF; border-radius: 9px; font-size: %2px; font-weight: 700;"
        ).arg(meta.badgeColor.name()).arg(meta.badge.size() >= 3 ? 11 : 14));

        const QString titleText = m_fromPdf
            ? QString("PDF → %1").arg(PdfDocumentConvertEngine::formatExtension(fmt).toUpper())
            : QString("%1 → PDF").arg(PdfDocumentConvertEngine::formatExtension(fmt).toUpper());
        auto* titleLbl = new QLabel(titleText, card);
        titleLbl->setStyleSheet(QString("color: %1; font-size: 14px; font-weight: 700; background: transparent;")
                                    .arg(t.textPrimary.name()));

        auto* subLbl = new QLabel(meta.subtitle, card);
        subLbl->setStyleSheet(QString("color: %1; font-size: 11.5px; background: transparent;")
                                  .arg(t.textSecondary.name()));

        cl->addWidget(badge);
        cl->addSpacing(4);
        cl->addWidget(titleLbl);
        cl->addWidget(subLbl);

        m_formatRow->addWidget(card, 1);
        m_formatCards.append(FormatCardInfo{card, fmt});
    }
    refreshFormatCardStyles();
    setUpdatesEnabled(true);
}

void ConvertDocumentWidget::updateOptionsVisibility() {
    m_fromPdfOptsWidget->setVisible(m_fromPdf);
    m_toPdfOptsWidget->setVisible(!m_fromPdf);
    m_pageMarkersCheck->setVisible(m_fromPdf && m_format == ConvertFormat::Txt);
    m_separateSheetsCheck->setVisible(m_fromPdf && m_format == ConvertFormat::Xlsx);
    m_monospaceCheck->setVisible(!m_fromPdf && m_format == ConvertFormat::Txt);
    m_noticeLabel->setText(PdfDocumentConvertEngine::limitationNotice(m_fromPdf, m_format));
}

void ConvertDocumentWidget::updateEmptyOrQueueState() {
    const bool hasItems = !m_items.isEmpty();
    m_dropZone->setVisible(!hasItems);
    m_queueBody->setVisible(hasItems);
}

void ConvertDocumentWidget::addFiles(const QStringList& paths) {
    if (m_running) return;
    int added = 0;
    for (const QString& raw : paths) {
        const QFileInfo fi(raw);
        if (!fi.exists() || !fi.isFile()) continue;

        QString effective = raw;
        if (fi.suffix().compare("pdf", Qt::CaseInsensitive) == 0 && m_resolvePdfFn) {
            effective = m_resolvePdfFn(raw);
            if (effective.isEmpty()) continue;
        }

        const QString ext = fi.suffix().toLower();
        if (m_fromPdf && ext != "pdf") {
            if (ext == "docx") { setDirection(false); setFormat(ConvertFormat::Docx); }
            else if (ext == "xlsx") { setDirection(false); setFormat(ConvertFormat::Xlsx); }
            else if (ext == "csv") { setDirection(false); setFormat(ConvertFormat::Csv); }
            else if (ext == "pptx") { setDirection(false); setFormat(ConvertFormat::Pptx); }
            else if (ext == "html" || ext == "htm") { setDirection(false); setFormat(ConvertFormat::Html); }
            else if (ext == "txt" || ext == "md" || ext == "log") { setDirection(false); setFormat(ConvertFormat::Txt); }
        }

        QueueItem item;
        item.inputPath = raw;
        item.effectivePath = effective;
        m_items.append(std::move(item));
        ++added;
    }
    if (added > 0) {
        refreshQueueList();
        updateEmptyOrQueueState();
        m_statusLabel->setText(QString("%1 file(s) ready to convert.").arg(m_items.size()));
    }
}

void ConvertDocumentWidget::promptAddFiles() {
    const QString filter = fileDialogFilterFor(m_fromPdf, m_format);
    const QStringList files = QFileDialog::getOpenFileNames(this, "Select Files to Convert", QString(), filter);
    if (!files.isEmpty()) addFiles(files);
}

void ConvertDocumentWidget::loadSourcePdf(const QString& pdfPath, ConvertFormat targetFormat) {
    setDirection(true);
    setFormat(targetFormat);
    m_items.clear();
    addFiles({pdfPath});
}

void ConvertDocumentWidget::refreshQueueList() {
    m_queueList->clear();
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#3B82F6"), QColor("#2563EB"));
    for (const auto& item : m_items) {
        const QFileInfo fi(item.inputPath);
        const QString line = QString("%1  (%2)  —  %3")
                                 .arg(fi.fileName(), formatSize(fi.size()), item.statusText);
        auto* li = new QListWidgetItem(line, m_queueList);
        const bool isPdf = (fi.suffix().compare("pdf", Qt::CaseInsensitive) == 0);
        li->setIcon(Icons::get(isPdf ? IconId::FilePdf : IconId::FileTxt,
                               item.isError ? QColor("#EF4444") : (item.isDone ? QColor("#10B981") : t.accent),
                               18));
        if (item.isError) li->setForeground(QColor("#EF4444"));
        else if (item.isDone) li->setForeground(QColor("#10B981"));
        else li->setForeground(t.textPrimary);
    }
}

void ConvertDocumentWidget::startBatchConvert() {
    if (m_running) return;
    if (m_items.isEmpty()) {
        m_statusLabel->setText("Please add at least one file first.");
        return;
    }
    const QString outDir = m_outputDirEdit->text().trimmed();
    if (outDir.isEmpty()) {
        m_statusLabel->setText("Please select an output folder.");
        return;
    }
    QDir().mkpath(outDir);

    m_singleOutputOverride.clear();
    const QString checkExt = m_fromPdf ? PdfDocumentConvertEngine::formatExtension(m_format) : "pdf";
    if (m_items.size() == 1) {
        const QString base = QFileInfo(m_items.first().inputPath).completeBaseName();
        const QString suggested = QDir(outDir).filePath(QString("%1.%2").arg(base, checkExt));
        const QString filter = QString("%1 Files (*.%2);;All Files (*.*)").arg(checkExt.toUpper(), checkExt);
        QString chosen = QFileDialog::getSaveFileName(this, "Save Converted File As", suggested, filter);
        if (chosen.isEmpty()) {
            m_statusLabel->setText("Conversion cancelled.");
            return;
        }
        if (!chosen.endsWith("." + checkExt, Qt::CaseInsensitive)) {
            chosen += "." + checkExt;
        }
        m_singleOutputOverride = chosen;
    } else {
        QStringList existingFiles;
        for (const auto& it : m_items) {
            const QString base = QFileInfo(it.inputPath).completeBaseName();
            QString candidate = QDir(outDir).filePath(QString("%1.%2").arg(base, checkExt));
            if (QFileInfo(candidate) == QFileInfo(it.inputPath)) {
                candidate = QDir(outDir).filePath(QString("%1_converted.%2").arg(base, checkExt));
            }
            if (QFileInfo::exists(candidate)) {
                existingFiles.append(QFileInfo(candidate).fileName());
            }
        }
        if (!existingFiles.isEmpty()) {
            const QString detail = QString("%1 output file(s) already exist in the output folder:\n\n%2\n\nDo you want to overwrite them?")
                                       .arg(existingFiles.size())
                                       .arg(existingFiles.mid(0, 5).join("\n") + (existingFiles.size() > 5 ? "\n..." : ""));
            const auto choice = QMessageBox::question(this,
                                                      "Overwrite Existing Files?",
                                                      detail,
                                                      QMessageBox::Yes | QMessageBox::No,
                                                      QMessageBox::No);
            if (choice != QMessageBox::Yes) {
                m_statusLabel->setText("Conversion cancelled (existing files were kept).");
                return;
            }
        }
    }

    m_cancelFlag.store(false);
    for (auto& it : m_items) {
        it.isDone = false;
        it.isError = false;
        it.statusText = "Queued";
    }
    m_activeIndex = 0;
    m_lastOutputPath.clear();
    m_progressBar->setRange(0, m_items.size());
    m_progressBar->setValue(0);
    setBusy(true);

    QueueItem& first = m_items[0];
    first.statusText = "Converting...";
    refreshQueueList();
    m_statusLabel->setText(QString("Converting 1 of %1: %2")
                               .arg(m_items.size())
                               .arg(QFileInfo(first.inputPath).fileName()));

    const QString base = QFileInfo(first.inputPath).completeBaseName();
    const QString ext = checkExt;
    QString outPath = !m_singleOutputOverride.isEmpty()
        ? m_singleOutputOverride
        : QDir(outDir).filePath(QString("%1.%2").arg(base, ext));
    if (QFileInfo(outPath) == QFileInfo(first.inputPath)) {
        outPath = QDir(outDir).filePath(QString("%1_converted.%2").arg(base, ext));
    }

    ConvertOptions opts;
    opts.fromPdf = m_fromPdf;
    opts.format = m_format;
    opts.pageRangeExpr = m_pageRangeEdit->text().trimmed();
    opts.includePageMarkers = m_pageMarkersCheck->isChecked();
    opts.separateSheetsPerPage = m_separateSheetsCheck->isChecked();
    opts.pageSize = static_cast<ConvertPageSize>(m_pageSizeCombo->currentIndex());
    opts.landscape = (m_orientCombo->currentIndex() == 1);
    opts.marginMm = m_marginSpin->value();
    opts.fontSizePt = m_fontSizeSpin->value();
    opts.monospaceTxt = m_monospaceCheck->isChecked();

    const QString inPath = first.effectivePath.isEmpty() ? first.inputPath : first.effectivePath;
    m_watcher->setFuture(QtConcurrent::run([inPath, outPath, opts] {
        return PdfDocumentConvertEngine::convert(inPath, outPath, opts);
    }));
}

void ConvertDocumentWidget::cancelBatchConvert() {
    m_cancelFlag.store(true);
    m_statusLabel->setText("Cancelling after current file finishes...");
}

void ConvertDocumentWidget::setBusy(bool busy) {
    m_running = busy;
    m_convertBtn->setEnabled(!busy);
    m_addBtn->setEnabled(!busy);
    m_removeBtn->setEnabled(!busy);
    m_clearBtn->setEnabled(!busy);
    m_dirSeg->setEnabled(!busy);
    m_cancelBtn->setVisible(busy);
    m_progressBar->setVisible(busy);
}

void ConvertDocumentWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void ConvertDocumentWidget::dropEvent(QDropEvent* event) {
    QStringList paths;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile()) paths.append(url.toLocalFile());
    }
    if (!paths.isEmpty()) addFiles(paths);
}

void ConvertDocumentWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // Document Converter = #3B82F6 -> #2563EB
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#3B82F6"), QColor("#2563EB"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.12)" : t.border.name();

    setStyleSheet(buildToolScreenQss("ConvertToolScreen", t) + QString(
        "QFrame#ConvertDropZone {"
        "  background: %1; border: 1.5px dashed %2; border-radius: 20px;"
        "}"
        "QLabel#ConvertDropTitle { color: %3; font-size: 16px; font-weight: 700; background: transparent; }"
        "QLabel#ConvertSectionTitle { color: %3; font-size: 14px; font-weight: 700; background: transparent; }"
        "QLabel#ConvertNoticeBox {"
        "  background: %4; color: %5; border: 1px solid %2; border-radius: 10px;"
        "  padding: 10px 12px; font-size: 11.5px;"
        "}"
        "QListWidget#ConvertQueueList { background: transparent; border: none; outline: none; }"
    ).arg(t.isDark ? "rgba(23,27,56,0.55)" : t.panel.name(),
          borderCss,
          t.textPrimary.name(),
          t.inputBg.name(),
          t.textSecondary.name()));

    m_header->applyTokens(t);
    m_dirSeg->applyTokens(t);

    m_dropIconTile->setStyleSheet(QString(
        "background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #3B82F6, stop:1 #2563EB);"
        "border-radius: 15px;"
    ));
    m_dropIconTile->setPixmap(Icons::get(IconId::ArrowUp, Qt::white, 24).pixmap(24, 24));
    m_browseBtn->setIcon(Icons::get(IconId::FolderOpen, Qt::white, 15));
    m_addBtn->setIcon(Icons::get(IconId::Plus, Qt::white, 14));
    m_browseOutBtn->setIcon(Icons::get(IconId::FolderOpen, t.textPrimary, 16));

    rebuildFormatCards();
    refreshQueueList();
}

} // namespace pdfstudio
