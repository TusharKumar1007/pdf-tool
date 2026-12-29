#include "modules/compress_pdf/CompressPdfWidget.hpp"
#include "engines/pdf/PdfOptimizeEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QMimeData>
#include <QPixmap>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

namespace {
QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QString("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}
} // namespace

CompressPdfWidget::CompressPdfWidget(DocumentManager* docManager,
                                     SettingsService* settings,
                                     QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* header = new QWidget(this);
    header->setObjectName("Toolbar");
    header->setFixedHeight(52);
    auto* hl = new QHBoxLayout(header);
    hl->setContentsMargins(14, 6, 14, 6);
    hl->setSpacing(10);

    m_backBtn = new QPushButton(" Tools", header);
    m_backBtn->setObjectName("ToolbarChip");
    m_backBtn->setIconSize(QSize(16, 16));
    m_backBtn->setCursor(Qt::PointingHandCursor);

    auto* title = new QLabel("Compress PDF", header);
    title->setObjectName("SectionTitle");
    title->setStyleSheet("font-size: 16px; font-weight: 600;");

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
    body->setContentsMargins(24, 20, 24, 20);
    body->setSpacing(20);

    auto* cfgCard = new QFrame(this);
    cfgCard->setObjectName("Card");
    auto* cl = new QVBoxLayout(cfgCard);
    cl->setContentsMargins(24, 22, 24, 22);
    cl->setSpacing(14);

    m_fileLabel = new QLabel("No PDF selected — click \"Choose PDF\" or drop a PDF here.", cfgCard);
    m_fileLabel->setObjectName("SectionTitle");
    m_fileLabel->setWordWrap(true);
    cl->addWidget(m_fileLabel);

    auto* modeHeading = new QLabel("COMPRESSION PROFILE", cfgCard);
    modeHeading->setObjectName("SecondaryText");
    modeHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.6px;");
    cl->addWidget(modeHeading);

    m_highQualityRadio = new QRadioButton("High Quality  (lossless stream & object compression only)", cfgCard);
    m_balancedRadio = new QRadioButton("Balanced — Recommended  (downsamples very large images, ~78% quality)", cfgCard);
    m_smallestRadio = new QRadioButton("Smallest Size  (strong image compression, ~55% quality)", cfgCard);
    m_balancedRadio->setChecked(true);
    cl->addWidget(m_highQualityRadio);
    cl->addWidget(m_balancedRadio);
    cl->addWidget(m_smallestRadio);

    auto* note = new QLabel(
        "Original files are never overwritten. Embedded images are only replaced when the compressed stream is strictly smaller.",
        cfgCard);
    note->setObjectName("SecondaryText");
    note->setWordWrap(true);
    note->setStyleSheet("font-size: 12px;");
    cl->addWidget(note);

    m_resultLabel = new QLabel(cfgCard);
    m_resultLabel->setWordWrap(true);
    m_resultLabel->setStyleSheet("font-size: 13px; font-weight: 600; padding: 10px 14px; border-radius: 8px;");
    m_resultLabel->hide();
    cl->addWidget(m_resultLabel);

    cl->addStretch(1);

    m_progressBar = new QProgressBar(cfgCard);
    m_progressBar->setRange(0, 100);
    m_progressBar->hide();
    cl->addWidget(m_progressBar);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    m_compressBtn = new QPushButton("Compress PDF (Save As…)", cfgCard);
    m_compressBtn->setObjectName("PrimaryButton");
    m_compressBtn->setMinimumHeight(40);
    m_compressBtn->setCursor(Qt::PointingHandCursor);

    m_cancelBtn = new QPushButton("Cancel", cfgCard);
    m_cancelBtn->setObjectName("SecondaryButton");
    m_cancelBtn->setMinimumHeight(40);
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    m_cancelBtn->hide();

    m_openResultBtn = new QPushButton("Open in Reader", cfgCard);
    m_openResultBtn->setObjectName("SecondaryButton");
    m_openResultBtn->setMinimumHeight(40);
    m_openResultBtn->setCursor(Qt::PointingHandCursor);
    m_openResultBtn->hide();

    btnRow->addWidget(m_compressBtn, 1);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_openResultBtn);
    cl->addLayout(btnRow);

    body->addWidget(cfgCard, 3);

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

    connect(m_backBtn, &QPushButton::clicked, this, &CompressPdfWidget::backRequested);
    connect(m_chooseBtn, &QPushButton::clicked, this, &CompressPdfWidget::chooseSourcePdf);
    connect(m_compressBtn, &QPushButton::clicked, this, &CompressPdfWidget::runCompress);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this] {
        m_cancelFlag.store(true, std::memory_order_relaxed);
    });
    connect(m_openResultBtn, &QPushButton::clicked, this, [this] {
        if (!m_lastOutputPath.isEmpty()) {
            emit openGeneratedPdfRequested(m_lastOutputPath);
        }
    });

    applyTheme(m_settings->theme());
}

