#include "modules/pdf_to_images/PdfToImagesWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/image/PdfImageExporter.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QAbstractItemView>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

class ExportRoundSlider : public QSlider {
public:
    explicit ExportRoundSlider(Qt::Orientation orientation, QWidget* parent = nullptr)
        : QSlider(orientation, parent) {
        setMinimumHeight(24);
        setCursor(Qt::PointingHandCursor);
    }

    QColor trackColor = QColor("#2E323C");
    QColor fillColor = QColor("#4C8DFF");
    QColor thumbBorder = QColor("#1D1F24");

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        constexpr qreal kTrackH = 5.0;
        constexpr qreal kRadius = 7.5;
        const qreal cy = height() * 0.5;
        const qreal left = kRadius + 2.0;
        const qreal right = width() - kRadius - 2.0;
        const qreal span = std::max<qreal>(1.0, right - left);
        const qreal t = (maximum() > minimum())
            ? static_cast<qreal>(value() - minimum()) / static_cast<qreal>(maximum() - minimum())
            : 0.0;
        const qreal thumbX = left + t * span;

        p.setPen(Qt::NoPen);
        p.setBrush(trackColor);
        p.drawRoundedRect(QRectF(left, cy - kTrackH * 0.5, span, kTrackH), kTrackH * 0.5, kTrackH * 0.5);

        p.setBrush(fillColor);
        p.drawRoundedRect(QRectF(left, cy - kTrackH * 0.5, std::max<qreal>(0.0, thumbX - left), kTrackH),
                          kTrackH * 0.5, kTrackH * 0.5);

        p.setPen(QPen(thumbBorder, 2.0));
        p.setBrush(fillColor);
        p.drawEllipse(QPointF(thumbX, cy), kRadius, kRadius);
    }
};

