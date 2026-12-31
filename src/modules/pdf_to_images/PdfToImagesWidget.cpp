#include "modules/pdf_to_images/PdfToImagesWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/image/PdfImageExporter.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "ui/Icons.hpp"

#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

class PdfToImagesPreviewWidget : public QWidget {
public:
    explicit PdfToImagesPreviewWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(200, 260);
    }

    QImage image;
    QColor textColor = QColor("#94A3B8");
    int zoomPercent = 100;
    QSize baseViewportSize;

    QSize computeTargetSize() const {
        if (image.isNull() || baseViewportSize.width() <= 40 || baseViewportSize.height() <= 40) {
            return baseViewportSize.expandedTo(QSize(260, 320));
        }
        const QSize baseAvail = baseViewportSize - QSize(32, 32);
        const QSize baseFit = image.size().scaled(baseAvail, Qt::KeepAspectRatio);
        const QSize zoomed = baseFit * (zoomPercent / 100.0);
        return (zoomed + QSize(32, 32)).expandedTo(baseViewportSize);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        if (image.isNull()) {
            p.setPen(textColor);
            p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                       "Choose or drop a PDF to preview pages before exporting.");
            return;
        }

        const qreal dpr = devicePixelRatioF();
        const QSize baseAvail = (baseViewportSize.width() > 40 && baseViewportSize.height() > 40)
            ? (baseViewportSize - QSize(32, 32))
            : (size() - QSize(28, 28));
        const QSize availLogical = baseAvail * (zoomPercent / 100.0);
        if (availLogical.width() <= 0 || availLogical.height() <= 0) return;

        const QSize fitLogical = image.size().scaled(availLogical, Qt::KeepAspectRatio);
        const QRect imgRect((width() - fitLogical.width()) / 2,
                            (height() - fitLogical.height()) / 2,
                            fitLogical.width(),
                            fitLogical.height());

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 60));
        p.drawRoundedRect(imgRect.adjusted(-2, 4, 4, 6), 4, 4);

        QPixmap pm = QPixmap::fromImage(
            image.scaled(fitLogical * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pm.setDevicePixelRatio(dpr);
        p.drawPixmap(imgRect, pm);
    }
};

