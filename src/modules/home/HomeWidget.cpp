#include "modules/home/HomeWidget.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace pdfstudio {

HomeWidget::HomeWidget(SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_settings(settings) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(40, 36, 40, 36);
    root->setSpacing(22);

    auto* headerCol = new QVBoxLayout();
    headerCol->setSpacing(6);
    auto* title = new QLabel("Welcome to PDF Studio", this);
    title->setObjectName("TitleText");
    auto* subtitle = new QLabel(
        "Fast, private, offline-first PDF reading. Drag and drop any PDF into this window to open it instantly.",
        this);
    subtitle->setObjectName("SecondaryText");
    subtitle->setWordWrap(true);
    headerCol->addWidget(title);
    headerCol->addWidget(subtitle);
    root->addLayout(headerCol);

    // Hero action card
    auto* heroCard = new QFrame(this);
    heroCard->setObjectName("Card");
    auto* heroLayout = new QHBoxLayout(heroCard);
    heroLayout->setContentsMargins(24, 22, 24, 22);
    heroLayout->setSpacing(20);

    auto* heroTextLayout = new QVBoxLayout();
    heroTextLayout->setSpacing(4);
    auto* heroTitle = new QLabel("Open a PDF Document", heroCard);
    heroTitle->setObjectName("SectionTitle");
    auto* heroDesc = new QLabel(
        "Multi-tab reading, continuous & two-page views, lazy thumbnails, fast text search, and non-destructive reading modes.",
        heroCard);
    heroDesc->setObjectName("SecondaryText");
    heroDesc->setWordWrap(true);
    heroTextLayout->addWidget(heroTitle);
    heroTextLayout->addWidget(heroDesc);

    m_openBtn = new QPushButton("  Browse PDF…", heroCard);
    m_openBtn->setObjectName("PrimaryButton");
    m_openBtn->setIconSize(QSize(16, 16));
    m_openBtn->setMinimumHeight(40);
    m_openBtn->setMinimumWidth(148);
    m_openBtn->setCursor(Qt::PointingHandCursor);
    connect(m_openBtn, &QPushButton::clicked, this, &HomeWidget::openPdfRequested);

    heroLayout->addLayout(heroTextLayout, 1);
    heroLayout->addWidget(m_openBtn);
    root->addWidget(heroCard);

    // Quick PDF Tools row
    auto* toolsTitle = new QLabel("Quick Tools", this);
    toolsTitle->setObjectName("SectionTitle");
    root->addWidget(toolsTitle);

    auto* quickRow = new QHBoxLayout();
    quickRow->setSpacing(12);
    auto makeQuick = [&](const QString& label, int toolId) {
        auto* btn = new QPushButton("  " + label, this);
        btn->setMinimumHeight(46);
        btn->setIconSize(QSize(18, 18));
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, toolId] { emit openToolRequested(toolId); });
        return btn;
    };
    m_quickImgBtn = makeQuick("Image to PDF", 1);
    m_quickMergeBtn = makeQuick("Merge PDFs", 2);
    m_quickSplitBtn = makeQuick("Split PDF", 3);
    m_quickOrgBtn = makeQuick("Page Organizer", 4);
    quickRow->addWidget(m_quickImgBtn);
    quickRow->addWidget(m_quickMergeBtn);
    quickRow->addWidget(m_quickSplitBtn);
    quickRow->addWidget(m_quickOrgBtn);
    root->addLayout(quickRow);

    // Recent Documents section
    auto* recentHeader = new QHBoxLayout();
    auto* recentTitle = new QLabel("Recent Documents", this);
    recentTitle->setObjectName("SectionTitle");
    m_clearBtn = new QPushButton("  Clear", this);
    m_clearBtn->setObjectName("ToolbarChip");
    m_clearBtn->setIconSize(QSize(15, 15));
    m_clearBtn->setCursor(Qt::PointingHandCursor);
    connect(m_clearBtn, &QPushButton::clicked, this, [this] {
        m_settings->clearRecentDocuments();
    });
    recentHeader->addWidget(recentTitle);
    recentHeader->addStretch(1);
    recentHeader->addWidget(m_clearBtn);
    root->addLayout(recentHeader);

    m_recentList = new QListWidget(this);
    m_recentList->setObjectName("RecentList");
    m_recentList->setIconSize(QSize(20, 20));
    m_recentList->setSpacing(2);
    m_recentList->setMinimumHeight(220);
    connect(m_recentList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        const QString path = item->data(Qt::UserRole).toString();
        if (!path.isEmpty()) {
            emit openRecentRequested(path);
        }
    });
    root->addWidget(m_recentList, 1);

    connect(m_settings, &SettingsService::recentDocumentsChanged,
            this, &HomeWidget::refreshRecentDocuments);
    applyTheme(m_settings->theme());
}

void HomeWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_openBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 16));
    m_clearBtn->setIcon(Icons::get(IconId::Trash, p.textSecondary, 15));
    m_quickImgBtn->setIcon(Icons::get(IconId::Image, p.accent, 18));
    m_quickMergeBtn->setIcon(Icons::get(IconId::Merge, p.accent, 18));
    m_quickSplitBtn->setIcon(Icons::get(IconId::Split, p.accent, 18));
    m_quickOrgBtn->setIcon(Icons::get(IconId::Layers, p.accent, 18));
    refreshRecentDocuments();
}

void HomeWidget::refreshRecentDocuments() {
    m_recentList->clear();
    const ThemePalette p = ThemeService::paletteFor(m_theme);
    const QIcon fileIcon = Icons::get(IconId::FilePdf, p.accent, 20);
    const QStringList recents = m_settings->recentDocuments();
    if (recents.isEmpty()) {
        auto* empty = new QListWidgetItem("No recent documents yet — click \"Browse PDF…\" or drop a file here.");
        empty->setFlags(Qt::NoItemFlags);
        m_recentList->addItem(empty);
        return;
    }
    for (const QString& path : recents) {
        const QFileInfo info(path);
        const QString label = info.exists()
            ? QString("%1   —   %2").arg(info.fileName(), info.absolutePath())
            : QString("%1 (missing)   —   %2").arg(info.fileName(), info.absolutePath());
        auto* item = new QListWidgetItem(fileIcon, label);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
        m_recentList->addItem(item);
    }
}

} // namespace pdfstudio
