#include "modules/rotate_crop/RotateCropWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/pdf/PdfOptimizeEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

namespace {
constexpr double kMmToPt = 72.0 / 25.4;
} // namespace

class CropPreviewLabel : public QWidget {
public:
    explicit CropPreviewLabel(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(180, 260);
    }

    QImage image;
    QColor accentColor = QColor("#4C8DFF");
    QColor textColor = QColor("#9AA3B5");
    bool showCropOverlay = false;
    // Normalized crop insets [0..0.49]
    double topFrac = 0.0;
    double rightFrac = 0.0;
    double bottomFrac = 0.0;
    double leftFrac = 0.0;

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        if (image.isNull()) {
            p.setPen(textColor);
            p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap, "Select a PDF to preview.");
            return;
        }

        const QSize avail = size() - QSize(12, 12);
        const QImage scaled = image.scaled(avail, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const QRect imgRect((width() - scaled.width()) / 2,
                            (height() - scaled.height()) / 2,
                            scaled.width(),
                            scaled.height());
        p.drawImage(imgRect, scaled);

        if (showCropOverlay) {
            const double lf = std::clamp(leftFrac, 0.0, 0.48);
            const double rf = std::clamp(rightFrac, 0.0, 0.48);
            const double tf = std::clamp(topFrac, 0.0, 0.48);
            const double bf = std::clamp(bottomFrac, 0.0, 0.48);

            const QRectF keepRect(
                imgRect.left() + imgRect.width() * lf,
                imgRect.top() + imgRect.height() * tf,
                imgRect.width() * (1.0 - lf - rf),
                imgRect.height() * (1.0 - tf - bf));

            // Dim cropped-away margins
            const QColor shade(0, 0, 0, 120);
            p.fillRect(QRectF(imgRect.left(), imgRect.top(), imgRect.width(), keepRect.top() - imgRect.top()), shade);
            p.fillRect(QRectF(imgRect.left(), keepRect.bottom(), imgRect.width(), imgRect.bottom() - keepRect.bottom()), shade);
            p.fillRect(QRectF(imgRect.left(), keepRect.top(), keepRect.left() - imgRect.left(), keepRect.height()), shade);
            p.fillRect(QRectF(keepRect.right(), keepRect.top(), imgRect.right() - keepRect.right(), keepRect.height()), shade);

            QPen pen(accentColor, 2.0, Qt::DashLine);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawRect(keepRect);
        }
    }
};