PdfToImagesWidget::PdfToImagesWidget(DocumentManager* docManager,
                                     SettingsService* settings,
                                     QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("PdfToImagesScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_header = new ToolHeaderBar("PDF to Images", IconId::Image, "Change file", this);
    root->addWidget(m_header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 12, 24, 24);
    body->setSpacing(24);

    // Center live preview column
    auto* prevCol = new QVBoxLayout();
    prevCol->setSpacing(12);
    m_previewScroll = new QScrollArea(this);
    m_previewScroll->setFrameShape(QFrame::NoFrame);
    m_previewScroll->setAlignment(Qt::AlignCenter);
    m_previewScroll->setWidgetResizable(false);
    m_previewScroll->setStyleSheet("QScrollArea { background: transparent; border: none; }"
                                   "QScrollArea > QWidget > QWidget { background: transparent; }");
    m_previewScroll->setFocusPolicy(Qt::StrongFocus);
    m_preview = new PdfToImagesPreviewWidget(m_previewScroll);
    m_previewScroll->setWidget(m_preview);
    m_previewScroll->installEventFilter(this);
    m_previewScroll->viewport()->installEventFilter(this);
    prevCol->addWidget(m_previewScroll, 1);

    auto* barRow = new QHBoxLayout();
    barRow->addStretch(1);
    m_previewBar = new ToolPreviewBar(this);
    m_previewBar->setPageState(1, 1);
    m_previewBar->setZoomPercent(100);
    barRow->addWidget(m_previewBar);
    barRow->addStretch(1);
    prevCol->addLayout(barRow);
    body->addLayout(prevCol, 1);

    // Right glass settings panel
    m_settingsPanel = new QFrame(this);
    m_settingsPanel->setObjectName("ToolGlassPanel");
    m_settingsPanel->setMinimumWidth(340);
    m_settingsPanel->setMaximumWidth(390);
    auto* spOuter = new QVBoxLayout(m_settingsPanel);
    spOuter->setContentsMargins(0, 0, 0, 0);
    spOuter->setSpacing(0);

    auto* scroll = new QScrollArea(m_settingsPanel);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* inner = new QWidget(scroll);
    inner->setObjectName("ToolScrollInner");
    auto* il = new QVBoxLayout(inner);
    il->setContentsMargins(20, 20, 20, 14);
    il->setSpacing(12);

    auto addFieldLabel = [](QVBoxLayout* lay, const QString& txt, QWidget* parent) {
        auto* l = new QLabel(txt, parent);
        l->setObjectName("ToolFieldLabel");
        lay->addWidget(l);
        return l;
    };

    m_modeSeg = new ToolSegmentedControl({"Render pages", "Extract originals"}, inner);
    il->addWidget(m_modeSeg);

    // Render options panel
    m_renderOptionsPanel = new QWidget(inner);
    m_renderOptionsPanel->setObjectName("ToolScrollInner");
    auto* rl = new QVBoxLayout(m_renderOptionsPanel);
    rl->setContentsMargins(0, 2, 0, 0);
    rl->setSpacing(10);

    addFieldLabel(rl, "Format", m_renderOptionsPanel);
    m_formatSeg = new ToolSegmentedControl({"PNG · lossless", "JPG"}, m_renderOptionsPanel);
    rl->addWidget(m_formatSeg);

    addFieldLabel(rl, "Resolution", m_renderOptionsPanel);
    m_dpiSeg = new ToolSegmentedControl({"96 DPI", "150 DPI", "300 DPI"}, m_renderOptionsPanel);
    m_dpiSeg->setCurrentIndex(1, false);
    rl->addWidget(m_dpiSeg);

    m_qualitySlider = new ToolValueSlider("JPG quality", 10, 100, 90, "%", m_renderOptionsPanel);
    rl->addWidget(m_qualitySlider);

    addFieldLabel(rl, "Pages", m_renderOptionsPanel);
    m_rangeEdit = new QLineEdit(m_renderOptionsPanel);
    m_rangeEdit->setObjectName("ToolInput");
    m_rangeEdit->setPlaceholderText("All pages (e.g. 1-3, 5, 8-10)");
    rl->addWidget(m_rangeEdit);

    auto* rangeHint = new QLabel("Leave blank to export all pages.", m_renderOptionsPanel);
    rangeHint->setObjectName("ToolFieldLabel");
    rangeHint->setStyleSheet("font-size: 11px;");
    rl->addWidget(rangeHint);

    il->addWidget(m_renderOptionsPanel);

    // File name prefix
    addFieldLabel(il, "File name prefix", inner);
    m_prefixEdit = new QLineEdit(inner);
    m_prefixEdit->setObjectName("ToolInput");
    m_prefixEdit->setPlaceholderText("output");
    il->addWidget(m_prefixEdit);

    // Output folder
    addFieldLabel(il, "Output folder", inner);
    auto* dirRow = new QHBoxLayout();
    dirRow->setSpacing(8);
    m_outputDirEdit = new QLineEdit(m_settings->defaultOutputFolder(), inner);
    m_outputDirEdit->setObjectName("ToolInput");
    m_browseOutBtn = new QPushButton(inner);
    m_browseOutBtn->setObjectName("ToolGhostBtn");
    m_browseOutBtn->setFixedSize(40, 40);
    m_browseOutBtn->setIconSize(QSize(16, 16));
    m_browseOutBtn->setToolTip("Choose output folder");
    m_browseOutBtn->setCursor(Qt::PointingHandCursor);
    m_browseOutBtn->setStyleSheet("padding: 0px; min-width: 40px; max-width: 40px;");
    dirRow->addWidget(m_outputDirEdit, 1);
    dirRow->addWidget(m_browseOutBtn);
    il->addLayout(dirRow);

    // Live summary box
    m_summaryCard = new QFrame(inner);
    m_summaryCard->setObjectName("ExportSummaryCard");
    auto* sl = new QVBoxLayout(m_summaryCard);
    sl->setContentsMargins(14, 12, 14, 12);
    sl->setSpacing(2);
    m_summaryTitle = new QLabel("Select a PDF to export", m_summaryCard);
    m_summaryTitle->setObjectName("ExportSummaryTitle");
    m_summaryDetail = new QLabel(m_summaryCard);
    m_summaryDetail->setObjectName("ExportSummaryDetail");
    m_summaryDetail->setWordWrap(true);
    sl->addWidget(m_summaryTitle);
    sl->addWidget(m_summaryDetail);
    il->addWidget(m_summaryCard);

    il->addStretch(1);
    scroll->setWidget(inner);
    spOuter->addWidget(scroll, 1);

    // Pinned footer
    auto* footer = new QWidget(m_settingsPanel);
    footer->setObjectName("ToolScrollInner");
    auto* fl = new QVBoxLayout(footer);
    fl->setContentsMargins(20, 10, 20, 20);
    fl->setSpacing(8);

    m_progressBar = new QProgressBar(footer);
    m_progressBar->setRange(0, 100);
    m_progressBar->hide();
    fl->addWidget(m_progressBar);

    m_exportBtn = new QPushButton("Export pages as PNG", footer);
    m_exportBtn->setObjectName("ToolPrimaryBtn");
    m_exportBtn->setCursor(Qt::PointingHandCursor);
    fl->addWidget(m_exportBtn);

    m_cancelBtn = new QPushButton("Cancel", footer);
    m_cancelBtn->setObjectName("ToolGhostBtn");
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    m_cancelBtn->hide();
    fl->addWidget(m_cancelBtn);

    m_openFolderBtn = new QPushButton("Open output folder", footer);
    m_openFolderBtn->setObjectName("ToolGhostBtn");
    m_openFolderBtn->setCursor(Qt::PointingHandCursor);
    m_openFolderBtn->hide();
    fl->addWidget(m_openFolderBtn);

    spOuter->addWidget(footer);
    body->addWidget(m_settingsPanel);
    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &PdfToImagesWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, &PdfToImagesWidget::chooseSourcePdf);
    connect(m_modeSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int) { updateModeUi(); });
    connect(m_formatSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int) { updateModeUi(); });
    connect(m_rangeEdit, &QLineEdit::textChanged, this, &PdfToImagesWidget::updateSummary);
    connect(m_prefixEdit, &QLineEdit::textChanged, this, &PdfToImagesWidget::updateSummary);

    connect(m_browseOutBtn, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, "Choose Output Folder", m_outputDirEdit->text());
        if (!dir.isEmpty()) m_outputDirEdit->setText(dir);
    });
    connect(m_exportBtn, &QPushButton::clicked, this, &PdfToImagesWidget::runExport);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this] {
        m_cancelFlag.store(true, std::memory_order_relaxed);
    });
    connect(m_openFolderBtn, &QPushButton::clicked, this, [this] {
        if (!m_lastOutputDir.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_lastOutputDir));
        }
    });

    connect(m_previewBar, &ToolPreviewBar::prevPageRequested, this, [this] {
        if (m_previewPage > 0) renderPreviewPage(m_previewPage - 1);
    });
    connect(m_previewBar, &ToolPreviewBar::nextPageRequested, this, [this] {
        if (m_previewPage + 1 < m_pageCount) renderPreviewPage(m_previewPage + 1);
    });
    connect(m_previewBar, &ToolPreviewBar::zoomOutRequested, this, [this] {
        setPreviewZoom(m_previewZoom - 15);
    });
    connect(m_previewBar, &ToolPreviewBar::zoomInRequested, this, [this] {
        setPreviewZoom(m_previewZoom + 15);
    });

    updateModeUi();
    applyTheme(m_settings->theme());
}

