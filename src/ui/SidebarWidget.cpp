#include "ui/SidebarWidget.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QHBoxLayout>
#include <QVBoxLayout>

namespace pdfstudio {

SidebarWidget::SidebarWidget(QWidget* parent) : QWidget(parent) {
    setObjectName("Sidebar");
    setFixedWidth(226);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 16, 14, 14);
    layout->setSpacing(6);

    // Header row: brand icon + title + collapse button
    auto* headerRow = new QHBoxLayout();
    headerRow->setContentsMargins(4, 0, 0, 10);
    headerRow->setSpacing(8);

    m_brandIcon = new QLabel(this);
    m_brandIcon->setFixedSize(24, 24);
    m_brandIcon->setStyleSheet("background: transparent;");

    auto* brand = new QLabel("PDF Studio", this);
    brand->setObjectName("BrandTitle");

    m_collapseBtn = new QPushButton(this);
    m_collapseBtn->setObjectName("IconButton");
    m_collapseBtn->setIconSize(QSize(17, 17));
    m_collapseBtn->setToolTip("Hide sidebar (Ctrl+B)");
    m_collapseBtn->setCursor(Qt::PointingHandCursor);

    headerRow->addWidget(m_brandIcon);
    headerRow->addWidget(brand, 1);
    headerRow->addWidget(m_collapseBtn);
    layout->addLayout(headerRow);

    // Primary action button
    m_openBtn = new QPushButton("  Open PDF", this);
    m_openBtn->setObjectName("PrimaryButton");
    m_openBtn->setIconSize(QSize(16, 16));
    m_openBtn->setMinimumHeight(38);
    m_openBtn->setCursor(Qt::PointingHandCursor);
    m_openBtn->setToolTip("Open one or more PDF documents (Ctrl+O)");
    layout->addWidget(m_openBtn);
    layout->addSpacing(12);

    auto* navLabel = new QLabel("NAVIGATION", this);
    navLabel->setObjectName("SecondaryText");
    navLabel->setStyleSheet("font-size: 10.5px; font-weight: 700; letter-spacing: 0.8px; padding: 0px 10px 4px 10px;");
    layout->addWidget(navLabel);

    m_homeBtn = new QPushButton("  Home", this);
    m_readerBtn = new QPushButton("  PDF Reader", this);
    m_toolsBtn = new QPushButton("  PDF Tools", this);
    m_settingsBtn = new QPushButton("  Settings", this);

    for (auto* btn : {m_homeBtn, m_readerBtn, m_toolsBtn, m_settingsBtn}) {
        btn->setObjectName("NavButton");
        btn->setCheckable(true);
        btn->setIconSize(QSize(17, 17));
        btn->setMinimumHeight(38);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setCursor(Qt::PointingHandCursor);
    }

    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);
    m_group->addButton(m_homeBtn, static_cast<int>(NavPage::Home));
    m_group->addButton(m_readerBtn, static_cast<int>(NavPage::Reader));
    m_group->addButton(m_toolsBtn, static_cast<int>(NavPage::Tools));
    m_group->addButton(m_settingsBtn, static_cast<int>(NavPage::Settings));

    layout->addWidget(m_homeBtn);
    layout->addWidget(m_readerBtn);
    layout->addWidget(m_toolsBtn);
    layout->addStretch(1);
    layout->addWidget(m_settingsBtn);

    auto* version = new QLabel("v2.2.0 · Offline-first", this);
    version->setObjectName("SecondaryText");
    version->setStyleSheet("font-size: 11px; padding: 6px 10px 0px 10px;");
    layout->addWidget(version);

    connect(m_collapseBtn, &QPushButton::clicked, this, &SidebarWidget::collapseRequested);
    connect(m_openBtn, &QPushButton::clicked, this, &SidebarWidget::openPdfRequested);
    connect(m_group, &QButtonGroup::idClicked, this, [this](int id) {
        emit pageSelected(static_cast<NavPage>(id));
    });

    m_homeBtn->setChecked(true);
    applyTheme(AppTheme::Light);
}

void SidebarWidget::setActivePage(NavPage page) {
    if (auto* btn = m_group->button(static_cast<int>(page))) {
        btn->setChecked(true);
    }
}

void SidebarWidget::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    const QPixmap brandPm(":/icons/brand_mark.png");
    if (!brandPm.isNull()) {
        m_brandIcon->setPixmap(brandPm.scaled(24, 24, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else {
        m_brandIcon->setPixmap(Icons::get(IconId::BrandPdf, p.accent, 22).pixmap(22, 22));
    }
    m_collapseBtn->setIcon(Icons::get(IconId::PanelLeft, p.textSecondary, 17));
    m_openBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 16));
    m_homeBtn->setIcon(Icons::getDual(IconId::Home, p.textSecondary, p.accent, 17));
    m_readerBtn->setIcon(Icons::getDual(IconId::BookOpen, p.textSecondary, p.accent, 17));
    m_toolsBtn->setIcon(Icons::getDual(IconId::Wrench, p.textSecondary, p.accent, 17));
    m_settingsBtn->setIcon(Icons::getDual(IconId::Settings, p.textSecondary, p.accent, 17));
}

} // namespace pdfstudio
