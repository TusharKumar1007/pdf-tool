#include "modules/reader/AnnotationsPanel.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QColorDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QListWidgetItem>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

namespace pdfstudio {

AnnotationsPanel::AnnotationsPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("AnnotationsPanel");
    setMinimumWidth(185);
    setMaximumWidth(480);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_stack = new QStackedWidget(this);

    m_emptyLabel = new QLabel("No annotations yet.\nClick Annotate on the toolbar\nto highlight, draw, or add notes.", m_stack);
    m_emptyLabel->setObjectName("AnnotationsEmpty");
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);

    m_list = new QListWidget(m_stack);
    m_list->setObjectName("AnnotationsList");
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setSpacing(4);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setUniformItemSizes(false);

    m_stack->addWidget(m_emptyLabel);
    m_stack->addWidget(m_list);
    root->addWidget(m_stack, 1);

    connect(m_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const int pageIdx = item->data(Qt::UserRole).toInt();
        if (pageIdx >= 0) {
            emit annotationSelected(pageIdx);
        }
    });
    connect(m_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString id = item->data(Qt::UserRole + 1).toString();
        for (auto a : m_annotations) {
            if (a.id == id && (a.type == AnnotationType::StickyNote || a.type == AnnotationType::FreeText)) {
                bool ok = false;
                const QString title = (a.type == AnnotationType::StickyNote)
                    ? QStringLiteral("Edit Sticky Note")
                    : QStringLiteral("Edit Text Box");
                const QString txt = QInputDialog::getMultiLineText(this, title, "Text:", a.contents, &ok);
                if (ok && !txt.trimmed().isEmpty()) {
                    a.contents = txt.trimmed();
                    emit annotationUpdated(a);
                }
                return;
            }
        }
    });

    applyTheme(AppTheme::Light);
}

void AnnotationsPanel::setAnnotations(const QVector<PdfAnnotation>& annotations) {
    m_annotations = annotations;
    m_list->clear();
    if (annotations.isEmpty()) {
        m_stack->setCurrentIndex(0);
        return;
    }

    const ThemePalette p = ThemeService::paletteFor(m_theme);
    for (const PdfAnnotation& ann : annotations) {
        auto* item = new QListWidgetItem(m_list);
        item->setData(Qt::UserRole, ann.pageIndex);
        item->setData(Qt::UserRole + 1, ann.id);
        item->setSizeHint(QSize(0, ann.contents.isEmpty() ? 48 : 66));

        auto* row = new QWidget(m_list);
        row->setObjectName("AnnotRow");
        auto* rl = new QHBoxLayout(row);
        rl->setContentsMargins(10, 8, 6, 8);
        rl->setSpacing(8);

        auto* dot = new QPushButton(row);
        dot->setFixedSize(16, 16);
        dot->setCursor(Qt::PointingHandCursor);
        dot->setToolTip("Click to change color");
        dot->setStyleSheet(QString(
            "QPushButton { background: %1; border-radius: 8px; border: 1.5px solid %2; padding: 0; }"
            "QPushButton:hover { border-color: %3; }")
                               .arg(ann.color.name(), p.border.name(), p.accent.name()));
        PdfAnnotation annCopy = ann;
        connect(dot, &QPushButton::clicked, this, [this, dot, annCopy]() mutable {
            QMenu menu(this);
            menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
            menu.setAttribute(Qt::WA_TranslucentBackground);
            auto makeSwatch = [](const QColor& c) {
                QPixmap pm(12, 12);
                pm.fill(Qt::transparent);
                QPainter pt(&pm);
                pt.setRenderHint(QPainter::Antialiasing, true);
                pt.setPen(Qt::NoPen);
                pt.setBrush(c);
                pt.drawEllipse(1, 1, 10, 10);
                return QIcon(pm);
            };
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
                QAction* act = menu.addAction(makeSwatch(col), name);
                act->setData(col);
            }
            menu.addSeparator();
            QAction* customAct = menu.addAction("Custom color…");
            QAction* chosen = menu.exec(dot->mapToGlobal(QPoint(0, dot->height() + 4)));
            if (!chosen) return;
            QColor newCol = (chosen == customAct)
                ? QColorDialog::getColor(annCopy.color, this, "Choose Annotation Color")
                : chosen->data().value<QColor>();
            if (newCol.isValid()) {
                annCopy.color = newCol;
                emit annotationUpdated(annCopy);
            }
        });
        rl->addWidget(dot, 0, Qt::AlignTop);

        auto* textCol = new QVBoxLayout();
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        const QString titleText = QString("%1  ·  p.%2")
            .arg(PdfAnnotationEngine::displayName(ann.type))
            .arg(ann.pageIndex + 1);
        auto* titleLbl = new QLabel(titleText, row);
        titleLbl->setStyleSheet(QString("font-size: 12px; font-weight: 600; color: %1; background: transparent;")
                                    .arg(p.textPrimary.name()));
        textCol->addWidget(titleLbl);

        if (!ann.contents.isEmpty()) {
            const QString preview = ann.contents.simplified().left(48);
            auto* bodyLbl = new QLabel(preview, row);
            bodyLbl->setStyleSheet(QString("font-size: 11.5px; color: %1; background: transparent;")
                                       .arg(p.textSecondary.name()));
            bodyLbl->setWordWrap(false);
            textCol->addWidget(bodyLbl);
        }
        rl->addLayout(textCol, 1);

        auto* delBtn = new QPushButton(row);
        delBtn->setObjectName("AnnotDelBtn");
        delBtn->setFixedSize(24, 24);
        delBtn->setIcon(Icons::get(IconId::Trash, p.textSecondary, 13));
        delBtn->setToolTip("Delete annotation");
        delBtn->setCursor(Qt::PointingHandCursor);
        const QString annId = ann.id;
        connect(delBtn, &QPushButton::clicked, this, [this, annId] {
            emit deleteAnnotationRequested(annId);
        });
        rl->addWidget(delBtn, 0, Qt::AlignVCenter);

        m_list->setItemWidget(item, row);
    }

    m_stack->setCurrentIndex(1);
}

void AnnotationsPanel::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);

    QString accentSoft = "#E8F0FE";
    if (theme == AppTheme::Dark) {
        accentSoft = "#1F2F4C";
    } else if (theme == AppTheme::EyeComfort) {
        accentSoft = "#E4D4BE";
    }

    setStyleSheet(QString(
        "QWidget#AnnotationsPanel { background: %1; }"
        "QLabel#AnnotationsEmpty { color: %2; font-size: 12px; padding: 24px 14px; background: %1; }"
        "QListWidget#AnnotationsList { background: %1; border: none; padding: 6px; outline: 0; }"
        "QListWidget#AnnotationsList::item { border-radius: 8px; background: %3; }"
        "QListWidget#AnnotationsList::item:hover { background: %4; }"
        "QListWidget#AnnotationsList::item:selected { background: %4; }"
        "QPushButton#AnnotDelBtn { background: transparent; border: none; border-radius: 6px; }"
        "QPushButton#AnnotDelBtn:hover { background: rgba(220, 38, 38, 0.16); }"
    ).arg(p.surfaceBg.name(), p.textSecondary.name(), p.surfaceAltBg.name(), accentSoft));

    if (!m_annotations.isEmpty()) {
        setAnnotations(m_annotations);
    }
}

} // namespace pdfstudio
