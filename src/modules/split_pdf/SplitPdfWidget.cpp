#include "modules/split_pdf/SplitPdfWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMetaObject>
#include <QPixmap>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

SplitPdfWidget::SplitPdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* header = new QWidget(this);
    header->setObjectName("Toolbar");
    header->setFixedHeight(52);
    auto* hl = new QHBoxLayout(header);
    hl->setContentsMargins(12, 6, 16, 6);
    hl->setSpacing(8);

    m_backBtn = new QPushButton("  Tools", header);
    m_backBtn->setObjectName("ToolbarChip");
    m_backBtn->setIconSize(QSize(16, 16));
    m_backBtn->setCursor(Qt::PointingHandCursor);

    auto* title = new QLabel("Split PDF", header);
    title->setObjectName("SectionTitle");

    m_chooseBtn = new QPushButton("  Choose PDF", header);
    m_chooseBtn->setObjectName("PrimaryButton");
    m_chooseBtn->setIconSize(QSize(15, 15));
    m_chooseBtn->setCursor(Qt::PointingHandCursor);

    hl->addWidget(m_backBtn);
    hl->addWidget(title);
    hl->addStretch(1);
    hl->addWidget(m_chooseBtn);
    root->addWidget(header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 24, 24, 24);
    body->setSpacing(20);

    // Left config card
    auto* cfgCard = new QFrame(this);
    cfgCard->setObjectName("Card");
    auto* cl = new QVBoxLayout(cfgCard);
    cl->setContentsMargins(24, 22, 24, 22);
    cl->setSpacing(14);

    m_fileLabel = new QLabel("No PDF selected — click \"Choose PDF\" to begin.", cfgCard);
    m_fileLabel->setObjectName("SectionTitle");
    m_fileLabel->setWordWrap(true);
    cl->addWidget(m_fileLabel);

    auto* modeHeading = new QLabel("SPLIT MODE", cfgCard);
    modeHeading->setObjectName("SecondaryText");
    modeHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.7px; margin-top: 4px;");
    cl->addWidget(modeHeading);

    m_extractRadio = new QRadioButton("Extract selected pages into one PDF  (asks for filename)", cfgCard);
    m_byRangeRadio = new QRadioButton("Split into separate PDFs per range group", cfgCard);
    m_everyNRadio = new QRadioButton("Split every N pages", cfgCard);
    m_extractRadio->setChecked(true);

    cl->addWidget(m_extractRadio);
    cl->addWidget(m_byRangeRadio);

    auto* rangeRow = new QHBoxLayout();
    rangeRow->setContentsMargins(26, 0, 0, 0);
    rangeRow->setSpacing(10);
    auto* rangeLbl = new QLabel("Pages:", cfgCard);
    rangeLbl->setObjectName("SecondaryText");
    m_rangeEdit = new QLineEdit(cfgCard);
    m_rangeEdit->setPlaceholderText("Example: 1-3, 5, 8-10");
    rangeRow->addWidget(rangeLbl);
    rangeRow->addWidget(m_rangeEdit, 1);
    cl->addLayout(rangeRow);

    auto* nRow = new QHBoxLayout();
    nRow->setSpacing(12);
    nRow->addWidget(m_everyNRadio);
    m_everyNSpin = new QSpinBox(cfgCard);
    m_everyNSpin->setRange(1, 10000);
    m_everyNSpin->setValue(1);
    m_everyNSpin->setMinimumWidth(116);
    m_everyNSpin->setSuffix(" page(s)");
    nRow->addWidget(m_everyNSpin);
    nRow->addStretch(1);
    cl->addLayout(nRow);

    // Multi-file output settings (shown for Split by Range / Split every N)
    m_multiOutPanel = new QWidget(cfgCard);
    m_multiOutPanel->setStyleSheet("background: transparent;");
    auto* ml = new QVBoxLayout(m_multiOutPanel);
    ml->setContentsMargins(0, 8, 0, 0);
    ml->setSpacing(10);

    auto* outHeading = new QLabel("OUTPUT NAMING & FOLDER", m_multiOutPanel);
    outHeading->setObjectName("SecondaryText");
    outHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.7px;");
    ml->addWidget(outHeading);

    auto* prefixRow = new QHBoxLayout();
    prefixRow->setSpacing(10);
    auto* pfxLbl = new QLabel("Filename prefix:", m_multiOutPanel);
    pfxLbl->setFixedWidth(104);
    m_prefixEdit = new QLineEdit(m_multiOutPanel);
    m_prefixEdit->setPlaceholderText("e.g. report  →  report_part01.pdf, report_part02.pdf");
    prefixRow->addWidget(pfxLbl);
    prefixRow->addWidget(m_prefixEdit, 1);
    ml->addLayout(prefixRow);

    auto* outRow = new QHBoxLayout();
    outRow->setSpacing(10);
    auto* dirLbl = new QLabel("Output folder:", m_multiOutPanel);
    dirLbl->setFixedWidth(104);
    m_outputDirEdit = new QLineEdit(m_settings->defaultOutputFolder(), m_multiOutPanel);
    m_browseOutBtn = new QPushButton("Browse…", m_multiOutPanel);
    m_browseOutBtn->setObjectName("SecondaryButton");
    m_browseOutBtn->setMinimumWidth(96);
    m_browseOutBtn->setCursor(Qt::PointingHandCursor);
    outRow->addWidget(dirLbl);
    outRow->addWidget(m_outputDirEdit, 1);
    outRow->addWidget(m_browseOutBtn);
    ml->addLayout(outRow);

    cl->addWidget(m_multiOutPanel);

    m_outputHint = new QLabel("", cfgCard);
    m_outputHint->setObjectName("SecondaryText");
    m_outputHint->setStyleSheet("font-size: 12px;");
    m_outputHint->setWordWrap(true);
    cl->addWidget(m_outputHint);

    cl->addStretch(1);

    m_progressBar = new QProgressBar(cfgCard);
    m_progressBar->setRange(0, 100);
    m_progressBar->hide();
    cl->addWidget(m_progressBar);

    m_splitBtn = new QPushButton("Extract Pages…", cfgCard);
    m_splitBtn->setObjectName("PrimaryButton");
    m_splitBtn->setMinimumHeight(42);
    m_splitBtn->setCursor(Qt::PointingHandCursor);
    cl->addWidget(m_splitBtn);

    body->addWidget(cfgCard, 3);

    // Right preview card
    auto* prevCard = new QFrame(this);
    prevCard->setObjectName("Card");
    prevCard->setMinimumWidth(180);
    prevCard->setMaximumWidth(300);
    auto* pl = new QVBoxLayout(prevCard);
    pl->setContentsMargins(18, 18, 18, 18);
    pl->setSpacing(10);
    auto* pt = new QLabel("First Page Preview", prevCard);
    pt->setObjectName("SectionTitle");
    m_previewLabel = new QLabel("Select a PDF to preview.", prevCard);
    m_previewLabel->setObjectName("SecondaryText");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    pl->addWidget(pt);
    pl->addWidget(m_previewLabel, 1);
    body->addWidget(prevCard);

    root->addLayout(body, 1);

    connect(m_backBtn, &QPushButton::clicked, this, &SplitPdfWidget::backRequested);
    connect(m_chooseBtn, &QPushButton::clicked, this, &SplitPdfWidget::chooseSourcePdf);
    connect(m_extractRadio, &QRadioButton::toggled, this, &SplitPdfWidget::updateModeUi);
    connect(m_byRangeRadio, &QRadioButton::toggled, this, &SplitPdfWidget::updateModeUi);
    connect(m_everyNRadio, &QRadioButton::toggled, this, &SplitPdfWidget::updateModeUi);
    connect(m_browseOutBtn, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, "Choose Output Folder", m_outputDirEdit->text());
        if (!dir.isEmpty()) m_outputDirEdit->setText(dir);
    });
    connect(m_splitBtn, &QPushButton::clicked, this, &SplitPdfWidget::runSplit);

    updateModeUi();
    applyTheme(m_settings->theme());
}

void SplitPdfWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void SplitPdfWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void SplitPdfWidget::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_chooseBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 15));
}

void SplitPdfWidget::updateModeUi() {
    const bool isExtract = m_extractRadio->isChecked();
    const bool isEveryN = m_everyNRadio->isChecked();

    m_rangeEdit->setEnabled(!isEveryN);
    m_everyNSpin->setEnabled(isEveryN);
    m_multiOutPanel->setVisible(!isExtract);

    if (isExtract) {
        m_splitBtn->setText("Extract Pages (Save As…)");
        m_outputHint->setText("You will be prompted to choose the exact filename and location for the extracted PDF.");
    } else if (m_byRangeRadio->isChecked()) {
        m_splitBtn->setText("Split Into Separate PDFs");
        m_outputHint->setText("Each comma-separated range creates its own PDF named <prefix>_part01.pdf, <prefix>_part02.pdf, …");
    } else {
        m_splitBtn->setText("Split Every N Pages");
        m_outputHint->setText("Creates sequential PDFs named <prefix>_part01.pdf, <prefix>_part02.pdf, … and asks before overwriting.");
    }
}

void SplitPdfWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF to Split", {}, "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    loadSourcePdf(path);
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
    m_fileLabel->setText(QString("%1  (%2 page%3)")
                             .arg(fi.fileName())
                             .arg(m_pageCount)
                             .arg(m_pageCount == 1 ? "" : "s"));
    m_prefixEdit->setText(fi.completeBaseName());
    m_previewLabel->setText("Loading preview…");

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, 0, 0.45, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, img = std::move(img)]() {
                m_previewLabel->setText({});
                m_previewLabel->setPixmap(QPixmap::fromImage(img).scaled(
                    256, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation));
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

    if (m_extractRadio->isChecked()) {
        auto listRes = PageRangeParser::parsePageList(m_rangeEdit->text(), m_pageCount);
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
        if (m_byRangeRadio->isChecked()) {
            auto rangesRes = PageRangeParser::parseRanges(m_rangeEdit->text(), m_pageCount);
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
