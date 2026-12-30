#include "modules/reader/OutlinePanel.hpp"
#include "settings/ThemeService.hpp"

#include <QHeaderView>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

namespace pdfstudio {

OutlinePanel::OutlinePanel(QWidget* parent) : QWidget(parent) {
    setObjectName("OutlinePanel");
    setMinimumWidth(185);
    setMaximumWidth(480);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_stack = new QStackedWidget(this);

    m_emptyLabel = new QLabel("No table of contents\nin this PDF.", m_stack);
    m_emptyLabel->setObjectName("OutlineEmpty");
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);

    m_tree = new QTreeWidget(m_stack);
    m_tree->setObjectName("OutlineTree");
    m_tree->setColumnCount(2);
    m_tree->setHeaderHidden(true);
    m_tree->setIndentation(14);
    m_tree->setAllColumnsShowFocus(true);
    m_tree->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tree->setUniformRowHeights(false);
    m_tree->setWordWrap(false);
    m_tree->setTextElideMode(Qt::ElideRight);
    m_tree->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tree->setMouseTracking(true);
    m_tree->setCursor(Qt::PointingHandCursor);
    m_tree->setFrameShape(QFrame::NoFrame);
    m_tree->header()->setStretchLastSection(false);
    m_tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

    m_stack->addWidget(m_emptyLabel);
    m_stack->addWidget(m_tree);
    root->addWidget(m_stack, 1);

    auto emitJump = [this](QTreeWidgetItem* item) {
        if (!item) return;
        const int pageIdx = item->data(0, Qt::UserRole).toInt();
        if (pageIdx >= 0) {
            emit pageSelected(pageIdx);
        }
    };
    connect(m_tree, &QTreeWidget::itemClicked, this, emitJump);
    connect(m_tree, &QTreeWidget::itemActivated, this, emitJump);

    applyTheme(AppTheme::Light);
}

void OutlinePanel::setTableOfContents(const QVector<TocItem>& items) {
    m_tree->clear();
    if (items.isEmpty()) {
        m_stack->setCurrentIndex(0);
        return;
    }
    populateItems(nullptr, items, 0);
    m_stack->setCurrentIndex(1);
}

void OutlinePanel::populateItems(QTreeWidgetItem* parentItem, const QVector<TocItem>& items, int depth) {
    for (const TocItem& toc : items) {
        QTreeWidgetItem* node = parentItem
            ? new QTreeWidgetItem(parentItem)
            : new QTreeWidgetItem(m_tree);
        node->setText(0, toc.title);
        node->setToolTip(0, toc.pageIndex >= 0
            ? QString("%1 (Page %2)").arg(toc.title).arg(toc.pageIndex + 1)
            : toc.title);
        node->setData(0, Qt::UserRole, toc.pageIndex);

        if (toc.pageIndex >= 0) {
            node->setText(1, QString::number(toc.pageIndex + 1));
            node->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        }
        if (depth == 0) {
            QFont f = node->font(0);
            f.setWeight(QFont::Medium);
            node->setFont(0, f);
            node->setExpanded(true);
        }

        if (!toc.children.isEmpty()) {
            populateItems(node, toc.children, depth + 1);
        }
    }
}

void OutlinePanel::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);

    QString accentSoft = "#E8F0FE";
    if (theme == AppTheme::Dark) {
        accentSoft = "#1F2F4C";
    } else if (theme == AppTheme::EyeComfort) {
        accentSoft = "#E4D4BE";
    }

    setStyleSheet(QString(
        "QWidget#OutlinePanel { background: %1; }"
        "QLabel#OutlineEmpty { color: %2; font-size: 12.5px; padding: 24px 16px; background: %1; }"
        "QTreeWidget#OutlineTree {"
        "  background: %1;"
        "  border: none;"
        "  color: %3;"
        "  font-size: 12.5px;"
        "  padding: 6px 6px;"
        "  outline: 0;"
        "}"
        "QTreeWidget#OutlineTree::item {"
        "  padding: 6px 6px;"
        "  border-radius: 6px;"
        "  margin: 1px 0px;"
        "}"
        "QTreeWidget#OutlineTree::item:hover {"
        "  background: %4;"
        "  color: %5;"
        "}"
        "QTreeWidget#OutlineTree::item:selected {"
        "  background: %4;"
        "  color: %5;"
        "}"
        "QTreeWidget#OutlineTree::branch {"
        "  background: %1;"
        "  border: none;"
        "}"
        "QTreeWidget#OutlineTree::branch:hover {"
        "  background: %1;"
        "}"
        "QTreeWidget#OutlineTree::branch:selected {"
        "  background: %1;"
        "}"
    ).arg(p.surfaceBg.name(),
          p.textSecondary.name(),
          p.textPrimary.name(),
          accentSoft,
          p.accent.name()));

    // Subtle secondary tint on page-number column
    QTreeWidgetItemIterator it(m_tree);
    while (*it) {
        (*it)->setForeground(1, p.textSecondary);
        ++it;
    }
}

} // namespace pdfstudio
