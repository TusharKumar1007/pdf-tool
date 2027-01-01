#include "ui/ToolTheme.hpp"

#include <QColorDialog>
#include <QPainter>
#include <QVBoxLayout>
#include <algorithm>

namespace pdfstudio {

ToolTokens ToolTokens::forTheme(AppTheme theme, const QColor& accent, const QColor& accentEnd) {
    ToolTokens t;
    t.accent = accent;
    t.accentEnd = accentEnd.isValid() ? accentEnd : accent.darker(122);

    if (theme == AppTheme::Light) {
        t.bg = QColor("#F3F5FA");
        t.panel = QColor("#FFFFFF");
        t.panelHover = QColor("#F1F5F9");
        t.inputBg = QColor("#F8FAFC");
        t.border = QColor("#DCE1EC");
        t.textPrimary = QColor("#0F172A");
        t.textSecondary = QColor("#64748B");
        t.isDark = false;
    } else if (theme == AppTheme::EyeComfort) {
        t.bg = QColor("#EFE7D8");
        t.panel = QColor("#FAF4E8");
        t.panelHover = QColor("#EFE5D3");
        t.inputBg = QColor("#F3EBDD");
        t.border = QColor("#D6C7AC");
        t.textPrimary = QColor("#2B241A");
        t.textSecondary = QColor("#6D5E49");
        t.isDark = false;
    } else {
        t.bg = QColor("#080A1A");
        t.panel = QColor("#171B38");
        t.panelHover = QColor("#1F244A");
        t.inputBg = QColor("#0E1126");
        t.border = QColor(255, 255, 255, 24);
        t.textPrimary = QColor("#F8FAFC");
        t.textSecondary = QColor("#94A3B8");
        t.isDark = true;
    }
    return t;
}

QString buildToolScreenQss(const QString& rootObjectName, const ToolTokens& t) {
    const QString borderCss = t.isDark
        ? QString("rgba(255, 255, 255, 0.09)")
        : QString("rgba(15, 23, 42, 0.12)");
    const QString glowBg = t.isDark
        ? QString("qradialgradient(cx:0.42, cy:0.10, radius:0.95, fx:0.42, fy:0.08, stop:0 rgba(%1,%2,%3,0.16), stop:0.55 %4, stop:1 %4)")
              .arg(t.accent.red()).arg(t.accent.green()).arg(t.accent.blue()).arg(t.bg.name())
        : QString("qradialgradient(cx:0.42, cy:0.08, radius:0.95, fx:0.42, fy:0.06, stop:0 rgba(%1,%2,%3,0.08), stop:0.55 %4, stop:1 %4)")
              .arg(t.accent.red()).arg(t.accent.green()).arg(t.accent.blue()).arg(t.bg.name());
    const QString disabledText = t.isDark ? QString("rgba(248, 250, 252, 0.45)") : t.textSecondary.name();

    return QString(
        "QWidget#%1 { background: %2; }"
        "QFrame#ToolGlassPanel {"
        "  background: %3;"
        "  border: 1px solid %4;"
        "  border-radius: 20px;"
        "}"
        "QWidget#ToolScrollInner { background: transparent; border: none; }"
        "QLabel#ToolFieldLabel {"
        "  color: %5; font-size: 12px; font-weight: 500; background: transparent;"
        "}"
        "QCheckBox { color: %7; background: transparent; }"
        "QLineEdit#ToolInput, QSpinBox#ToolInput, QDoubleSpinBox#ToolInput, QComboBox#ToolInput {"
        "  background: %6; color: %7; border: 1px solid %4; border-radius: 10px;"
        "  min-height: 38px; max-height: 40px; padding: 0 10px; font-size: 13px; min-width: 0px;"
        "}"
        "QLineEdit#ToolInput:focus, QSpinBox#ToolInput:focus, QDoubleSpinBox#ToolInput:focus, QComboBox#ToolInput:focus {"
        "  border: 1.5px solid %8;"
        "}"
        "QComboBox#ToolInput QAbstractItemView {"
        "  background: %3; color: %7; border: 1px solid %4; border-radius: 10px;"
        "  padding: 4px; outline: none; selection-background-color: %8; selection-color: #FFFFFF;"
        "}"
        "QComboBox#ToolInput QAbstractItemView::item {"
        "  min-height: 30px; padding: 4px 10px; border-radius: 6px;"
        "}"
        "QComboBox#ToolInput QAbstractItemView::item:hover {"
        "  background: %11; color: %7;"
        "}"
        "QComboBox#ToolInput QAbstractItemView::item:selected {"
        "  background: %8; color: #FFFFFF;"
        "}"
        "QPushButton#ToolPrimaryBtn {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %8, stop:1 %9);"
        "  color: #FFFFFF; border: none; border-radius: 11px;"
        "  min-height: 42px; padding: 0 18px; font-size: 13.5px; font-weight: 600;"
        "}"
        "QPushButton#ToolPrimaryBtn:hover {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %10, stop:1 %8);"
        "}"
        "QPushButton#ToolPrimaryBtn:pressed {"
        "  background: %9;"
        "}"
        "QPushButton#ToolPrimaryBtn:disabled {"
        "  background: rgba(148, 163, 184, 0.25); color: %12;"
        "}"
        "QPushButton#ToolGhostBtn {"
        "  background: transparent; color: %7; border: 1px solid %4; border-radius: 10px;"
        "  min-height: 36px; padding: 0 14px; font-size: 12.5px; font-weight: 500;"
        "}"
        "QPushButton#ToolGhostBtn:hover { background: %11; border-color: %8; }"
    ).arg(rootObjectName,
          glowBg,
          t.panel.name(),
          borderCss,
          t.textSecondary.name(),
          t.inputBg.name(),
          t.textPrimary.name(),
          t.accent.name(),
          t.accentEnd.name(),
          t.accent.lighter(112).name(),
          t.panelHover.name(),
          disabledText);
}

// --- ToolHeaderBar ---

ToolHeaderBar::ToolHeaderBar(const QString& title,
                             IconId iconId,
                             const QString& actionText,
                             QWidget* parent)
    : QWidget(parent), m_iconId(iconId) {
    setObjectName("ToolHeaderBar");
    setFixedHeight(64);

    auto* hl = new QHBoxLayout(this);
    hl->setContentsMargins(20, 10, 20, 10);
    hl->setSpacing(12);

    m_backBtn = new QPushButton(this);
    m_backBtn->setObjectName("ToolBackBtn");
    m_backBtn->setFixedSize(36, 36);
    m_backBtn->setIconSize(QSize(16, 16));
    m_backBtn->setToolTip("Back to PDF Tools");
    m_backBtn->setCursor(Qt::PointingHandCursor);
    connect(m_backBtn, &QPushButton::clicked, this, &ToolHeaderBar::backClicked);

    m_iconTile = new QLabel(this);
    m_iconTile->setFixedSize(38, 38);
    m_iconTile->setAlignment(Qt::AlignCenter);

    m_titleLbl = new QLabel(title, this);
    m_titleLbl->setObjectName("ToolHeaderTitle");

    m_fileChip = new QLabel(this);
    m_fileChip->setObjectName("ToolFileChip");
    m_fileChip->setVisible(false);

    hl->addWidget(m_backBtn);
    hl->addWidget(m_iconTile);
    hl->addWidget(m_titleLbl);
    hl->addWidget(m_fileChip);
    hl->addStretch(1);

    m_rightSlot = new QHBoxLayout();
    m_rightSlot->setSpacing(8);
    hl->addLayout(m_rightSlot);

    if (!actionText.isEmpty()) {
        m_actionBtn = new QPushButton("  " + actionText, this);
        m_actionBtn->setObjectName("ToolGhostBtn");
        m_actionBtn->setIconSize(QSize(14, 14));
        m_actionBtn->setCursor(Qt::PointingHandCursor);
        connect(m_actionBtn, &QPushButton::clicked, this, &ToolHeaderBar::actionClicked);
        hl->addWidget(m_actionBtn);
    }
}

void ToolHeaderBar::setFileChip(const QString& text) {
    m_fileChip->setText(text);
    m_fileChip->setVisible(!text.trimmed().isEmpty());
}

void ToolHeaderBar::setActionVisible(bool visible) {
    if (m_actionBtn) m_actionBtn->setVisible(visible);
}

void ToolHeaderBar::addRightWidget(QWidget* w) {
    if (m_rightSlot && w) m_rightSlot->addWidget(w);
}

void ToolHeaderBar::applyTokens(const ToolTokens& t) {
    const QString borderCss = t.isDark ? "rgba(255, 255, 255, 0.10)" : t.border.name();
    setStyleSheet(QString(
        "QWidget#ToolHeaderBar { background: transparent; }"
        "QPushButton#ToolBackBtn { background: %1; border: 1px solid %2; border-radius: 10px; }"
        "QPushButton#ToolBackBtn:hover { border-color: %3; background: %4; }"
        "QLabel#ToolHeaderTitle { color: %5; font-size: 19px; font-weight: 700; background: transparent; }"
        "QLabel#ToolFileChip {"
        "  background: %1; color: %6; border: 1px solid %2; border-radius: 14px;"
        "  padding: 4px 12px; font-size: 12px;"
        "}"
    ).arg(t.panel.name(), borderCss, t.accent.name(), t.panelHover.name(),
          t.textPrimary.name(), t.textSecondary.name()));

    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, t.textPrimary, 16));
    m_iconTile->setStyleSheet(QString(
        "background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 %1, stop:1 %2);"
        "border-radius: 11px;"
    ).arg(t.accent.name(), t.accentEnd.name()));
    m_iconTile->setPixmap(Icons::get(m_iconId, Qt::white, 20).pixmap(20, 20));
    if (m_actionBtn) {
        m_actionBtn->setIcon(Icons::get(IconId::FolderOpen, t.textPrimary, 14));
    }
}

