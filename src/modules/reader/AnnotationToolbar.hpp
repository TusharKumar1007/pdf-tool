#pragma once

#include "settings/SettingsService.hpp"

#include <QColor>
#include <QComboBox>
#include <QPushButton>
#include <QWidget>

namespace pdfstudio {

enum class AnnotationTool {
    None = 0,
    Highlight,
    Underline,
    Strikethrough,
    StickyNote,
    FreeText,
    Ink,
    Rectangle,
    Ellipse,
    Line,
    Eraser
};

/**
 * Collapsible Fluent annotation toolbar inside PDF Reader.
 * Hidden by default so everyday reading stays uncluttered.
 */
class AnnotationToolbar : public QWidget {
    Q_OBJECT
public:
    explicit AnnotationToolbar(QWidget* parent = nullptr);

    [[nodiscard]] AnnotationTool activeTool() const { return m_activeTool; }
    [[nodiscard]] QColor activeColor() const { return m_activeColor; }
    [[nodiscard]] double activeStrokeWidth() const;

    void setActiveTool(AnnotationTool tool);
    void setUndoRedoEnabled(bool canUndo, bool canRedo);
    void setDirty(bool dirty);
    void applyTheme(AppTheme theme);

signals:
    void toolChanged(pdfstudio::AnnotationTool tool);
    void colorChanged(const QColor& color);
    void strokeWidthChanged(double widthPts);
    void undoRequested();
    void redoRequested();
    void saveRequested();
    void saveAsRequested();

private:
    void selectTool(AnnotationTool tool, bool emitSignal = true);
    void updateColorSwatch();

    struct ToolButtonEntry {
        AnnotationTool tool;
        QPushButton* button = nullptr;
    };

    AnnotationTool m_activeTool = AnnotationTool::None;
    QColor m_activeColor = QColor("#FFE066");
    AppTheme m_theme = AppTheme::Light;
    bool m_dirty = false;

    QVector<ToolButtonEntry> m_toolButtons;
    QPushButton* m_colorBtn = nullptr;
    QComboBox* m_widthCombo = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QPushButton* m_redoBtn = nullptr;
    QPushButton* m_saveBtn = nullptr;
    QPushButton* m_saveAsBtn = nullptr;
};

} // namespace pdfstudio
