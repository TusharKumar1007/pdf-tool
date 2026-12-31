#include "modules/convert_pdf/ConvertDocumentWidget.hpp"
#include "settings/ThemeService.hpp"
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
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

namespace {

IconId iconForFormat(ConvertFormat fmt) {
    switch (fmt) {
    case ConvertFormat::Txt:  return IconId::FileTxt;
    case ConvertFormat::Docx: return IconId::FileDocx;
    case ConvertFormat::Xlsx:
    case ConvertFormat::Csv:  return IconId::FileXlsx;
    case ConvertFormat::Pptx: return IconId::FilePptx;
    case ConvertFormat::Html: return IconId::FileHtml;
    }
    return IconId::FilePdf;
}

QIcon customFormatIcon(ConvertFormat fmt, int size = 18) {
    QString path;
    switch (fmt) {
    case ConvertFormat::Txt:  path = ":/icons/convert/file-txt.png"; break;
    case ConvertFormat::Docx: path = ":/icons/convert/file-docx.png"; break;
    case ConvertFormat::Xlsx: path = ":/icons/convert/file-xlsx.png"; break;
    case ConvertFormat::Csv:  path = ":/icons/convert/file-csv.png"; break;
    case ConvertFormat::Pptx: path = ":/icons/convert/file-pptx.png"; break;
    case ConvertFormat::Html: path = ":/icons/convert/file-html.png"; break;
    }
    QPixmap pm(path);
    if (pm.isNull()) return Icons::get(iconForFormat(fmt), QColor("#2563eb"), size);
    return QIcon(pm.scaled(size * 2, size * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

QIcon tintedSwapIcon(const QColor& color, int size = 18) {
    QPixmap src(":/icons/convert/convert-swap.png");
    if (src.isNull()) return Icons::get(IconId::ConvertSwap, color, size);
    QPixmap scaled = src.scaled(size * 2, size * 2, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPixmap tinted(scaled.size());
    tinted.fill(Qt::transparent);
    QPainter p(&tinted);
    p.drawPixmap(0, 0, scaled);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(tinted.rect(), color);
    p.end();
    tinted.setDevicePixelRatio(2.0);
    return QIcon(tinted);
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

} // namespace

ConvertDocumentWidget::ConvertDocumentWidget(SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_settings(settings) {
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

        // Advance to next queued item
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

        // Launch next item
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
    root->setContentsMargins(28, 22, 28, 22);
    root->setSpacing(14);

    // Header row
    auto* header = new QHBoxLayout();
    m_backBtn = new QPushButton("Back to Tools", this);
    m_backBtn->setObjectName("SecondaryButton");
    m_backBtn->setCursor(Qt::PointingHandCursor);
    connect(m_backBtn, &QPushButton::clicked, this, &ConvertDocumentWidget::backRequested);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(2);
    auto* title = new QLabel("Document Converter", this);
    title->setObjectName("TitleText");
    auto* subtitle = new QLabel(
        "Offline batch conversion between PDF, TXT, DOCX, XLSX/CSV, PPTX, and HTML — zero cloud uploads.",
        this);
    subtitle->setObjectName("SecondaryText");
    titleCol->addWidget(title);
    titleCol->addWidget(subtitle);

    header->addWidget(m_backBtn, 0, Qt::AlignTop);
    header->addSpacing(12);
    header->addLayout(titleCol, 1);
    root->addLayout(header);

    // Direction & format bar card
    auto* dirCard = new QFrame(this);
    dirCard->setObjectName("Card");
    auto* dirLayout = new QVBoxLayout(dirCard);
    dirLayout->setContentsMargins(16, 12, 16, 12);
    dirLayout->setSpacing(10);

    auto* topDirRow = new QHBoxLayout();
    m_fromPdfBtn = new QPushButton("From PDF", dirCard);
    m_fromPdfBtn->setCheckable(true);
    m_fromPdfBtn->setMinimumHeight(34);
    m_fromPdfBtn->setCursor(Qt::PointingHandCursor);

    m_swapBtn = new QPushButton(dirCard);
    m_swapBtn->setObjectName("IconButton");
    m_swapBtn->setFixedSize(36, 34);
    m_swapBtn->setToolTip("Swap conversion direction");
    m_swapBtn->setCursor(Qt::PointingHandCursor);

    m_toPdfBtn = new QPushButton("To PDF", dirCard);
    m_toPdfBtn->setCheckable(true);
    m_toPdfBtn->setMinimumHeight(34);
    m_toPdfBtn->setCursor(Qt::PointingHandCursor);

    connect(m_fromPdfBtn, &QPushButton::clicked, this, [this] { setDirection(true); });
    connect(m_toPdfBtn, &QPushButton::clicked, this, [this] { setDirection(false); });
    connect(m_swapBtn, &QPushButton::clicked, this, [this] { setDirection(!m_fromPdf); });

    topDirRow->addWidget(m_fromPdfBtn);
    topDirRow->addWidget(m_swapBtn);
    topDirRow->addWidget(m_toPdfBtn);
    topDirRow->addStretch(1);
    dirLayout->addLayout(topDirRow);

    m_formatBar = new QHBoxLayout();
    m_formatBar->setSpacing(8);
    dirLayout->addLayout(m_formatBar);
    root->addWidget(dirCard);

    // Two-pane body
    auto* body = new QHBoxLayout();
    body->setSpacing(16);

    // Left: Batch file queue
    auto* queueCard = new QFrame(this);
    queueCard->setObjectName("Card");
    auto* ql = new QVBoxLayout(queueCard);
    ql->setContentsMargins(16, 14, 16, 14);
    ql->setSpacing(10);

    auto* qHeader = new QHBoxLayout();
    auto* qTitle = new QLabel("Files to Convert (Drag & Drop supported)", queueCard);
    qTitle->setObjectName("SectionTitle");
    m_addBtn = new QPushButton("Add Files", queueCard);
    m_addBtn->setObjectName("PrimaryButton");
    m_addBtn->setCursor(Qt::PointingHandCursor);
    m_removeBtn = new QPushButton("Remove", queueCard);
    m_removeBtn->setObjectName("SecondaryButton");
    m_removeBtn->setCursor(Qt::PointingHandCursor);
    m_clearBtn = new QPushButton("Clear", queueCard);
    m_clearBtn->setObjectName("SecondaryButton");
    m_clearBtn->setCursor(Qt::PointingHandCursor);
    connect(m_addBtn, &QPushButton::clicked, this, &ConvertDocumentWidget::promptAddFiles);
    connect(m_removeBtn, &QPushButton::clicked, this, [this] {
        const int row = m_queueList->currentRow();
        if (row >= 0 && row < m_items.size() && !m_running) {
            m_items.removeAt(row);
            refreshQueueList();
        }
    });
    connect(m_clearBtn, &QPushButton::clicked, this, [this] {
        if (!m_running) {
            m_items.clear();
            refreshQueueList();
        }
    });

    qHeader->addWidget(qTitle, 1);
    qHeader->addWidget(m_addBtn);
    qHeader->addWidget(m_removeBtn);
    qHeader->addWidget(m_clearBtn);
    ql->addLayout(qHeader);

    m_queueList = new QListWidget(queueCard);
    m_queueList->setAlternatingRowColors(false);
    m_queueList->setMinimumHeight(220);
    ql->addWidget(m_queueList, 1);

    body->addWidget(queueCard, 3);

    // Right: Options & notice
    auto* optsCard = new QFrame(this);
    optsCard->setObjectName("Card");
    optsCard->setMinimumWidth(300);
    optsCard->setMaximumWidth(390);
    auto* ol = new QVBoxLayout(optsCard);
    ol->setContentsMargins(16, 14, 16, 14);
    ol->setSpacing(12);

    auto* optsTitle = new QLabel("Conversion Options", optsCard);
    optsTitle->setObjectName("SectionTitle");
    ol->addWidget(optsTitle);

    m_noticeLabel = new QLabel(optsCard);
    m_noticeLabel->setWordWrap(true);
    m_noticeLabel->setObjectName("SecondaryText");
    m_noticeLabel->setStyleSheet(
        "padding: 8px 10px; border-radius: 6px; border: 1px solid rgba(128,128,128,0.28); font-size: 12px;");
    ol->addWidget(m_noticeLabel);

    // From-PDF options
    m_fromPdfOptsWidget = new QWidget(optsCard);
    auto* fpo = new QVBoxLayout(m_fromPdfOptsWidget);
    fpo->setContentsMargins(0, 0, 0, 0);
    fpo->setSpacing(8);
    fpo->addWidget(new QLabel("Page range (blank = all pages):", m_fromPdfOptsWidget));
    m_pageRangeEdit = new QLineEdit(m_fromPdfOptsWidget);
    m_pageRangeEdit->setPlaceholderText("e.g. 1-3, 5");
    fpo->addWidget(m_pageRangeEdit);
    m_pageMarkersCheck = new QCheckBox("Include '--- Page N ---' markers (TXT)", m_fromPdfOptsWidget);
    m_pageMarkersCheck->setChecked(true);
    fpo->addWidget(m_pageMarkersCheck);
    m_separateSheetsCheck = new QCheckBox("One worksheet per PDF page (XLSX)", m_fromPdfOptsWidget);
    m_separateSheetsCheck->setChecked(true);
    fpo->addWidget(m_separateSheetsCheck);
    ol->addWidget(m_fromPdfOptsWidget);

    // To-PDF options
    m_toPdfOptsWidget = new QWidget(optsCard);
    auto* tpo = new QVBoxLayout(m_toPdfOptsWidget);
    tpo->setContentsMargins(0, 0, 0, 0);
    tpo->setSpacing(8);
    auto* psRow = new QHBoxLayout();
    psRow->addWidget(new QLabel("Page size:", m_toPdfOptsWidget));
    m_pageSizeCombo = new QComboBox(m_toPdfOptsWidget);
    m_pageSizeCombo->addItems({"A4", "Letter", "Legal"});
    psRow->addWidget(m_pageSizeCombo, 1);
    tpo->addLayout(psRow);

    auto* orRow = new QHBoxLayout();
    orRow->addWidget(new QLabel("Orientation:", m_toPdfOptsWidget));
    m_orientCombo = new QComboBox(m_toPdfOptsWidget);
    m_orientCombo->addItems({"Portrait", "Landscape"});
    orRow->addWidget(m_orientCombo, 1);
    tpo->addLayout(orRow);

    auto* mgRow = new QHBoxLayout();
    mgRow->addWidget(new QLabel("Margins (mm):", m_toPdfOptsWidget));
    m_marginSpin = new QDoubleSpinBox(m_toPdfOptsWidget);
    m_marginSpin->setRange(0.0, 40.0);
    m_marginSpin->setValue(14.0);
    m_marginSpin->setSingleStep(1.0);
    mgRow->addWidget(m_marginSpin, 1);
    tpo->addLayout(mgRow);

    auto* fsRow = new QHBoxLayout();
    fsRow->addWidget(new QLabel("Base font size (pt):", m_toPdfOptsWidget));
    m_fontSizeSpin = new QSpinBox(m_toPdfOptsWidget);
    m_fontSizeSpin->setRange(6, 28);
    m_fontSizeSpin->setValue(10);
    fsRow->addWidget(m_fontSizeSpin, 1);
    tpo->addLayout(fsRow);

    m_monospaceCheck = new QCheckBox("Use monospace font for TXT", m_toPdfOptsWidget);
    m_monospaceCheck->setChecked(true);
    tpo->addWidget(m_monospaceCheck);
    ol->addWidget(m_toPdfOptsWidget);

    // Output directory
    ol->addSpacing(4);
    ol->addWidget(new QLabel("Output folder:", optsCard));
    auto* outRow = new QHBoxLayout();
    m_outputDirEdit = new QLineEdit(optsCard);
    const QString defaultOut = settings ? settings->defaultOutputFolder() : QDir::homePath();
    m_outputDirEdit->setText(defaultOut.isEmpty() ? QDir::homePath() : defaultOut);
    m_browseOutBtn = new QPushButton("Browse...", optsCard);
    m_browseOutBtn->setObjectName("SecondaryButton");
    connect(m_browseOutBtn, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, "Choose Output Folder", m_outputDirEdit->text());
        if (!dir.isEmpty()) m_outputDirEdit->setText(dir);
    });
    outRow->addWidget(m_outputDirEdit, 1);
    outRow->addWidget(m_browseOutBtn);
    ol->addLayout(outRow);

    ol->addStretch(1);

    // Progress + action buttons
    m_progressBar = new QProgressBar(optsCard);
    m_progressBar->setVisible(false);
    ol->addWidget(m_progressBar);

    m_statusLabel = new QLabel("Add files to start converting.", optsCard);
    m_statusLabel->setObjectName("SecondaryText");
    m_statusLabel->setWordWrap(true);
    ol->addWidget(m_statusLabel);

    auto* actRow = new QHBoxLayout();
    m_convertBtn = new QPushButton("Convert All", optsCard);
    m_convertBtn->setObjectName("PrimaryButton");
    m_convertBtn->setMinimumHeight(38);
    m_convertBtn->setCursor(Qt::PointingHandCursor);
    m_cancelBtn = new QPushButton("Cancel", optsCard);
    m_cancelBtn->setObjectName("SecondaryButton");
    m_cancelBtn->setMinimumHeight(38);
    m_cancelBtn->setVisible(false);
    connect(m_convertBtn, &QPushButton::clicked, this, &ConvertDocumentWidget::startBatchConvert);
    connect(m_cancelBtn, &QPushButton::clicked, this, &ConvertDocumentWidget::cancelBatchConvert);
    actRow->addWidget(m_convertBtn, 1);
    actRow->addWidget(m_cancelBtn);
    ol->addLayout(actRow);

    body->addWidget(optsCard, 2);
    root->addLayout(body, 1);

    setDirection(true);
    if (settings) applyTheme(settings->theme());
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
    m_fromPdfBtn->setChecked(fromPdf);
    m_toPdfBtn->setChecked(!fromPdf);
    m_fromPdfBtn->setObjectName(fromPdf ? "PrimaryButton" : "SecondaryButton");
    m_toPdfBtn->setObjectName(!fromPdf ? "PrimaryButton" : "SecondaryButton");
    style()->unpolish(m_fromPdfBtn);
    style()->polish(m_fromPdfBtn);
    style()->unpolish(m_toPdfBtn);
    style()->polish(m_toPdfBtn);

    if (fromPdf && (m_format == ConvertFormat::Pptx || m_format == ConvertFormat::Html)) {
        m_format = ConvertFormat::Docx;
    }
    rebuildFormatButtons();
    updateOptionsVisibility();
}

void ConvertDocumentWidget::setFormat(ConvertFormat fmt) {
    m_format = fmt;
    rebuildFormatButtons();
    updateOptionsVisibility();
}

void ConvertDocumentWidget::rebuildFormatButtons() {
    while (m_formatBar->count() > 0) {
        QLayoutItem* item = m_formatBar->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    m_formatButtons.clear();

    const QVector<ConvertFormat> fmts = m_fromPdf
        ? QVector<ConvertFormat>{ConvertFormat::Docx, ConvertFormat::Xlsx, ConvertFormat::Txt, ConvertFormat::Csv}
        : QVector<ConvertFormat>{ConvertFormat::Docx, ConvertFormat::Xlsx, ConvertFormat::Pptx,
                                 ConvertFormat::Html, ConvertFormat::Txt, ConvertFormat::Csv};

    const ThemePalette p = ThemeService::paletteFor(m_theme);
    for (ConvertFormat fmt : fmts) {
        const QString label = m_fromPdf
            ? QString("PDF → %1").arg(PdfDocumentConvertEngine::formatExtension(fmt).toUpper())
            : QString("%1 → PDF").arg(PdfDocumentConvertEngine::formatExtension(fmt).toUpper());
        auto* btn = new QPushButton(label, this);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setMinimumHeight(34);
        btn->setCheckable(true);
        const bool active = (fmt == m_format);
        btn->setChecked(active);
        btn->setObjectName(active ? "PrimaryButton" : "SecondaryButton");
        btn->setIcon(customFormatIcon(fmt, 18));
        btn->setIconSize(QSize(18, 18));
        connect(btn, &QPushButton::clicked, this, [this, fmt] { setFormat(fmt); });
        m_formatBar->addWidget(btn);
        m_formatButtons.append(FormatBtnInfo{btn, fmt, active});
    }
    m_formatBar->addStretch(1);
}

void ConvertDocumentWidget::updateOptionsVisibility() {
    m_fromPdfOptsWidget->setVisible(m_fromPdf);
    m_toPdfOptsWidget->setVisible(!m_fromPdf);
    m_pageMarkersCheck->setVisible(m_fromPdf && m_format == ConvertFormat::Txt);
    m_separateSheetsCheck->setVisible(m_fromPdf && m_format == ConvertFormat::Xlsx);
    m_monospaceCheck->setVisible(!m_fromPdf && m_format == ConvertFormat::Txt);
    m_noticeLabel->setText(PdfDocumentConvertEngine::limitationNotice(m_fromPdf, m_format));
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
            if (effective.isEmpty()) continue; // Cancelled password prompt
        }

        // Auto-detect direction if user drops a non-PDF file while in From-PDF mode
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
    const ThemePalette p = ThemeService::paletteFor(m_theme);
    for (const auto& item : m_items) {
        const QFileInfo fi(item.inputPath);
        const QString line = QString("%1  (%2)  —  %3")
                                 .arg(fi.fileName(), formatSize(fi.size()), item.statusText);
        auto* li = new QListWidgetItem(line, m_queueList);
        const bool isPdf = (fi.suffix().compare("pdf", Qt::CaseInsensitive) == 0);
        li->setIcon(isPdf ? Icons::getDual(IconId::FilePdf,
                                           item.isError ? QColor("#dc2626") : p.accent,
                                           QColor(Qt::white), 18)
                          : customFormatIcon(m_format, 18));
        if (item.isError) {
            li->setForeground(QColor("#dc2626"));
        } else if (item.isDone) {
            li->setForeground(QColor("#16a34a"));
        }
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

    // Check for existing output files and ask before overwriting
    QStringList existingFiles;
    const QString checkExt = m_fromPdf ? PdfDocumentConvertEngine::formatExtension(m_format) : "pdf";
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
        const QString detail = existingFiles.size() == 1
            ? QString("The file \"%1\" already exists in the output folder.\n\nDo you want to overwrite it?")
                  .arg(existingFiles.first())
            : QString("%1 output file(s) already exist in the output folder:\n\n%2\n\nDo you want to overwrite them?")
                  .arg(existingFiles.size())
                  .arg(existingFiles.mid(0, 5).join("\n") + (existingFiles.size() > 5 ? "\n..." : ""));
        const auto choice = QMessageBox::question(this,
                                                  "Overwrite Existing File?",
                                                  detail,
                                                  QMessageBox::Yes | QMessageBox::No,
                                                  QMessageBox::No);
        if (choice != QMessageBox::Yes) {
            m_statusLabel->setText("Conversion cancelled (existing files were kept).");
            return;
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
    const QString ext = m_fromPdf ? PdfDocumentConvertEngine::formatExtension(m_format) : "pdf";
    QString outPath = QDir(outDir).filePath(QString("%1.%2").arg(base, ext));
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
    m_fromPdfBtn->setEnabled(!busy);
    m_toPdfBtn->setEnabled(!busy);
    m_swapBtn->setEnabled(!busy);
    for (const auto& info : m_formatButtons) {
        if (info.button) info.button->setEnabled(!busy);
    }
    m_cancelBtn->setVisible(busy);
    m_progressBar->setVisible(busy);
}

bool ConvertDocumentWidget::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_backBtn && (event->type() == QEvent::Enter || event->type() == QEvent::Leave)) {
        const bool hovered = (event->type() == QEvent::Enter);
        const ThemePalette p = ThemeService::paletteFor(m_theme);
        m_backBtn->setIcon(Icons::get(IconId::ChevronLeft,
                                      hovered ? QColor(Qt::white) : p.accent, 16));
    }
    return QWidget::eventFilter(watched, event);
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
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.accent, 16));
    m_backBtn->installEventFilter(this);
    m_swapBtn->setIcon(tintedSwapIcon(p.accent, 18));
    m_swapBtn->setIconSize(QSize(18, 18));
    rebuildFormatButtons();
    refreshQueueList();
}

} // namespace pdfstudio
