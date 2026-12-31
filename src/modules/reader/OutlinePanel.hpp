#pragma once

#include "engines/pdf/IPdfRenderEngine.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QStackedWidget>
#include <QTreeWidget>
#include <QWidget>

namespace pdfstudio {

/**
 * Displays a PDF's bookmarks / Table of Contents (outline) tree.
 * Clicking or activating an entry jumps the reader viewport straight to that page.
 */
class OutlinePanel : public QWidget {
    Q_OBJECT
public:
    explicit OutlinePanel(QWidget* parent = nullptr);

    void setTableOfContents(const QVector<TocItem>& items);
    void applyTheme(AppTheme theme);

signals:
    void pageSelected(int pageIndex);

private:
    void populateItems(QTreeWidgetItem* parentItem, const QVector<TocItem>& items, int depth);

    QStackedWidget* m_stack = nullptr;
    QTreeWidget* m_tree = nullptr;
    QLabel* m_emptyLabel = nullptr;
    AppTheme m_theme = AppTheme::Light;
};

} // namespace pdfstudio
