#include "modules/reader/AnnotationToolbar.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QColorDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QPixmap>

namespace pdfstudio {

namespace {
QFrame* makeVDivider(QWidget* parent) {
    auto* div = new QFrame(parent);
    div->setObjectName("VDivider");
    div->setFixedHeight(20);
    return div;
}

QIcon makeColorDotIcon(const QColor& color, const QColor& border) {
    constexpr qreal dpr = 2.0;
    QPixmap pm(qRound(16 * dpr), qRound(16 * dpr));
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(dpr);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(border, 1.2));
    p.setBrush(color);
    p.drawEllipse(QRectF(2.0, 2.0, 12.0, 12.0));
    return QIcon(pm);
}
} // namespace

AnnotationToolbar::AnnotationToolbar(QWidget* parent) : QWidget(parent) {
    setObjectName("AnnotationToolbar");
    setFixedHeight(44);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 4, 12, 4);
    layout->setSpacing(4);

    auto addTool = [&](AnnotationTool tool, const QString& tip) {
        auto* btn = new QPushButton(this);
        btn->setObjectName("IconButton");
        btn->setCheckable(true);
        btn->setIconSize(QSize(16, 16));
        btn->setToolTip(tip);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedSize(32, 32);
        connect(btn, &QPushButton::clicked, this, [this, tool] { selectTool(tool, true); });
        m_toolButtons.append({tool, btn});
        layout->addWidget(btn);
    };

    addTool(AnnotationTool::None, "Pan / Select (exit drawing mode)");
    layout->addWidget(makeVDivider(this));
    addTool(AnnotationTool::Highlight, "Highlight (drag across area)");
    addTool(AnnotationTool::Underline, "Underline (drag across text)");
    addTool(AnnotationTool::Strikethrough, "Strikethrough (drag across text)");
    layout->addWidget(makeVDivider(this));
    addTool(AnnotationTool::StickyNote, "Sticky Note (click to add comment)");
    addTool(AnnotationTool::FreeText, "Text Box (click to add text)");
    layout->addWidget(makeVDivider(this));
    addTool(AnnotationTool::Ink, "Freehand Ink (draw with mouse)");
    addTool(AnnotationTool::Rectangle, "Rectangle");
    addTool(AnnotationTool::Ellipse, "Ellipse");
    addTool(AnnotationTool::Line, "Line");
    addTool(AnnotationTool::Eraser, "Eraser (click or drag over ink/shapes to erase)");
    layout->addWidget(makeVDivider(this));

    m_colorBtn = new QPushButton("  Color", this);
    m_colorBtn->setObjectName("ToolbarChip");
    m_colorBtn->setIconSize(QSize(14, 14));
    m_colorBtn->setToolTip("Annotation color");
    m_colorBtn->setCursor(Qt::PointingHandCursor);
    m_colorBtn->setFixedHeight(30);
    layout->addWidget(m_colorBtn);

    m_widthCombo = new QComboBox(this);
    m_widthCombo->addItem("1 pt", 1.0);
    m_widthCombo->addItem("2 pt", 2.0);
    m_widthCombo->addItem("3 pt", 3.0);
    m_widthCombo->addItem("5 pt", 5.0);
    m_widthCombo->setCurrentIndex(1);
    m_widthCombo->setMinimumWidth(84);
    m_widthCombo->setToolTip("Stroke width");
    layout->addWidget(m_widthCombo);

    layout->addStretch(1);

    m_undoBtn = new QPushButton(this);
    m_undoBtn->setObjectName("IconButton");
    m_undoBtn->setIconSize(QSize(15, 15));
    m_undoBtn->setToolTip("Undo annotation (Ctrl+Z)");
    m_undoBtn->setCursor(Qt::PointingHandCursor);
    m_undoBtn->setFixedSize(30, 30);
    m_undoBtn->setEnabled(false);

    m_redoBtn = new QPushButton(this);
    m_redoBtn->setObjectName("IconButton");
    m_redoBtn->setIconSize(QSize(15, 15));
    m_redoBtn->setToolTip("Redo annotation (Ctrl+Y)");
    m_redoBtn->setCursor(Qt::PointingHandCursor);
    m_redoBtn->setFixedSize(30, 30);
    m_redoBtn->setEnabled(false);

    m_saveBtn = new QPushButton("  Save", this);
    m_saveBtn->setObjectName("ToolbarChip");
    m_saveBtn->setIconSize(QSize(14, 14));
    m_saveBtn->setToolTip("Save annotations to original PDF (in-place)");
    m_saveBtn->setCursor(Qt::PointingHandCursor);
    m_saveBtn->setFixedHeight(30);
    m_saveBtn->setEnabled(false);

    m_saveAsBtn = new QPushButton("Save As…", this);
    m_saveAsBtn->setObjectName("ToolbarChip");
    m_saveAsBtn->setToolTip("Save annotated copy as a new PDF");
    m_saveAsBtn->setCursor(Qt::PointingHandCursor);
    m_saveAsBtn->setFixedHeight(30);

    layout->addWidget(m_undoBtn);
    layout->addWidget(m_redoBtn);
    layout->addSpacing(4);
    layout->addWidget(m_saveBtn);
    layout->addWidget(m_saveAsBtn);

    connect(m_colorBtn, &QPushButton::clicked, this, [this] {
        const ThemePalette p = ThemeService::paletteFor(m_theme);
        QMenu menu(this);
        menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        menu.setAttribute(Qt::WA_TranslucentBackground);
        const QVector<QPair<QString, QColor>> presets = {
            {"Yellow", QColor("#FFE066")},
            {"Green",  QColor("#4ADE80")},
            {"Blue",   QColor("#3B82F6")},
            {"Red",    QColor("#EF4444")},
            {"Purple", QColor("#8B5CF6")},
            {"Orange", QColor("#F97316")},
            {"Ink",    QColor("#111827")}
        };
        for (const auto& [name, col] : presets) {
            QAction* act = menu.addAction(makeColorDotIcon(col, p.border), name);
            act->setData(col);
        }
        menu.addSeparator();
        QAction* customAct = menu.addAction("Custom color…");

        QAction* chosen = menu.exec(m_colorBtn->mapToGlobal(QPoint(0, m_colorBtn->height() + 4)));
        if (!chosen) return;
        QColor newColor;
        if (chosen == customAct) {
            newColor = QColorDialog::getColor(m_activeColor, this, "Choose Annotation Color");
        } else {
            newColor = chosen->data().value<QColor>();
        }
        if (newColor.isValid()) {
            m_activeColor = newColor;
            updateColorSwatch();
            emit colorChanged(m_activeColor);
        }
    });

    connect(m_widthCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        emit strokeWidthChanged(activeStrokeWidth());
    });
    connect(m_undoBtn, &QPushButton::clicked, this, &AnnotationToolbar::undoRequested);
    connect(m_redoBtn, &QPushButton::clicked, this, &AnnotationToolbar::redoRequested);
    connect(m_saveBtn, &QPushButton::clicked, this, &AnnotationToolbar::saveRequested);
    connect(m_saveAsBtn, &QPushButton::clicked, this, &AnnotationToolbar::saveAsRequested);

    selectTool(AnnotationTool::None, false);
    applyTheme(AppTheme::Light);
}

