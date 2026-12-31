#include "modules/rotate_crop/RotateCropWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/pdf/PdfOptimizeEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMetaObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <cmath>

namespace pdfstudio {

namespace {
constexpr double kMmToPt = 72.0 / 25.4;
} // namespace

class CropPreviewLabel : public QWidget {
public:
    explicit CropPreviewLabel(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(200, 260);
        setMouseTracking(true);
    }

    QImage image;
    QColor accentColor = QColor("#06B6D4");
    QColor textColor = QColor("#94A3B8");
    bool showCropOverlay = false;
    int previewAngle = 0; // 0, 90, 270, 180
    int zoomPercent = 100;
    QSize baseViewportSize;

    double topFrac = 0.0;
    double rightFrac = 0.0;
    double bottomFrac = 0.0;
    double leftFrac = 0.0;
    std::function<void(double topF, double rightF, double bottomF, double leftF)> onMarginsDragged;

    QSize computeTargetSize() const {
        if (image.isNull() || baseViewportSize.width() <= 40 || baseViewportSize.height() <= 40) {
            return baseViewportSize.expandedTo(QSize(260, 320));
        }
        const QImage rotated = rotatedImage();
        const QSize baseAvail = baseViewportSize - QSize(32, 32);
        const QSize baseFit = rotated.size().scaled(baseAvail, Qt::KeepAspectRatio);
        const QSize zoomed = baseFit * (zoomPercent / 100.0);
        return (zoomed + QSize(32, 32)).expandedTo(baseViewportSize);
    }

protected:
    QImage rotatedImage() const {
        if (image.isNull() || previewAngle == 0) return image;
        QTransform tr;
        tr.rotate(previewAngle);
        return image.transformed(tr, Qt::SmoothTransformation);
    }

    QRect currentImgRect() const {
        if (image.isNull()) return {};
        const QImage rot = rotatedImage();
        const QSize baseAvail = (baseViewportSize.width() > 40 && baseViewportSize.height() > 40)
            ? (baseViewportSize - QSize(32, 32))
            : (size() - QSize(28, 28));
        const QSize avail = baseAvail * (zoomPercent / 100.0);
        if (avail.width() <= 0 || avail.height() <= 0) return {};
        const QSize fit = rot.size().scaled(avail, Qt::KeepAspectRatio);
        return QRect((width() - fit.width()) / 2,
                     (height() - fit.height()) / 2,
                     fit.width(), fit.height());
    }

    QRectF currentKeepRect(const QRect& imgRect) const {
        const double lf = std::clamp(leftFrac, 0.0, 0.48);
        const double rf = std::clamp(rightFrac, 0.0, 0.48);
        const double tf = std::clamp(topFrac, 0.0, 0.48);
        const double bf = std::clamp(bottomFrac, 0.0, 0.48);
        return QRectF(
            imgRect.left() + imgRect.width() * lf,
            imgRect.top() + imgRect.height() * tf,
            imgRect.width() * (1.0 - lf - rf),
            imgRect.height() * (1.0 - tf - bf));
    }

    enum class DragEdge { None, Top, Bottom, Left, Right };