CompressPdfWidget::~CompressPdfWidget() {
    m_cancelFlag.store(true, std::memory_order_relaxed);
}

void CompressPdfWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void CompressPdfWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void CompressPdfWidget::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_chooseBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 15));
    m_resultLabel->setStyleSheet(
        QString("font-size: 13px; font-weight: 600; padding: 10px 14px; border-radius: 8px;"
                " background-color: %1; color: %2; border: 1px solid %3;")
            .arg(p.surfaceAltBg.name(), p.textPrimary.name(), p.border.name()));
}

void CompressPdfWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void CompressPdfWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            loadSourcePdf(u.toLocalFile());
            return;
        }
    }
}

void CompressPdfWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF to Compress", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
}

void CompressPdfWidget::loadSourcePdf(const QString& rawPath) {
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
    m_sourceBytes = QFileInfo(path).size();
    m_resultLabel->hide();
    m_openResultBtn->hide();
    m_fileLabel->setText(QString("%1  (%2 page%3  ·  %4)")
                             .arg(QFileInfo(path).fileName())
                             .arg(m_pageCount)
                             .arg(m_pageCount == 1 ? "" : "s")
                             .arg(formatBytes(m_sourceBytes)));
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
            QMetaObject::invokeMethod(this, [this, path, img = std::move(img)]() {
                if (m_sourcePath != path) return;
                m_previewLabel->setText({});
                m_previewLabel->setPixmap(QPixmap::fromImage(img).scaled(
                    240, 340, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }, Qt::QueuedConnection);
        }
    });
}

void CompressPdfWidget::runCompress() {
    if (m_sourcePath.isEmpty()) {
        emit notifyRequested("Please choose a PDF file first.", 2);
        return;
    }

    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    QString outPath = QFileDialog::getSaveFileName(
        this,
        "Save Compressed PDF As",
        m_settings->defaultOutputFolder() + "/" + base + "_compressed.pdf",
        "PDF Files (*.pdf)");
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

    if (m_isFileOpenFn && m_isFileOpenFn(outPath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                .arg(QFileInfo(outPath).fileName()),
            2);
        return;
    }

    CompressionLevel level = CompressionLevel::Balanced;
    if (m_highQualityRadio->isChecked()) level = CompressionLevel::HighQuality;
    else if (m_smallestRadio->isChecked()) level = CompressionLevel::Smallest;

    m_cancelFlag.store(false, std::memory_order_relaxed);
    m_compressBtn->setEnabled(false);
    m_chooseBtn->setEnabled(false);
    m_openResultBtn->hide();
    m_resultLabel->hide();
    m_cancelBtn->show();
    m_progressBar->setRange(0, 0);
    m_progressBar->show();

    const QString src = m_sourcePath;
    (void)QtConcurrent::run([this, src, outPath, level]() {
        auto onProgress = [this](int done, int total) {
            QMetaObject::invokeMethod(this, [this, done, total]() {
                if (total > 0) {
                    m_progressBar->setRange(0, total);
                    m_progressBar->setValue(done);
                }
            }, Qt::QueuedConnection);
        };

        const auto res = PdfOptimizeEngine::compressPdf(src, outPath, level, false, &m_cancelFlag, onProgress);

        QMetaObject::invokeMethod(this, [this, res, outPath]() {
            m_progressBar->hide();
            m_cancelBtn->hide();
            m_compressBtn->setEnabled(true);
            m_chooseBtn->setEnabled(true);

            if (res.isErr()) {
                emit notifyRequested(QString("Compression failed: %1").arg(res.error().message), 3);
                return;
            }
            const auto& r = res.value();
            if (r.cancelled) {
                emit notifyRequested("Compression cancelled.", 2);
                return;
            }

            m_lastOutputPath = outPath;
            m_openResultBtn->show();

            if (r.alreadyCompact) {
                m_resultLabel->setText(
                    QString("%1  →  %2  (This PDF is already compact.)")
                        .arg(formatBytes(r.originalBytes), formatBytes(r.outputBytes)));
                emit notifyRequested("Saved — PDF was already compact.", 1);
            } else {
                const double pct = (r.originalBytes > 0)
                    ? (100.0 * static_cast<double>(r.originalBytes - r.outputBytes) / static_cast<double>(r.originalBytes))
                    : 0.0;
                const QString imgInfo = (r.imagesCompressed > 0)
                    ? QString("  ·  %1 image(s) optimized").arg(r.imagesCompressed)
                    : QString();
                m_resultLabel->setText(
                    QString("%1  →  %2  ·  Saved %3%%4")
                        .arg(formatBytes(r.originalBytes), formatBytes(r.outputBytes))
                        .arg(QString::number(pct, 'f', 1))
                        .arg(imgInfo));
                emit notifyRequested(
                    QString("Compressed PDF saved — reduced by %1%!").arg(QString::number(pct, 'f', 1)), 1);
            }
            m_resultLabel->show();
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
