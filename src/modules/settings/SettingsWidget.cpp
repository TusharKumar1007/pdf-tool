#include "modules/settings/SettingsWidget.hpp"
#include "ui/Icons.hpp"
#include "ui/ToolTheme.hpp"

#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QListView>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QVBoxLayout>

namespace pdfstudio {

namespace {

QFrame* makeSettingsCard(QWidget* parent, const QString& titleText, const QString& descText, QVBoxLayout** outBody) {
    auto* card = new QFrame(parent);
    card->setObjectName("SettingsCard");
    auto* lay = new QVBoxLayout(card);
    lay->setContentsMargins(24, 20, 24, 22);
    lay->setSpacing(14);

    auto* hdrCol = new QVBoxLayout();
    hdrCol->setSpacing(2);
    auto* title = new QLabel(titleText, card);
    title->setObjectName("SettingsCardTitle");
    auto* desc = new QLabel(descText, card);
    desc->setObjectName("SettingsCardDesc");
    hdrCol->addWidget(title);
    hdrCol->addWidget(desc);
    lay->addLayout(hdrCol);

    auto* sep = new QFrame(card);
    sep->setObjectName("SettingsSep");
    sep->setFixedHeight(1);
    lay->addWidget(sep);

    *outBody = lay;
    return card;
}

QHBoxLayout* makeSettingRow(QWidget* parent, const QString& labelText, const QString& hintText, QWidget* control) {
    auto* row = new QHBoxLayout();
    row->setSpacing(18);

    auto* left = new QVBoxLayout();
    left->setSpacing(2);
    auto* lbl = new QLabel(labelText, parent);
    lbl->setObjectName("SettingsRowLabel");
    lbl->setTextFormat(Qt::PlainText); // Never interpret '&' as mnemonic underscore
    left->addWidget(lbl);
    if (!hintText.isEmpty()) {
        auto* hint = new QLabel(hintText, parent);
        hint->setObjectName("SettingsRowHint");
        hint->setTextFormat(Qt::PlainText);
        hint->setWordWrap(true);
        left->addWidget(hint);
    }
    row->addLayout(left, 1);
    row->addWidget(control, 0, Qt::AlignVCenter);
    return row;
}

void styleComboPopup(QComboBox* combo) {
    auto* lv = new QListView(combo);
    lv->setFrameShape(QFrame::NoFrame);
    combo->setView(lv);
}

} // namespace

SettingsWidget::SettingsWidget(SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_settings(settings) {
    setObjectName("SettingsScreen");

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* page = new QWidget(scroll);
    page->setObjectName("SettingsPage");
    auto* pageLay = new QVBoxLayout(page);
    pageLay->setContentsMargins(36, 30, 36, 36);
    pageLay->setSpacing(18);

    // Header row with gradient icon tile
    auto* headerRow = new QHBoxLayout();
    headerRow->setSpacing(14);
    auto* iconTile = new QLabel(page);
    iconTile->setObjectName("SettingsIconTile");
    iconTile->setFixedSize(44, 44);
    iconTile->setAlignment(Qt::AlignCenter);
    iconTile->setPixmap(Icons::get(IconId::Settings, Qt::white, 22).pixmap(22, 22));

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(3);
    auto* title = new QLabel("Settings", page);
    title->setObjectName("SettingsTitle");
    auto* subtitle = new QLabel("Customize appearance, reading defaults, storage, and memory limits.", page);
    subtitle->setObjectName("SettingsSubtitle");
    headerCol->addWidget(title);
    headerCol->addWidget(subtitle);
    headerRow->addWidget(iconTile);
    headerRow->addLayout(headerCol, 1);
    pageLay->addLayout(headerRow);

    // Card 1: Appearance & Reading
    QVBoxLayout* appBody = nullptr;
    auto* appCard = makeSettingsCard(
        page,
        "Appearance & Reading",
        "Control theme colors, page rendering mood, and default startup behavior.",
        &appBody);

    m_themeCombo = new QComboBox(appCard);
    m_themeCombo->setObjectName("SettingsCombo");
    m_themeCombo->setFixedWidth(240);
    styleComboPopup(m_themeCombo);
    m_themeCombo->addItems({"Light Mode", "Dark Mode", "Eye Comfort Mode"});
    m_themeCombo->setCurrentIndex(static_cast<int>(m_settings->theme()));
    connect(m_themeCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        m_settings->setTheme(static_cast<AppTheme>(idx));
    });
    appBody->addLayout(makeSettingRow(
        appCard,
        "Application Theme",
        "Applies instantly across Home, Reader, Tools, and Settings.",
        m_themeCombo));

    m_readingModeCombo = new QComboBox(appCard);
    m_readingModeCombo->setObjectName("SettingsCombo");
    m_readingModeCombo->setFixedWidth(240);
    styleComboPopup(m_readingModeCombo);
    m_readingModeCombo->addItems({"Light (Original)", "Dark (Non-destructive)", "Eye Comfort (Warm Paper)"});
    m_readingModeCombo->setCurrentIndex(static_cast<int>(m_settings->defaultReadingMode()));
    connect(m_readingModeCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        m_settings->setDefaultReadingMode(static_cast<ReadingMode>(idx));
    });
    appBody->addLayout(makeSettingRow(
        appCard,
        "Default Reading Mode",
        "Choose how PDF pages are displayed when opened in the reader.",
        m_readingModeCombo));