PdfToImagesWidget::~PdfToImagesWidget() {
    m_cancelFlag.store(true, std::memory_order_relaxed);
}

void PdfToImagesWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void PdfToImagesWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void PdfToImagesWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // PDF to Images = #F08C2E orange -> #E8467C pink
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#F08C2E"), QColor("#E8467C"));
    setStyleSheet(buildToolScreenQss("PdfToImagesScreen", t));
    m_header->applyTokens(t);
    m_modeSeg->applyTokens(t);
    m_formatSeg->applyTokens(t);
    m_dpiSeg->applyTokens(t);
    m_qualitySlider->applyTokens(t);
    m_previewBar->applyTokens(t);

    m_browseOutBtn->setIcon(Icons::get(IconId::FolderOpen, t.textPrimary, 16));

    const QString borderCss = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();
    m_summaryCard->setStyleSheet(QString(
        "QFrame#ExportSummaryCard { background: %1; border: 1px solid %2; border-radius: 12px; }"
        "QLabel#ExportSummaryTitle { color: %3; font-size: 12.5px; font-weight: 600; background: transparent; }"
        "QLabel#ExportSummaryDetail { color: %4; font-size: 11.5px; background: transparent; }"
    ).arg(t.inputBg.name(), borderCss, t.textPrimary.name(), t.textSecondary.name()));

    if (m_preview) {
        m_preview->textColor = t.textSecondary;
        m_preview->update();
    }
}

void PdfToImagesWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void PdfToImagesWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            loadSourcePdf(u.toLocalFile());
            return;
        }
    }
}

void PdfToImagesWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updatePreviewSize();
}

void PdfToImagesWidget::updatePreviewSize() {
    if (!m_previewScroll || !m_preview) return;
    const QSize vp = m_previewScroll->viewport()->size();
    if (vp.width() > 20 && vp.height() > 20) {
        m_preview->baseViewportSize = vp;
        m_preview->resize(m_preview->computeTargetSize());
    }
}