    DragEdge hitTestEdge(const QPointF& pos) const {
        if (!showCropOverlay || image.isNull()) return DragEdge::None;
        const QRect imgRect = currentImgRect();
        if (imgRect.isEmpty()) return DragEdge::None;
        const QRectF kr = currentKeepRect(imgRect);
        constexpr double kHit = 10.0;
        if (pos.x() >= kr.left() - kHit && pos.x() <= kr.right() + kHit) {
            if (std::abs(pos.y() - kr.top()) <= kHit) return DragEdge::Top;
            if (std::abs(pos.y() - kr.bottom()) <= kHit) return DragEdge::Bottom;
        }
        if (pos.y() >= kr.top() - kHit && pos.y() <= kr.bottom() + kHit) {
            if (std::abs(pos.x() - kr.left()) <= kHit) return DragEdge::Left;
            if (std::abs(pos.x() - kr.right()) <= kHit) return DragEdge::Right;
        }
        return DragEdge::None;
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton && showCropOverlay) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            m_dragEdge = hitTestEdge(event->position());
#else
            m_dragEdge = hitTestEdge(event->localPos());
#endif
            if (m_dragEdge != DragEdge::None) {
                event->accept();
                return;
            }
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF p = event->position();
#else
        const QPointF p = event->localPos();
#endif
        if (m_dragEdge == DragEdge::None) {
            const DragEdge e = hitTestEdge(p);
            if (e == DragEdge::Top || e == DragEdge::Bottom) setCursor(Qt::SizeVerCursor);
            else if (e == DragEdge::Left || e == DragEdge::Right) setCursor(Qt::SizeHorCursor);
            else unsetCursor();
            QWidget::mouseMoveEvent(event);
            return;
        }
        const QRect imgRect = currentImgRect();
        if (imgRect.width() <= 1 || imgRect.height() <= 1) return;
        if (m_dragEdge == DragEdge::Top) {
            topFrac = std::clamp((p.y() - imgRect.top()) / imgRect.height(), 0.0, 0.48);
        } else if (m_dragEdge == DragEdge::Bottom) {
            bottomFrac = std::clamp((imgRect.bottom() - p.y()) / imgRect.height(), 0.0, 0.48);
        } else if (m_dragEdge == DragEdge::Left) {
            leftFrac = std::clamp((p.x() - imgRect.left()) / imgRect.width(), 0.0, 0.48);
        } else if (m_dragEdge == DragEdge::Right) {
            rightFrac = std::clamp((imgRect.right() - p.x()) / imgRect.width(), 0.0, 0.48);
        }
        if (onMarginsDragged) onMarginsDragged(topFrac, rightFrac, bottomFrac, leftFrac);
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        m_dragEdge = DragEdge::None;
        QWidget::mouseReleaseEvent(event);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        if (image.isNull()) {
            p.setPen(textColor);
            p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                       "Choose or drop a PDF to rotate or crop with live preview.");
            return;
        }

