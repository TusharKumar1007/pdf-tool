#include "ui/OutputPopup.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QProcess>
#include <QUrl>
#include <QVBoxLayout>

namespace pdfstudio {

OutputPopup::OutputPopup(SettingsService* settings, QWidget* parent)
    : QFrame(parent), m_settings(settings) {
    setObjectName("OutputPopupCard");
    setFixedWidth(360);
    hide();

    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &QWidget::hide);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 14, 12);
    root->setSpacing(8);

    // Header row: status + close button
    auto* hdr = new QHBoxLayout();
    hdr->setSpacing(6);
    m_titleLbl = new QLabel("File Saved", this);
    m_titleLbl->setObjectName("OutputPopupTitle");
    m_closeBtn = new QPushButton(this);
    m_closeBtn->setObjectName("OutputPopupClose");
    m_closeBtn->setFixedSize(22, 22);
    m_closeBtn->setCursor(Qt::PointingHandCursor);
    m_closeBtn->setToolTip("Dismiss");
    hdr->addWidget(m_titleLbl, 1);
    hdr->addWidget(m_closeBtn);
    root->addLayout(hdr);

    // File name
    m_fileLbl = new QLabel(this);
    m_fileLbl->setObjectName("OutputPopupFile");
    m_fileLbl->setWordWrap(false);
    root->addWidget(m_fileLbl);

    // Action buttons row
    auto* btns = new QHBoxLayout();
    btns->setSpacing(8);
    m_explorerBtn = new QPushButton("Show in Folder", this);
    m_explorerBtn->setObjectName("SecondaryButton");
    m_explorerBtn->setCursor(Qt::PointingHandCursor);
    m_explorerBtn->setFixedHeight(30);

    m_openBtn = new QPushButton("Open", this);
    m_openBtn->setObjectName("PrimaryButton");
    m_openBtn->setCursor(Qt::PointingHandCursor);
    m_openBtn->setFixedHeight(30);
    m_openBtn->setMinimumWidth(72);

    btns->addWidget(m_explorerBtn);
    btns->addStretch(1);
    btns->addWidget(m_openBtn);
    root->addLayout(btns);

    // Opt-out checkbox
    m_dontShowCheck = new QCheckBox("Don't show this message again", this);
    m_dontShowCheck->setObjectName("OutputPopupCheck");
    m_dontShowCheck->setCursor(Qt::PointingHandCursor);
    root->addWidget(m_dontShowCheck);

    connect(m_closeBtn, &QPushButton::clicked, this, &QWidget::hide);
    connect(m_openBtn, &QPushButton::clicked, this, [this] {
        if (!m_filePath.isEmpty()) {
            emit openFileRequested(m_filePath);
        }
        hide();
    });
    connect(m_explorerBtn, &QPushButton::clicked, this, [this] {
        if (m_filePath.isEmpty()) return;
        const QString nativePath = QDir::toNativeSeparators(QFileInfo(m_filePath).absoluteFilePath());
#ifdef Q_OS_WIN
        QProcess::startDetached("explorer.exe", {QStringLiteral("/select,"), nativePath});
#else
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_filePath).absolutePath()));
#endif
        hide();
    });
    connect(m_dontShowCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_settings && checked) {
            m_settings->setShowOutputPopup(false);
            m_settings->sync();
            hide();
        }
    });

    applyTheme(AppTheme::Light);
}

void OutputPopup::showForFile(const QString& filePath, const QString& subtitle) {
    if (m_settings && !m_settings->showOutputPopup()) {
        return;
    }
    m_filePath = filePath;
    m_titleLbl->setText(subtitle);
    const QFileInfo fi(filePath);
    const QFontMetrics fm(m_fileLbl->font());
    m_fileLbl->setText(fm.elidedText(fi.fileName(), Qt::ElideMiddle, 320));
    m_fileLbl->setToolTip(fi.absoluteFilePath());
    m_openBtn->setVisible(fi.suffix().compare("pdf", Qt::CaseInsensitive) == 0);
    m_dontShowCheck->blockSignals(true);
    m_dontShowCheck->setChecked(false);
    m_dontShowCheck->blockSignals(false);

    adjustSize();
    repositionInParent();
    show();
    raise();
    m_timer.start(9000);
}

void OutputPopup::repositionInParent() {
    if (!parentWidget()) return;
    constexpr int kMargin = 18;
    const int x = parentWidget()->width() - width() - kMargin;
    const int y = parentWidget()->height() - height() - kMargin - 24; // Clear status bar
    move(std::max(8, x), std::max(8, y));
}

void OutputPopup::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);

    setStyleSheet(QString(
        "QFrame#OutputPopupCard {"
        "  background: %1;"
        "  border: 1px solid %2;"
        "  border-radius: 12px;"
        "}"
        "QLabel#OutputPopupTitle { font-size: 13px; font-weight: 600; color: %3; background: transparent; }"
        "QLabel#OutputPopupFile { font-size: 12px; color: %4; background: transparent; }"
        "QCheckBox#OutputPopupCheck { font-size: 11.5px; color: %4; background: transparent; }"
        "QPushButton#OutputPopupClose { background: transparent; border: none; border-radius: 11px; }"
        "QPushButton#OutputPopupClose:hover { background: %5; }"
    ).arg(p.surfaceBg.name(), p.border.name(), p.textPrimary.name(),
          p.textSecondary.name(), p.surfaceAltBg.name()));
    m_closeBtn->setIcon(Icons::get(IconId::Close, p.textSecondary, 12));
}

} // namespace pdfstudio
