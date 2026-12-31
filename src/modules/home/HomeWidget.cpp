#include "modules/home/HomeWidget.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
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
    setObjectName("HomePage");

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(32, 24, 32, 24);
    root->setSpacing(18);

    // 1. Compact gradient welcome banner
    m_welcomeBanner = new QFrame(this);
    m_welcomeBanner->setObjectName("HomeWelcomeBanner");
    auto* wl = new QVBoxLayout(m_welcomeBanner);
    wl->setContentsMargins(26, 20, 26, 20);
    wl->setSpacing(6);
    auto* title = new QLabel("Welcome to PDF Studio", m_welcomeBanner);
    title->setObjectName("HomeWelcomeTitle");
    auto* subtitle = new QLabel(
        "Fast, private, offline-first PDF reading. Drag and drop any PDF into this window to open it instantly.",
        m_welcomeBanner);
    subtitle->setObjectName("HomeWelcomeSubtitle");
    subtitle->setWordWrap(true);
    wl->addWidget(title);
    wl->addWidget(subtitle);
    root->addWidget(m_welcomeBanner);

    // 2. Prominent Open PDF panel
    m_openCard = new QFrame(this);
    m_openCard->setObjectName("HomeOpenCard");
    auto* ol = new QHBoxLayout(m_openCard);
    ol->setContentsMargins(20, 16, 20, 16);
    ol->setSpacing(16);

    m_openIconBadge = new QLabel(m_openCard);
    m_openIconBadge->setFixedSize(44, 44);
    m_openIconBadge->setAlignment(Qt::AlignCenter);
    m_openIconBadge->setStyleSheet("background: #2563EB; border-radius: 12px;");

    auto* openTextCol = new QVBoxLayout();
    openTextCol->setSpacing(3);
    auto* heroTitle = new QLabel("Open a PDF Document", m_openCard);
    heroTitle->setObjectName("HomeCardTitle");
    auto* heroDesc = new QLabel(
        "Multi-tab reading, continuous & two-page views, lazy thumbnails, fast text search, and non-destructive reading modes.",
        m_openCard);
    heroDesc->setObjectName("HomeCardDesc");
    heroDesc->setWordWrap(true);
    openTextCol->addWidget(heroTitle);
    openTextCol->addWidget(heroDesc);

    m_openBtn = new QPushButton("  Browse PDF…", m_openCard);
    m_openBtn->setObjectName("PrimaryButton");
    m_openBtn->setIconSize(QSize(16, 16));
    m_openBtn->setFixedHeight(40);
    m_openBtn->setMinimumWidth(148);
    m_openBtn->setCursor(Qt::PointingHandCursor);
    connect(m_openBtn, &QPushButton::clicked, this, &HomeWidget::openPdfRequested);

    ol->addWidget(m_openIconBadge);
    ol->addLayout(openTextCol, 1);
    ol->addWidget(m_openBtn);
    root->addWidget(m_openCard);

    // 3. Quick Tools — 3 larger, visually distinct cards
    auto* toolsHeader = new QHBoxLayout();
    auto* toolsBolt = new QLabel("⚡", this);
    toolsBolt->setStyleSheet("font-size: 14px; background: transparent;");
    auto* toolsTitle = new QLabel("Quick Tools", this);
    toolsTitle->setObjectName("SectionTitle");
    toolsHeader->addWidget(toolsBolt);
    toolsHeader->addSpacing(4);
    toolsHeader->addWidget(toolsTitle);
    toolsHeader->addStretch(1);
    root->addLayout(toolsHeader);

    auto* quickRow = new QHBoxLayout();
    quickRow->setSpacing(14);

    auto makeQuickCard = [&](QLabel** iconOut, const QString& badgeColor,
                             const QString& heading, const QString& sub, int toolId) {
        auto* btn = new QPushButton(this);
        btn->setObjectName("HomeQuickCard");
        btn->setFixedHeight(78);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

        auto* hl = new QHBoxLayout(btn);
        hl->setContentsMargins(16, 12, 16, 12);
        hl->setSpacing(14);

        auto* badge = new QLabel(btn);
        badge->setFixedSize(44, 44);
        badge->setAlignment(Qt::AlignCenter);
        badge->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        badge->setStyleSheet(QString("background: %1; border-radius: 12px;").arg(badgeColor));
        *iconOut = badge;

        auto* tc = new QVBoxLayout();
        tc->setSpacing(2);
        auto* h = new QLabel(heading, btn);
        h->setObjectName("HomeCardTitle");
        h->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        auto* s = new QLabel(sub, btn);
        s->setObjectName("HomeCardDesc");
        s->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        tc->addWidget(h);
        tc->addWidget(s);

        auto* chev = new QLabel("›", btn);
        chev->setObjectName("HomeQuickChev");
        chev->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        hl->addWidget(badge);
        hl->addLayout(tc, 1);
        hl->addWidget(chev);
        connect(btn, &QPushButton::clicked, this, [this, toolId] { emit openToolRequested(toolId); });
        return btn;
    };

    quickRow->addWidget(makeQuickCard(&m_quickImgIcon, "#2563EB", "Image to PDF", "Convert images", 1));
    quickRow->addWidget(makeQuickCard(&m_quickMergeIcon, "#10B981", "Merge PDFs", "Combine files", 2));
    quickRow->addWidget(makeQuickCard(&m_quickOrgIcon, "#F59E0B", "Page Organizer", "Reorder pages", 4));
    root->addLayout(quickRow);

    // 4. Recent Documents section (structured rows with real metadata & status)
    auto* recentHeader = new QHBoxLayout();
    recentHeader->setSpacing(10);
    auto* recentTitle = new QLabel("Recent Documents", this);
    recentTitle->setObjectName("SectionTitle");

    m_recentSearchEdit = new QLineEdit(this);
    m_recentSearchEdit->setObjectName("HomeRecentSearch");
    m_recentSearchEdit->setPlaceholderText("Find recent document…");
    m_recentSearchEdit->setClearButtonEnabled(true);
    m_recentSearchEdit->setFixedHeight(34);
    m_recentSearchEdit->setMinimumWidth(200);
    m_recentSearchEdit->setMaximumWidth(300);
    connect(m_recentSearchEdit, &QLineEdit::textChanged, this, [this] {
        refreshRecentDocuments();
    });

    m_clearBtn = new QPushButton("  Clear", this);
    m_clearBtn->setObjectName("ToolbarChip");
    m_clearBtn->setIconSize(QSize(15, 15));
    m_clearBtn->setFixedHeight(34);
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
    m_recentList->setSpacing(4);
    m_recentList->setMinimumHeight(180);
    m_recentList->setUniformItemSizes(true);
    m_recentList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_recentList, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        const QString path = item->data(Qt::UserRole).toString();
        if (!path.isEmpty() && QFileInfo::exists(path)) {
            emit openRecentRequested(path);
        }
    });
    connect(m_recentList, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QListWidgetItem* item = m_recentList->itemAt(pos);
        if (!item) return;
        const QString path = item->data(Qt::UserRole).toString();
        if (path.isEmpty()) return;

        const bool exists = QFileInfo::exists(path);
        QMenu menu(this);
        menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        menu.setAttribute(Qt::WA_TranslucentBackground);
        QAction* openAct = menu.addAction("Open");
        openAct->setEnabled(exists);
        QAction* showAct = menu.addAction("Show in Explorer");
        showAct->setEnabled(exists);
        menu.addSeparator();
        QAction* removeAct = menu.addAction("Remove from Recent");

        QAction* chosen = menu.exec(m_recentList->viewport()->mapToGlobal(pos));
        if (chosen == openAct) {
            emit openRecentRequested(path);
        } else if (chosen == showAct) {
            const QString nativePath = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
            QProcess::startDetached("explorer.exe", {QStringLiteral("/select,"), nativePath});
        } else if (chosen == removeAct) {
            m_settings->removeRecentDocument(path);
        }
    });
    root->addWidget(m_recentList, 1);

    // 5. Bottom Pro Tip bar
    m_proTipCard = new QFrame(this);
    m_proTipCard->setObjectName("HomeProTipCard");
    auto* tpl = new QHBoxLayout(m_proTipCard);
    tpl->setContentsMargins(18, 12, 18, 12);
    tpl->setSpacing(12);
    auto* bulb = new QLabel("💡", m_proTipCard);
    bulb->setStyleSheet("font-size: 16px; background: transparent;");
    auto* tipTextCol = new QVBoxLayout();
    tipTextCol->setSpacing(1);
    auto* tipTitle = new QLabel("Pro Tip", m_proTipCard);
    tipTitle->setStyleSheet("font-size: 12.5px; font-weight: 600; background: transparent;");
    auto* tipBody = new QLabel(
        "Use Ctrl+O to open a PDF quickly · Ctrl+F to search · Ctrl+P to print · Ctrl+B to toggle sidebar.",
        m_proTipCard);
    tipBody->setObjectName("HomeCardDesc");
    tipBody->setWordWrap(true);
    tipTextCol->addWidget(tipTitle);
    tipTextCol->addWidget(tipBody);
    tpl->addWidget(bulb);
    tpl->addLayout(tipTextCol, 1);
    root->addWidget(m_proTipCard);

    connect(m_settings, &SettingsService::recentDocumentsChanged,
            this, &HomeWidget::refreshRecentDocuments);
    applyTheme(m_settings->theme());
}

void HomeWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);

    m_openIconBadge->setPixmap(Icons::get(IconId::FilePdf, Qt::white, 22).pixmap(22, 22));
    m_openBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 16));
    m_clearBtn->setIcon(Icons::get(IconId::Trash, p.textSecondary, 15));
    m_quickImgIcon->setPixmap(Icons::get(IconId::Image, Qt::white, 22).pixmap(22, 22));
    m_quickMergeIcon->setPixmap(Icons::get(IconId::Merge, Qt::white, 22).pixmap(22, 22));
    m_quickOrgIcon->setPixmap(Icons::get(IconId::Layers, Qt::white, 22).pixmap(22, 22));

    if (m_recentSearchEdit) {
        const auto existing = m_recentSearchEdit->findChildren<QAction*>("HomeRecentSearchIcon");
        for (QAction* act : existing) {
            m_recentSearchEdit->removeAction(act);
            act->deleteLater();
        }
        auto* sa = m_recentSearchEdit->addAction(
            Icons::get(IconId::Search, p.textSecondary, 14), QLineEdit::LeadingPosition);
        sa->setObjectName("HomeRecentSearchIcon");
    }

    QString heroBg;
    QString heroTitle;
    QString heroSub;
    QString tipBg;
    if (theme == AppTheme::Dark) {
        heroBg = "qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #172038, stop:0.55 #1E2C5E, stop:1 #3A1F68)";
        heroTitle = "#F8FAFC";
        heroSub = "#CBD5E1";
        tipBg = "qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #191D2A, stop:1 #241F3B)";
    } else if (theme == AppTheme::EyeComfort) {
        heroBg = "qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #EFE2CE, stop:1 #E3CFAF)";
        heroTitle = "#2E251B";
        heroSub = "#5C4D3B";
        tipBg = "#EDE0CA";
    } else {
        heroBg = "qlineargradient(x1:0, y1:0, x2:1, y2:1, stop:0 #EFF4FF, stop:0.65 #E0E9FF, stop:1 #EDE9FE)";
        heroTitle = "#0F172A";
        heroSub = "#475569";
        tipBg = "#F1F5F9";
    }

    setStyleSheet(QString(
        "QFrame#HomeWelcomeBanner { background: %1; border: 1px solid %2; border-radius: 14px; }"
        "QLabel#HomeWelcomeTitle { font-size: 22px; font-weight: 700; color: %3; background: transparent; }"
        "QLabel#HomeWelcomeSubtitle { font-size: 13px; color: %4; background: transparent; }"
        "QFrame#HomeOpenCard { background: %5; border: 1px solid %2; border-radius: 12px; }"
        "QLabel#HomeCardTitle { font-size: 14px; font-weight: 600; color: %6; background: transparent; }"
        "QLabel#HomeCardDesc { font-size: 12px; color: %7; background: transparent; }"
        "QPushButton#HomeQuickCard { background: %5; border: 1px solid %2; border-radius: 12px; text-align: left; }"
        "QPushButton#HomeQuickCard:hover { border-color: %8; background: %9; }"
        "QLabel#HomeQuickChev { font-size: 18px; color: %7; background: transparent; }"
        "QLineEdit#HomeRecentSearch { background: %5; color: %6; border: 1px solid %2; border-radius: 8px; padding: 0 10px 0 4px; font-size: 12.5px; }"
        "QLineEdit#HomeRecentSearch:focus { border-color: %8; }"
        "QFrame#HomeProTipCard { background: %10; border: 1px solid %2; border-radius: 12px; }"
    ).arg(heroBg,
          p.border.name(),
          heroTitle,
          heroSub,
          p.surfaceBg.name(),
          p.textPrimary.name(),
          p.textSecondary.name(),
          p.accent.name(),
          p.surfaceAltBg.name(),
          tipBg));

    refreshRecentDocuments();
}