// --- ToolSegmentedControl ---

ToolSegmentedControl::ToolSegmentedControl(const QStringList& labels, QWidget* parent)
    : QFrame(parent) {
    setObjectName("ToolSegWrap");
    setFixedHeight(40);
    auto* hl = new QHBoxLayout(this);
    hl->setContentsMargins(4, 4, 4, 4);
    hl->setSpacing(4);

    for (int i = 0; i < labels.size(); ++i) {
        auto* btn = new QPushButton(labels[i], this);
        btn->setCheckable(true);
        btn->setChecked(i == 0);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedHeight(32);
        connect(btn, &QPushButton::clicked, this, [this, i] { setCurrentIndex(i, true); });
        m_buttons.append(btn);
        hl->addWidget(btn, 1);
    }
}

void ToolSegmentedControl::setCurrentIndex(int index, bool emitSignal) {
    if (index < 0 || index >= m_buttons.size()) return;
    m_currentIndex = index;
    refreshStyles();
    if (emitSignal) {
        emit currentIndexChanged(index);
    }
}

void ToolSegmentedControl::applyTokens(const ToolTokens& t) {
    m_tokens = t;
    refreshStyles();
}

void ToolSegmentedControl::refreshStyles() {
    const QString borderCss = m_tokens.isDark ? "rgba(255, 255, 255, 0.09)" : m_tokens.border.name();
    setStyleSheet(QString(
        "QFrame#ToolSegWrap { background: %1; border: 1px solid %2; border-radius: 11px; }"
    ).arg(m_tokens.inputBg.name(), borderCss));

    for (int i = 0; i < m_buttons.size(); ++i) {
        const bool active = (i == m_currentIndex);
        m_buttons[i]->setChecked(active);
        if (active) {
            m_buttons[i]->setStyleSheet(QString(
                "QPushButton { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 %1, stop:1 %2);"
                "  color: #FFFFFF; border: none; border-radius: 8px; font-size: 12.5px; font-weight: 600;"
                "  padding: 0 8px; min-width: 0px; }"
            ).arg(m_tokens.accent.name(), m_tokens.accentEnd.name()));
        } else {
            m_buttons[i]->setStyleSheet(QString(
                "QPushButton { background: transparent; color: %1; border: none; border-radius: 8px;"
                "  font-size: 12.5px; font-weight: 500; padding: 0 8px; min-width: 0px; }"
                "QPushButton:hover { color: %2; background: %3; }"
            ).arg(m_tokens.textSecondary.name(), m_tokens.textPrimary.name(), m_tokens.panelHover.name()));
        }
    }
}

