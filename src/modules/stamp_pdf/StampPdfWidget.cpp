#include "modules/stamp_pdf/StampPdfWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/pdf/PdfMetadataAndStampEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QColorDialog>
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
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

class StampRoundSlider : public QSlider {
public:
    explicit StampRoundSlider(Qt::Orientation orientation, QWidget* parent = nullptr)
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

class StampPreviewWidget : public QWidget {
public:
    explicit StampPreviewWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(180, 260);
    }

    QImage image;
    QSizeF pageSizePt{612.0, 792.0};
    QColor textColor = QColor("#9AA3B5");
    bool isWatermark = true;

    QString wmText = "CONFIDENTIAL";
    double wmFontSizePt = 48.0;
    double wmAngle = 45.0;
    double wmOpacity = 0.25;
    QColor wmColor = QColor(180, 40, 40);

    QString numSample = "Page 1 of 10";
    double numFontSizePt = 10.5;
    double numMarginMm = 12.0;
    PageNumberPosition numPos = PageNumberPosition::BottomCenter;
    QColor numColor = QColor(50, 55, 65);

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        if (image.isNull()) {
            p.setPen(textColor);
            p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, "Select a PDF to preview.");
            return;
        }

        const qreal dpr = devicePixelRatioF();
        const QSize availLogical = size() - QSize(12, 12);
        if (availLogical.width() <= 0 || availLogical.height() <= 0) return;

        const QSize fitLogical = image.size().scaled(availLogical, Qt::KeepAspectRatio);
        const QRect imgRect((width() - fitLogical.width()) / 2,
                            (height() - fitLogical.height()) / 2,
                            fitLogical.width(),
                            fitLogical.height());

        QPixmap pm = QPixmap::fromImage(
            image.scaled(fitLogical * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pm.setDevicePixelRatio(dpr);
        p.drawPixmap(imgRect, pm);
        p.setClipRect(imgRect);

        const double ptScale = (pageSizePt.width() > 1.0)
            ? (static_cast<double>(imgRect.width()) / pageSizePt.width())
            : 0.5;

        if (isWatermark && !wmText.trimmed().isEmpty()) {
            p.save();
            p.translate(imgRect.center());
            p.rotate(-wmAngle);
            QColor c = wmColor;
            c.setAlphaF(std::clamp(wmOpacity, 0.05, 0.95));
            p.setPen(c);
            QFont f("Helvetica");
            f.setBold(true);
            f.setPixelSize(std::max(6, qRound(wmFontSizePt * ptScale)));
            p.setFont(f);
            p.drawText(QRect(-imgRect.width(), -imgRect.height() / 2,
                             imgRect.width() * 2, imgRect.height()),
                       Qt::AlignCenter, wmText.trimmed());
            p.restore();
        } else if (!isWatermark && !numSample.isEmpty()) {
            p.save();
            p.setPen(numColor);
            QFont f("Helvetica");
            f.setBold(true);
            f.setPixelSize(std::max(5, qRound(numFontSizePt * ptScale)));
            p.setFont(f);
            const int marginPx = std::max(0, qRound((numMarginMm * (72.0 / 25.4)) * ptScale));
            const QRect inner = imgRect.adjusted(marginPx, marginPx, -marginPx, -marginPx);
            int align = Qt::AlignBottom | Qt::AlignHCenter;
            switch (numPos) {
            case PageNumberPosition::BottomLeft:   align = Qt::AlignBottom | Qt::AlignLeft; break;
            case PageNumberPosition::BottomCenter: align = Qt::AlignBottom | Qt::AlignHCenter; break;
            case PageNumberPosition::BottomRight:  align = Qt::AlignBottom | Qt::AlignRight; break;
            case PageNumberPosition::TopLeft:      align = Qt::AlignTop | Qt::AlignLeft; break;
            case PageNumberPosition::TopCenter:    align = Qt::AlignTop | Qt::AlignHCenter; break;
            case PageNumberPosition::TopRight:     align = Qt::AlignTop | Qt::AlignRight; break;
            }
            p.drawText(inner, align, numSample);
            p.restore();
        }
    }
};

