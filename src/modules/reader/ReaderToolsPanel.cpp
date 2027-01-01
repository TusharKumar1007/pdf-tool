#include "modules/reader/ReaderToolsPanel.hpp"
#include "settings/ThemeService.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace pdfstudio {

ReaderToolsPanel::ReaderToolsPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("ReaderToolsPanel");
    setMinimumWidth(210);
    setMaximumWidth(360);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header
    auto* hdr = new QWidget(this);
    hdr->setObjectName("ReaderToolsHeader");
    hdr->setFixedHeight(44);
    auto* hl = new QHBoxLayout(hdr);
    hl->setContentsMargins(14, 0, 10, 0);
    auto* title = new QLabel("Tools", hdr);
    title->setObjectName("ReaderToolsTitle");
    m_closeBtn = new QPushButton(hdr);
    m_closeBtn->setObjectName("IconButton");
    m_closeBtn->setFixedSize(26, 26);
    m_closeBtn->setIconSize(QSize(13, 13));
    m_closeBtn->setToolTip("Hide Tools panel");
    m_closeBtn->setCursor(Qt::PointingHandCursor);
    connect(m_closeBtn, &QPushButton::clicked, this, &ReaderToolsPanel::closeRequested);
    hl->addWidget(title, 1);
    hl->addWidget(m_closeBtn);
    root->addWidget(hdr);

    // Scrollable categorized tool sections
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto* content = new QWidget(scroll);
    content->setObjectName("ReaderToolsContent");
    auto* cl = new QVBoxLayout(content);
    cl->setContentsMargins(10, 10, 10, 14);
    cl->setSpacing(10);

    addCategorySection(cl, "Convert", {
        {1,  IconId::Image,       "#2563EB", "Image to PDF"},
        {2,  IconId::Merge,       "#7C3AED", "Merge PDFs"},
        {3,  IconId::Split,       "#10B981", "Split PDF"},
        {11, IconId::ConvertSwap, "#0D9488", "Document Converter"},
    });
    addCategorySection(cl, "Organize", {
        {4,  IconId::Layers,      "#F59E0B", "Page Organizer"},
    });
    addCategorySection(cl, "Edit && Enhance", {
        {13, IconId::TypeText,    "#8B5CF6", "Edit PDF Text"},
        {6,  IconId::FitPage,     "#0891B2", "Compress PDF"},
        {7,  IconId::RotateCw,    "#3B82F6", "Rotate && Crop"},
        {8,  IconId::Info,        "#6366F1", "Metadata Editor"},
        {12, IconId::Search,      "#06B6D4", "OCR && Scanned Docs"},
    });
    addCategorySection(cl, "Security", {
        {9,  IconId::Palette,     "#16A34A", "Watermark && Numbers"},
        {10, IconId::Shield,      "#E11D48", "Protect && Unlock"},
    });

    cl->addStretch(1);
    scroll->setWidget(content);
    root->addWidget(scroll, 1);

    applyTheme(AppTheme::Light);
}

QWidget* ReaderToolsPanel::addCategorySection(
    QVBoxLayout* parentLayout,
    const QString& title,
    const QVector<std::tuple<int, IconId, QString, QString>>& items) {
    auto* card = new QFrame(this);
    card->setObjectName("ReaderToolGroup");
    auto* vl = new QVBoxLayout(card);
    vl->setContentsMargins(8, 6, 8, 8);
    vl->setSpacing(4);

    auto* toggle = new QPushButton(card);
    toggle->setObjectName("ReaderToolGroupHdr");
    toggle->setCheckable(true);
    toggle->setChecked(true);
    toggle->setCursor(Qt::PointingHandCursor);
    toggle->setText(title + "  ▾");

    auto* body = new QWidget(card);
    body->setObjectName("ReaderToolGroupBody");
    auto* bl = new QVBoxLayout(body);
    bl->setContentsMargins(0, 4, 0, 2);
    bl->setSpacing(4);

    for (const auto& [toolId, iconId, badgeColor, label] : items) {
        auto* btn = new QPushButton(body);
        btn->setObjectName("ReaderToolRowBtn");
        btn->setFixedHeight(40);
        btn->setCursor(Qt::PointingHandCursor);

        auto* rLay = new QHBoxLayout(btn);
        rLay->setContentsMargins(8, 0, 10, 0);
        rLay->setSpacing(10);

        auto* badge = new QLabel(btn);
        badge->setFixedSize(26, 26);
        badge->setAlignment(Qt::AlignCenter);
        badge->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        badge->setStyleSheet(QString("background: %1; border-radius: 7px;").arg(badgeColor));

        QString cleanLabel = label;
        cleanLabel.replace("&&", "&");
        auto* lbl = new QLabel(cleanLabel, btn);
        lbl->setObjectName("ReaderToolRowText");
        lbl->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        rLay->addWidget(badge);
        rLay->addWidget(lbl, 1);

        connect(btn, &QPushButton::clicked, this, [this, toolId] {
            emit toolRequested(toolId);
        });
        bl->addWidget(btn);

        m_toolRefs.append({toolId, iconId, badgeColor, badge});
    }

    connect(toggle, &QPushButton::toggled, this, [body, toggle, title](bool open) {
        body->setVisible(open);
        toggle->setText(open ? (title + "  ▾") : (title + "  ▸"));
    });

    vl->addWidget(toggle);
    vl->addWidget(body);
    parentLayout->addWidget(card);
    return card;
}

void ReaderToolsPanel::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);

    for (const auto& ref : m_toolRefs) {
        if (ref.iconLbl) {
            ref.iconLbl->setPixmap(Icons::get(ref.iconId, Qt::white, 14).pixmap(14, 14));
        }
    }
    m_closeBtn->setIcon(Icons::get(IconId::Close, p.textSecondary, 12));

    QString hoverBg = "#E8F0FE";
    if (theme == AppTheme::Dark) hoverBg = "#1F2F4C";
    else if (theme == AppTheme::EyeComfort) hoverBg = "#E4D4BE";

    setStyleSheet(QString(
        "QWidget#ReaderToolsPanel, QWidget#ReaderToolsContent { background: %1; }"
        "QWidget#ReaderToolsHeader { background: %1; border-bottom: 1px solid %2; }"
        "QLabel#ReaderToolsTitle { font-size: 13.5px; font-weight: 600; color: %3; background: transparent; }"
        "QFrame#ReaderToolGroup { background: %4; border: 1px solid %2; border-radius: 10px; }"
        "QWidget#ReaderToolGroupBody { background: transparent; border: none; }"
        "QPushButton#ReaderToolGroupHdr {"
        "  background: transparent; border: none; color: %5; font-size: 11.5px;"
        "  font-weight: 600; text-align: left; padding: 4px 8px;"
        "}"
        "QPushButton#ReaderToolGroupHdr:hover { color: %3; }"
        "QPushButton#ReaderToolRowBtn { background: transparent; border: none; border-radius: 8px; padding: 0; }"
        "QPushButton#ReaderToolRowBtn:hover { background: %6; }"
        "QLabel#ReaderToolRowText { font-size: 12.5px; color: %3; background: transparent; }"
    ).arg(p.surfaceBg.name(),
          p.border.name(),
          p.textPrimary.name(),
          p.surfaceAltBg.name(),
          p.textSecondary.name(),
          hoverBg));
}

} // namespace pdfstudio