// --- ToolValueSlider ---

class AccentPaintSlider : public QSlider {
public:
    explicit AccentPaintSlider(Qt::Orientation o, QWidget* parent = nullptr) : QSlider(o, parent) {
        setMinimumHeight(22);
        setCursor(Qt::PointingHandCursor);
    }
    QColor trackColor = QColor("#252A4A");
    QColor fillColor = QColor("#E8467C");
    QColor thumbColor = QColor("#FFFFFF");

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        constexpr qreal kH = 5.0;
        constexpr qreal kR = 7.0;
        const qreal cy = height() * 0.5;
        const qreal left = kR + 1.0;
        const qreal right = width() - kR - 1.0;
        const qreal span = std::max<qreal>(1.0, right - left);
        const qreal t = (maximum() > minimum())
            ? static_cast<qreal>(value() - minimum()) / static_cast<qreal>(maximum() - minimum())
            : 0.0;
        const qreal x = left + t * span;

        p.setPen(Qt::NoPen);
        p.setBrush(trackColor);
        p.drawRoundedRect(QRectF(left, cy - kH * 0.5, span, kH), kH * 0.5, kH * 0.5);
        p.setBrush(fillColor);
        p.drawRoundedRect(QRectF(left, cy - kH * 0.5, std::max<qreal>(0.0, x - left), kH), kH * 0.5, kH * 0.5);
        p.setPen(QPen(fillColor, 1.5));
        p.setBrush(thumbColor);
        p.drawEllipse(QPointF(x, cy), kR, kR);
    }
};