    m_defaultZoomCombo = new QComboBox(appCard);
    m_defaultZoomCombo->setObjectName("SettingsCombo");
    m_defaultZoomCombo->setFixedWidth(240);
    styleComboPopup(m_defaultZoomCombo);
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
    connect(m_defaultZoomCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        m_settings->setDefaultZoom(m_defaultZoomCombo->itemData(idx).toDouble());
        m_settings->sync();
    });
    appBody->addLayout(makeSettingRow(
        appCard,
        "Default Zoom",
        "Initial zoom level for newly opened documents.",
        m_defaultZoomCombo));

    m_rememberLastDocCheck = new QCheckBox("Reopen last document on startup", appCard);
    m_rememberLastDocCheck->setObjectName("SettingsCheck");
    m_rememberLastDocCheck->setChecked(m_settings->rememberLastDocument());
    connect(m_rememberLastDocCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setRememberLastDocument(on);
        m_settings->sync();
    });
    appBody->addLayout(makeSettingRow(
        appCard,
        "Startup",
        "Automatically restore your most recent PDF tab when launching.",
        m_rememberLastDocCheck));

    pageLay->addWidget(appCard);

    // Card 2: Storage & Notifications
    QVBoxLayout* storageBody = nullptr;
    auto* storageCard = makeSettingsCard(
        page,
        "Storage & Notifications",
        "Configure default save locations and export feedback.",
        &storageBody);

    auto* outWrap = new QWidget(storageCard);
    outWrap->setObjectName("SettingsTransparent");
    auto* outRow = new QHBoxLayout(outWrap);
    outRow->setContentsMargins(0, 0, 0, 0);
    outRow->setSpacing(10);
    m_outputFolderEdit = new QLineEdit(m_settings->defaultOutputFolder(), outWrap);
    m_outputFolderEdit->setObjectName("SettingsInput");
    m_outputFolderEdit->setMinimumWidth(260);
    auto* browseBtn = new QPushButton("Browse…", outWrap);
    browseBtn->setObjectName("SettingsSecondaryBtn");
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
    storageBody->addLayout(makeSettingRow(
        storageCard,
        "Default Output Folder",
        "Used as the starting directory for exports and conversions.",
        outWrap));

    m_showPopupCheck = new QCheckBox("Show export popup", storageCard);
    m_showPopupCheck->setObjectName("SettingsCheck");
    m_showPopupCheck->setChecked(m_settings->showOutputPopup());
    connect(m_showPopupCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setShowOutputPopup(on);
        m_settings->sync();
    });
    connect(m_settings, &SettingsService::outputPopupSettingChanged, m_showPopupCheck, [this](bool on) {
        m_showPopupCheck->blockSignals(true);
        m_showPopupCheck->setChecked(on);
        m_showPopupCheck->blockSignals(false);
    });
    storageBody->addLayout(makeSettingRow(
        storageCard,
        "Output Notifications",
        "Display a quick bottom-right card after saving or exporting files.",
        m_showPopupCheck));

    pageLay->addWidget(storageCard);

    // Card 3: Performance & Cache Memory
    QVBoxLayout* perfBody = nullptr;
    auto* perfCard = makeSettingsCard(
        page,
        "Performance & Cache",
        "Tune memory budgets for page rendering and scanned-text OCR caching.",
        &perfBody);

    auto* renderWrap = new QWidget(perfCard);
    renderWrap->setObjectName("SettingsTransparent");
    auto* renderRow = new QHBoxLayout(renderWrap);
    renderRow->setContentsMargins(0, 0, 0, 0);
    renderRow->setSpacing(10);
    m_cacheMBSpin = new QSpinBox(renderWrap);
    m_cacheMBSpin->setObjectName("SettingsSpin");
    m_cacheMBSpin->setRange(32, 512);
    m_cacheMBSpin->setSingleStep(32);
    m_cacheMBSpin->setSuffix(" MB");
    m_cacheMBSpin->setFixedWidth(132);
    m_cacheMBSpin->setValue(m_settings->maxCacheMB());
    m_renderCacheBadge = new QLabel(QString("Active: %1 MB").arg(m_settings->maxCacheMB()), renderWrap);
    m_renderCacheBadge->setObjectName("SettingsSavedBadge");
    m_renderCacheBadge->setMinimumWidth(122);
    connect(m_cacheMBSpin, &QSpinBox::valueChanged, this, [this](int mb) {
        m_settings->setMaxCacheMB(mb);
        m_settings->sync();
        m_renderCacheBadge->setText(QString("✓ Saved (%1 MB)").arg(mb));
        emit cacheLimitChanged(mb);
    });
    renderRow->addWidget(m_cacheMBSpin);
    renderRow->addWidget(m_renderCacheBadge);
    perfBody->addLayout(makeSettingRow(
        perfCard,
        "Render Cache Limit",
        "Maximum RAM used for rendered reader pages and thumbnails (32–512 MB).",
        renderWrap));

    auto* editorWrap = new QWidget(perfCard);
    editorWrap->setObjectName("SettingsTransparent");
    auto* editorRow = new QHBoxLayout(editorWrap);
    editorRow->setContentsMargins(0, 0, 0, 0);
    editorRow->setSpacing(10);
    m_editorCacheSpin = new QSpinBox(editorWrap);
    m_editorCacheSpin->setObjectName("SettingsSpin");
    m_editorCacheSpin->setRange(32, 1024);
    m_editorCacheSpin->setSingleStep(32);
    m_editorCacheSpin->setSuffix(" MB");
    m_editorCacheSpin->setFixedWidth(132);
    m_editorCacheSpin->setValue(m_settings->editorCacheMB());
    m_editorCacheBadge = new QLabel(QString("Active: %1 MB").arg(m_settings->editorCacheMB()), editorWrap);
    m_editorCacheBadge->setObjectName("SettingsSavedBadge");
    m_editorCacheBadge->setMinimumWidth(122);
    connect(m_editorCacheSpin, &QSpinBox::valueChanged, this, [this](int mb) {
        m_settings->setEditorCacheMB(mb);
        m_settings->sync();
        m_editorCacheBadge->setText(QString("✓ Saved (%1 MB)").arg(mb));
    });
    editorRow->addWidget(m_editorCacheSpin);
    editorRow->addWidget(m_editorCacheBadge);
    perfBody->addLayout(makeSettingRow(
        perfCard,
        "Editor & OCR Cache",
        "Memory budget for high-DPI scanned pages and OCR word maps in Edit PDF Text (32–1024 MB).",
        editorWrap));

    pageLay->addWidget(perfCard);

    // Card 4: About PDF Studio
    auto* aboutCard = new QFrame(page);
    aboutCard->setObjectName("SettingsCard");
    auto* aboutRow = new QHBoxLayout(aboutCard);
    aboutRow->setContentsMargins(24, 18, 24, 18);
    aboutRow->setSpacing(16);

    auto* aboutCol = new QVBoxLayout();
    aboutCol->setSpacing(4);
    auto* aboutTitle = new QLabel("PDF Studio", aboutCard);
    aboutTitle->setObjectName("SettingsCardTitle");
    auto* aboutBody = new QLabel(
        "C++20 · Qt 6.8.2 (LGPL v3) · PDFium (BSD/Apache-2.0) · QPDF (Apache-2.0)\n"
        "100% offline-first: all document processing stays strictly on your device.",
        aboutCard);
    aboutBody->setObjectName("SettingsRowHint");
    aboutBody->setWordWrap(true);
    aboutCol->addWidget(aboutTitle);
    aboutCol->addWidget(aboutBody);
    aboutRow->addLayout(aboutCol, 1);

    auto* verPill = new QLabel("v2.6.0", aboutCard);
    verPill->setObjectName("SettingsVersionPill");
    verPill->setAlignment(Qt::AlignCenter);
    aboutRow->addWidget(verPill, 0, Qt::AlignVCenter);
    pageLay->addWidget(aboutCard);

    pageLay->addStretch(1);
    scroll->setWidget(page);
    outer->addWidget(scroll);

    applyTheme(m_settings->theme());
    connect(m_settings, &SettingsService::themeChanged, this, &SettingsWidget::applyTheme);
}

