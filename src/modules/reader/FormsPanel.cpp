#include "modules/reader/FormsPanel.hpp"
#include "settings/ThemeService.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPlainTextEdit>

namespace pdfstudio {

FormsPanel::FormsPanel(QWidget* parent) : QWidget(parent) {
    setObjectName("FormsPanel");

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // Quick Sign, Insert Image & Edit Links (work on ANY PDF!)
    m_signBtn = new QPushButton("Sign PDF…", this);
    m_signBtn->setObjectName("PrimaryButton");
    m_signBtn->setFixedHeight(36);
    m_signBtn->setCursor(Qt::PointingHandCursor);
    connect(m_signBtn, &QPushButton::clicked, this, &FormsPanel::signPdfRequested);
    root->addWidget(m_signBtn);

    auto* editRow = new QHBoxLayout();
    editRow->setSpacing(6);
    m_insertImgBtn = new QPushButton("Insert image…", this);
    m_insertImgBtn->setObjectName("SecondaryButton");
    m_insertImgBtn->setFixedHeight(32);
    m_insertImgBtn->setCursor(Qt::PointingHandCursor);
    connect(m_insertImgBtn, &QPushButton::clicked, this, &FormsPanel::insertImageRequested);

    m_linksBtn = new QPushButton("Edit links…", this);
    m_linksBtn->setObjectName("SecondaryButton");
    m_linksBtn->setFixedHeight(32);
    m_linksBtn->setCursor(Qt::PointingHandCursor);
    connect(m_linksBtn, &QPushButton::clicked, this, &FormsPanel::editLinksRequested);

    editRow->addWidget(m_insertImgBtn, 1);
    editRow->addWidget(m_linksBtn, 1);
    root->addLayout(editRow);

    auto* overlayNote = new QLabel(
        "Overlay editing: images, signatures & links are added without altering existing vector text.",
        this);
    overlayNote->setObjectName("SecondaryText");
    overlayNote->setStyleSheet("font-size: 10.5px; padding: 0 2px;");
    overlayNote->setWordWrap(true);
    root->addWidget(overlayNote);

    m_headerLbl = new QLabel("No fillable form fields found.", this);
    m_headerLbl->setObjectName("SecondaryText");
    m_headerLbl->setStyleSheet("font-size: 11.5px; padding: 2px 2px;");
    m_headerLbl->setWordWrap(true);
    root->addWidget(m_headerLbl);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    m_listContainer = new QWidget(m_scroll);
    m_listContainer->setStyleSheet("background: transparent;");
    m_listLayout = new QVBoxLayout(m_listContainer);
    m_listLayout->setContentsMargins(0, 0, 2, 0);
    m_listLayout->setSpacing(8);
    m_listLayout->addStretch(1);
    m_scroll->setWidget(m_listContainer);
    root->addWidget(m_scroll, 1);

    m_saveBtn = new QPushButton("Save filled copy…", this);
    m_saveBtn->setObjectName("SecondaryButton");
    m_saveBtn->setFixedHeight(34);
    m_saveBtn->setCursor(Qt::PointingHandCursor);
    connect(m_saveBtn, &QPushButton::clicked, this, [this] { emit saveFilledRequested(false); });

    m_flattenBtn = new QPushButton("Save flattened…", this);
    m_flattenBtn->setObjectName("ToolbarChip");
    m_flattenBtn->setFixedHeight(32);
    m_flattenBtn->setToolTip("Bake form values permanently into the PDF pages");
    m_flattenBtn->setCursor(Qt::PointingHandCursor);
    connect(m_flattenBtn, &QPushButton::clicked, this, [this] { emit saveFilledRequested(true); });

    root->addWidget(m_saveBtn);
    root->addWidget(m_flattenBtn);

    m_saveBtn->setVisible(false);
    m_flattenBtn->setVisible(false);
}

void FormsPanel::setFields(const QVector<FormFieldInfo>& fields) {
    m_fields = fields;
    rebuildFieldWidgets();
}

void FormsPanel::applyTheme(AppTheme theme) {
    m_theme = theme;
    rebuildFieldWidgets();
}

void FormsPanel::rebuildFieldWidgets() {
    while (m_listLayout->count() > 0) {
        QLayoutItem* item = m_listLayout->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }

    const ThemePalette p = ThemeService::paletteFor(m_theme);
    const bool hasFields = !m_fields.isEmpty();
    m_saveBtn->setVisible(hasFields);
    m_flattenBtn->setVisible(hasFields);

    if (!hasFields) {
        m_headerLbl->setText("No fillable form fields detected. You can still place a signature on the current page above.");
        m_listLayout->addStretch(1);
        return;
    }

    m_headerLbl->setText(QString("%1 fillable field%2 found · Click a label to jump to its page.")
                             .arg(m_fields.size())
                             .arg(m_fields.size() == 1 ? "" : "s"));

    for (int i = 0; i < m_fields.size(); ++i) {
        const auto& f = m_fields[i];
        auto* card = new QFrame(m_listContainer);
        card->setStyleSheet(QString(
            "QFrame { background: %1; border: 1px solid %2; border-radius: 10px; }"
        ).arg(p.surfaceAltBg.name(), p.border.name()));
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(10, 8, 10, 8);
        cl->setSpacing(6);

        auto* lblBtn = new QPushButton(QString("%1  (p.%2)").arg(f.displayName).arg(f.pageIndex + 1), card);
        lblBtn->setFlat(true);
        lblBtn->setCursor(Qt::PointingHandCursor);
        lblBtn->setStyleSheet(QString(
            "QPushButton { color: %1; font-size: 11.5px; font-weight: 600; text-align: left; border: none; padding: 0; background: transparent; }"
            "QPushButton:hover { color: %2; }"
        ).arg(p.textPrimary.name(), p.accent.name()));
        const int targetPage = f.pageIndex;
        connect(lblBtn, &QPushButton::clicked, this, [this, targetPage] { emit fieldJumpRequested(targetPage); });
        cl->addWidget(lblBtn);

        if (f.type == FormFieldType::Checkbox) {
            auto* cb = new QCheckBox("Checked", card);
            cb->setChecked(f.value.compare("Yes", Qt::CaseInsensitive) == 0 || f.value == "1");
            cb->setEnabled(!f.readOnly);
            cb->setStyleSheet(QString("color: %1; font-size: 12px; background: transparent; border: none;").arg(p.textSecondary.name()));
            connect(cb, &QCheckBox::toggled, this, [this, i](bool on) {
                if (i < m_fields.size()) m_fields[i].value = on ? "Yes" : "Off";
            });
            cl->addWidget(cb);
        } else if (f.type == FormFieldType::Choice && !f.options.isEmpty()) {
            auto* combo = new QComboBox(card);
            combo->addItems(f.options);
            const int cur = f.options.indexOf(f.value);
            if (cur >= 0) combo->setCurrentIndex(cur);
            combo->setEnabled(!f.readOnly);
            connect(combo, &QComboBox::currentTextChanged, this, [this, i](const QString& txt) {
                if (i < m_fields.size()) m_fields[i].value = txt;
            });
            cl->addWidget(combo);
        } else if (f.multiline) {
            auto* edit = new QPlainTextEdit(f.value, card);
            edit->setFixedHeight(64);
            edit->setReadOnly(f.readOnly);
            connect(edit, &QPlainTextEdit::textChanged, this, [this, i, edit] {
                if (i < m_fields.size()) m_fields[i].value = edit->toPlainText();
            });
            cl->addWidget(edit);
        } else {
            auto* edit = new QLineEdit(f.value, card);
            edit->setReadOnly(f.readOnly);
            edit->setPlaceholderText(f.type == FormFieldType::Radio ? "Radio option value" : "Enter value…");
            connect(edit, &QLineEdit::textChanged, this, [this, i](const QString& txt) {
                if (i < m_fields.size()) m_fields[i].value = txt;
            });
            cl->addWidget(edit);
        }

        m_listLayout->addWidget(card);
    }

    m_listLayout->addStretch(1);
}

} // namespace pdfstudio