ToolValueSlider::ToolValueSlider(const QString& label,
                                 int minVal,
                                 int maxVal,
                                 int initialVal,
                                 const QString& suffix,
                                 QWidget* parent)
    : QWidget(parent), m_suffix(suffix) {
    auto* vl = new QVBoxLayout(this);
    vl->setContentsMargins(0, 0, 0, 0);
    vl->setSpacing(4);

    auto* top = new QHBoxLayout();
    m_label = new QLabel(label, this);
    m_label->setObjectName("ToolFieldLabel");
    m_valLabel = new QLabel(QString("%1%2").arg(initialVal).arg(suffix), this);
    m_valLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    top->addWidget(m_label);
    top->addStretch(1);
    top->addWidget(m_valLabel);

    auto* s = new AccentPaintSlider(Qt::Horizontal, this);
    s->setRange(minVal, maxVal);
    s->setValue(initialVal);
    m_slider = s;

    connect(m_slider, &QSlider::valueChanged, this, [this](int val) {
        m_valLabel->setText(QString("%1%2").arg(val).arg(m_suffix));
        emit valueChanged(val);
    });

    vl->addLayout(top);
    vl->addWidget(m_slider);
}

int ToolValueSlider::value() const {
    return m_slider ? m_slider->value() : 0;
}

void ToolValueSlider::setValue(int val) {
    if (m_slider) m_slider->setValue(val);
}

void ToolValueSlider::applyTokens(const ToolTokens& t) {
    m_label->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 500; background: transparent;")
                               .arg(t.textSecondary.name()));
    m_valLabel->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 600; background: transparent;")
                                  .arg(t.textPrimary.name()));
    if (auto* s = static_cast<AccentPaintSlider*>(m_slider)) {
        s->trackColor = t.isDark ? QColor(255, 255, 255, 30) : t.border;
        s->fillColor = t.accent;
        s->thumbColor = Qt::white;
        s->update();
    }
}

// --- ToolColorSwatches ---

ToolColorSwatches::ToolColorSwatches(const QVector<QColor>& presets,
                                     const QColor& initial,
                                     QWidget* parent)
    : QWidget(parent), m_presets(presets), m_color(initial) {
    auto* hl = new QHBoxLayout(this);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setSpacing(8);

    for (const QColor& c : m_presets) {
        auto* btn = new QPushButton(this);
        btn->setFixedSize(26, 26);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setProperty("swatchColor", c);
        connect(btn, &QPushButton::clicked, this, [this, c] { setColor(c, true); });
        m_swatchBtns.append(btn);
        hl->addWidget(btn);
    }

    m_hexBtn = new QPushButton(initial.name().toUpper(), this);
    m_hexBtn->setFixedHeight(26);
    m_hexBtn->setCursor(Qt::PointingHandCursor);
    m_hexBtn->setToolTip("Pick custom color");
    connect(m_hexBtn, &QPushButton::clicked, this, [this] {
        const QColor picked = QColorDialog::getColor(m_color, this, "Choose Color");
        if (picked.isValid()) {
            setColor(picked, true);
        }
    });
    hl->addWidget(m_hexBtn);
    hl->addStretch(1);
    refresh();
}

void ToolColorSwatches::setColor(const QColor& c, bool emitSignal) {
    if (!c.isValid()) return;
    m_color = c;
    refresh();
    if (emitSignal) emit colorChanged(m_color);
}

void ToolColorSwatches::applyTokens(const ToolTokens& t) {
    m_tokens = t;
    refresh();
}

