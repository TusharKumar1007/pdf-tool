#include "modules/home/HomeWidget.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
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
    recentHeader->setSpacing(10);
    auto* recentTitle = new QLabel("Recent Documents", this);
    recentTitle->setObjectName("SectionTitle");

    m_recentSearchEdit = new QLineEdit(this);
    m_recentSearchEdit->setPlaceholderText("Find recent document…");
    m_recentSearchEdit->setClearButtonEnabled(true);
    m_recentSearchEdit->setFixedHeight(32);
    m_recentSearchEdit->setMinimumWidth(180);
    m_recentSearchEdit->setMaximumWidth(280);
    connect(m_recentSearchEdit, &QLineEdit::textChanged, this, [this] {
        refreshRecentDocuments();
    });

    m_clearBtn = new QPushButton("  Clear", this);
    m_clearBtn->setObjectName("ToolbarChip");
    m_clearBtn->setIconSize(QSize(15, 15));
    m_clearBtn->setCursor(Qt::PointingHandCursor);
    connect(m_clearBtn, &QPushButton::clicked, this, [this] {
        if (m_settings->recentDocuments().isEmpty()) {
            return;
        }
        const auto ans = QMessageBox::question(
            this,
            "Clear Recent Documents",
            "Clear all recent documents from your history?\n\nYour PDF files on disk will not be deleted.",
            QMessageBox::Yes | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (ans == QMessageBox::Yes) {
            m_settings->clearRecentDocuments();
        }
    });
    recentHeader->addWidget(recentTitle);
    recentHeader->addStretch(1);
    recentHeader->addWidget(m_recentSearchEdit);
    recentHeader->addWidget(m_clearBtn);
    root->addLayout(recentHeader);

    m_recentList = new QListWidget(this);
    m_recentList->setObjectName("RecentList");
    m_recentList->setIconSize(QSize(20, 20));
    m_recentList->setSpacing(2);
    m_recentList->setMinimumHeight(220);
    m_recentList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_recentList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        const QString path = item->data(Qt::UserRole).toString();
        if (!path.isEmpty()) {
            emit openRecentRequested(path);
        }
    });
    connect(m_recentList, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* item = m_recentList->itemAt(pos);
        if (!item) return;
        const QString path = item->data(Qt::UserRole).toString();
        if (path.isEmpty()) return;

        QMenu menu(this);
        menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        menu.setAttribute(Qt::WA_TranslucentBackground);
        QAction* openAct = menu.addAction("Open");
        QAction* showAct = menu.addAction("Show in Explorer");
        menu.addSeparator();
        QAction* removeAct = menu.addAction("Remove from Recent");

        QAction* chosen = menu.exec(m_recentList->viewport()->mapToGlobal(pos));
        if (chosen == openAct) {
            emit openRecentRequested(path);
        } else if (chosen == showAct) {
            const QString nativePath = QFileInfo(path).absoluteFilePath().replace('/', '\\');
            QProcess::startDetached("explorer.exe", {QStringLiteral("/select,\"%1\"").arg(nativePath)});
        } else if (chosen == removeAct) {
            m_settings->removeRecentDocument(path);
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
    const QIcon closeIcon = Icons::get(IconId::Close, p.textSecondary, 13);
    const QStringList allRecents = m_settings->recentDocuments();
    m_clearBtn->setEnabled(!allRecents.isEmpty());
    const QString filter = m_recentSearchEdit ? m_recentSearchEdit->text().trimmed() : QString();

    if (allRecents.isEmpty()) {
        auto* empty = new QListWidgetItem("   No recent documents yet — click \"Browse PDF…\" or drop a file here.");
        empty->setFlags(Qt::NoItemFlags);
        empty->setSizeHint(QSize(0, 48));
        m_recentList->addItem(empty);
        return;
    }

    QStringList recents;
    for (const QString& path : allRecents) {
        if (filter.isEmpty() || path.contains(filter, Qt::CaseInsensitive)) {
            recents.append(path);
        }
    }

    if (recents.isEmpty()) {
        auto* empty = new QListWidgetItem(
            QString("   No recent documents match \"%1\".").arg(filter));
        empty->setFlags(Qt::NoItemFlags);
        empty->setSizeHint(QSize(0, 48));
        m_recentList->addItem(empty);
        return;
    }

    for (const QString& path : recents) {
        const QFileInfo info(path);
        const QString label = info.exists()
            ? QString("%1   —   %2").arg(info.fileName(), info.absolutePath())
            : QString("%1 (missing)   —   %2").arg(info.fileName(), info.absolutePath());

        auto* item = new QListWidgetItem();
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
        item->setSizeHint(QSize(0, 44));
        m_recentList->addItem(item);

        auto* row = new QWidget(m_recentList);
        row->setStyleSheet("background: transparent;");
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(12, 0, 8, 0);
        hl->setSpacing(10);

        auto* iconLbl = new QLabel(row);
        iconLbl->setPixmap(fileIcon.pixmap(18, 18));
        iconLbl->setFixedSize(20, 20);
        iconLbl->setAlignment(Qt::AlignCenter);
        iconLbl->setStyleSheet("background: transparent;");

        auto* textLbl = new QLabel(label, row);
        textLbl->setStyleSheet(QString("background: transparent; color: %1; font-size: 13px;")
                                   .arg(info.exists() ? p.textPrimary.name() : p.textSecondary.name()));
        textLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

        auto* removeBtn = new QPushButton(row);
        removeBtn->setIcon(closeIcon);
        removeBtn->setIconSize(QSize(14, 14));
        removeBtn->setFixedSize(28, 28);
        removeBtn->setToolTip("Remove from recent documents");
        removeBtn->setCursor(Qt::PointingHandCursor);
        removeBtn->setStyleSheet(QString(
            "QPushButton { background: transparent; border: none; border-radius: 6px; padding: 0px;"
            " min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; }"
            "QPushButton:hover { background: %1; }")
            .arg(p.surfaceAltBg.name()));
        connect(removeBtn, &QPushButton::clicked, this, [this, path] {
            m_settings->removeRecentDocument(path);
        });

        hl->addWidget(iconLbl, 0, Qt::AlignVCenter);
        hl->addWidget(textLbl, 1, Qt::AlignVCenter);
        hl->addWidget(removeBtn, 0, Qt::AlignVCenter);
        m_recentList->setItemWidget(item, row);
    }
}

} // namespace pdfstudio
