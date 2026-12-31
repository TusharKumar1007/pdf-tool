#pragma once

#include "settings/SettingsService.hpp"
#include "ui/Icons.hpp"

#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>

namespace pdfstudio {

/**
 * Collapsible, resizable right-side Tools panel inside PDF Reader.
 * Organizes existing PDF tools into expandable categories without duplicating logic.
 */
class ReaderToolsPanel : public QWidget {
    Q_OBJECT
public:
    explicit ReaderToolsPanel(QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);

signals:
    void toolRequested(int toolId);
    void closeRequested();

private:
    struct ToolItemRef {
        int toolId = 0;
        IconId iconId = IconId::Wrench;
        QString badgeColor;
        QLabel* iconLbl = nullptr;
    };

    QWidget* addCategorySection(QVBoxLayout* parentLayout,
                                const QString& title,
                                const QVector<std::tuple<int, IconId, QString, QString>>& items);

    AppTheme m_theme = AppTheme::Light;
    QPushButton* m_closeBtn = nullptr;
    QVector<ToolItemRef> m_toolRefs;
};

} // namespace pdfstudio
