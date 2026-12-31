#include "modules/compress_pdf/CompressPdfWidget.hpp"
#include "engines/pdf/PdfOptimizeEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

namespace {
QString formatBytes(qint64 bytes) {
    if (bytes <= 0) return QStringLiteral("—");
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QString("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}

class ClickableLevelCard : public QFrame {
public:
    ClickableLevelCard(const std::function<void()>& onClick, QWidget* parent = nullptr)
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

CompressPdfWidget::CompressPdfWidget(DocumentManager* docManager,
                                     SettingsService* settings,
                                     QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("CompressToolScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_header = new ToolHeaderBar("Compress PDF", IconId::ChevronDown, "Change file", this);
    root->addWidget(m_header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 12, 24, 24);
    body->setSpacing(24);

    // Center column: preview + real size comparison card
    auto* centerCol = new QVBoxLayout();
    centerCol->setSpacing(18);

    m_previewLabel = new QLabel("Choose or drop a PDF to inspect and compress.", this);
    m_previewLabel->setObjectName("ToolFieldLabel");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setWordWrap(true);
    m_previewLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    centerCol->addWidget(m_previewLabel, 1);

    // Real Before -> After comparison card (never fake mockup numbers)
    auto* compRow = new QHBoxLayout();
    compRow->addStretch(1);
    m_compareCard = new QFrame(this);
    m_compareCard->setObjectName("CompressCompareCard");
    m_compareCard->setMinimumWidth(420);
    m_compareCard->setMaximumWidth(560);
    auto* ccl = new QVBoxLayout(m_compareCard);
    ccl->setContentsMargins(20, 14, 20, 14);
    ccl->setSpacing(10);

    auto* valsRow = new QHBoxLayout();
    valsRow->setSpacing(16);

    auto* origCol = new QVBoxLayout();
    origCol->setSpacing(1);
    auto* origCap = new QLabel("Original", m_compareCard);
    origCap->setObjectName("ToolFieldLabel");
    m_origSizeVal = new QLabel("—", m_compareCard);
    m_origSizeVal->setObjectName("CompOrigVal");
    origCol->addWidget(origCap);
    origCol->addWidget(m_origSizeVal);

    auto* arrowLbl = new QLabel("→", m_compareCard);
    arrowLbl->setObjectName("CompArrow");
    arrowLbl->setAlignment(Qt::AlignCenter);

    auto* newCol = new QVBoxLayout();
    newCol->setSpacing(1);
    m_newSizeCap = new QLabel("Compressed", m_compareCard);
    m_newSizeCap->setObjectName("ToolFieldLabel");
    m_newSizeVal = new QLabel("—", m_compareCard);
    m_newSizeVal->setObjectName("CompNewVal");
    newCol->addWidget(m_newSizeCap);
    newCol->addWidget(m_newSizeVal);

    m_savingsBadge = new QLabel("Run to measure", m_compareCard);
    m_savingsBadge->setObjectName("CompSavingsBadge");
    m_savingsBadge->setAlignment(Qt::AlignCenter);

    valsRow->addLayout(origCol);
    valsRow->addWidget(arrowLbl);
    valsRow->addLayout(newCol);
    valsRow->addStretch(1);
    valsRow->addWidget(m_savingsBadge, 0, Qt::AlignVCenter);
    ccl->addLayout(valsRow);

    m_ratioBar = new QProgressBar(m_compareCard);
    m_ratioBar->setObjectName("CompRatioBar");
    m_ratioBar->setRange(0, 100);
    m_ratioBar->setValue(0);
    m_ratioBar->setTextVisible(false);
    m_ratioBar->setFixedHeight(6);
    ccl->addWidget(m_ratioBar);

    compRow->addWidget(m_compareCard, 1);
    compRow->addStretch(1);
    centerCol->addLayout(compRow);
    body->addLayout(centerCol, 1);

    // Right glass settings panel (fixed width prevents shake)
    m_rightPanel = new QFrame(this);
    m_rightPanel->setObjectName("ToolGlassPanel");
    m_rightPanel->setFixedWidth(340);
    m_rightPanel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    auto* rl = new QVBoxLayout(m_rightPanel);
    rl->setContentsMargins(20, 20, 20, 20);
    rl->setSpacing(12);

    auto* lvlHeading = new QLabel("Compression level", m_rightPanel);
    lvlHeading->setObjectName("CompHeading");
    rl->addWidget(lvlHeading);

    struct LevelSpec {
        QString title;
        QString sub;
        QString badge;
    };
    const LevelSpec specs[3] = {
        {"High quality", "Lossless stream & object compression", "Lossless"},
        {"Balanced · recommended", "Downsamples large images", "~78% q"},
        {"Smallest size", "Strong image compression", "~55% q"},
    };

    for (int i = 0; i < 3; ++i) {
        auto* card = new ClickableLevelCard([this, i] { selectLevel(i); }, m_rightPanel);
        card->setObjectName("CompLevelCard");
        auto* cl = new QHBoxLayout(card);
        cl->setContentsMargins(14, 14, 14, 14);
        cl->setSpacing(10);

        auto* textCol = new QVBoxLayout();
        textCol->setSpacing(3);
        auto* t = new QLabel(specs[i].title, card);
        t->setObjectName("CompCardTitle");
        auto* s = new QLabel(specs[i].sub, card);
        s->setObjectName("ToolFieldLabel");
        textCol->addWidget(t);
        textCol->addWidget(s);

        auto* badge = new QLabel(specs[i].badge, card);
        badge->setObjectName("CompCardBadge");
        badge->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

        cl->addLayout(textCol, 1);
        cl->addWidget(badge);

        rl->addWidget(card);
        m_levelCards.append(card);
        m_levelBadges.append(badge);
    }

    auto* note = new QLabel(
        "Original files are never overwritten. Images are only replaced when the compressed stream is strictly smaller.",
        m_rightPanel);
    note->setObjectName("ToolFieldLabel");
    note->setWordWrap(true);
    rl->addWidget(note);

    rl->addStretch(1);

    m_progressBar = new QProgressBar(m_rightPanel);
    m_progressBar->setRange(0, 100);
    m_progressBar->hide();
    rl->addWidget(m_progressBar);

    m_compressBtn = new QPushButton("Compress PDF", m_rightPanel);
    m_compressBtn->setObjectName("ToolPrimaryBtn");
    m_compressBtn->setCursor(Qt::PointingHandCursor);
    rl->addWidget(m_compressBtn);

    m_cancelBtn = new QPushButton("Cancel", m_rightPanel);
    m_cancelBtn->setObjectName("ToolGhostBtn");
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    m_cancelBtn->hide();
    rl->addWidget(m_cancelBtn);

    m_openResultBtn = new QPushButton("Open in Reader", m_rightPanel);
    m_openResultBtn->setObjectName("ToolGhostBtn");
    m_openResultBtn->setCursor(Qt::PointingHandCursor);
    m_openResultBtn->hide();
    rl->addWidget(m_openResultBtn);

    body->addWidget(m_rightPanel);
    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &CompressPdfWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, &CompressPdfWidget::chooseSourcePdf);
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

void CompressPdfWidget::selectLevel(int levelIndex) {
    m_selectedLevel = std::clamp(levelIndex, 0, 2);
    refreshLevelCardStyles();
}

void CompressPdfWidget::refreshLevelCardStyles() {
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#12B76A"), QColor("#059669"));
    const QString borderInactive = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();
    for (int i = 0; i < m_levelCards.size(); ++i) {
        const bool active = (i == m_selectedLevel);
        const QString bg = active
            ? (t.isDark ? "rgba(18, 183, 106, 0.14)" : "rgba(18, 183, 106, 0.10)")
            : t.inputBg.name();
        m_levelCards[i]->setStyleSheet(QString(
            "QFrame#CompLevelCard { background: %1; border: %2 solid %3; border-radius: 14px; }"
            "QFrame#CompLevelCard:hover { border-color: #12B76A; }"
            "QLabel#CompCardTitle { color: %4; font-size: 13px; font-weight: 700; background: transparent; }"
        ).arg(bg, active ? "1.6px" : "1px", active ? "#12B76A" : borderInactive, t.textPrimary.name()));

        m_levelBadges[i]->setStyleSheet(QString(
            "color: %1; font-size: 12px; font-weight: 700; background: transparent;"
        ).arg(active ? "#12B76A" : t.textSecondary.name()));
    }
}

void CompressPdfWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // Compress PDF = #12B76A -> #059669 emerald green
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#12B76A"), QColor("#059669"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();

    setStyleSheet(buildToolScreenQss("CompressToolScreen", t) + QString(
        "QLabel#CompHeading { color: %1; font-size: 13.5px; font-weight: 700; background: transparent; }"
        "QFrame#CompressCompareCard { background: %2; border: 1px solid %3; border-radius: 16px; }"
        "QLabel#CompOrigVal { color: %1; font-size: 18px; font-weight: 700; background: transparent; }"
        "QLabel#CompNewVal { color: #12B76A; font-size: 18px; font-weight: 700; background: transparent; }"
        "QLabel#CompArrow { color: %4; font-size: 18px; background: transparent; }"
        "QLabel#CompSavingsBadge {"
        "  background: rgba(18, 183, 106, 0.16); color: #12B76A; border-radius: 12px;"
        "  padding: 5px 12px; font-size: 12px; font-weight: 700;"
        "}"
        "QProgressBar#CompRatioBar { background: rgba(255,255,255,0.10); border: none; border-radius: 3px; }"
        "QProgressBar#CompRatioBar::chunk { background: #12B76A; border-radius: 3px; }"
    ).arg(t.textPrimary.name(), t.panel.name(), borderCss, t.textSecondary.name()));

    m_header->applyTokens(t);
    refreshLevelCardStyles();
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
    m_openResultBtn->hide();
    m_header->setFileChip(QString("%1 · %2 page%3")
                              .arg(QFileInfo(path).fileName())
                              .arg(m_pageCount)
                              .arg(m_pageCount == 1 ? "" : "s"));

    m_origSizeVal->setText(formatBytes(m_sourceBytes));
    m_newSizeCap->setText("Compressed");
    m_newSizeVal->setText("—");
    m_savingsBadge->setText("Run to measure");
    m_ratioBar->setValue(0);

    if (m_previewLabel->pixmap(Qt::ReturnByValue).isNull()) {
        m_previewLabel->setText("Loading preview…");
    }

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, 0, 0.75, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, img = std::move(img)]() {
                if (m_sourcePath != path) return;
                const QSize box = m_previewLabel->size().boundedTo(QSize(560, 520)).expandedTo(QSize(220, 280));
                m_previewLabel->setText({});
                m_previewLabel->setPixmap(QPixmap::fromImage(img).scaled(
                    box, Qt::KeepAspectRatio, Qt::SmoothTransformation));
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
    if (m_selectedLevel == 0) level = CompressionLevel::HighQuality;
    else if (m_selectedLevel == 2) level = CompressionLevel::Smallest;

    m_cancelFlag.store(false, std::memory_order_relaxed);
    m_compressBtn->setEnabled(false);
    m_openResultBtn->hide();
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
            m_origSizeVal->setText(formatBytes(r.originalBytes));
            m_newSizeVal->setText(formatBytes(r.outputBytes));

            if (r.alreadyCompact) {
                m_savingsBadge->setText("Already compact");
                m_ratioBar->setValue(100);
                emit notifyRequested("Saved — PDF was already compact.", 1);
            } else {
                const double pct = (r.originalBytes > 0)
                    ? (100.0 * static_cast<double>(r.originalBytes - r.outputBytes) / static_cast<double>(r.originalBytes))
                    : 0.0;
                const int ratio = (r.originalBytes > 0)
                    ? std::clamp(qRound(100.0 * static_cast<double>(r.outputBytes) / static_cast<double>(r.originalBytes)), 0, 100)
                    : 100;
                m_savingsBadge->setText(QString("%1% smaller").arg(QString::number(pct, 'f', 1)));
                m_ratioBar->setValue(ratio);
                emit notifyRequested(
                    QString("Compressed PDF saved — reduced by %1%!").arg(QString::number(pct, 'f', 1)), 1);
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