void SettingsWidget::applyTheme(AppTheme theme) {
    const ToolTokens t = ToolTokens::forTheme(theme, QColor("#4F7BFF"), QColor("#7C3AED"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();
    const QString cardBg = t.isDark ? "#11162F" : t.panel.name();
    const QString sepCss = t.isDark ? "rgba(255,255,255,0.07)" : t.border.name();
    const QString popupBg = t.isDark ? "#141A33" : t.panel.name();
    const QString popupHover = t.isDark ? "#1F294D" : t.panelHover.name();

    setStyleSheet(QString(
        "QWidget#SettingsScreen, QWidget#SettingsPage, QWidget#SettingsTransparent { background: transparent; border: none; }"
        "QLabel#SettingsIconTile {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #4F7BFF, stop:1 #7C3AED);"
        "  border-radius: 12px;"
        "}"
        "QLabel#SettingsTitle { color: %1; font-size: 24px; font-weight: 700; }"
        "QLabel#SettingsSubtitle { color: %2; font-size: 13.5px; }"
        "QFrame#SettingsCard {"
        "  background: %3; border: 1px solid %4; border-radius: 16px;"
        "}"
        "QFrame#SettingsSep { background: %5; border: none; }"
        "QLabel#SettingsCardTitle { color: %1; font-size: 15.5px; font-weight: 700; background: transparent; }"
        "QLabel#SettingsCardDesc { color: %2; font-size: 12.5px; background: transparent; }"
        "QLabel#SettingsRowLabel { color: %1; font-size: 13.5px; font-weight: 600; background: transparent; }"
        "QLabel#SettingsRowHint { color: %2; font-size: 12px; background: transparent; }"
        "QComboBox#SettingsCombo, QLineEdit#SettingsInput, QSpinBox#SettingsSpin {"
        "  background: %6; color: %1; border: 1px solid %4; border-radius: 10px;"
        "  min-height: 38px; padding: 0 12px; font-size: 13px;"
        "}"
        "QComboBox#SettingsCombo:hover, QLineEdit#SettingsInput:hover, QSpinBox#SettingsSpin:hover {"
        "  border-color: #4F7BFF;"
        "}"
        "QComboBox#SettingsCombo:focus, QLineEdit#SettingsInput:focus, QSpinBox#SettingsSpin:focus {"
        "  border: 1.5px solid #4F7BFF;"
        "}"
        "QComboBox#SettingsCombo::drop-down { border: none; width: 26px; }"
        "QPushButton#SettingsSecondaryBtn {"
        "  background: %6; color: %1; border: 1px solid %4; border-radius: 10px;"
        "  min-height: 38px; padding: 0 16px; font-size: 13px; font-weight: 600;"
        "}"
        "QPushButton#SettingsSecondaryBtn:hover { border-color: #4F7BFF; background: rgba(79,123,255,0.14); }"
        "QCheckBox#SettingsCheck { color: %1; font-size: 13px; font-weight: 500; spacing: 8px; }"
        "QLabel#SettingsSavedBadge {"
        "  color: #10B981; background: rgba(16,185,129,0.12); border: 1px solid rgba(16,185,129,0.32);"
        "  border-radius: 8px; padding: 6px 10px; font-size: 12px; font-weight: 600;"
        "}"
        "QLabel#SettingsVersionPill {"
        "  color: #FFFFFF; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #4F7BFF, stop:1 #7C3AED);"
        "  border-radius: 10px; padding: 6px 14px; font-size: 12.5px; font-weight: 700;"
        "}"
    ).arg(t.textPrimary.name(), t.textSecondary.name(), cardBg, borderCss, sepCss, t.inputBg.name()));

    const QString popupQss = QString(
        "QListView { background-color: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 4px; }"
        "QListView::item { background-color: %1; color: %2; padding: 7px 10px; border-radius: 6px; }"
        "QListView::item:hover { background-color: %4; }"
        "QListView::item:selected { background-color: #4F7BFF; color: #FFFFFF; }"
    ).arg(popupBg, t.textPrimary.name(), borderCss, popupHover);

    for (QComboBox* combo : {m_themeCombo, m_readingModeCombo, m_defaultZoomCombo}) {
        if (combo && combo->view()) {
            combo->view()->setAutoFillBackground(true);
            combo->view()->setStyleSheet(popupQss);
        }
    }
}

} // namespace pdfstudio
