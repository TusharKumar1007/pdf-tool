#include "modules/reader/SearchBar.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QGuiApplication>
#include <QHBoxLayout>

namespace pdfstudio {

SearchBar::SearchBar(QWidget* parent) : QWidget(parent) {
    setObjectName("Toolbar");
    setVisible(false);
    setFixedHeight(44);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 4, 10, 4);
    layout->setSpacing(8);

    m_searchIcon = new QLabel(this);
    m_searchIcon->setFixedSize(18, 18);
    m_searchIcon->setStyleSheet("background: transparent;");

    m_input = new QLineEdit(this);
    m_input->setPlaceholderText("Find in document…");
    m_input->setMinimumWidth(130);
    m_input->setMaximumWidth(340);

    m_caseCheck = new QCheckBox("Match case", this);
    m_wholeWordCheck = new QCheckBox("Whole word", this);

    m_countLabel = new QLabel("", this);
    m_countLabel->setObjectName("SecondaryText");
    m_countLabel->setMinimumWidth(78);

    m_prevBtn = new QPushButton(this);
    m_prevBtn->setObjectName("IconButton");
    m_prevBtn->setIconSize(QSize(16, 16));
    m_prevBtn->setToolTip("Previous match (Shift+Enter)");
    m_prevBtn->setCursor(Qt::PointingHandCursor);

    m_nextBtn = new QPushButton(this);
    m_nextBtn->setObjectName("IconButton");
    m_nextBtn->setIconSize(QSize(16, 16));
    m_nextBtn->setToolTip("Next match (Enter)");
    m_nextBtn->setCursor(Qt::PointingHandCursor);

    m_closeBtn = new QPushButton(this);
    m_closeBtn->setObjectName("IconButton");
    m_closeBtn->setIconSize(QSize(15, 15));
    m_closeBtn->setToolTip("Close search (Esc)");
    m_closeBtn->setCursor(Qt::PointingHandCursor);

    layout->addWidget(m_searchIcon);
    layout->addWidget(m_input);
    layout->addSpacing(4);
    layout->addWidget(m_caseCheck);
    layout->addWidget(m_wholeWordCheck);
    layout->addSpacing(4);
    layout->addWidget(m_countLabel);
    layout->addWidget(m_prevBtn);
    layout->addWidget(m_nextBtn);
    layout->addStretch(1);
    layout->addWidget(m_closeBtn);

    auto trigger = [this] {
        SearchOptions opts;
        opts.caseSensitive = m_caseCheck->isChecked();
        opts.wholeWord = m_wholeWordCheck->isChecked();
        emit searchRequested(m_input->text(), opts);
    };

    connect(m_input, &QLineEdit::returnPressed, this, [this, trigger] {
        if (!m_countLabel->text().isEmpty() && !m_countLabel->text().startsWith("0")) {
            if (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier) {
                emit prevRequested();
            } else {
                emit nextRequested();
            }
        } else {
            trigger();
        }
    });
    connect(m_input, &QLineEdit::textChanged, this, [this](const QString& text) {
        m_countLabel->clear();
        if (text.isEmpty()) {
            emit searchRequested({}, {});
        }
    });
    connect(m_caseCheck, &QCheckBox::toggled, this, [trigger] { trigger(); });
    connect(m_wholeWordCheck, &QCheckBox::toggled, this, [trigger] { trigger(); });
    connect(m_prevBtn, &QPushButton::clicked, this, &SearchBar::prevRequested);
    connect(m_nextBtn, &QPushButton::clicked, this, &SearchBar::nextRequested);
    connect(m_closeBtn, &QPushButton::clicked, this, [this] {
        hide();
        emit closed();
    });

    applyTheme(AppTheme::Light);
}

void SearchBar::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_searchIcon->setPixmap(Icons::get(IconId::Search, p.textSecondary, 16).pixmap(16, 16));
    m_prevBtn->setIcon(Icons::get(IconId::ChevronUp, p.textPrimary, 16));
    m_nextBtn->setIcon(Icons::get(IconId::ChevronDown, p.textPrimary, 16));
    m_closeBtn->setIcon(Icons::get(IconId::Close, p.textSecondary, 15));
}

void SearchBar::activate() {
    show();
    m_input->setFocus();
    m_input->selectAll();
}

void SearchBar::setResultSummary(int currentIndex, int totalCount) {
    if (totalCount <= 0) {
        m_countLabel->setText("0 matches");
    } else {
        m_countLabel->setText(QString("%1 of %2").arg(currentIndex + 1).arg(totalCount));
    }
}

void SearchBar::setSearching(bool searching) {
    if (searching) {
        m_countLabel->setText("Searching…");
    }
}

} // namespace pdfstudio