void PdfToImagesWidget::setPreviewZoom(int percent) {
    const int clamped = std::clamp(percent, 50, 200);
    if (clamped == m_previewZoom) return;
    m_previewZoom = clamped;
    if (m_previewBar) m_previewBar->setZoomPercent(m_previewZoom);
    if (m_preview) {
        m_preview->zoomPercent = m_previewZoom;
        updatePreviewSize();
        m_preview->update();
    }
}

bool PdfToImagesWidget::eventFilter(QObject* watched, QEvent* event) {
    if (m_previewScroll) {
        if (watched == m_previewScroll->viewport() && event->type() == QEvent::Wheel) {
            auto* we = static_cast<QWheelEvent*>(event);
            if (we->modifiers() & Qt::ControlModifier) {
                const int delta = we->angleDelta().y();
                if (delta != 0) {
                    setPreviewZoom(m_previewZoom + (delta > 0 ? 15 : -15));
                }
                return true;
            }
        }
        if ((watched == m_previewScroll || watched == m_previewScroll->viewport())
            && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
            && m_pageCount > 1) {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Left || ke->key() == Qt::Key_PageUp) {
                if (event->type() == QEvent::ShortcutOverride) {
                    event->accept();
                } else if (m_previewPage > 0) {
                    renderPreviewPage(m_previewPage - 1);
                }
                return true;
            }
            if (ke->key() == Qt::Key_Right || ke->key() == Qt::Key_PageDown) {
                if (event->type() == QEvent::ShortcutOverride) {
                    event->accept();
                } else if (m_previewPage + 1 < m_pageCount) {
                    renderPreviewPage(m_previewPage + 1);
                }
                return true;
            }
        }
        if (watched == m_previewScroll->viewport() && event->type() == QEvent::MouseButtonPress) {
            m_previewScroll->setFocus(Qt::MouseFocusReason);
        }
    }
    return QWidget::eventFilter(watched, event);
}

void PdfToImagesWidget::updateModeUi() {
    const bool isRender = (m_modeSeg->currentIndex() == 0);
    const bool isJpg = (m_formatSeg->currentIndex() == 1);

    m_renderOptionsPanel->setVisible(isRender);
    m_qualitySlider->setVisible(isRender && isJpg);
    updateSummary();
}

void PdfToImagesWidget::updateSummary() {
    const bool isRender = (m_modeSeg->currentIndex() == 0);
    const bool isJpg = (m_formatSeg->currentIndex() == 1);
    const QString ext = isJpg ? "jpg" : "png";
    const QString prefix = m_prefixEdit->text().trimmed().isEmpty()
        ? QStringLiteral("output")
        : m_prefixEdit->text().trimmed();

    if (!isRender) {
        m_exportBtn->setText("Extract embedded images");
        m_summaryTitle->setText("Lossless image extraction");
        m_summaryDetail->setText(
            "Saves original JPEG streams as .jpg and 8-bit RGB/Gray/CMYK images as .png. Duplicates are skipped.");
        return;
    }

    if (m_pageCount <= 0) {
        m_exportBtn->setText(isJpg ? "Export pages as JPG" : "Export pages as PNG");
        m_summaryTitle->setText("No PDF loaded");
        m_summaryDetail->setText(QString("%1_page_001.%2, %1_page_002.%2, …").arg(prefix, ext));
        return;
    }

    int count = m_pageCount;
    const QString rangeText = m_rangeEdit->text().trimmed();
    if (!rangeText.isEmpty()) {
        auto parsed = PageRangeParser::parsePageList(rangeText, m_pageCount);
        if (parsed.isOk()) {
            count = parsed.value().size();
        } else {
            m_exportBtn->setText(isJpg ? "Export pages as JPG" : "Export pages as PNG");
            m_summaryTitle->setText("Invalid page range");
            m_summaryDetail->setText(parsed.error().message);
            return;
        }
    }

    m_exportBtn->setText(
        QString("Export %1 page%2 as %3").arg(count).arg(count == 1 ? "" : "s", isJpg ? "JPG" : "PNG"));
    m_summaryTitle->setText(QString("%1 file%2 will be created").arg(count).arg(count == 1 ? "" : "s"));
    m_summaryDetail->setText(QString("%1_page_001.%2").arg(prefix, ext));
}

void PdfToImagesWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) {
        loadSourcePdf(path);
    }
}

void PdfToImagesWidget::renderPreviewPage(int pageIndex) {
    if (m_sourcePath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) return;
    m_previewPage = pageIndex;
    m_previewBar->setPageState(pageIndex + 1, m_pageCount);

    const QString path = m_sourcePath;
    (void)QtConcurrent::run([this, path, pageIndex]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, pageIndex, 1.0, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, pageIndex, img = std::move(img)]() {
                if (m_sourcePath != path || m_previewPage != pageIndex) return;
                m_preview->image = img;
                updatePreviewSize();
                m_preview->update();
            }, Qt::QueuedConnection);
        }
    });
}