        const QRect imgRect = currentImgRect();
        if (imgRect.isEmpty()) return;

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 60));
        p.drawRoundedRect(imgRect.adjusted(-2, 4, 4, 6), 4, 4);

        const qreal dpr = devicePixelRatioF();
        QPixmap pm = QPixmap::fromImage(
            rotatedImage().scaled(imgRect.size() * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pm.setDevicePixelRatio(dpr);
        p.drawPixmap(imgRect, pm);

        if (showCropOverlay) {
            const QRectF keepRect = currentKeepRect(imgRect);
            const QColor shade(0, 0, 0, 125);
            p.fillRect(QRectF(imgRect.left(), imgRect.top(), imgRect.width(), keepRect.top() - imgRect.top()), shade);
            p.fillRect(QRectF(imgRect.left(), keepRect.bottom(), imgRect.width(), imgRect.bottom() - keepRect.bottom()), shade);
            p.fillRect(QRectF(imgRect.left(), keepRect.top(), keepRect.left() - imgRect.left(), keepRect.height()), shade);
            p.fillRect(QRectF(keepRect.right(), keepRect.top(), imgRect.right() - keepRect.right(), keepRect.height()), shade);

            p.setPen(QPen(accentColor, 2.0, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(keepRect);

            // Crisp pill handles on the 4 edges
            p.setPen(Qt::NoPen);
            p.setBrush(accentColor);
            p.drawRoundedRect(QRectF(keepRect.center().x() - 14, keepRect.top() - 3, 28, 6), 3, 3);
            p.drawRoundedRect(QRectF(keepRect.center().x() - 14, keepRect.bottom() - 3, 28, 6), 3, 3);
            p.drawRoundedRect(QRectF(keepRect.left() - 3, keepRect.center().y() - 14, 6, 28), 3, 3);
            p.drawRoundedRect(QRectF(keepRect.right() - 3, keepRect.center().y() - 14, 6, 28), 3, 3);
        }
    }

private:
    DragEdge m_dragEdge = DragEdge::None;
};

RotateCropWidget::RotateCropWidget(DocumentManager* docManager,
                                   SettingsService* settings,
                                   QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("RotateCropScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_header = new ToolHeaderBar("Rotate & Crop", IconId::RotateCw, "Change file", this);
    root->addWidget(m_header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 12, 24, 24);
    body->setSpacing(24);

    // Center scrollable live preview
    auto* prevCol = new QVBoxLayout();
    prevCol->setSpacing(12);
    m_previewScroll = new QScrollArea(this);
    m_previewScroll->setFrameShape(QFrame::NoFrame);
    m_previewScroll->setAlignment(Qt::AlignCenter);
    m_previewScroll->setWidgetResizable(false);
    m_previewScroll->setStyleSheet("QScrollArea { background: transparent; border: none; }"
                                   "QScrollArea > QWidget > QWidget { background: transparent; }");
    m_previewScroll->setFocusPolicy(Qt::StrongFocus);
    m_previewLabel = new CropPreviewLabel(m_previewScroll);
    m_previewScroll->setWidget(m_previewLabel);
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

    // Right glass settings panel (fixed width prevents shake)
    m_settingsPanel = new QFrame(this);
    m_settingsPanel->setObjectName("ToolGlassPanel");
    m_settingsPanel->setFixedWidth(340);
    m_settingsPanel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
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

    m_modeSeg = new ToolSegmentedControl({"Rotate", "Crop"}, inner);
    il->addWidget(m_modeSeg);

    // Rotate panel
    m_rotatePanel = new QWidget(inner);
    m_rotatePanel->setObjectName("ToolScrollInner");
    auto* rl = new QVBoxLayout(m_rotatePanel);
    rl->setContentsMargins(0, 2, 0, 0);
    rl->setSpacing(10);
    addFieldLabel(rl, "Angle", m_rotatePanel);
    m_angleSeg = new ToolSegmentedControl({"90° CW", "90° CCW", "180°"}, m_rotatePanel);
    rl->addWidget(m_angleSeg);
    il->addWidget(m_rotatePanel);

    // Crop panel
    m_cropPanel = new QWidget(inner);
    m_cropPanel->setObjectName("ToolScrollInner");
    auto* cl = new QVBoxLayout(m_cropPanel);
    cl->setContentsMargins(0, 2, 0, 0);
    cl->setSpacing(10);
    addFieldLabel(cl, "Margins (drag preview handles or enter mm)", m_cropPanel);

    auto* cg = new QGridLayout();
    cg->setHorizontalSpacing(10);
    cg->setVerticalSpacing(6);
    auto makeMarginSpin = [this]() {
        auto* s = new QDoubleSpinBox(m_cropPanel);
        s->setObjectName("ToolInput");
        s->setMinimumWidth(0);
        s->setRange(0.0, 120.0);
        s->setDecimals(1);
        s->setSingleStep(1.0);
        s->setSuffix(" mm");
        s->setValue(0.0);
        connect(s, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, &RotateCropWidget::updateCropPreview);
        return s;
    };
    auto makeMiniLbl = [&](const QString& txt) {
        auto* l = new QLabel(txt, m_cropPanel);
        l->setObjectName("ToolFieldLabel");
        return l;
    };
    m_topSpin = makeMarginSpin();
    m_bottomSpin = makeMarginSpin();
    m_leftSpin = makeMarginSpin();
    m_rightSpin = makeMarginSpin();

    cg->addWidget(makeMiniLbl("Top"), 0, 0);
    cg->addWidget(makeMiniLbl("Bottom"), 0, 1);
    cg->addWidget(m_topSpin, 1, 0);
    cg->addWidget(m_bottomSpin, 1, 1);
    cg->addWidget(makeMiniLbl("Left"), 2, 0);
    cg->addWidget(makeMiniLbl("Right"), 2, 1);
    cg->addWidget(m_leftSpin, 3, 0);
    cg->addWidget(m_rightSpin, 3, 1);
    cg->setColumnStretch(0, 1);
    cg->setColumnStretch(1, 1);
    cl->addLayout(cg);

    m_resetCropBtn = new QPushButton("Reset margins", m_cropPanel);
    m_resetCropBtn->setObjectName("ToolGhostBtn");
    m_resetCropBtn->setCursor(Qt::PointingHandCursor);
    cl->addWidget(m_resetCropBtn);
    il->addWidget(m_cropPanel);

    // Sync dragged crop handles -> spinboxes
    m_previewLabel->onMarginsDragged = [this](double tf, double rf, double bf, double lf) {
        const double pw = std::max(72.0, m_firstPageSizePt.width());
        const double ph = std::max(72.0, m_firstPageSizePt.height());
        QSignalBlocker b1(m_topSpin), b2(m_bottomSpin), b3(m_leftSpin), b4(m_rightSpin);
        m_topSpin->setValue((tf * ph) / kMmToPt);
        m_bottomSpin->setValue((bf * ph) / kMmToPt);
        m_leftSpin->setValue((lf * pw) / kMmToPt);
        m_rightSpin->setValue((rf * pw) / kMmToPt);
    };

    // Shared Pages range input
    addFieldLabel(il, "Pages", inner);
    m_rangeEdit = new QLineEdit(inner);
    m_rangeEdit->setObjectName("ToolInput");
    m_rangeEdit->setPlaceholderText("All pages (e.g. 1-3, 5, 8-10)");
    il->addWidget(m_rangeEdit);

    auto* rangeHint = new QLabel("Leave blank to apply to all pages.", inner);
    rangeHint->setObjectName("ToolFieldLabel");
    rangeHint->setStyleSheet("font-size: 11px;");
    il->addWidget(rangeHint);

    m_hintLabel = new QLabel(inner);
    m_hintLabel->setObjectName("ToolFieldLabel");
    m_hintLabel->setWordWrap(true);
    il->addWidget(m_hintLabel);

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
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    fl->addWidget(m_progressBar);

    m_applyBtn = new QPushButton("Rotate && save as…", footer);
    m_applyBtn->setObjectName("ToolPrimaryBtn");
    m_applyBtn->setCursor(Qt::PointingHandCursor);
    fl->addWidget(m_applyBtn);

    spOuter->addWidget(footer);
    body->addWidget(m_settingsPanel);
    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &RotateCropWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, &RotateCropWidget::chooseSourcePdf);
    connect(m_modeSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int) { updateModeUi(); });
    connect(m_angleSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int) { updateCropPreview(); });
    connect(m_resetCropBtn, &QPushButton::clicked, this, [this] {
        m_topSpin->setValue(0.0);
        m_bottomSpin->setValue(0.0);
        m_leftSpin->setValue(0.0);
        m_rightSpin->setValue(0.0);
    });
    connect(m_applyBtn, &QPushButton::clicked, this, &RotateCropWidget::runApply);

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

void RotateCropWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void RotateCropWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void RotateCropWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // Rotate & Crop = #06B6D4 cyan -> #0284C7 blue
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#06B6D4"), QColor("#0284C7"));
    setStyleSheet(buildToolScreenQss("RotateCropScreen", t));
    m_header->applyTokens(t);
    m_modeSeg->applyTokens(t);
    m_angleSeg->applyTokens(t);
    m_previewBar->applyTokens(t);
    m_previewLabel->accentColor = t.accent;
    m_previewLabel->textColor = t.textSecondary;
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

void RotateCropWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updatePreviewSize();
}

