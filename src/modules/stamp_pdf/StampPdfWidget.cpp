#include "modules/stamp_pdf/StampPdfWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/pdf/PdfMetadataAndStampEngine.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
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
#include <QPainter>
#include <QResizeEvent>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

class StampPreviewWidget : public QWidget {
public:
    explicit StampPreviewWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(200, 260);
    }

    QImage image;
    QSizeF pageSizePt{612.0, 792.0};
    QColor textColor = QColor("#94A3B8");
    bool isWatermark = true;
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

    QString wmText = "CONFIDENTIAL";
    double wmFontSizePt = 48.0;
    double wmAngle = 45.0;
    double wmOpacity = 0.25;
    QColor wmColor = QColor("#B42828");

    QString numSample = "Page 1 of 10";
    double numFontSizePt = 10.5;
    double numMarginMm = 12.0;
    PageNumberPosition numPos = PageNumberPosition::BottomCenter;
    QColor numColor = QColor("#323741");

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        if (image.isNull()) {
            p.setPen(textColor);
            p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                       "Choose or drop a PDF to see a live preview.");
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

        // Subtle soft shadow behind white page
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 60));
        p.drawRoundedRect(imgRect.adjusted(-2, 4, 4, 6), 4, 4);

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
    setObjectName("StampPdfScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Shared Header Bar
    m_header = new ToolHeaderBar("Watermark & Page Numbers", IconId::Shield, "Change file", this);
    root->addWidget(m_header);

    // Main split body: centered live preview + right glass settings panel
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
    m_preview = new StampPreviewWidget(m_previewScroll);
    m_previewScroll->setWidget(m_preview);
    m_previewScroll->setFocusPolicy(Qt::StrongFocus);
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

    // Right glass settings panel (20px radius, scrollable + pinned primary button)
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
    il->setSpacing(14);

    m_modeSeg = new ToolSegmentedControl({"Watermark", "Page numbers"}, inner);
    il->addWidget(m_modeSeg);

    auto addFieldLabel = [](QVBoxLayout* lay, const QString& txt, QWidget* parent) {
        auto* l = new QLabel(txt, parent);
        l->setObjectName("ToolFieldLabel");
        lay->addWidget(l);
        return l;
    };

    // --- Watermark controls ---
    m_wmPanel = new QWidget(inner);
    m_wmPanel->setObjectName("ToolScrollInner");
    auto* wl = new QVBoxLayout(m_wmPanel);
    wl->setContentsMargins(0, 0, 0, 0);
    wl->setSpacing(12);

    addFieldLabel(wl, "Text", m_wmPanel);
    m_wmTextEdit = new QLineEdit("CONFIDENTIAL", m_wmPanel);
    m_wmTextEdit->setObjectName("ToolInput");
    wl->addWidget(m_wmTextEdit);

    m_wmSizeSlider = new ToolValueSlider("Font size", 10, 160, 48, " pt", m_wmPanel);
    m_wmAngleSlider = new ToolValueSlider("Angle", -90, 90, 45, "°", m_wmPanel);
    m_wmOpacitySlider = new ToolValueSlider("Opacity", 5, 90, 25, "%", m_wmPanel);
    wl->addWidget(m_wmSizeSlider);
    wl->addWidget(m_wmAngleSlider);
    wl->addWidget(m_wmOpacitySlider);

    addFieldLabel(wl, "Color", m_wmPanel);
    m_wmColors = new ToolColorSwatches(
        {QColor("#B42828"), QColor("#4B5563"), QColor("#2563EB"),
         QColor("#16A34A"), QColor("#EA580C")},
        m_watermarkColor,
        m_wmPanel);
    wl->addWidget(m_wmColors);
    il->addWidget(m_wmPanel);

    // --- Page number controls ---
    m_numPanel = new QWidget(inner);
    m_numPanel->setObjectName("ToolScrollInner");
    auto* nl = new QVBoxLayout(m_numPanel);
    nl->setContentsMargins(0, 0, 0, 0);
    nl->setSpacing(12);

    addFieldLabel(nl, "Format", m_numPanel);
    m_numFormatCombo = new QComboBox(m_numPanel);
    m_numFormatCombo->setObjectName("ToolInput");
    m_numFormatCombo->addItems({"1, 2, 3…", "Page 1, Page 2…", "Page 1 of N"});
    m_numFormatCombo->setCurrentIndex(2);
    nl->addWidget(m_numFormatCombo);

    addFieldLabel(nl, "Position", m_numPanel);
    auto* posGrid = new QGridLayout();
    posGrid->setSpacing(6);
    m_posGroup = new QButtonGroup(this);
    m_posGroup->setExclusive(true);
    // Maps to PageNumberPosition: 0=BottomCenter, 1=BottomRight, 2=BottomLeft, 3=TopCenter, 4=TopRight, 5=TopLeft
    const int gridOrder[2][3] = {{5, 3, 4}, {2, 0, 1}};
    for (int r = 0; r < 2; ++r) {
        for (int c = 0; c < 3; ++c) {
            const int enumIdx = gridOrder[r][c];
            auto* b = new QPushButton("—", m_numPanel);
            b->setCheckable(true);
            b->setChecked(enumIdx == 0);
            b->setMinimumSize(0, 32);
            b->setMaximumHeight(32);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setCursor(Qt::PointingHandCursor);
            m_posGroup->addButton(b, enumIdx);
            posGrid->addWidget(b, r, c);
        }
    }
    nl->addLayout(posGrid);

    auto* row3 = new QGridLayout();
    row3->setHorizontalSpacing(8);
    row3->setVerticalSpacing(6);
    auto makeMiniLabel = [&](const QString& txt) {
        auto* l = new QLabel(txt, m_numPanel);
        l->setObjectName("ToolFieldLabel");
        return l;
    };
    m_numSizeSpin = new QDoubleSpinBox(m_numPanel);
    m_numSizeSpin->setObjectName("ToolInput");
    m_numSizeSpin->setMinimumWidth(0);
    m_numSizeSpin->setRange(6.0, 36.0);
    m_numSizeSpin->setSuffix(" pt");
    m_numSizeSpin->setValue(10.5);

    m_numMarginSpin = new QDoubleSpinBox(m_numPanel);
    m_numMarginSpin->setObjectName("ToolInput");
    m_numMarginSpin->setMinimumWidth(0);
    m_numMarginSpin->setRange(2.0, 40.0);
    m_numMarginSpin->setSuffix(" mm");
    m_numMarginSpin->setValue(12.0);

    m_numStartSpin = new QSpinBox(m_numPanel);
    m_numStartSpin->setObjectName("ToolInput");
    m_numStartSpin->setMinimumWidth(0);
    m_numStartSpin->setRange(0, 9999);
    m_numStartSpin->setValue(1);

    row3->addWidget(makeMiniLabel("Font size"), 0, 0);
    row3->addWidget(makeMiniLabel("Margin"), 0, 1);
    row3->addWidget(m_numSizeSpin, 1, 0);
    row3->addWidget(m_numMarginSpin, 1, 1);
    row3->addWidget(makeMiniLabel("Start at"), 2, 0);
    row3->addWidget(m_numStartSpin, 3, 0);
    row3->setColumnStretch(0, 1);
    row3->setColumnStretch(1, 1);
    nl->addLayout(row3);

    addFieldLabel(nl, "Color", m_numPanel);
    m_numColors = new ToolColorSwatches(
        {QColor("#B42828"), QColor("#323741"), QColor("#2563EB"),
         QColor("#16A34A"), QColor("#EA580C")},
        m_numberColor,
        m_numPanel);
    nl->addWidget(m_numColors);
    il->addWidget(m_numPanel);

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

    il->addStretch(1);
    scroll->setWidget(inner);
    spOuter->addWidget(scroll, 1);

    // Pinned bottom action bar
    auto* footer = new QWidget(m_settingsPanel);
    footer->setObjectName("ToolScrollInner");
    auto* fl = new QVBoxLayout(footer);
    fl->setContentsMargins(20, 10, 20, 20);
    fl->setSpacing(8);

    m_progressBar = new QProgressBar(footer);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    fl->addWidget(m_progressBar);

    m_applyBtn = new QPushButton("Apply watermark && save as…", footer);
    m_applyBtn->setObjectName("ToolPrimaryBtn");
    m_applyBtn->setCursor(Qt::PointingHandCursor);
    fl->addWidget(m_applyBtn);
    spOuter->addWidget(footer);

    body->addWidget(m_settingsPanel);
    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &StampPdfWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, &StampPdfWidget::chooseSourcePdf);
    connect(m_modeSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int) { updateModeUi(); });

    connect(m_wmTextEdit, &QLineEdit::textChanged, this, &StampPdfWidget::updatePreview);
    connect(m_wmSizeSlider, &ToolValueSlider::valueChanged, this, [this](int) { updatePreview(); });
    connect(m_wmAngleSlider, &ToolValueSlider::valueChanged, this, [this](int) { updatePreview(); });
    connect(m_wmOpacitySlider, &ToolValueSlider::valueChanged, this, [this](int) { updatePreview(); });
    connect(m_wmColors, &ToolColorSwatches::colorChanged, this, [this](const QColor& c) {
        m_watermarkColor = c;
        updatePreview();
    });

    connect(m_numFormatCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &StampPdfWidget::updatePreview);
    connect(m_posGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_numPosIndex = id;
        refreshAccentTheme();
        updatePreview();
    });
    connect(m_numSizeSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &StampPdfWidget::updatePreview);
    connect(m_numMarginSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &StampPdfWidget::updatePreview);
    connect(m_numStartSpin, qOverload<int>(&QSpinBox::valueChanged), this, &StampPdfWidget::updatePreview);
    connect(m_numColors, &ToolColorSwatches::colorChanged, this, [this](const QColor& c) {
        m_numberColor = c;
        updatePreview();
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

    connect(m_applyBtn, &QPushButton::clicked, this, &StampPdfWidget::runApply);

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
    m_theme = theme;
    refreshAccentTheme();
}

void StampPdfWidget::refreshAccentTheme() {
    const bool isWm = (m_modeSeg->currentIndex() == 0);
    // Watermark = #E8467C, Page Numbers = #8B5CF6
    const QColor accent = isWm ? QColor("#E8467C") : QColor("#8B5CF6");
    const QColor accentEnd = isWm ? QColor("#C0265E") : QColor("#6D28D9");
    const ToolTokens t = ToolTokens::forTheme(m_theme, accent, accentEnd);

    setStyleSheet(buildToolScreenQss("StampPdfScreen", t));
    m_header->applyTokens(t);
    m_modeSeg->applyTokens(t);
    m_previewBar->applyTokens(t);
    m_wmSizeSlider->applyTokens(t);
    m_wmAngleSlider->applyTokens(t);
    m_wmOpacitySlider->applyTokens(t);
    m_wmColors->applyTokens(t);
    m_numColors->applyTokens(t);

    if (m_posGroup) {
        const QString borderCss = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();
        for (auto* ab : m_posGroup->buttons()) {
            const bool active = ab->isChecked();
            ab->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border: %3 solid %4; border-radius: 8px;"
                "  font-weight: 700; padding: 0px; min-width: 0px; }"
                "QPushButton:hover { border-color: %5; }"
            ).arg(active ? QString("rgba(%1,%2,%3,0.22)").arg(accent.red()).arg(accent.green()).arg(accent.blue()) : t.inputBg.name(),
                  active ? accent.name() : t.textSecondary.name(),
                  active ? "1.5px" : "1px",
                  active ? accent.name() : borderCss,
                  accent.name()));
        }
    }

    m_preview->textColor = t.textSecondary;
    m_preview->update();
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

void StampPdfWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updatePreviewSize();
}

void StampPdfWidget::setPreviewZoom(int percent) {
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

void StampPdfWidget::keyPressEvent(QKeyEvent* event) {
    const QWidget* fw = focusWidget();
    const bool inTextInput = qobject_cast<const QLineEdit*>(fw)
        || qobject_cast<const QSpinBox*>(fw)
        || qobject_cast<const QDoubleSpinBox*>(fw);

    if (!inTextInput && m_pageCount > 1) {
        if (event->key() == Qt::Key_Left || event->key() == Qt::Key_PageUp) {
            if (m_previewPage > 0) renderPreviewPage(m_previewPage - 1);
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Right || event->key() == Qt::Key_PageDown) {
            if (m_previewPage + 1 < m_pageCount) renderPreviewPage(m_previewPage + 1);
            event->accept();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

bool StampPdfWidget::eventFilter(QObject* watched, QEvent* event) {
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

void StampPdfWidget::updatePreviewSize() {
    if (!m_previewScroll || !m_preview) return;
    const QSize vp = m_previewScroll->viewport()->size();
    if (vp.width() > 20 && vp.height() > 20) {
        m_preview->baseViewportSize = vp;
        const QSize target = m_preview->computeTargetSize();
        m_preview->resize(target);
    }
}

void StampPdfWidget::updateModeUi() {
    const bool isWm = (m_modeSeg->currentIndex() == 0);
    m_wmPanel->setVisible(isWm);
    m_numPanel->setVisible(!isWm);
    m_applyBtn->setText(isWm ? "Apply watermark && save as…" : "Add page numbers && save as…");
    refreshAccentTheme();
    updatePreview();
}

void StampPdfWidget::updatePreview() {
    m_preview->pageSizePt = m_firstPageSizePt;
    m_preview->isWatermark = (m_modeSeg->currentIndex() == 0);
    m_preview->wmText = m_wmTextEdit->text();
    m_preview->wmFontSizePt = m_wmSizeSlider->value();
    m_preview->wmAngle = m_wmAngleSlider->value();
    m_preview->wmOpacity = m_wmOpacitySlider->value() / 100.0;
    m_preview->wmColor = m_watermarkColor;

    const int startNum = m_numStartSpin->value();
    const int total = std::max(1, m_pageCount);
    const int curNum = startNum + m_previewPage;
    switch (m_numFormatCombo->currentIndex()) {
    case 0: m_preview->numSample = QString::number(curNum); break;
    case 1: m_preview->numSample = QString("Page %1").arg(curNum); break;
    default: m_preview->numSample = QString("Page %1 of %2").arg(curNum).arg(startNum + total - 1); break;
    }
    m_preview->numFontSizePt = m_numSizeSpin->value();
    m_preview->numMarginMm = m_numMarginSpin->value();
    m_preview->numPos = static_cast<PageNumberPosition>(m_numPosIndex);
    m_preview->numColor = m_numberColor;
    m_preview->update();
}

void StampPdfWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
}

void StampPdfWidget::renderPreviewPage(int pageIndex) {
    if (m_sourcePath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) return;
    m_previewPage = pageIndex;
    m_previewBar->setPageState(pageIndex + 1, m_pageCount);
    updatePreview();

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
                m_preview->image = img;
                updatePreviewSize();
                updatePreview();
            }, Qt::QueuedConnection);
        }
    });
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
    m_header->setFileChip(QString("%1 · %2 page%3")
                              .arg(QFileInfo(path).fileName())
                              .arg(m_pageCount)
                              .arg(m_pageCount == 1 ? "" : "s"));
    if (m_previewScroll) m_previewScroll->setFocus(Qt::OtherFocusReason);
    renderPreviewPage(0);
}

void StampPdfWidget::runApply() {
    if (m_sourcePath.isEmpty() || m_pageCount <= 0) {
        emit notifyRequested("Please choose a PDF file first.", 2);
        return;
    }
    const bool isWm = (m_modeSeg->currentIndex() == 0);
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
    wmOpts.fontSizePt = m_wmSizeSlider->value();
    wmOpts.angleDeg = m_wmAngleSlider->value();
    wmOpts.opacity = m_wmOpacitySlider->value() / 100.0;
    wmOpts.color = m_watermarkColor;
    wmOpts.zeroBasedPages = pages;

    PageNumberOptions numOpts;
    numOpts.format = static_cast<PageNumberFormat>(m_numFormatCombo->currentIndex());
    numOpts.position = static_cast<PageNumberPosition>(m_numPosIndex);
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
