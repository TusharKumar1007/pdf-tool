#include "modules/split_pdf/SplitPdfWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "ui/Icons.hpp"

#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

namespace {
class ClickableModeCard : public QFrame {
public:
    ClickableModeCard(const std::function<void()>& onClick, QWidget* parent = nullptr)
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

SplitPdfWidget::SplitPdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("SplitToolScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_header = new ToolHeaderBar("Split PDF", IconId::Split, "Change file", this);
    root->addWidget(m_header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 12, 24, 24);
    body->setSpacing(24);

    // Left scrollable mode cards + output preview
    auto* leftScroll = new QScrollArea(this);
    leftScroll->setWidgetResizable(true);
    leftScroll->setFrameShape(QFrame::NoFrame);
    leftScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    leftScroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* leftInner = new QWidget(leftScroll);
    leftInner->setObjectName("ToolScrollInner");
    auto* ll = new QVBoxLayout(leftInner);
    ll->setContentsMargins(0, 0, 4, 0);
    ll->setSpacing(12);

    auto makeModeCard = [&](int idx, const QString& title, const QString& sub, QWidget* innerInput) {
        auto* card = new ClickableModeCard([this, idx] { setMode(idx); }, leftInner);
        card->setObjectName("SplitModeCard");
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(18, 16, 18, 16);
        cl->setSpacing(8);

        auto* t = new QLabel(title, card);
        t->setObjectName("SplitCardTitle");
        auto* s = new QLabel(sub, card);
        s->setObjectName("ToolFieldLabel");
        cl->addWidget(t);
        cl->addWidget(s);
        cl->addWidget(innerInput);

        m_modeCards.append(card);
        return card;
    };

    m_extractRangeEdit = new QLineEdit(leftInner);
    m_extractRangeEdit->setObjectName("ToolInput");
    m_extractRangeEdit->setPlaceholderText("Example: 1-3, 5, 8-10");
    ll->addWidget(makeModeCard(
        0, "Extract pages", "Save selected pages into a single PDF (asks for filename).", m_extractRangeEdit));

    m_groupRangeEdit = new QLineEdit(leftInner);
    m_groupRangeEdit->setObjectName("ToolInput");
    m_groupRangeEdit->setPlaceholderText("Example: 1-3, 4-6, 7-10");
    ll->addWidget(makeModeCard(
        1, "Split by range groups", "Creates one separate PDF per comma-separated range.", m_groupRangeEdit));

    m_everyNSpin = new QSpinBox(leftInner);
    m_everyNSpin->setObjectName("ToolInput");
    m_everyNSpin->setRange(1, 10000);
    m_everyNSpin->setValue(1);
    m_everyNSpin->setSuffix(" page(s) per file");
    ll->addWidget(makeModeCard(
        2, "Split every N pages", "Creates sequential equal-sized PDF parts.", m_everyNSpin));

    // Multi-file output naming card (shown for modes 1 & 2)
    m_multiOutCard = new QFrame(leftInner);
    m_multiOutCard->setObjectName("ToolGlassPanel");
    auto* ml = new QVBoxLayout(m_multiOutCard);
    ml->setContentsMargins(18, 16, 18, 16);
    ml->setSpacing(10);

    auto* pfxLbl = new QLabel("Filename prefix", m_multiOutCard);
    pfxLbl->setObjectName("ToolFieldLabel");
    m_prefixEdit = new QLineEdit(m_multiOutCard);
    m_prefixEdit->setObjectName("ToolInput");
    m_prefixEdit->setPlaceholderText("e.g. report → report_part01.pdf");

    auto* dirLbl = new QLabel("Output folder", m_multiOutCard);
    dirLbl->setObjectName("ToolFieldLabel");
    auto* dirRow = new QHBoxLayout();
    dirRow->setSpacing(8);
    m_outputDirEdit = new QLineEdit(m_settings->defaultOutputFolder(), m_multiOutCard);
    m_outputDirEdit->setObjectName("ToolInput");
    m_browseOutBtn = new QPushButton(m_multiOutCard);
    m_browseOutBtn->setObjectName("ToolGhostBtn");
    m_browseOutBtn->setFixedSize(40, 40);
    m_browseOutBtn->setIconSize(QSize(16, 16));
    m_browseOutBtn->setToolTip("Choose output folder");
    m_browseOutBtn->setStyleSheet("padding: 0px; min-width: 40px; max-width: 40px;");
    m_browseOutBtn->setCursor(Qt::PointingHandCursor);
    dirRow->addWidget(m_outputDirEdit, 1);
    dirRow->addWidget(m_browseOutBtn);

    ml->addWidget(pfxLbl);
    ml->addWidget(m_prefixEdit);
    ml->addWidget(dirLbl);
    ml->addLayout(dirRow);
    ll->addWidget(m_multiOutCard);

    // Live output preview card
    m_outputPreviewCard = new QFrame(leftInner);
    m_outputPreviewCard->setObjectName("SplitPreviewCard");
    auto* opl = new QVBoxLayout(m_outputPreviewCard);
    opl->setContentsMargins(18, 14, 18, 14);
    opl->setSpacing(4);
    m_outputPreviewTitle = new QLabel("Output preview", m_outputPreviewCard);
    m_outputPreviewTitle->setObjectName("SplitCardTitle");
    m_outputPreviewBody = new QLabel("Choose a PDF and enter a range to preview output files.", m_outputPreviewCard);
    m_outputPreviewBody->setObjectName("ToolFieldLabel");
    m_outputPreviewBody->setWordWrap(true);
    opl->addWidget(m_outputPreviewTitle);
    opl->addWidget(m_outputPreviewBody);
    ll->addWidget(m_outputPreviewCard);

    ll->addStretch(1);
    leftScroll->setWidget(leftInner);
    body->addWidget(leftScroll, 3);

    // Right glass preview & action panel (fixed width prevents shake)
    m_rightPanel = new QFrame(this);
    m_rightPanel->setObjectName("ToolGlassPanel");
    m_rightPanel->setFixedWidth(308);
    m_rightPanel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    auto* pl = new QVBoxLayout(m_rightPanel);
    pl->setContentsMargins(20, 20, 20, 20);
    pl->setSpacing(12);

    m_previewLabel = new QLabel("Choose or drop a PDF to preview.", m_rightPanel);
    m_previewLabel->setObjectName("ToolFieldLabel");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setWordWrap(true);
    m_previewLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    pl->addWidget(m_previewLabel, 1);

    m_outputHint = new QLabel(m_rightPanel);
    m_outputHint->setObjectName("ToolFieldLabel");
    m_outputHint->setWordWrap(true);
    pl->addWidget(m_outputHint);

    m_progressBar = new QProgressBar(m_rightPanel);
    m_progressBar->setRange(0, 100);
    m_progressBar->hide();
    pl->addWidget(m_progressBar);

    m_splitBtn = new QPushButton("Extract pages…", m_rightPanel);
    m_splitBtn->setObjectName("ToolPrimaryBtn");
    m_splitBtn->setCursor(Qt::PointingHandCursor);
    pl->addWidget(m_splitBtn);

    body->addWidget(m_rightPanel);
    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &SplitPdfWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, &SplitPdfWidget::chooseSourcePdf);
    connect(m_extractRangeEdit, &QLineEdit::textChanged, this, &SplitPdfWidget::updateOutputPreview);
    connect(m_groupRangeEdit, &QLineEdit::textChanged, this, &SplitPdfWidget::updateOutputPreview);
    connect(m_everyNSpin, qOverload<int>(&QSpinBox::valueChanged), this, &SplitPdfWidget::updateOutputPreview);
    connect(m_prefixEdit, &QLineEdit::textChanged, this, &SplitPdfWidget::updateOutputPreview);
    connect(m_browseOutBtn, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, "Choose Output Folder", m_outputDirEdit->text());
        if (!dir.isEmpty()) m_outputDirEdit->setText(dir);
    });
    connect(m_splitBtn, &QPushButton::clicked, this, &SplitPdfWidget::runSplit);

    setMode(0);
    applyTheme(m_settings->theme());
}

void SplitPdfWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void SplitPdfWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void SplitPdfWidget::setMode(int mode) {
    m_mode = std::clamp(mode, 0, 2);
    m_extractRangeEdit->setVisible(m_mode == 0);
    m_groupRangeEdit->setVisible(m_mode == 1);
    m_everyNSpin->setVisible(m_mode == 2);
    m_multiOutCard->setVisible(m_mode != 0);
    refreshModeCardStyles();
    updateOutputPreview();
}

void SplitPdfWidget::refreshModeCardStyles() {
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#22C55E"), QColor("#16A34A"));
    const QString borderInactive = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();
    for (int i = 0; i < m_modeCards.size(); ++i) {
        const bool active = (i == m_mode);
        const QString bg = active
            ? (t.isDark ? "rgba(34, 197, 94, 0.14)" : "rgba(34, 197, 94, 0.08)")
            : t.panel.name();
        m_modeCards[i]->setStyleSheet(QString(
            "QFrame#SplitModeCard { background: %1; border: %2 solid %3; border-radius: 16px; }"
            "QFrame#SplitModeCard:hover { border-color: #22C55E; }"
            "QLabel#SplitCardTitle { color: %4; font-size: 13.5px; font-weight: 700; background: transparent; }"
        ).arg(bg, active ? "1.6px" : "1px", active ? "#22C55E" : borderInactive, t.textPrimary.name()));
    }
}

void SplitPdfWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // Split PDF = #22C55E -> #16A34A green
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#22C55E"), QColor("#16A34A"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();

    setStyleSheet(buildToolScreenQss("SplitToolScreen", t) + QString(
        "QFrame#SplitPreviewCard { background: %1; border: 1px solid %2; border-radius: 14px; }"
    ).arg(t.inputBg.name(), borderCss));

    m_header->applyTokens(t);
    m_browseOutBtn->setIcon(Icons::get(IconId::FolderOpen, t.textPrimary, 16));
    refreshModeCardStyles();
}

void SplitPdfWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void SplitPdfWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            loadSourcePdf(u.toLocalFile());
            return;
        }
    }
}

void SplitPdfWidget::updateOutputPreview() {
    if (m_mode == 0) {
        m_splitBtn->setText("Extract pages…");
        m_outputHint->setText("You will be prompted to choose the exact filename and location.");
    } else if (m_mode == 1) {
        m_splitBtn->setText("Split into separate PDFs");
        m_outputHint->setText("Each range creates <prefix>_part01.pdf, <prefix>_part02.pdf, …");
    } else {
        m_splitBtn->setText("Split every N pages");
        m_outputHint->setText("Creates sequential PDFs and asks before overwriting.");
    }

    if (m_sourcePath.isEmpty() || m_pageCount <= 0) {
        m_outputPreviewTitle->setText("Output preview");
        m_outputPreviewBody->setText("Choose a PDF to preview output files.");
        return;
    }

    const QString prefix = m_prefixEdit->text().trimmed().isEmpty()
        ? QFileInfo(m_sourcePath).completeBaseName()
        : m_prefixEdit->text().trimmed();

    if (m_mode == 0) {
        const QString txt = m_extractRangeEdit->text().trimmed();
        if (txt.isEmpty()) {
            m_outputPreviewTitle->setText("1 output PDF");
            m_outputPreviewBody->setText("Enter page numbers like 1-3, 5, 8-10.");
            return;
        }
        auto res = PageRangeParser::parsePageList(txt, m_pageCount);
        if (res.isErr()) {
            m_outputPreviewTitle->setText("Check page range");
            m_outputPreviewBody->setText(res.error().message);
        } else {
            m_outputPreviewTitle->setText(QString("1 PDF · %1 page%2").arg(res.value().size()).arg(res.value().size() == 1 ? "" : "s"));
            m_outputPreviewBody->setText(QString("%1_extracted.pdf").arg(prefix));
        }
        return;
    }

    QVector<PageRange> ranges;
    if (m_mode == 1) {
        const QString txt = m_groupRangeEdit->text().trimmed();
        if (txt.isEmpty()) {
            m_outputPreviewTitle->setText("Output preview");
            m_outputPreviewBody->setText("Enter range groups like 1-3, 4-6, 7-10.");
            return;
        }
        auto res = PageRangeParser::parseRanges(txt, m_pageCount);
        if (res.isErr()) {
            m_outputPreviewTitle->setText("Check range groups");
            m_outputPreviewBody->setText(res.error().message);
            return;
        }
        ranges = std::move(res).value();
    } else {
        ranges = PageRangeParser::splitEveryN(m_pageCount, m_everyNSpin->value());
    }

    QStringList parts;
    const int previewCap = std::min(6, static_cast<int>(ranges.size()));
    for (int i = 0; i < previewCap; ++i) {
        parts.append(QString("%1_part%2.pdf (pp. %3–%4)")
                         .arg(prefix)
                         .arg(i + 1, 2, 10, QChar('0'))
                         .arg(ranges[i].startZeroBased + 1)
                         .arg(ranges[i].endZeroBased + 1));
    }
    if (ranges.size() > previewCap) {
        parts.append(QString("… +%1 more file(s)").arg(ranges.size() - previewCap));
    }
    m_outputPreviewTitle->setText(QString("%1 PDF file%2 will be created").arg(ranges.size()).arg(ranges.size() == 1 ? "" : "s"));
    m_outputPreviewBody->setText(parts.join("  ·  "));
}

void SplitPdfWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF to Split", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
}

void SplitPdfWidget::loadSourcePdf(const QString& rawPath) {
    if (rawPath.isEmpty()) return;
    const QString path = m_resolvePdfFn ? m_resolvePdfFn(rawPath) : rawPath;
    if (path.isEmpty()) return;

    QpdfEngine qpdf;
    const auto pcRes = qpdf.getPageCount(path);
    if (pcRes.isErr()) {
        emit notifyRequested(QString("Could not open PDF: %1").arg(pcRes.error().message), 3);
        return;
    }

    m_sourcePath = path;
    m_pageCount = pcRes.value();
    const QFileInfo fi(path);
    m_header->setFileChip(QString("%1 · %2 page%3")
                              .arg(fi.fileName())
                              .arg(m_pageCount)
                              .arg(m_pageCount == 1 ? "" : "s"));
    m_prefixEdit->setText(fi.completeBaseName());
    updateOutputPreview();

    if (m_previewLabel->pixmap(Qt::ReturnByValue).isNull()) {
        m_previewLabel->setText("Loading preview…");
    }

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, 0, 0.55, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, img = std::move(img)]() {
                if (m_sourcePath != path) return;
                const QSize box = m_previewLabel->size().boundedTo(QSize(268, 420)).expandedTo(QSize(180, 240));
                m_previewLabel->setText({});
                m_previewLabel->setPixmap(QPixmap::fromImage(img).scaled(
                    box, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }, Qt::QueuedConnection);
        }
    });
}