RotateCropWidget::RotateCropWidget(DocumentManager* docManager,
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

    auto* title = new QLabel("Rotate & Crop PDF", header);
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

    auto* modeHeading = new QLabel("OPERATION", cfgCard);
    modeHeading->setObjectName("SecondaryText");
    modeHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.6px;");
    cl->addWidget(modeHeading);

    m_rotateRadio = new QRadioButton("Rotate pages losslessly", cfgCard);
    m_cropRadio = new QRadioButton("Crop page margins (live preview)", cfgCard);
    m_rotateRadio->setChecked(true);
    cl->addWidget(m_rotateRadio);
    cl->addWidget(m_cropRadio);

    // Page range selector (shared)
    auto* rangeForm = new QFormLayout();
    rangeForm->setContentsMargins(0, 4, 0, 0);
    rangeForm->setSpacing(10);
    rangeForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_rangeEdit = new QLineEdit(cfgCard);
    m_rangeEdit->setPlaceholderText("All pages  (or e.g. 1-3, 5, 8-10)");
    rangeForm->addRow("Pages:", m_rangeEdit);
    cl->addLayout(rangeForm);

    // Rotate panel
    m_rotatePanel = new QWidget(cfgCard);
    m_rotatePanel->setStyleSheet("background: transparent;");
    auto* rf = new QFormLayout(m_rotatePanel);
    rf->setContentsMargins(0, 4, 0, 4);
    rf->setSpacing(10);
    rf->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_angleCombo = new QComboBox(m_rotatePanel);
    m_angleCombo->addItem("90° Clockwise (Right)", 90);
    m_angleCombo->addItem("90° Counter-Clockwise (Left)", 270);
    m_angleCombo->addItem("180° (Upside Down)", 180);
    rf->addRow("Angle:", m_angleCombo);
    cl->addWidget(m_rotatePanel);

    // Crop panel
    m_cropPanel = new QWidget(cfgCard);
    m_cropPanel->setStyleSheet("background: transparent;");
    auto* cg = new QGridLayout(m_cropPanel);
    cg->setContentsMargins(0, 4, 0, 4);
    cg->setHorizontalSpacing(14);
    cg->setVerticalSpacing(10);

    auto makeMarginSpin = [this]() {
        auto* s = new QDoubleSpinBox(m_cropPanel);
        s->setRange(0.0, 120.0);
        s->setDecimals(1);
        s->setSingleStep(1.0);
        s->setSuffix(" mm");
        s->setValue(0.0);
        connect(s, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &RotateCropWidget::updateCropPreview);
        return s;
    };
    m_topSpin = makeMarginSpin();
    m_bottomSpin = makeMarginSpin();
    m_leftSpin = makeMarginSpin();
    m_rightSpin = makeMarginSpin();

    cg->addWidget(new QLabel("Top:", m_cropPanel), 0, 0);
    cg->addWidget(m_topSpin, 0, 1);
    cg->addWidget(new QLabel("Bottom:", m_cropPanel), 0, 2);
    cg->addWidget(m_bottomSpin, 0, 3);
    cg->addWidget(new QLabel("Left:", m_cropPanel), 1, 0);
    cg->addWidget(m_leftSpin, 1, 1);
    cg->addWidget(new QLabel("Right:", m_cropPanel), 1, 2);
    cg->addWidget(m_rightSpin, 1, 3);
    cg->setColumnStretch(1, 1);
    cg->setColumnStretch(3, 1);
    cl->addWidget(m_cropPanel);

    m_hintLabel = new QLabel(cfgCard);
    m_hintLabel->setObjectName("SecondaryText");
    m_hintLabel->setWordWrap(true);
    m_hintLabel->setStyleSheet("font-size: 12px;");
    cl->addWidget(m_hintLabel);

    cl->addStretch(1);

    m_progressBar = new QProgressBar(cfgCard);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    cl->addWidget(m_progressBar);

    m_applyBtn = new QPushButton("Rotate & Save As…", cfgCard);
    m_applyBtn->setObjectName("PrimaryButton");
    m_applyBtn->setMinimumHeight(40);
    m_applyBtn->setCursor(Qt::PointingHandCursor);
    cl->addWidget(m_applyBtn);

    body->addWidget(cfgCard, 3);

    auto* prevCard = new QFrame(this);
    prevCard->setObjectName("Card");
    prevCard->setMinimumWidth(200);
    prevCard->setMaximumWidth(320);
    auto* pl = new QVBoxLayout(prevCard);
    pl->setContentsMargins(18, 18, 18, 18);
    pl->setSpacing(10);
    auto* pt = new QLabel("First Page Preview", prevCard);
    pt->setObjectName("SectionTitle");
    m_previewLabel = new CropPreviewLabel(prevCard);
    pl->addWidget(pt);
    pl->addWidget(m_previewLabel, 1);
    body->addWidget(prevCard);

    root->addLayout(body, 1);

    connect(m_backBtn, &QPushButton::clicked, this, &RotateCropWidget::backRequested);
    connect(m_chooseBtn, &QPushButton::clicked, this, &RotateCropWidget::chooseSourcePdf);
    connect(m_rotateRadio, &QRadioButton::toggled, this, &RotateCropWidget::updateModeUi);
    connect(m_cropRadio, &QRadioButton::toggled, this, &RotateCropWidget::updateModeUi);
    connect(m_applyBtn, &QPushButton::clicked, this, &RotateCropWidget::runApply);

    updateModeUi();
    applyTheme(m_settings->theme());
}

void RotateCropWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void RotateCropWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void RotateCropWidget::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_chooseBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 15));
    m_previewLabel->accentColor = p.accent;
    m_previewLabel->textColor = p.textSecondary;
    m_previewLabel->update();
}

void RotateCropWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void RotateCropWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            loadSourcePdf(u.toLocalFile());
            return;
        }
    }
}

void RotateCropWidget::updateModeUi() {
    const bool isRotate = m_rotateRadio->isChecked();
    m_rotatePanel->setVisible(isRotate);
    m_cropPanel->setVisible(!isRotate);
    m_previewLabel->showCropOverlay = !isRotate;
    updateCropPreview();

    if (isRotate) {
        m_applyBtn->setText("Rotate & Save As…");
        m_hintLabel->setText("Lossless PDF rotation — updates the page /Rotate flag without re-encoding images or text.");
    } else {
        m_applyBtn->setText("Crop & Save As…");
        m_hintLabel->setText("Adjusts each page's /CropBox losslessly (reversible in PDF viewers). Original file is preserved.");
    }
}

void RotateCropWidget::updateCropPreview() {
    const double pw = std::max(72.0, m_firstPageSizePt.width());
    const double ph = std::max(72.0, m_firstPageSizePt.height());
    m_previewLabel->topFrac = (m_topSpin->value() * kMmToPt) / ph;
    m_previewLabel->bottomFrac = (m_bottomSpin->value() * kMmToPt) / ph;
    m_previewLabel->leftFrac = (m_leftSpin->value() * kMmToPt) / pw;
    m_previewLabel->rightFrac = (m_rightSpin->value() * kMmToPt) / pw;
    m_previewLabel->update();
}

void RotateCropWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
}

void RotateCropWidget::loadSourcePdf(const QString& rawPath) {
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

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        const QSizeF sz = !openRes.value().pageSizesPts.isEmpty()
            ? openRes.value().pageSizesPts.first()
            : QSizeF(612.0, 792.0);
        auto imgRes = engine->renderPage(id, 0, 0.45, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, sz, img = std::move(img)]() {
                if (m_sourcePath != path) return;
                if (sz.width() > 10.0 && sz.height() > 10.0) {
                    m_firstPageSizePt = sz;
                }
                m_previewImage = img;
                m_previewLabel->image = img;
                updateCropPreview();
            }, Qt::QueuedConnection);
        }
    });
}

void RotateCropWidget::runApply() {
    if (m_sourcePath.isEmpty() || m_pageCount <= 0) {
        emit notifyRequested("Please choose a PDF file first.", 2);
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

    const bool isRotate = m_rotateRadio->isChecked();
    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    const QString suffix = isRotate ? "_rotated.pdf" : "_cropped.pdf";
    QString outPath = QFileDialog::getSaveFileName(
        this,
        isRotate ? "Save Rotated PDF As" : "Save Cropped PDF As",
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

    const int angle = m_angleCombo->currentData().toInt();
    const CropMarginsPt margins{
        m_topSpin->value() * kMmToPt,
        m_rightSpin->value() * kMmToPt,
        m_bottomSpin->value() * kMmToPt,
        m_leftSpin->value() * kMmToPt
    };

    m_applyBtn->setEnabled(false);
    m_progressBar->show();
    const QString src = m_sourcePath;

    (void)QtConcurrent::run([this, src, outPath, pages, isRotate, angle, margins]() {
        const Result<void> res = isRotate
            ? PdfOptimizeEngine::rotatePdf(src, outPath, pages, angle, false)
            : PdfOptimizeEngine::cropPdf(src, outPath, pages, margins, false);

        QMetaObject::invokeMethod(this, [this, res, outPath, isRotate]() {
            m_progressBar->hide();
            m_applyBtn->setEnabled(true);
            if (res.isErr()) {
                emit notifyRequested(QString("%1 failed: %2")
                                         .arg(isRotate ? "Rotate" : "Crop", res.error().message),
                                     3);
                return;
            }
            emit notifyRequested(
                QString("Saved %1 PDF to %2").arg(isRotate ? "rotated" : "cropped", QFileInfo(outPath).fileName()),
                1);
            emit openGeneratedPdfRequested(outPath);
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