void RotateCropWidget::updatePreviewSize() {
    if (!m_previewScroll || !m_previewLabel) return;
    const QSize vp = m_previewScroll->viewport()->size();
    if (vp.width() > 20 && vp.height() > 20) {
        m_previewLabel->baseViewportSize = vp;
        m_previewLabel->resize(m_previewLabel->computeTargetSize());
    }
}

void RotateCropWidget::setPreviewZoom(int percent) {
    const int clamped = std::clamp(percent, 50, 200);
    if (clamped == m_previewZoom) return;
    m_previewZoom = clamped;
    if (m_previewBar) m_previewBar->setZoomPercent(m_previewZoom);
    if (m_previewLabel) {
        m_previewLabel->zoomPercent = m_previewZoom;
        updatePreviewSize();
        m_previewLabel->update();
    }
}

bool RotateCropWidget::eventFilter(QObject* watched, QEvent* event) {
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
                if (event->type() == QEvent::ShortcutOverride) event->accept();
                else if (m_previewPage > 0) renderPreviewPage(m_previewPage - 1);
                return true;
            }
            if (ke->key() == Qt::Key_Right || ke->key() == Qt::Key_PageDown) {
                if (event->type() == QEvent::ShortcutOverride) event->accept();
                else if (m_previewPage + 1 < m_pageCount) renderPreviewPage(m_previewPage + 1);
                return true;
            }
        }
        if (watched == m_previewScroll->viewport() && event->type() == QEvent::MouseButtonPress) {
            m_previewScroll->setFocus(Qt::MouseFocusReason);
        }
    }
    return QWidget::eventFilter(watched, event);
}

