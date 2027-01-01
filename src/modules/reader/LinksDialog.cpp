#include "modules/reader/LinksDialog.hpp"

#include <QFrame>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <algorithm>

namespace pdfstudio {

LinksDialog::LinksDialog(const QVector<PdfLinkInfo>& links,
                         int currentPageOneBased,
                         int totalPages,
                         AppTheme theme,
                         QWidget* parent)
    : QDialog(parent),
      m_links(links),
      m_currentPage(std::max(1, currentPageOneBased)),
      m_totalPages(std::max(1, totalPages)),
      m_theme(theme) {
    setWindowTitle("Edit PDF Links");
    setMinimumSize(560, 480);
    resize(600, 520);

    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#3B82F6"), QColor("#2563EB"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();
    setObjectName("LinksDlg");
    setStyleSheet(buildToolScreenQss("LinksDlg", t) + QString(
        "QDialog#LinksDlg { background: %1; }"
        "QLabel#LinksTitle { color: %2; font-size: 16px; font-weight: 700; background: transparent; }"
        "QListWidget#LinksList { background: %3; color: %2; border: 1px solid %4; border-radius: 12px; padding: 6px; }"
        "QListWidget#LinksList::item { padding: 8px 10px; border-radius: 8px; }"
        "QListWidget#LinksList::item:selected { background: rgba(59, 130, 246, 0.24); color: %2; }"
    ).arg(t.panel.name(), t.textPrimary.name(), t.inputBg.name(), borderCss));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 20);
    root->setSpacing(12);

    auto* title = new QLabel("Edit PDF Links", this);
    title->setObjectName("LinksTitle");
    root->addWidget(title);

    auto* hint = new QLabel(
        "View, add, or remove clickable web URLs and internal page-jump links (lossless /Link annotations).",
        this);
    hint->setObjectName("ToolFieldLabel");
    hint->setWordWrap(true);
    root->addWidget(hint);

    m_list = new QListWidget(this);
    m_list->setObjectName("LinksList");
    root->addWidget(m_list, 1);

    auto* listBtnRow = new QHBoxLayout();
    listBtnRow->addStretch(1);
    m_removeBtn = new QPushButton("Remove selected link", this);
    m_removeBtn->setObjectName("ToolGhostBtn");
    m_removeBtn->setCursor(Qt::PointingHandCursor);
    listBtnRow->addWidget(m_removeBtn);
    root->addLayout(listBtnRow);

    // Add new link box
    auto* addCard = new QFrame(this);
    addCard->setObjectName("ToolGlassPanel");
    addCard->setStyleSheet(QString("QFrame#ToolGlassPanel { background: %1; border: 1px solid %2; border-radius: 14px; }")
                               .arg(t.inputBg.name(), borderCss));
    auto* al = new QVBoxLayout(addCard);
    al->setContentsMargins(14, 12, 14, 12);
    al->setSpacing(8);

    auto* topAdd = new QHBoxLayout();
    m_kindSeg = new ToolSegmentedControl({"Web URL", "Page jump"}, addCard);
    m_kindSeg->applyTokens(t);
    m_kindSeg->setFixedHeight(36);
    auto* pgLbl = new QLabel("On page", addCard);
    pgLbl->setObjectName("ToolFieldLabel");
    m_srcPageSpin = new QSpinBox(addCard);
    m_srcPageSpin->setObjectName("ToolInput");
    m_srcPageSpin->setRange(1, m_totalPages);
    m_srcPageSpin->setValue(std::clamp(m_currentPage, 1, m_totalPages));
    m_srcPageSpin->setFixedWidth(74);
    topAdd->addWidget(m_kindSeg, 1);
    topAdd->addSpacing(8);
    topAdd->addWidget(pgLbl);
    topAdd->addWidget(m_srcPageSpin);
    al->addLayout(topAdd);

    auto* valRow = new QHBoxLayout();
    m_uriEdit = new QLineEdit(addCard);
    m_uriEdit->setObjectName("ToolInput");
    m_uriEdit->setPlaceholderText("https://example.com");
    m_targetPageSpin = new QSpinBox(addCard);
    m_targetPageSpin->setObjectName("ToolInput");
    m_targetPageSpin->setRange(1, m_totalPages);
    m_targetPageSpin->setPrefix("Go to page ");
    m_targetPageSpin->hide();
    m_addBtn = new QPushButton("Add link", addCard);
    m_addBtn->setObjectName("ToolPrimaryBtn");
    m_addBtn->setMinimumHeight(38);
    m_addBtn->setMaximumHeight(40);
    m_addBtn->setCursor(Qt::PointingHandCursor);
    valRow->addWidget(m_uriEdit, 1);
    valRow->addWidget(m_targetPageSpin, 1);
    valRow->addWidget(m_addBtn);
    al->addLayout(valRow);

