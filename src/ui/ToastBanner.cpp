#include "ui/ToastBanner.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QHBoxLayout>

namespace pdfstudio {

ToastBanner::ToastBanner(QWidget* parent) : QFrame(parent) {
    setVisible(false);
    setStyleSheet("ToastBanner { background: transparent; border: none; }");

    auto* outer = new QHBoxLayout(this);
    outer->setContentsMargins(16, 10, 16, 4);
    outer->setSpacing(0);

    m_card = new QFrame(this);
    m_card->setObjectName("ToastCard");
    auto* layout = new QHBoxLayout(m_card);
    layout->setContentsMargins(14, 10, 10, 10);
    layout->setSpacing(10);

    m_badge = new QLabel(m_card);
    m_badge->setFixedSize(22, 22);
    m_badge->setAlignment(Qt::AlignCenter);

    m_label = new QLabel(m_card);
    m_label->setWordWrap(true);
    m_label->setStyleSheet("background: transparent; font-size: 13px; font-weight: 500;");

    m_closeBtn = new QPushButton(m_card);
    m_closeBtn->setIconSize(QSize(13, 13));
    m_closeBtn->setFixedSize(28, 28);
    m_closeBtn->setToolTip("Dismiss");
    m_closeBtn->setCursor(Qt::PointingHandCursor);

    layout->addWidget(m_badge, 0, Qt::AlignVCenter);
    layout->addWidget(m_label, 1, Qt::AlignVCenter);
    layout->addWidget(m_closeBtn, 0, Qt::AlignVCenter);
    outer->addWidget(m_card, 1);

    connect(m_closeBtn, &QPushButton::clicked, this, &QWidget::hide);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &QWidget::hide);
    restyle();
}

void ToastBanner::applyTheme(AppTheme theme) {
    m_theme = theme;
    restyle();
}

void ToastBanner::restyle() {
    const ThemePalette p = ThemeService::paletteFor(m_theme);
    const bool isDark = p.isDark;

    QString accent = "#3B82F6";
    QString tintBg = isDark ? "#17253B" : "#EFF6FF";
    QString border = isDark ? "#26446E" : "#BFDBFE";
    QString glyph = "i";

    switch (m_level) {
    case Level::Success:
        accent = isDark ? "#34D399" : "#059669";
        tintBg = isDark ? "#102820" : "#ECFDF5";
        border = isDark ? "#1E513E" : "#A7F3D0";
        glyph = QString::fromUtf8("\xE2\x9C\x93"); // ✓
        break;
    case Level::Warning:
        accent = isDark ? "#FBBF24" : "#D97706";
        tintBg = isDark ? "#2B2110" : "#FFFBEB";
        border = isDark ? "#59411A" : "#FDE68A";
        glyph = "!";
        break;
    case Level::Error:
        accent = isDark ? "#F87171" : "#DC2626";
        tintBg = isDark ? "#2D1618" : "#FEF2F2";
        border = isDark ? "#5C262B" : "#FECACA";
        glyph = "!";
        break;
    case Level::Info:
    default:
        accent = isDark ? "#60A5FA" : "#2563EB";
        tintBg = isDark ? "#17253B" : "#EFF6FF";
        border = isDark ? "#26446E" : "#BFDBFE";
        glyph = "i";
        break;
    }

    m_card->setStyleSheet(QString(
        "QFrame#ToastCard {"
        "  background-color: %1;"
        "  border: 1px solid %2;"
        "  border-left: 3px solid %3;"
        "  border-radius: 10px;"
        "}")
        .arg(tintBg, border, accent));

    m_badge->setText(glyph);
    m_badge->setStyleSheet(QString(
        "QLabel {"
        "  background-color: %1;"
        "  color: %2;"
        "  border-radius: 11px;"
        "  font-size: 12px;"
        "  font-weight: 700;"
        "}")
        .arg(accent, isDark ? "#111216" : "#FFFFFF"));

    m_label->setStyleSheet(QString(
        "background: transparent; color: %1; font-size: 13px; font-weight: 500;")
        .arg(p.textPrimary.name()));

    m_closeBtn->setIcon(Icons::get(IconId::Close, p.textSecondary, 13));
    m_closeBtn->setStyleSheet(QString(
        "QPushButton { background: transparent; border: none; border-radius: 14px; padding: 0;"
        " min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; }"
        "QPushButton:hover { background-color: %1; }")
        .arg(border));
}

void ToastBanner::showMessage(const QString& text, Level level, int timeoutMs) {
    m_level = level;
    restyle();
    m_label->setText(text);
    setVisible(true);
    if (timeoutMs > 0) {
        m_timer.start(timeoutMs);
    } else {
        m_timer.stop();
    }
}

} // namespace pdfstudio