double AnnotationToolbar::activeStrokeWidth() const {
    return m_widthCombo ? m_widthCombo->currentData().toDouble() : 2.0;
}

void AnnotationToolbar::setActiveTool(AnnotationTool tool) {
    selectTool(tool, false);
}

void AnnotationToolbar::selectTool(AnnotationTool tool, bool emitSignal) {
    m_activeTool = tool;
    for (auto& entry : m_toolButtons) {
        entry.button->setChecked(entry.tool == tool);
    }

    // Sensible default color when switching tool families
    if (emitSignal) {
        if (tool == AnnotationTool::Highlight && m_activeColor == QColor("#EF4444")) {
            m_activeColor = QColor("#FFE066");
            updateColorSwatch();
            emit colorChanged(m_activeColor);
        } else if ((tool == AnnotationTool::Ink || tool == AnnotationTool::Rectangle ||
                    tool == AnnotationTool::Ellipse || tool == AnnotationTool::Line ||
                    tool == AnnotationTool::Underline || tool == AnnotationTool::Strikethrough) &&
                   m_activeColor == QColor("#FFE066")) {
            m_activeColor = QColor("#EF4444");
            updateColorSwatch();
            emit colorChanged(m_activeColor);
        } else if (tool == AnnotationTool::FreeText && m_activeColor == QColor("#FFE066")) {
            m_activeColor = QColor("#111827");
            updateColorSwatch();
            emit colorChanged(m_activeColor);
        }
        emit toolChanged(tool);
    }
}

void AnnotationToolbar::setUndoRedoEnabled(bool canUndo, bool canRedo) {
    m_undoBtn->setEnabled(canUndo);
    m_redoBtn->setEnabled(canRedo);
}

void AnnotationToolbar::setDirty(bool dirty) {
    m_dirty = dirty;
    m_saveBtn->setEnabled(dirty);
    m_saveBtn->setText(dirty ? "  Save *" : "  Save");
}

void AnnotationToolbar::updateColorSwatch() {
    const ThemePalette p = ThemeService::paletteFor(m_theme);
    m_colorBtn->setIcon(makeColorDotIcon(m_activeColor, p.border));
}

void AnnotationToolbar::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);

    setStyleSheet(QString(
        "QWidget#AnnotationToolbar { background: %1; border-bottom: 1px solid %2; }"
    ).arg(p.surfaceAltBg.name(), p.border.name()));

    auto iconFor = [](AnnotationTool t) -> IconId {
        switch (t) {
        case AnnotationTool::None:          return IconId::Pointer;
        case AnnotationTool::Highlight:     return IconId::Highlighter;
        case AnnotationTool::Underline:     return IconId::Underline;
        case AnnotationTool::Strikethrough: return IconId::Strikethrough;
        case AnnotationTool::StickyNote:    return IconId::StickyNote;
        case AnnotationTool::FreeText:      return IconId::TypeText;
        case AnnotationTool::Ink:           return IconId::Pen;
        case AnnotationTool::Rectangle:     return IconId::Square;
        case AnnotationTool::Ellipse:       return IconId::Circle;
        case AnnotationTool::Line:          return IconId::LineShape;
        case AnnotationTool::Eraser:        return IconId::Eraser;
        }
        return IconId::Pointer;
    };

    for (auto& entry : m_toolButtons) {
        entry.button->setIcon(Icons::getDual(iconFor(entry.tool), p.textSecondary, p.accent, 16));
    }
    m_undoBtn->setIcon(Icons::get(IconId::Undo, p.textPrimary, 15));
    m_redoBtn->setIcon(Icons::get(IconId::Redo, p.textPrimary, 15));
    m_saveBtn->setIcon(Icons::get(IconId::Save, p.textPrimary, 14));
    updateColorSwatch();
}

} // namespace pdfstudio