void HomeWidget::refreshRecentDocuments() {
    m_recentList->clear();
    const ThemePalette p = ThemeService::paletteFor(m_theme);
    const QIcon fileIcon = Icons::get(IconId::FilePdf, p.accent, 18);
    const QIcon mutedIcon = Icons::get(IconId::FilePdf, p.textSecondary, 18);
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

    enum class DocStatus { Available, Missing, Unavailable };

    for (const QString& path : recents) {
        const QFileInfo info(path);
        DocStatus status = DocStatus::Missing;
        QString dateStr = "—";
        if (info.exists() && info.isFile()) {
            QFile probe(path);
            if (probe.open(QIODevice::ReadOnly)) {
                status = DocStatus::Available;
                probe.close();
            } else {
                status = DocStatus::Unavailable;
            }
            const QDateTime dt = info.lastModified();
            if (dt.isValid()) {
                dateStr = dt.toString("MMM d, yyyy · h:mm AP");
            }
        }

        const bool isAvail = (status == DocStatus::Available);

        auto* item = new QListWidgetItem();
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
        item->setSizeHint(QSize(0, 46));
        m_recentList->addItem(item);

        auto* row = new QWidget(m_recentList);
        row->setStyleSheet("background: transparent;");
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(12, 0, 10, 0);
        hl->setSpacing(12);

        auto* iconLbl = new QLabel(row);
        iconLbl->setPixmap((isAvail ? fileIcon : mutedIcon).pixmap(18, 18));
        iconLbl->setFixedSize(20, 20);
        iconLbl->setAlignment(Qt::AlignCenter);
        iconLbl->setStyleSheet("background: transparent;");

        const QFontMetrics fmName(m_recentList->font());
        const QString dispName = fmName.elidedText(info.fileName(), Qt::ElideMiddle, 252);
        auto* nameLbl = new QLabel(dispName, row);
        nameLbl->setFixedWidth(260);
        nameLbl->setStyleSheet(QString("background: transparent; color: %1; font-size: 13px; font-weight: %2;")
                                   .arg(isAvail ? p.textPrimary.name() : p.textSecondary.name(),
                                        isAvail ? "500" : "400"));

        auto* pathLbl = new QLabel(info.absolutePath(), row);
        pathLbl->setStyleSheet(QString("background: transparent; color: %1; font-size: 12px;")
                                   .arg(p.textSecondary.name()));
        pathLbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

        hl->addWidget(iconLbl, 0, Qt::AlignVCenter);
        hl->addWidget(nameLbl, 0, Qt::AlignVCenter);
        hl->addWidget(pathLbl, 1, Qt::AlignVCenter);

        if (status != DocStatus::Available) {
            auto* badge = new QLabel(status == DocStatus::Missing ? "Missing" : "Unavailable", row);
            badge->setStyleSheet(status == DocStatus::Missing
                ? "background: rgba(239, 68, 68, 0.16); color: #F87171; border-radius: 5px; font-size: 10.5px; font-weight: 600; padding: 2px 7px;"
                : "background: rgba(245, 158, 11, 0.16); color: #FBBF24; border-radius: 5px; font-size: 10.5px; font-weight: 600; padding: 2px 7px;");
            hl->addWidget(badge, 0, Qt::AlignVCenter);
        }

        auto* dateLbl = new QLabel(dateStr, row);
        dateLbl->setFixedWidth(148);
        dateLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        dateLbl->setStyleSheet(QString("background: transparent; color: %1; font-size: 11.5px;")
                                   .arg(p.textSecondary.name()));
        hl->addWidget(dateLbl, 0, Qt::AlignVCenter);

        auto* openBtn = new QPushButton("Open", row);
        openBtn->setFixedSize(64, 28);
        openBtn->setEnabled(isAvail);
        openBtn->setCursor(isAvail ? Qt::PointingHandCursor : Qt::ForbiddenCursor);
        openBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px;"
            "  font-size: 12px; font-weight: 500; padding: 0 10px; }"
            "QPushButton:hover { background: %4; color: #FFFFFF; border-color: %4; }"
            "QPushButton:disabled { opacity: 0.45; color: %5; }")
            .arg(p.surfaceAltBg.name(), p.textPrimary.name(), p.border.name(),
                 p.accent.name(), p.textSecondary.name()));
        connect(openBtn, &QPushButton::clicked, this, [this, path] {
            emit openRecentRequested(path);
        });
        hl->addWidget(openBtn, 0, Qt::AlignVCenter);

        auto* moreBtn = new QPushButton("⋮", row);
        moreBtn->setFixedSize(28, 28);
        moreBtn->setToolTip("More options");
        moreBtn->setCursor(Qt::PointingHandCursor);
        moreBtn->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; border-radius: 14px;"
            "  font-size: 16px; font-weight: 700; padding: 0; }"
            "QPushButton:hover { background: %2; color: %3; }")
            .arg(p.textSecondary.name(), p.surfaceAltBg.name(), p.textPrimary.name()));
        connect(moreBtn, &QPushButton::clicked, this, [this, moreBtn, path, isAvail] {
            QMenu menu(this);
            menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
            menu.setAttribute(Qt::WA_TranslucentBackground);
            QAction* openAct = menu.addAction("Open");
            openAct->setEnabled(isAvail);
            QAction* showAct = menu.addAction("Show in Explorer");
            showAct->setEnabled(QFileInfo::exists(path));
            menu.addSeparator();
            QAction* removeAct = menu.addAction("Remove from Recent");

            QAction* chosen = menu.exec(moreBtn->mapToGlobal(QPoint(0, moreBtn->height() + 4)));
            if (chosen == openAct) {
                emit openRecentRequested(path);
            } else if (chosen == showAct) {
                const QString nativePath = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
                QProcess::startDetached("explorer.exe", {QStringLiteral("/select,"), nativePath});
            } else if (chosen == removeAct) {
                m_settings->removeRecentDocument(path);
            }
        });
        hl->addWidget(moreBtn, 0, Qt::AlignVCenter);

        m_recentList->setItemWidget(item, row);
    }
}

} // namespace pdfstudio