    m_labelEdit = new QLineEdit(addCard);
    m_labelEdit->setObjectName("ToolInput");
    m_labelEdit->setPlaceholderText("Visible link text on page (optional, e.g. Visit Website)");
    al->addWidget(m_labelEdit);
    root->addWidget(addCard);

    // Dialog footer
    auto* foot = new QHBoxLayout();
    foot->addStretch(1);
    auto* cancelBtn = new QPushButton("Cancel", this);
    cancelBtn->setObjectName("ToolGhostBtn");
    cancelBtn->setCursor(Qt::PointingHandCursor);
    auto* saveBtn = new QPushButton("Save links copy…", this);
    saveBtn->setObjectName("ToolPrimaryBtn");
    saveBtn->setCursor(Qt::PointingHandCursor);
    foot->addWidget(cancelBtn);
    foot->addWidget(saveBtn);
    root->addLayout(foot);

    connect(m_kindSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int) { updateKindUi(); });
    connect(m_addBtn, &QPushButton::clicked, this, &LinksDialog::addLink);
    connect(m_removeBtn, &QPushButton::clicked, this, &LinksDialog::removeSelectedLink);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(saveBtn, &QPushButton::clicked, this, &QDialog::accept);

    updateKindUi();
    refreshList();
}

void LinksDialog::updateKindUi() {
    const bool isUri = (m_kindSeg->currentIndex() == 0);
    m_uriEdit->setVisible(isUri);
    m_targetPageSpin->setVisible(!isUri);
}

void LinksDialog::refreshList() {
    m_list->clear();
    if (m_links.isEmpty()) {
        auto* empty = new QListWidgetItem("No links in this PDF yet. Add one below.");
        empty->setFlags(Qt::NoItemFlags);
        m_list->addItem(empty);
        m_removeBtn->setEnabled(false);
        return;
    }
    m_removeBtn->setEnabled(true);
    for (const auto& l : m_links) {
        const QString lbl = l.displayText.trimmed();
        const QString desc = (l.kind == PdfLinkKind::Uri)
            ? (lbl.isEmpty()
                   ? QString("Page %1  ·  URL: %2").arg(l.pageIndex + 1).arg(l.uri)
                   : QString("Page %1  ·  \"%2\"  →  %3").arg(l.pageIndex + 1).arg(lbl, l.uri))
            : (lbl.isEmpty()
                   ? QString("Page %1  ·  Go to Page %2").arg(l.pageIndex + 1).arg(l.targetPageIndex + 1)
                   : QString("Page %1  ·  \"%2\"  →  Page %3").arg(l.pageIndex + 1).arg(lbl).arg(l.targetPageIndex + 1));
        m_list->addItem(desc);
    }
}

void LinksDialog::addLink() {
    PdfLinkInfo info;
    info.id = QString("new_%1").arg(m_links.size() + 1);
    info.pageIndex = m_srcPageSpin->value() - 1;
    // Leave rectPdf empty so PdfFormEngine::writeLinks() places it cleanly at the real page's
    // top-left corner and sizes the hitbox tightly to the exact rendered link text width.
    info.rectPdf = QRectF();
    const QString customLabel = m_labelEdit->text().trimmed();
    if (m_kindSeg->currentIndex() == 0) {
        const QString u = m_uriEdit->text().trimmed();
        if (u.isEmpty()) return;
        info.kind = PdfLinkKind::Uri;
        info.uri = u.contains("://") ? u : ("https://" + u);
        info.displayText = customLabel.isEmpty() ? info.uri : customLabel;
        m_uriEdit->clear();
    } else {
        info.kind = PdfLinkKind::InternalPage;
        info.targetPageIndex = m_targetPageSpin->value() - 1;
        info.displayText = customLabel.isEmpty()
            ? QString("Go to Page %1").arg(info.targetPageIndex + 1)
            : customLabel;
    }
    m_labelEdit->clear();
    m_links.append(info);
    refreshList();
    m_list->setCurrentRow(m_links.size() - 1);
}

void LinksDialog::removeSelectedLink() {
    const int row = m_list->currentRow();
    if (row >= 0 && row < m_links.size()) {
        m_links.removeAt(row);
        refreshList();
    }
}

} // namespace pdfstudio