void SplitPdfWidget::runSplit() {
    if (m_sourcePath.isEmpty() || m_pageCount <= 0) {
        emit notifyRequested("Choose a PDF file first.", 2);
        return;
    }

    const QString baseName = QFileInfo(m_sourcePath).completeBaseName();
    struct JobItem { QVector<PageSpec> pages; QString outPath; };
    QVector<JobItem> jobs;

    if (m_mode == 0) {
        auto listRes = PageRangeParser::parsePageList(m_extractRangeEdit->text(), m_pageCount);
        if (listRes.isErr()) {
            emit notifyRequested(listRes.error().message, 2);
            return;
        }
        const QString defaultFile = m_settings->defaultOutputFolder() + "/" + baseName + "_extracted.pdf";
        QString savePath = QFileDialog::getSaveFileName(
            this, "Save Extracted PDF As", defaultFile, "PDF Files (*.pdf)");
        if (savePath.isEmpty()) return;
        if (!savePath.endsWith(".pdf", Qt::CaseInsensitive)) savePath += ".pdf";

        if (m_isFileOpenFn && m_isFileOpenFn(savePath)) {
            emit notifyRequested(
                QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                    .arg(QFileInfo(savePath).fileName()),
                2);
            return;
        }

        QVector<PageSpec> specs;
        for (int p : listRes.value()) specs.append(PageSpec{p, 0});
        jobs.append(JobItem{specs, savePath});
    } else {
        const QString outDir = m_outputDirEdit->text().trimmed();
        if (outDir.isEmpty() || !QDir(outDir).exists()) {
            emit notifyRequested("Choose a valid existing output folder.", 2);
            return;
        }
        const QString prefix = m_prefixEdit->text().trimmed().isEmpty()
            ? baseName
            : m_prefixEdit->text().trimmed();

        QVector<PageRange> ranges;
        if (m_mode == 1) {
            auto rangesRes = PageRangeParser::parseRanges(m_groupRangeEdit->text(), m_pageCount);
            if (rangesRes.isErr()) {
                emit notifyRequested(rangesRes.error().message, 2);
                return;
            }
            ranges = std::move(rangesRes).value();
        } else {
            ranges = PageRangeParser::splitEveryN(m_pageCount, m_everyNSpin->value());
        }

        int idx = 1;
        QStringList existingFiles;
        for (const PageRange& r : ranges) {
            QVector<PageSpec> specs;
            for (int p = r.startZeroBased; p <= r.endZeroBased; ++p) specs.append(PageSpec{p, 0});
            const QString outPath = QDir(outDir).filePath(
                QString("%1_part%2.pdf").arg(prefix).arg(idx++, 2, 10, QChar('0')));
            if (m_isFileOpenFn && m_isFileOpenFn(outPath)) {
                emit notifyRequested(
                    QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or change the filename prefix.")
                        .arg(QFileInfo(outPath).fileName()),
                    2);
                return;
            }
            if (QFile::exists(outPath)) {
                existingFiles.append(QFileInfo(outPath).fileName());
            }
            jobs.append(JobItem{specs, outPath});
        }

        if (!existingFiles.isEmpty()) {
            const auto ans = QMessageBox::question(
                this,
                "Overwrite Existing Files?",
                QString("These file(s) already exist in the output folder:\n%1\n\nOverwrite them? (Choose No to change the filename prefix.)")
                    .arg(existingFiles.join(", ")),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No);
            if (ans != QMessageBox::Yes) {
                return;
            }
        }
    }

    m_splitBtn->setEnabled(false);
    m_progressBar->setValue(0);
    m_progressBar->show();

    const QString src = m_sourcePath;
    (void)QtConcurrent::run([this, src, jobs]() {
        QpdfEngine qpdf;
        const int total = static_cast<int>(jobs.size());
        QString firstOut;
        for (int i = 0; i < total; ++i) {
            const auto res = qpdf.extractPages(src, jobs[i].pages, jobs[i].outPath);
            if (res.isErr()) {
                QMetaObject::invokeMethod(this, [this, msg = res.error().message]() {
                    m_splitBtn->setEnabled(true);
                    m_progressBar->hide();
                    emit notifyRequested(QString("Split failed: %1").arg(msg), 3);
                }, Qt::QueuedConnection);
                return;
            }
            if (firstOut.isEmpty()) firstOut = jobs[i].outPath;
            const int pct = ((i + 1) * 100) / total;
            QMetaObject::invokeMethod(this, [this, pct]() { m_progressBar->setValue(pct); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(this, [this, total, firstOut]() {
            m_splitBtn->setEnabled(true);
            m_progressBar->hide();
            emit notifyRequested(QString("Created %1 PDF file(s).").arg(total), 1);
            if (total == 1 && !firstOut.isEmpty()) {
                emit openGeneratedPdfRequested(firstOut);
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