StampPdfWidget::StampPdfWidget(DocumentManager* docManager,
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

    auto* title = new QLabel("Watermark & Page Numbers", header);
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
    auto* cardOuter = new QVBoxLayout(cfgCard);
    cardOuter->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(cfgCard);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; }");

    auto* scrollContent = new QWidget(scroll);
    auto* cl = new QVBoxLayout(scrollContent);
    cl->setContentsMargins(24, 22, 24, 22);
    cl->setSpacing(14);

    m_fileLabel = new QLabel("No PDF selected — click \"Choose PDF\" or drop a PDF here.", scrollContent);
    m_fileLabel->setObjectName("SectionTitle");
    m_fileLabel->setWordWrap(true);
    cl->addWidget(m_fileLabel);

    auto* modeHeading = new QLabel("STAMP MODE", scrollContent);
    modeHeading->setObjectName("SecondaryText");
    modeHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.6px;");
    cl->addWidget(modeHeading);

    m_watermarkRadio = new QRadioButton("Add text watermark", scrollContent);
    m_pageNumRadio = new QRadioButton("Add page numbers", scrollContent);
    m_watermarkRadio->setChecked(true);
    cl->addWidget(m_watermarkRadio);
    cl->addWidget(m_pageNumRadio);

    auto* rangeForm = new QFormLayout();
    rangeForm->setContentsMargins(0, 4, 0, 0);
    rangeForm->setSpacing(10);
    rangeForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_rangeEdit = new QLineEdit(scrollContent);
    m_rangeEdit->setPlaceholderText("All pages  (or e.g. 1-3, 5, 8-10)");
    rangeForm->addRow("Pages:", m_rangeEdit);
    cl->addLayout(rangeForm);

    // Watermark panel
    m_wmPanel = new QWidget(scrollContent);
    auto* wmForm = new QFormLayout(m_wmPanel);
    wmForm->setContentsMargins(0, 4, 0, 4);
    wmForm->setSpacing(12);
    wmForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_wmTextEdit = new QLineEdit("CONFIDENTIAL", m_wmPanel);
    m_wmSizeSpin = new QDoubleSpinBox(m_wmPanel);
    m_wmSizeSpin->setRange(10.0, 160.0);
    m_wmSizeSpin->setSuffix(" pt");
    m_wmSizeSpin->setValue(48.0);

    m_wmAngleSpin = new QDoubleSpinBox(m_wmPanel);
    m_wmAngleSpin->setRange(-90.0, 90.0);
    m_wmAngleSpin->setSuffix("°");
    m_wmAngleSpin->setValue(45.0);

    auto* opRow = new QHBoxLayout();
    opRow->setSpacing(10);
    m_wmOpacitySlider = new StampRoundSlider(Qt::Horizontal, m_wmPanel);
    m_wmOpacitySlider->setRange(5, 90);
    m_wmOpacitySlider->setValue(25);
    m_opacityLabel = new QLabel("25%", m_wmPanel);
    m_opacityLabel->setFixedWidth(40);
    m_opacityLabel->setStyleSheet("background: transparent; font-weight: 600;");
    opRow->addWidget(m_wmOpacitySlider, 1);
    opRow->addWidget(m_opacityLabel);

    m_wmColorBtn = new QPushButton(m_watermarkColor.name().toUpper(), m_wmPanel);
    m_wmColorBtn->setObjectName("SecondaryButton");
    m_wmColorBtn->setCursor(Qt::PointingHandCursor);

    wmForm->addRow("Text:", m_wmTextEdit);
    wmForm->addRow("Font size:", m_wmSizeSpin);
    wmForm->addRow("Angle:", m_wmAngleSpin);
    wmForm->addRow("Opacity:", opRow);
    wmForm->addRow("Color:", m_wmColorBtn);
    cl->addWidget(m_wmPanel);

    // Page numbers panel
    m_numPanel = new QWidget(scrollContent);
    auto* numForm = new QFormLayout(m_numPanel);
    numForm->setContentsMargins(0, 4, 0, 4);
    numForm->setSpacing(12);
    numForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_numFormatCombo = new QComboBox(m_numPanel);
    m_numFormatCombo->addItems({"1, 2, 3…", "Page 1, Page 2…", "Page 1 of N"});
    m_numFormatCombo->setCurrentIndex(2);
    m_numFormatCombo->setMinimumWidth(180);

    m_numPosCombo = new QComboBox(m_numPanel);
    m_numPosCombo->addItems({
        "Bottom Center", "Bottom Right", "Bottom Left",
        "Top Center", "Top Right", "Top Left"
    });
    m_numPosCombo->setMinimumWidth(180);

    m_numSizeSpin = new QDoubleSpinBox(m_numPanel);
    m_numSizeSpin->setRange(6.0, 36.0);
    m_numSizeSpin->setSuffix(" pt");
    m_numSizeSpin->setValue(10.5);

    m_numMarginSpin = new QDoubleSpinBox(m_numPanel);
    m_numMarginSpin->setRange(2.0, 40.0);
    m_numMarginSpin->setSuffix(" mm");
    m_numMarginSpin->setValue(12.0);

    m_numStartSpin = new QSpinBox(m_numPanel);
    m_numStartSpin->setRange(0, 9999);
    m_numStartSpin->setValue(1);

    m_numColorBtn = new QPushButton(m_numberColor.name().toUpper(), m_numPanel);
    m_numColorBtn->setObjectName("SecondaryButton");
    m_numColorBtn->setCursor(Qt::PointingHandCursor);

    numForm->addRow("Format:", m_numFormatCombo);
    numForm->addRow("Position:", m_numPosCombo);
    numForm->addRow("Font size:", m_numSizeSpin);
    numForm->addRow("Margin:", m_numMarginSpin);
    numForm->addRow("Start at:", m_numStartSpin);
    numForm->addRow("Color:", m_numColorBtn);
    cl->addWidget(m_numPanel);

    cl->addStretch(1);

    m_progressBar = new QProgressBar(scrollContent);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    cl->addWidget(m_progressBar);

    m_applyBtn = new QPushButton("Apply Watermark (Save As…)", scrollContent);
    m_applyBtn->setObjectName("PrimaryButton");
    m_applyBtn->setMinimumHeight(40);
    m_applyBtn->setCursor(Qt::PointingHandCursor);
    cl->addWidget(m_applyBtn);

    scroll->setWidget(scrollContent);
    cardOuter->addWidget(scroll);
    body->addWidget(cfgCard, 3);

    auto* prevCard = new QFrame(this);
    prevCard->setObjectName("Card");
    prevCard->setMinimumWidth(200);
    prevCard->setMaximumWidth(320);
    auto* pl = new QVBoxLayout(prevCard);
    pl->setContentsMargins(18, 18, 18, 18);
    pl->setSpacing(10);
    auto* pt = new QLabel("Live Preview", prevCard);
    pt->setObjectName("SectionTitle");
    m_preview = new StampPreviewWidget(prevCard);
    pl->addWidget(pt);
    pl->addWidget(m_preview, 1);
    body->addWidget(prevCard);

    root->addLayout(body, 1);

    // Connections
    connect(m_backBtn, &QPushButton::clicked, this, &StampPdfWidget::backRequested);
    connect(m_chooseBtn, &QPushButton::clicked, this, &StampPdfWidget::chooseSourcePdf);
    connect(m_watermarkRadio, &QRadioButton::toggled, this, &StampPdfWidget::updateModeUi);
    connect(m_pageNumRadio, &QRadioButton::toggled, this, &StampPdfWidget::updateModeUi);

    connect(m_wmTextEdit, &QLineEdit::textChanged, this, &StampPdfWidget::updatePreview);
    connect(m_wmSizeSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &StampPdfWidget::updatePreview);
    connect(m_wmAngleSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &StampPdfWidget::updatePreview);
    connect(m_wmOpacitySlider, &QSlider::valueChanged, this, [this](int val) {
        m_opacityLabel->setText(QString("%1%").arg(val));
        updatePreview();
    });
    connect(m_wmColorBtn, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_watermarkColor, this, "Choose Watermark Color");
        if (c.isValid()) {
            m_watermarkColor = c;
            m_wmColorBtn->setText(c.name().toUpper());
            updatePreview();
        }
    });

    connect(m_numFormatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &StampPdfWidget::updatePreview);
    connect(m_numPosCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &StampPdfWidget::updatePreview);
    connect(m_numSizeSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &StampPdfWidget::updatePreview);
    connect(m_numMarginSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &StampPdfWidget::updatePreview);
    connect(m_numStartSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, &StampPdfWidget::updatePreview);
    connect(m_numColorBtn, &QPushButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(m_numberColor, this, "Choose Page Number Color");
        if (c.isValid()) {
            m_numberColor = c;
            m_numColorBtn->setText(c.name().toUpper());
            updatePreview();
        }
    });

    connect(m_applyBtn, &QPushButton::clicked, this, &StampPdfWidget::runApply);

    m_wmColorBtn->setText(m_watermarkColor.name().toUpper());
    updateModeUi();
    applyTheme(m_settings->theme());
}

void StampPdfWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void StampPdfWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void StampPdfWidget::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_chooseBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 15));
    m_preview->textColor = p.textSecondary;
    m_preview->update();
    if (m_wmOpacitySlider) {
        m_wmOpacitySlider->trackColor = p.border;
        m_wmOpacitySlider->fillColor = p.accent;
        m_wmOpacitySlider->thumbBorder = p.surfaceBg;
        m_wmOpacitySlider->update();
    }
}

void StampPdfWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void StampPdfWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            loadSourcePdf(u.toLocalFile());
            return;
        }
    }
}

void StampPdfWidget::updateModeUi() {
    const bool isWm = m_watermarkRadio->isChecked();
    m_wmPanel->setVisible(isWm);
    m_numPanel->setVisible(!isWm);
    m_applyBtn->setText(isWm ? "Apply Watermark (Save As…)" : "Add Page Numbers (Save As…)");
    updatePreview();
}

void StampPdfWidget::updatePreview() {
    m_preview->pageSizePt = m_firstPageSizePt;
    m_preview->isWatermark = m_watermarkRadio->isChecked();
    m_preview->wmText = m_wmTextEdit->text();
    m_preview->wmFontSizePt = m_wmSizeSpin->value();
    m_preview->wmAngle = m_wmAngleSpin->value();
    m_preview->wmOpacity = m_wmOpacitySlider->value() / 100.0;
    m_preview->wmColor = m_watermarkColor;

    const int startNum = m_numStartSpin->value();
    const int total = std::max(1, m_pageCount);
    switch (m_numFormatCombo->currentIndex()) {
    case 0: m_preview->numSample = QString::number(startNum); break;
    case 1: m_preview->numSample = QString("Page %1").arg(startNum); break;
    default: m_preview->numSample = QString("Page %1 of %2").arg(startNum).arg(startNum + total - 1); break;
    }
    m_preview->numFontSizePt = m_numSizeSpin->value();
    m_preview->numMarginMm = m_numMarginSpin->value();
    m_preview->numPos = static_cast<PageNumberPosition>(m_numPosCombo->currentIndex());
    m_preview->numColor = m_numberColor;
    m_preview->update();
}

void StampPdfWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
}

void StampPdfWidget::loadSourcePdf(const QString& rawPath) {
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
    m_fileLabel->setText(QString("%1  (%2 page%3)")
                             .arg(QFileInfo(path).fileName())
                             .arg(m_pageCount)
                             .arg(m_pageCount == 1 ? "" : "s"));
    updatePreview();

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        const QSizeF sz = !openRes.value().pageSizesPts.isEmpty()
            ? openRes.value().pageSizesPts.first()
            : QSizeF(612.0, 792.0);
        // 1.0x gives crisp HiDPI preview (~1.5 MB RAM for one page, freed on switch)
        auto imgRes = engine->renderPage(id, 0, 1.0, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, sz, img = std::move(img)]() {
                if (m_sourcePath != path) return;
                if (sz.width() > 10.0 && sz.height() > 10.0) {
                    m_firstPageSizePt = sz;
                }
                m_preview->image = img;
                updatePreview();
            }, Qt::QueuedConnection);
        }
    });
}

void StampPdfWidget::runApply() {
    if (m_sourcePath.isEmpty() || m_pageCount <= 0) {
        emit notifyRequested("Please choose a PDF file first.", 2);
        return;
    }
    const bool isWm = m_watermarkRadio->isChecked();
    if (isWm && m_wmTextEdit->text().trimmed().isEmpty()) {
        emit notifyRequested("Please enter watermark text.", 2);
        return;
    }

    QVector<int> pages;
    const QString rangeText = m_rangeEdit->text().trimmed();
    if (!rangeText.isEmpty()) {
        auto parsed = PageRangeParser::parsePageList(rangeText, m_pageCount);
        if (parsed.isErr()) {
            emit notifyRequested(parsed.error().message, 2);
            return;
        }
        pages = std::move(parsed).value();
    }

    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    const QString suffix = isWm ? "_watermarked.pdf" : "_numbered.pdf";
    QString outPath = QFileDialog::getSaveFileName(
        this,
        isWm ? "Save Watermarked PDF As" : "Save Numbered PDF As",
        m_settings->defaultOutputFolder() + "/" + base + suffix,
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

    WatermarkOptions wmOpts;
    wmOpts.text = m_wmTextEdit->text();
    wmOpts.fontSizePt = m_wmSizeSpin->value();
    wmOpts.angleDeg = m_wmAngleSpin->value();
    wmOpts.opacity = m_wmOpacitySlider->value() / 100.0;
    wmOpts.color = m_watermarkColor;
    wmOpts.zeroBasedPages = pages;

    PageNumberOptions numOpts;
    numOpts.format = static_cast<PageNumberFormat>(m_numFormatCombo->currentIndex());
    numOpts.position = static_cast<PageNumberPosition>(m_numPosCombo->currentIndex());
    numOpts.fontSizePt = m_numSizeSpin->value();
    numOpts.marginMm = m_numMarginSpin->value();
    numOpts.startNumber = m_numStartSpin->value();
    numOpts.color = m_numberColor;
    numOpts.zeroBasedPages = pages;

    m_applyBtn->setEnabled(false);
    m_progressBar->show();
    const QString src = m_sourcePath;

    (void)QtConcurrent::run([this, src, outPath, isWm, wmOpts, numOpts]() {
        const Result<void> res = isWm
            ? PdfMetadataAndStampEngine::addWatermark(src, outPath, wmOpts, false)
            : PdfMetadataAndStampEngine::addPageNumbers(src, outPath, numOpts, false);

        QMetaObject::invokeMethod(this, [this, res, outPath, isWm]() {
            m_progressBar->hide();
            m_applyBtn->setEnabled(true);
            if (res.isErr()) {
                emit notifyRequested(
                    QString("%1 failed: %2").arg(isWm ? "Watermark" : "Page numbering", res.error().message), 3);
                return;
            }
            emit notifyRequested(
                QString("Saved %1 PDF to %2").arg(isWm ? "watermarked" : "numbered", QFileInfo(outPath).fileName()), 1);
            emit openGeneratedPdfRequested(outPath);
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