void ToolColorSwatches::refresh() {
    for (QPushButton* btn : m_swatchBtns) {
        const QColor c = btn->property("swatchColor").value<QColor>();
        const bool selected = (c.name().compare(m_color.name(), Qt::CaseInsensitive) == 0);
        btn->setStyleSheet(QString(
            "QPushButton { background: %1; border-radius: 13px; border: %2px solid %3; }"
            "QPushButton:hover { border: 2px solid %4; }"
        ).arg(c.name(),
              selected ? "2.5" : "1",
              selected ? "#FFFFFF" : "rgba(255,255,255,0.22)",
              m_tokens.accent.name()));
    }
    if (m_hexBtn) {
        const QString borderCss = m_tokens.isDark ? "rgba(255,255,255,0.12)" : m_tokens.border.name();
        m_hexBtn->setText(m_color.name().toUpper());
        m_hexBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3;"
            "  border-radius: 8px; padding: 0 10px; font-size: 11.5px; font-weight: 600; }"
            "QPushButton:hover { border-color: %4; }"
        ).arg(m_tokens.inputBg.name(), m_tokens.textPrimary.name(), borderCss, m_tokens.accent.name()));
    }
}

// --- ToolPreviewBar ---

ToolPreviewBar::ToolPreviewBar(QWidget* parent) : QFrame(parent) {
    setObjectName("ToolPreviewBar");
    setFixedHeight(38);
    auto* hl = new QHBoxLayout(this);
    hl->setContentsMargins(10, 4, 10, 4);
    hl->setSpacing(6);

    auto makeMiniBtn = [&](const QString& txt) {
        auto* b = new QPushButton(txt, this);
        b->setObjectName("ToolPreviewMiniBtn");
        b->setFixedSize(26, 26);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    m_prevBtn = makeMiniBtn("‹");
    m_pageLbl = new QLabel("Page 1 of 1", this);
    m_pageLbl->setObjectName("ToolPreviewInfo");
    m_nextBtn = makeMiniBtn("›");

    auto* sep = new QFrame(this);
    sep->setFixedSize(1, 16);
    sep->setStyleSheet("background: rgba(255,255,255,0.14);");

    m_zoomOutBtn = makeMiniBtn("−");
    m_zoomLbl = new QLabel("100%", this);
    m_zoomLbl->setObjectName("ToolPreviewInfo");
    m_zoomLbl->setFixedWidth(42);
    m_zoomLbl->setAlignment(Qt::AlignCenter);
    m_zoomInBtn = makeMiniBtn("+");

    hl->addWidget(m_prevBtn);
    hl->addWidget(m_pageLbl);
    hl->addWidget(m_nextBtn);
    hl->addSpacing(4);
    hl->addWidget(sep);
    hl->addSpacing(4);
    hl->addWidget(m_zoomOutBtn);
    hl->addWidget(m_zoomLbl);
    hl->addWidget(m_zoomInBtn);

    connect(m_prevBtn, &QPushButton::clicked, this, &ToolPreviewBar::prevPageRequested);
    connect(m_nextBtn, &QPushButton::clicked, this, &ToolPreviewBar::nextPageRequested);
    connect(m_zoomOutBtn, &QPushButton::clicked, this, &ToolPreviewBar::zoomOutRequested);
    connect(m_zoomInBtn, &QPushButton::clicked, this, &ToolPreviewBar::zoomInRequested);
}

void ToolPreviewBar::setPageState(int oneBasedPage, int totalPages) {
    const int tot = std::max(1, totalPages);
    const int cur = std::clamp(oneBasedPage, 1, tot);
    m_pageLbl->setText(QString("Page %1 of %2").arg(cur).arg(tot));
    m_prevBtn->setEnabled(cur > 1);
    m_nextBtn->setEnabled(cur < tot);
}

void ToolPreviewBar::setZoomPercent(int percent) {
    m_zoomLbl->setText(QString("%1%").arg(percent));
}

void ToolPreviewBar::applyTokens(const ToolTokens& t) {
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();
    setStyleSheet(QString(
        "QFrame#ToolPreviewBar { background: %1; border: 1px solid %2; border-radius: 19px; }"
        "QLabel#ToolPreviewInfo { color: %3; font-size: 12px; background: transparent; padding: 0 4px; }"
        "QPushButton#ToolPreviewMiniBtn {"
        "  background: transparent; color: %3; border: none; border-radius: 13px;"
        "  font-size: 16px; font-weight: 600; padding: 0px;"
        "  min-width: 26px; max-width: 26px; min-height: 26px; max-height: 26px;"
        "}"
        "QPushButton#ToolPreviewMiniBtn:hover { background: %4; color: %5; }"
        "QPushButton#ToolPreviewMiniBtn:disabled { color: rgba(148,163,184,0.35); }"
    ).arg(t.panel.name(), borderCss, t.textSecondary.name(), t.panelHover.name(), t.textPrimary.name()));
}

} // namespace pdfstudio