void RotateCropWidget::updateModeUi() {
    const bool isRotate = (m_modeSeg->currentIndex() == 0);
    m_rotatePanel->setVisible(isRotate);
    m_cropPanel->setVisible(!isRotate);
    m_previewLabel->showCropOverlay = !isRotate;
    updateCropPreview();

    if (isRotate) {
        m_applyBtn->setText("Rotate && save as…");
        m_hintLabel->setText("Lossless PDF rotation — updates the page /Rotate flag without re-encoding images or text.");
    } else {
        m_applyBtn->setText("Crop && save as…");
        m_hintLabel->setText("Adjusts each page's /CropBox losslessly (reversible in PDF viewers). Original file is preserved.");
    }
}

void RotateCropWidget::updateCropPreview() {
    const bool isRotate = (m_modeSeg->currentIndex() == 0);
    const int angles[3] = {90, 270, 180};
    m_previewLabel->previewAngle = isRotate ? angles[std::clamp(m_angleSeg->currentIndex(), 0, 2)] : 0;

    const double pw = std::max(72.0, m_firstPageSizePt.width());
    const double ph = std::max(72.0, m_firstPageSizePt.height());
    m_previewLabel->topFrac = (m_topSpin->value() * kMmToPt) / ph;
    m_previewLabel->bottomFrac = (m_bottomSpin->value() * kMmToPt) / ph;
    m_previewLabel->leftFrac = (m_leftSpin->value() * kMmToPt) / pw;
    m_previewLabel->rightFrac = (m_rightSpin->value() * kMmToPt) / pw;
    updatePreviewSize();
    m_previewLabel->update();
}

void RotateCropWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
}

void RotateCropWidget::renderPreviewPage(int pageIndex) {
    if (m_sourcePath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) return;
    m_previewPage = pageIndex;
    m_previewBar->setPageState(pageIndex + 1, m_pageCount);

    const QString path = m_sourcePath;
    (void)QtConcurrent::run([this, path, pageIndex]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        const QSizeF sz = (pageIndex < openRes.value().pageSizesPts.size())
            ? openRes.value().pageSizesPts[pageIndex]
            : QSizeF(612.0, 792.0);
        auto imgRes = engine->renderPage(id, pageIndex, 1.0, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, pageIndex, sz, img = std::move(img)]() {
                if (m_sourcePath != path || m_previewPage != pageIndex) return;
                if (sz.width() > 10.0 && sz.height() > 10.0) m_firstPageSizePt = sz;
                m_previewLabel->image = img;
                updateCropPreview();
            }, Qt::QueuedConnection);
        }
    });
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
    m_header->setFileChip(QString("%1 · %2 page%3")
                              .arg(QFileInfo(path).fileName())
                              .arg(m_pageCount)
                              .arg(m_pageCount == 1 ? "" : "s"));
    if (m_previewScroll) m_previewScroll->setFocus(Qt::OtherFocusReason);
    renderPreviewPage(0);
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

    const bool isRotate = (m_modeSeg->currentIndex() == 0);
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

    const int angles[3] = {90, 270, 180};
    const int angle = angles[std::clamp(m_angleSeg->currentIndex(), 0, 2)];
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
