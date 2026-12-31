#include "modules/settings/SettingsWidget.hpp"

#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace pdfstudio {

SettingsWidget::SettingsWidget(SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_settings(settings) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(40, 36, 40, 36);
    root->setSpacing(22);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(6);
    auto* title = new QLabel("Settings", this);
    title->setObjectName("TitleText");
    auto* subtitle = new QLabel("Customize appearance, reading defaults, storage, and render performance.", this);
    subtitle->setObjectName("SecondaryText");
    headerCol->addWidget(title);
    headerCol->addWidget(subtitle);
    root->addLayout(headerCol);

    auto* card = new QFrame(this);
    card->setObjectName("Card");
    auto* form = new QFormLayout(card);
    form->setContentsMargins(24, 22, 24, 22);
    form->setHorizontalSpacing(20);
    form->setVerticalSpacing(14);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);

    m_themeCombo = new QComboBox(card);
    m_themeCombo->addItems({"Light Mode", "Dark Mode", "Eye Comfort Mode"});
    m_themeCombo->setCurrentIndex(static_cast<int>(m_settings->theme()));
    connect(m_themeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_settings->setTheme(static_cast<AppTheme>(idx));
    });
    form->addRow("Application Theme:", m_themeCombo);

    m_readingModeCombo = new QComboBox(card);
    m_readingModeCombo->addItems({"Light (Original)", "Dark (Non-destructive)", "Eye Comfort (Warm Paper)"});
    m_readingModeCombo->setCurrentIndex(static_cast<int>(m_settings->defaultReadingMode()));
    connect(m_readingModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_settings->setDefaultReadingMode(static_cast<ReadingMode>(idx));
    });
    form->addRow("Default Reading Mode:", m_readingModeCombo);

    m_defaultZoomCombo = new QComboBox(card);
    m_defaultZoomCombo->addItem("75%", 0.75);
    m_defaultZoomCombo->addItem("100%", 1.0);
    m_defaultZoomCombo->addItem("125%", 1.25);
    m_defaultZoomCombo->addItem("150%", 1.5);
    const double curZoom = m_settings->defaultZoom();
    int zoomIdx = 1;
    for (int i = 0; i < m_defaultZoomCombo->count(); ++i) {
        if (qAbs(m_defaultZoomCombo->itemData(i).toDouble() - curZoom) < 0.01) {
            zoomIdx = i;
            break;
        }
    }
    m_defaultZoomCombo->setCurrentIndex(zoomIdx);
    connect(m_defaultZoomCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        m_settings->setDefaultZoom(m_defaultZoomCombo->itemData(idx).toDouble());
        m_settings->sync();
    });
    form->addRow("Default Zoom:", m_defaultZoomCombo);

    m_rememberLastDocCheck = new QCheckBox("Reopen last document on startup", card);
    m_rememberLastDocCheck->setChecked(m_settings->rememberLastDocument());
    connect(m_rememberLastDocCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setRememberLastDocument(on);
        m_settings->sync();
    });
    form->addRow("Startup:", m_rememberLastDocCheck);

    auto* outRow = new QHBoxLayout();
    outRow->setSpacing(10);
    m_outputFolderEdit = new QLineEdit(m_settings->defaultOutputFolder(), card);
    auto* browseBtn = new QPushButton("Browse…", card);
    browseBtn->setObjectName("SecondaryButton");
    browseBtn->setMinimumWidth(96);
    browseBtn->setCursor(Qt::PointingHandCursor);
    connect(browseBtn, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(
            this, "Select Default Output Folder", m_outputFolderEdit->text());
        if (!dir.isEmpty()) {
            m_outputFolderEdit->setText(dir);
            m_settings->setDefaultOutputFolder(dir);
            m_settings->sync();
        }
    });
    connect(m_outputFolderEdit, &QLineEdit::editingFinished, this, [this] {
        m_settings->setDefaultOutputFolder(m_outputFolderEdit->text());
        m_settings->sync();
    });
    outRow->addWidget(m_outputFolderEdit, 1);
    outRow->addWidget(browseBtn);
    form->addRow("Default Output Folder:", outRow);

    m_cacheMBSpin = new QSpinBox(card);
    m_cacheMBSpin->setRange(64, 1024);
    m_cacheMBSpin->setSingleStep(64);
    m_cacheMBSpin->setSuffix(" MB");
    m_cacheMBSpin->setValue(m_settings->maxCacheMB());
    connect(m_cacheMBSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int mb) {
        m_settings->setMaxCacheMB(mb);
        m_settings->sync();
        emit cacheLimitChanged(mb);
    });
    form->addRow("Render Cache Limit:", m_cacheMBSpin);

    auto* showPopupCheck = new QCheckBox("Show bottom-right popup after saving/exporting files", card);
    showPopupCheck->setChecked(m_settings->showOutputPopup());
    connect(showPopupCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setShowOutputPopup(on);
        m_settings->sync();
    });
    connect(m_settings, &SettingsService::outputPopupSettingChanged, showPopupCheck, [showPopupCheck](bool on) {
        showPopupCheck->blockSignals(true);
        showPopupCheck->setChecked(on);
        showPopupCheck->blockSignals(false);
    });
    form->addRow("Output Notifications:", showPopupCheck);

    root->addWidget(card);

    auto* aboutCard = new QFrame(this);
    aboutCard->setObjectName("Card");
    auto* aboutLayout = new QVBoxLayout(aboutCard);
    aboutLayout->setContentsMargins(20, 16, 20, 16);
    auto* aboutTitle = new QLabel("About PDF Studio", aboutCard);
    aboutTitle->setObjectName("SectionTitle");
    auto* aboutBody = new QLabel(
        "Version 2.2.0\n"
        "Engine: C++20 · Qt 6.8.2 (LGPL v3) · PDFium (BSD/Apache-2.0) · QPDF (Apache-2.0)\n"
        "Offline-first: all document processing stays strictly on your device.",
        aboutCard);
    aboutBody->setObjectName("SecondaryText");
    aboutBody->setWordWrap(true);
    aboutLayout->addWidget(aboutTitle);
    aboutLayout->addWidget(aboutBody);
    root->addWidget(aboutCard);

    root->addStretch(1);
}

} // namespace pdfstudio
