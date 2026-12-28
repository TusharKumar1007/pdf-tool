#include "ui/ToastBanner.hpp"
#include "ui/Icons.hpp"

#include <QHBoxLayout>

namespace pdfstudio {

ToastBanner::ToastBanner(QWidget* parent) : QFrame(parent) {
    setVisible(false);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 8, 10, 8);
    layout->setSpacing(10);

    m_label = new QLabel(this);
    m_label->setWordWrap(true);
    m_label->setStyleSheet("background: transparent; font-weight: 500;");

    m_closeBtn = new QPushButton(this);
    m_closeBtn->setIcon(Icons::get(IconId::Close, Qt::white, 15));
    m_closeBtn->setIconSize(QSize(15, 15));
    m_closeBtn->setFixedSize(26, 26);
    m_closeBtn->setCursor(Qt::PointingHandCursor);
    m_closeBtn->setStyleSheet("border: none; background: transparent; border-radius: 6px;");

    layout->addWidget(m_label, 1);
    layout->addWidget(m_closeBtn);

    connect(m_closeBtn, &QPushButton::clicked, this, &QWidget::hide);
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &QWidget::hide);
}

void ToastBanner::showMessage(const QString& text, Level level, int timeoutMs) {
    QString bg = "#2563EB";
    switch (level) {
    case Level::Success: bg = "#15803D"; break;
    case Level::Warning: bg = "#B45309"; break;
    case Level::Error:   bg = "#B91C1C"; break;
    case Level::Info:
    default:             bg = "#2563EB"; break;
    }
    setStyleSheet(QString("QFrame { background-color: %1; color: #FFFFFF; border-radius: 0px; } "
                          "QLabel, QPushButton { color: #FFFFFF; background: transparent; }")
                      .arg(bg));
    m_label->setText(text);
    setVisible(true);
    if (timeoutMs > 0) {
        m_timer.start(timeoutMs);
    } else {
        m_timer.stop();
    }
}

} // namespace pdfstudio