PdfToImagesWidget::PdfToImagesWidget(DocumentManager* docManager,
                                     SettingsService* settings,
                                     QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header bar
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

    auto* title = new QLabel("PDF to Images", header);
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

    // Two-column body
    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 20, 24, 20);
    body->setSpacing(20);

    // Left config card
    auto* cfgCard = new QFrame(this);
    cfgCard->setObjectName("Card");
    auto* cl = new QVBoxLayout(cfgCard);
    cl->setContentsMargins(24, 22, 24, 22);
    cl->setSpacing(14);

    m_fileLabel = new QLabel("No PDF selected — click \"Choose PDF\" or drop a PDF here.", cfgCard);
    m_fileLabel->setObjectName("SectionTitle");
    m_fileLabel->setWordWrap(true);
    cl->addWidget(m_fileLabel);

    auto* modeHeading = new QLabel("EXPORT MODE", cfgCard);
    modeHeading->setObjectName("SecondaryText");
    modeHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.6px;");
    cl->addWidget(modeHeading);

    m_renderRadio = new QRadioButton("Render PDF pages as images (PNG / JPG)", cfgCard);
    m_extractRadio = new QRadioButton("Extract embedded original images losslessly", cfgCard);
    m_renderRadio->setChecked(true);
    cl->addWidget(m_renderRadio);
    cl->addWidget(m_extractRadio);

    // Render options panel
    m_renderOptionsPanel = new QWidget(cfgCard);
    m_renderOptionsPanel->setStyleSheet("background: transparent;");
    auto* form = new QFormLayout(m_renderOptionsPanel);
    form->setContentsMargins(22, 10, 0, 8);
    form->setSpacing(12);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_formatCombo = new QComboBox(m_renderOptionsPanel);
    m_formatCombo->addItems({"PNG (Lossless)", "JPG (Smaller size)"});
    m_formatCombo->setCursor(Qt::PointingHandCursor);
    m_formatCombo->view()->setMouseTracking(true);
    m_formatCombo->view()->setCursor(Qt::PointingHandCursor);

    m_dpiCombo = new QComboBox(m_renderOptionsPanel);
    m_dpiCombo->addItem("96 DPI (Screen)", 96);
    m_dpiCombo->addItem("150 DPI (Balanced)", 150);
    m_dpiCombo->addItem("300 DPI (High / Print)", 300);
    m_dpiCombo->setCurrentIndex(1);
    m_dpiCombo->setCursor(Qt::PointingHandCursor);
    m_dpiCombo->view()->setMouseTracking(true);
    m_dpiCombo->view()->setCursor(Qt::PointingHandCursor);

    m_rangeEdit = new QLineEdit(m_renderOptionsPanel);
    m_rangeEdit->setPlaceholderText("All pages  (or e.g. 1-3, 5, 8-10)");

    m_qualityRow = new QWidget(m_renderOptionsPanel);
    m_qualityRow->setStyleSheet("background: transparent;");
    auto* qLayout = new QHBoxLayout(m_qualityRow);
    qLayout->setContentsMargins(0, 0, 0, 0);
    qLayout->setSpacing(10);
    m_qualitySlider = new ExportRoundSlider(Qt::Horizontal, m_qualityRow);
    m_qualitySlider->setRange(10, 100);
    m_qualitySlider->setValue(90);
    m_qualityLabel = new QLabel("90%", m_qualityRow);
    m_qualityLabel->setFixedWidth(40);
    m_qualityLabel->setStyleSheet("background: transparent; font-weight: 600;");
    qLayout->addWidget(m_qualitySlider, 1);
    qLayout->addWidget(m_qualityLabel);

    form->addRow("Format:", m_formatCombo);
    form->addRow("Resolution:", m_dpiCombo);
    form->addRow("Pages:", m_rangeEdit);
    form->addRow("JPG Quality:", m_qualityRow);
    cl->addWidget(m_renderOptionsPanel);

    // Output settings
    auto* outHeading = new QLabel("OUTPUT", cfgCard);
    outHeading->setObjectName("SecondaryText");
    outHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.6px; margin-top: 4px;");
    cl->addWidget(outHeading);

    auto* outForm = new QFormLayout();
    outForm->setContentsMargins(0, 0, 0, 0);
    outForm->setSpacing(10);
    outForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_prefixEdit = new QLineEdit(cfgCard);
    m_prefixEdit->setPlaceholderText("output");

    auto* dirRow = new QHBoxLayout();
    dirRow->setSpacing(8);
    m_outputDirEdit = new QLineEdit(m_settings->defaultOutputFolder(), cfgCard);
    m_browseOutBtn = new QPushButton("Browse…", cfgCard);
    m_browseOutBtn->setObjectName("SecondaryButton");
    m_browseOutBtn->setCursor(Qt::PointingHandCursor);
    dirRow->addWidget(m_outputDirEdit, 1);
    dirRow->addWidget(m_browseOutBtn);

    outForm->addRow("Prefix:", m_prefixEdit);
    outForm->addRow("Folder:", dirRow);
    cl->addLayout(outForm);

    m_hintLabel = new QLabel(cfgCard);
    m_hintLabel->setObjectName("SecondaryText");
    m_hintLabel->setWordWrap(true);
    m_hintLabel->setStyleSheet("font-size: 12px;");
    cl->addWidget(m_hintLabel);

    cl->addStretch(1);

    m_progressBar = new QProgressBar(cfgCard);
    m_progressBar->setRange(0, 100);
    m_progressBar->hide();
    cl->addWidget(m_progressBar);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    m_exportBtn = new QPushButton("Export Images", cfgCard);
    m_exportBtn->setObjectName("PrimaryButton");
    m_exportBtn->setMinimumHeight(40);
    m_exportBtn->setCursor(Qt::PointingHandCursor);

    m_cancelBtn = new QPushButton("Cancel", cfgCard);
    m_cancelBtn->setObjectName("SecondaryButton");
    m_cancelBtn->setMinimumHeight(40);
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    m_cancelBtn->hide();

    m_openFolderBtn = new QPushButton("Open Output Folder", cfgCard);
    m_openFolderBtn->setObjectName("SecondaryButton");
    m_openFolderBtn->setMinimumHeight(40);
    m_openFolderBtn->setCursor(Qt::PointingHandCursor);
    m_openFolderBtn->hide();

    btnRow->addWidget(m_exportBtn, 1);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_openFolderBtn);
    cl->addLayout(btnRow);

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

    // Connections
    connect(m_backBtn, &QPushButton::clicked, this, &PdfToImagesWidget::backRequested);
    connect(m_chooseBtn, &QPushButton::clicked, this, &PdfToImagesWidget::chooseSourcePdf);
    connect(m_renderRadio, &QRadioButton::toggled, this, &PdfToImagesWidget::updateModeUi);
    connect(m_extractRadio, &QRadioButton::toggled, this, &PdfToImagesWidget::updateModeUi);
    connect(m_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &PdfToImagesWidget::updateModeUi);
    connect(m_qualitySlider, &QSlider::valueChanged, this, [this](int val) {
        m_qualityLabel->setText(QString("%1%").arg(val));
    });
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
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_chooseBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 15));
    if (m_qualitySlider) {
        m_qualitySlider->trackColor = p.border;
        m_qualitySlider->fillColor = p.accent;
        m_qualitySlider->thumbBorder = p.surfaceBg;
        m_qualitySlider->update();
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

void PdfToImagesWidget::updateModeUi() {
    const bool isRender = m_renderRadio->isChecked();
    const bool isJpg = (m_formatCombo->currentIndex() == 1);

    m_renderOptionsPanel->setVisible(isRender);
    m_qualityRow->setVisible(isRender && isJpg);

    if (isRender) {
        m_exportBtn->setText(isJpg ? "Export Pages as JPG" : "Export Pages as PNG");
        m_hintLabel->setText("Output files are named <prefix>_page_001.png/.jpg, <prefix>_page_002.png/.jpg, …");
    } else {
        m_exportBtn->setText("Extract Embedded Images");
        m_hintLabel->setText(
            "Saves original JPEG streams losslessly as .jpg and 8-bit RGB/Gray/CMYK images as .png. Duplicate image objects are skipped automatically.");
    }
}

void PdfToImagesWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) {
        loadSourcePdf(path);
    }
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
            QMetaObject::invokeMethod(this, [this, path, img = std::move(img)]() {
                if (m_sourcePath != path) return;
                m_previewLabel->setText({});
                m_previewLabel->setPixmap(QPixmap::fromImage(img).scaled(
                    240, 340, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }, Qt::QueuedConnection);
        }
    });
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
    const bool isRender = m_renderRadio->isChecked();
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
    m_chooseBtn->setEnabled(false);
    m_openFolderBtn->hide();
    m_cancelBtn->show();
    m_progressBar->setRange(0, 0);
    m_progressBar->show();

    const QString src = m_sourcePath;
    const ExportImageFormat fmt = (m_formatCombo->currentIndex() == 1)
        ? ExportImageFormat::Jpg
        : ExportImageFormat::Png;
    const int dpi = m_dpiCombo->currentData().toInt();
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
            m_chooseBtn->setEnabled(true);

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