void PdfToImagesWidget::loadSourcePdf(const QString& rawPath) {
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
    m_openFolderBtn->hide();
    const QFileInfo fi(path);
    m_header->setFileChip(QString("%1 · %2 page%3")
                              .arg(fi.fileName())
                              .arg(m_pageCount)
                              .arg(m_pageCount == 1 ? "" : "s"));
    m_prefixEdit->setText(fi.completeBaseName());
    updateSummary();

    if (m_previewScroll) m_previewScroll->setFocus(Qt::OtherFocusReason);
    renderPreviewPage(0);
}

void PdfToImagesWidget::runExport() {
    if (m_sourcePath.isEmpty() || m_pageCount <= 0) {
        emit notifyRequested("Please choose a PDF file first.", 2);
        return;
    }
    const QString outDir = m_outputDirEdit->text().trimmed();
    if (outDir.isEmpty()) {
        emit notifyRequested("Please choose an output folder.", 2);
        return;
    }

    const QString prefix = m_prefixEdit->text().trimmed();
    const bool isRender = (m_modeSeg->currentIndex() == 0);
    QVector<int> pages;

    if (isRender) {
        const QString rangeText = m_rangeEdit->text().trimmed();
        if (!rangeText.isEmpty()) {
            auto parsed = PageRangeParser::parsePageList(rangeText, m_pageCount);
            if (parsed.isErr()) {
                emit notifyRequested(parsed.error().message, 2);
                return;
            }
            pages = std::move(parsed).value();
        }
    }

    m_cancelFlag.store(false, std::memory_order_relaxed);
    m_exportBtn->setEnabled(false);
    m_openFolderBtn->hide();
    m_cancelBtn->show();
    m_progressBar->setRange(0, 0);
    m_progressBar->show();

    const QString src = m_sourcePath;
    const ExportImageFormat fmt = (m_formatSeg->currentIndex() == 1)
        ? ExportImageFormat::Jpg
        : ExportImageFormat::Png;
    const int dpiChoices[3] = {96, 150, 300};
    const int dpi = dpiChoices[std::clamp(m_dpiSeg->currentIndex(), 0, 2)];
    const int quality = m_qualitySlider->value();

    (void)QtConcurrent::run([this, src, outDir, prefix, isRender, pages, fmt, dpi, quality]() {
        auto onProgress = [this](int done, int total) {
            QMetaObject::invokeMethod(this, [this, done, total]() {
                if (total > 0) {
                    m_progressBar->setRange(0, total);
                    m_progressBar->setValue(done);
                }
            }, Qt::QueuedConnection);
        };

        Result<PdfImageExportResult> res = isRender
            ? PdfImageExporter::exportPagesToImages(
                  PdfToImagesOptions{src, outDir, prefix, pages, fmt, dpi, quality},
                  &m_cancelFlag, onProgress)
            : PdfImageExporter::extractEmbeddedImages(
                  src, outDir, prefix, &m_cancelFlag, onProgress);

        QMetaObject::invokeMethod(this, [this, res, outDir, isRender]() {
            m_progressBar->hide();
            m_cancelBtn->hide();
            m_exportBtn->setEnabled(true);

            if (res.isErr()) {
                emit notifyRequested(QString("Export failed: %1").arg(res.error().message), 3);
                return;
            }
            const auto& r = res.value();
            if (r.cancelled) {
                emit notifyRequested(
                    QString("Cancelled after saving %1 image(s).").arg(r.outputFiles.size()), 2);
                if (!r.outputFiles.isEmpty()) {
                    m_lastOutputDir = outDir;
                    m_openFolderBtn->show();
                }
                return;
            }
            if (r.outputFiles.isEmpty()) {
                const QString msg = isRender
                    ? "No images were exported."
                    : QString("No supported embedded images found%1.")
                          .arg(r.skippedCount > 0 ? QString(" (%1 unsupported skipped)").arg(r.skippedCount) : "");
                emit notifyRequested(msg, 2);
                return;
            }

            m_lastOutputDir = outDir;
            m_openFolderBtn->show();
            const QString skipNote = r.skippedCount > 0
                ? QString(" (%1 skipped)").arg(r.skippedCount)
                : "";
            emit notifyRequested(
                QString("Exported %1 image(s) to %2%3").arg(r.outputFiles.size()).arg(QFileInfo(outDir).fileName(), skipNote),
                1);
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
