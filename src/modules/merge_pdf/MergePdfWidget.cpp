#include "modules/merge_pdf/MergePdfWidget.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QStyledItemDelegate>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

namespace {
constexpr int kRolePath = Qt::UserRole;
constexpr int kRolePages = Qt::UserRole + 1;
constexpr int kRoleSize = Qt::UserRole + 2;
constexpr int kRoleThumb = Qt::UserRole + 3;
constexpr int kRowHeight = 76;
constexpr int kTrashHitWidth = 44;

QString fmtSize(qint64 bytes) {
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QString("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}
} // namespace

class MergeRowDelegate : public QStyledItemDelegate {
public:
    explicit MergeRowDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

    ToolTokens tokens = ToolTokens::forTheme(AppTheme::Dark, QColor("#4F7BFF"), QColor("#2563EB"));

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        return QSize(300, kRowHeight);
    }

    static QRect trashRectFor(const QRect& itemRect) {
        const QRect card = itemRect.adjusted(0, 4, 0, -4);
        return QRect(card.right() - kTrashHitWidth, card.top(), kTrashHitWidth, card.height());
    }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);
        p->setRenderHint(QPainter::SmoothPixmapTransform, true);

        const QRect card = opt.rect.adjusted(1, 4, -1, -4);
        const bool selected = opt.state & QStyle::State_Selected;
        const bool hovered = opt.state & QStyle::State_MouseOver;

        const QColor bg = selected
            ? (tokens.isDark ? QColor(79, 123, 255, 28) : QColor(79, 123, 255, 18))
            : (hovered ? tokens.panelHover : tokens.panel);
        const QColor border = selected
            ? tokens.accent
            : (tokens.isDark ? QColor(255, 255, 255, 22) : tokens.border);

        p->setBrush(bg);
        p->setPen(QPen(border, selected ? 1.6 : 1.0));
        p->drawRoundedRect(card, 12, 12);

        // Drag handle (6 dots)
        p->setPen(Qt::NoPen);
        p->setBrush(tokens.textSecondary);
        const int gx = card.left() + 14;
        const int gcy = card.center().y();
        for (int r = -1; r <= 1; ++r) {
            p->drawEllipse(QPoint(gx, gcy + r * 5), 1, 1);
            p->drawEllipse(QPoint(gx + 4, gcy + r * 5), 1, 1);
        }

        // Order number (1-based)
        p->setPen(tokens.textSecondary);
        QFont numFont = opt.font;
        numFont.setPointSize(10);
        numFont.setWeight(QFont::DemiBold);
        p->setFont(numFont);
        p->drawText(QRect(card.left() + 26, card.top(), 24, card.height()),
                    Qt::AlignCenter, QString::number(idx.row() + 1));

        // Thumbnail box
        const QRect thumbRect(card.left() + 56, card.top() + 8, 38, card.height() - 16);
        const QPixmap thumb = idx.data(kRoleThumb).value<QPixmap>();
        if (!thumb.isNull()) {
            const QSize fit = thumb.size().scaled(thumbRect.size(), Qt::KeepAspectRatio);
            const QRect drawR(thumbRect.center().x() - fit.width() / 2,
                              thumbRect.center().y() - fit.height() / 2,
                              fit.width(), fit.height());
            p->setBrush(Qt::white);
            p->setPen(QPen(QColor(255, 255, 255, 40), 1));
            p->drawRoundedRect(drawR.adjusted(-1, -1, 1, 1), 3, 3);
            p->drawPixmap(drawR, thumb);
        } else {
            p->setBrush(Qt::white);
            p->setPen(Qt::NoPen);
            p->drawRoundedRect(thumbRect, 4, 4);
            const QPixmap pdfIcon = Icons::get(IconId::FilePdf, tokens.accent, 18).pixmap(18, 18);
            p->drawPixmap(thumbRect.center().x() - 9, thumbRect.center().y() - 9, pdfIcon);
        }

        // Filename & subtitle
        const QString path = idx.data(kRolePath).toString();
        const int pages = idx.data(kRolePages).toInt();
        const qint64 sz = idx.data(kRoleSize).toLongLong();
        const QString name = QFileInfo(path).fileName();
        const QString meta = QString("%1 page%2  ·  %3")
                                 .arg(pages)
                                 .arg(pages == 1 ? "" : "s")
                                 .arg(fmtSize(sz));

        const int textLeft = thumbRect.right() + 14;
        const int textWidth = card.right() - kTrashHitWidth - textLeft - 8;
        QFont titleFont = opt.font;
        titleFont.setPointSize(10);
        titleFont.setWeight(QFont::DemiBold);
        p->setFont(titleFont);
        p->setPen(tokens.textPrimary);
        const QString elidedName = p->fontMetrics().elidedText(name, Qt::ElideMiddle, std::max(40, textWidth));
        p->drawText(QRect(textLeft, card.top() + 14, textWidth, 20),
                    Qt::AlignLeft | Qt::AlignVCenter, elidedName);

        QFont metaFont = opt.font;
        metaFont.setPointSize(9);
        p->setFont(metaFont);
        p->setPen(tokens.textSecondary);
        p->drawText(QRect(textLeft, card.top() + 36, textWidth, 18),
                    Qt::AlignLeft | Qt::AlignVCenter, meta);

        // Delete icon on right
        const QRect tr = trashRectFor(opt.rect);
        const QPixmap trashPm = Icons::get(IconId::Trash, tokens.textSecondary, 16).pixmap(16, 16);
        p->drawPixmap(tr.center().x() - 8, tr.center().y() - 8, trashPm);

        p->restore();
    }
};

MergePdfWidget::MergePdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("MergeToolScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_header = new ToolHeaderBar("Merge PDFs", IconId::Merge, "", this);

    auto makeHeaderIconBtn = [&](const QString& tip) {
        auto* b = new QPushButton(m_header);
        b->setObjectName("ToolHeaderIconBtn");
        b->setFixedSize(36, 36);
        b->setIconSize(QSize(16, 16));
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    m_undoBtn = makeHeaderIconBtn("Undo (Ctrl+Z)");
    m_undoBtn->setEnabled(false);
    m_redoBtn = makeHeaderIconBtn("Redo (Ctrl+Y)");
    m_redoBtn->setEnabled(false);
    m_upBtn = makeHeaderIconBtn("Move up");
    m_downBtn = makeHeaderIconBtn("Move down");

    m_clearBtn = new QPushButton("Clear all", m_header);
    m_clearBtn->setObjectName("ToolGhostBtn");
    m_clearBtn->setCursor(Qt::PointingHandCursor);

    m_addBtn = new QPushButton("  Add PDFs", m_header);
    m_addBtn->setObjectName("ToolPrimaryBtn");
    m_addBtn->setMinimumHeight(36);
    m_addBtn->setMaximumHeight(36);
    m_addBtn->setIconSize(QSize(15, 15));
    m_addBtn->setCursor(Qt::PointingHandCursor);

    m_header->addRightWidget(m_undoBtn);
    m_header->addRightWidget(m_redoBtn);
    m_header->addRightWidget(m_upBtn);
    m_header->addRightWidget(m_downBtn);
    m_header->addRightWidget(m_clearBtn);
    m_header->addRightWidget(m_addBtn);
    root->addWidget(m_header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 12, 24, 24);
    body->setSpacing(24);

    // Left list column
    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(10);

    auto* hint = new QLabel("Drag to set merge order · Lossless QPDF merge", this);
    hint->setObjectName("ToolFieldLabel");
    leftCol->addWidget(hint);

    m_list = new QListWidget(this);
    m_list->setObjectName("MergeCardList");
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setSpacing(2);
    m_list->setMouseTracking(true);
    m_list->setDragEnabled(true);
    m_list->setAcceptDrops(true);
    m_list->setDropIndicatorShown(true);
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_delegate = new MergeRowDelegate(m_list);
    m_list->setItemDelegate(m_delegate);
    m_list->viewport()->installEventFilter(this);
    leftCol->addWidget(m_list, 1);

    m_dropZone = new QPushButton("Drop more PDFs here", this);
    m_dropZone->setObjectName("MergeDropZone");
    m_dropZone->setMinimumHeight(88);
    m_dropZone->setCursor(Qt::PointingHandCursor);
    leftCol->addWidget(m_dropZone);

    body->addLayout(leftCol, 3);

    // Right glass preview & action panel (fixed width prevents shake during async preview load)
    m_rightPanel = new QFrame(this);
    m_rightPanel->setObjectName("ToolGlassPanel");
    m_rightPanel->setFixedWidth(310);
    m_rightPanel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    auto* pl = new QVBoxLayout(m_rightPanel);
    pl->setContentsMargins(20, 20, 20, 20);
    pl->setSpacing(10);

    m_previewLabel = new QLabel("Select a PDF to preview its first page.", m_rightPanel);
    m_previewLabel->setObjectName("ToolFieldLabel");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setWordWrap(true);
    m_previewLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    pl->addWidget(m_previewLabel, 1);

    m_previewName = new QLabel("", m_rightPanel);
    m_previewName->setObjectName("MergePreviewName");
    m_previewName->setAlignment(Qt::AlignCenter);
    m_previewName->setWordWrap(true);
    pl->addWidget(m_previewName);

    m_previewMeta = new QLabel("", m_rightPanel);
    m_previewMeta->setObjectName("ToolFieldLabel");
    m_previewMeta->setAlignment(Qt::AlignCenter);
    pl->addWidget(m_previewMeta);

    pl->addSpacing(8);

    auto* outRow = new QHBoxLayout();
    auto* outLbl = new QLabel("Output", m_rightPanel);
    outLbl->setObjectName("ToolFieldLabel");
    m_outputPagesLbl = new QLabel("0 pages", m_rightPanel);
    m_outputPagesLbl->setObjectName("MergeOutputVal");
    outRow->addWidget(outLbl);
    outRow->addStretch(1);
    outRow->addWidget(m_outputPagesLbl);
    pl->addLayout(outRow);

    m_progressBar = new QProgressBar(m_rightPanel);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    pl->addWidget(m_progressBar);

    m_mergeBtn = new QPushButton("Merge PDFs…", m_rightPanel);
    m_mergeBtn->setObjectName("ToolPrimaryBtn");
    m_mergeBtn->setCursor(Qt::PointingHandCursor);
    pl->addWidget(m_mergeBtn);

    body->addWidget(m_rightPanel);
    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &MergePdfWidget::backRequested);
    connect(m_addBtn, &QPushButton::clicked, this, &MergePdfWidget::promptAddPdfs);
    connect(m_dropZone, &QPushButton::clicked, this, &MergePdfWidget::promptAddPdfs);
    connect(m_undoBtn, &QPushButton::clicked, this, &MergePdfWidget::undo);
    connect(m_redoBtn, &QPushButton::clicked, this, &MergePdfWidget::redo);
    connect(m_upBtn, &QPushButton::clicked, this, [this] {
        const int r = m_list->currentRow();
        if (r > 0) {
            const auto before = captureState();
            auto* item = m_list->takeItem(r);
            m_list->insertItem(r - 1, item);
            m_list->setCurrentRow(r - 1);
            commitStateChange(before);
        }
    });
    connect(m_downBtn, &QPushButton::clicked, this, [this] {
        const int r = m_list->currentRow();
        if (r >= 0 && r < m_list->count() - 1) {
            const auto before = captureState();
            auto* item = m_list->takeItem(r);
            m_list->insertItem(r + 1, item);
            m_list->setCurrentRow(r + 1);
            commitStateChange(before);
        }
    });
    connect(m_clearBtn, &QPushButton::clicked, this, [this] {
        if (m_list->count() == 0) return;
        const auto before = captureState();
        m_list->clear();
        commitStateChange(before);
        updateSummaryAndPreview();
    });
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this, [this] {
        m_undoStack.push(m_lastState);
        m_lastState = captureState();
        updateUndoRedoButtons();
        m_list->viewport()->update();
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this] { updateSummaryAndPreview(); });
    connect(m_mergeBtn, &QPushButton::clicked, this, &MergePdfWidget::startMerge);

    applyTheme(m_settings->theme());
}

void MergePdfWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void MergePdfWidget::promptAddPdfs() {
    const QStringList files = QFileDialog::getOpenFileNames(
        this, "Select PDFs to Merge", {}, "PDF Files (*.pdf)");
    addPdfFiles(files);
}

void MergePdfWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // Merge PDFs = #4F7BFF -> #2563EB electric blue
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#4F7BFF"), QColor("#2563EB"));
    setStyleSheet(buildToolScreenQss("MergeToolScreen", t) + QString(
        "QPushButton#ToolHeaderIconBtn {"
        "  background: %1; border: 1px solid %2; border-radius: 10px; padding: 0px;"
        "  min-width: 36px; max-width: 36px; min-height: 36px; max-height: 36px;"
        "}"
        "QPushButton#ToolHeaderIconBtn:hover { border-color: %3; background: %4; }"
        "QPushButton#ToolHeaderIconBtn:disabled { opacity: 0.4; }"
        "QListWidget#MergeCardList { background: transparent; border: none; outline: none; }"
        "QPushButton#MergeDropZone {"
        "  background: transparent; color: %5; border: 1.5px dashed %2; border-radius: 14px;"
        "  font-size: 12.5px; font-weight: 500;"
        "}"
        "QPushButton#MergeDropZone:hover { border-color: %3; color: %6; background: %4; }"
        "QLabel#MergePreviewName { color: %6; font-size: 13px; font-weight: 600; background: transparent; }"
        "QLabel#MergeOutputVal { color: %6; font-size: 13px; font-weight: 600; background: transparent; }"
    ).arg(t.panel.name(),
          t.isDark ? "rgba(255,255,255,0.12)" : t.border.name(),
          t.accent.name(),
          t.panelHover.name(),
          t.textSecondary.name(),
          t.textPrimary.name()));

    m_header->applyTokens(t);
    m_delegate->tokens = t;
    m_list->viewport()->update();

    m_addBtn->setIcon(Icons::get(IconId::Plus, Qt::white, 15));
    m_undoBtn->setIcon(Icons::get(IconId::Undo, t.textPrimary, 16));
    m_redoBtn->setIcon(Icons::get(IconId::Redo, t.textPrimary, 16));
    m_upBtn->setIcon(Icons::get(IconId::ArrowUp, t.textPrimary, 16));
    m_downBtn->setIcon(Icons::get(IconId::ArrowDown, t.textPrimary, 16));
}

bool MergePdfWidget::eventFilter(QObject* watched, QEvent* event) {
    if (m_list && watched == m_list->viewport() && event->type() == QEvent::MouseButtonRelease) {
        auto* me = static_cast<QMouseEvent*>(event);
        if (me->button() == Qt::LeftButton) {
            const QModelIndex idx = m_list->indexAt(me->pos());
            if (idx.isValid()) {
                const QRect rect = m_list->visualRect(idx);
                if (MergeRowDelegate::trashRectFor(rect).contains(me->pos())) {
                    removeRow(idx.row());
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MergePdfWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void MergePdfWidget::dropEvent(QDropEvent* event) {
    QStringList files;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            files.append(u.toLocalFile());
        }
    }
    addPdfFiles(files);
}

MergePdfWidget::MergeListSnapshot MergePdfWidget::captureState() const {
    MergeListSnapshot snap;
    snap.reserve(m_list->count());
    for (int i = 0; i < m_list->count(); ++i) {
        auto* it = m_list->item(i);
        snap.append(MergeEntryState{
            it->data(kRolePath).toString(),
            it->data(kRolePages).toInt(),
            it->data(kRoleSize).toLongLong()
        });
    }
    return snap;
}

void MergePdfWidget::commitStateChange(const MergeListSnapshot& before) {
    m_undoStack.push(before);
    m_lastState = captureState();
    updateUndoRedoButtons();
}

void MergePdfWidget::updateUndoRedoButtons() {
    if (m_undoBtn) m_undoBtn->setEnabled(m_undoStack.canUndo());
    if (m_redoBtn) m_redoBtn->setEnabled(m_undoStack.canRedo());
}

void MergePdfWidget::removeRow(int row) {
    if (row < 0 || row >= m_list->count()) return;
    const auto before = captureState();
    delete m_list->takeItem(row);
    commitStateChange(before);
    updateSummaryAndPreview();
}

void MergePdfWidget::restoreState(const MergeListSnapshot& state) {
    m_list->clear();
    for (const auto& e : state) {
        auto* item = new QListWidgetItem();
        item->setData(kRolePath, e.path);
        item->setData(kRolePages, e.pages);
        item->setData(kRoleSize, e.fileSize);
        item->setToolTip(e.path);
        m_list->addItem(item);
        requestThumbnail(e.path);
    }
    m_lastState = captureState();
    if (m_list->count() > 0) m_list->setCurrentRow(0);
    updateUndoRedoButtons();
    updateSummaryAndPreview();
}

void MergePdfWidget::undo() {
    if (auto prev = m_undoStack.undo(captureState()); prev.has_value()) {
        restoreState(*prev);
    }
}

void MergePdfWidget::redo() {
    if (auto next = m_undoStack.redo(captureState()); next.has_value()) {
        restoreState(*next);
    }
}

void MergePdfWidget::requestThumbnail(const QString& path) {
    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, 0, 0.25, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, img = std::move(img)]() {
                const QPixmap pm = QPixmap::fromImage(img).scaled(
                    76, 108, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                for (int i = 0; i < m_list->count(); ++i) {
                    auto* it = m_list->item(i);
                    if (it->data(kRolePath).toString() == path && it->data(kRoleThumb).isNull()) {
                        it->setData(kRoleThumb, pm);
                    }
                }
                m_list->viewport()->update();
            }, Qt::QueuedConnection);
        }
    });
}

void MergePdfWidget::addPdfFiles(const QStringList& paths) {
    if (paths.isEmpty()) return;
    const auto before = captureState();
    int added = 0;
    for (const QString& path : paths) {
        const QFileInfo fi(path);
        QpdfEngine qpdf;
        const auto pcRes = qpdf.getPageCount(path);
        if (pcRes.isErr()) {
            emit notifyRequested(
                QString("Skipped \"%1\": %2").arg(fi.fileName(), pcRes.error().message), 3);
            continue;
        }
        auto* item = new QListWidgetItem();
        item->setData(kRolePath, path);
        item->setData(kRolePages, pcRes.value());
        item->setData(kRoleSize, fi.size());
        item->setToolTip(path);
        m_list->addItem(item);
        requestThumbnail(path);
        ++added;
    }
    if (added > 0) commitStateChange(before);
    if (m_list->count() > 0 && m_list->currentRow() < 0) {
        m_list->setCurrentRow(0);
    }
    updateSummaryAndPreview();
}

void MergePdfWidget::updateSummaryAndPreview() {
    int totalPages = 0;
    for (int i = 0; i < m_list->count(); ++i) {
        totalPages += m_list->item(i)->data(kRolePages).toInt();
    }
    const int files = m_list->count();
    m_header->setFileChip(files > 0
        ? QString("%1 file%2 · %3 page%4").arg(files).arg(files == 1 ? "" : "s").arg(totalPages).arg(totalPages == 1 ? "" : "s")
        : QString());
    m_outputPagesLbl->setText(QString("%1 page%2").arg(totalPages).arg(totalPages == 1 ? "" : "s"));
    m_mergeBtn->setText(files >= 2 ? QString("Merge %1 PDFs…").arg(files) : "Merge PDFs…");

    auto* item = m_list->currentItem();
    if (!item) {
        m_previewLabel->setPixmap(QPixmap());
        m_previewLabel->setText("Select a PDF to preview its first page.");
        m_previewName->clear();
        m_previewMeta->clear();
        return;
    }

    const QString path = item->data(kRolePath).toString();
    const int pages = item->data(kRolePages).toInt();
    const qint64 sz = item->data(kRoleSize).toLongLong();
    m_previewName->setText(QFileInfo(path).fileName());
    m_previewMeta->setText(QString("%1 page%2 · %3").arg(pages).arg(pages == 1 ? "" : "s", fmtSize(sz)));
    if (const QPixmap thumb = item->data(kRoleThumb).value<QPixmap>(); !thumb.isNull()) {
        m_previewLabel->setText({});
        m_previewLabel->setPixmap(thumb.scaled(260, 380, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else if (m_previewLabel->pixmap(Qt::ReturnByValue).isNull()) {
        m_previewLabel->setText("Loading preview…");
    }

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, 0, 0.5, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, img = std::move(img)]() {
                if (auto* cur = m_list->currentItem(); cur && cur->data(kRolePath).toString() == path) {
                    const QSize box = m_previewLabel->size().boundedTo(QSize(268, 380)).expandedTo(QSize(180, 240));
                    const QPixmap pm = QPixmap::fromImage(img).scaled(
                        box, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                    m_previewLabel->setText({});
                    m_previewLabel->setPixmap(pm);
                }
            }, Qt::QueuedConnection);
        }
    });
}

void MergePdfWidget::startMerge() {
    if (m_list->count() < 2) {
        emit notifyRequested("Add at least two PDF files to merge.", 2);
        return;
    }
    const QString defaultFile = m_settings->defaultOutputFolder() + "/merged.pdf";
    QString savePath = QFileDialog::getSaveFileName(this, "Save Merged PDF", defaultFile, "PDF Files (*.pdf)");
    if (savePath.isEmpty()) return;
    if (!savePath.endsWith(".pdf", Qt::CaseInsensitive)) savePath += ".pdf";

    if (m_isFileOpenFn && m_isFileOpenFn(savePath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or save with a different name.")
                .arg(QFileInfo(savePath).fileName()),
            2);
        return;
    }

    QStringList inputs;
    for (int i = 0; i < m_list->count(); ++i) {
        inputs.append(m_list->item(i)->data(kRolePath).toString());
    }

    m_mergeBtn->setEnabled(false);
    m_progressBar->show();

    (void)QtConcurrent::run([this, inputs, savePath]() {
        QpdfEngine qpdf;
        const auto res = qpdf.mergePdfs(inputs, savePath);
        QMetaObject::invokeMethod(this, [this, res, savePath]() {
            m_mergeBtn->setEnabled(true);
            m_progressBar->hide();
            if (res.isOk()) {
                emit notifyRequested(QString("Merged PDF saved to %1").arg(QFileInfo(savePath).fileName()), 1);
                emit openGeneratedPdfRequested(savePath);
            } else {
                emit notifyRequested(QString("Merge failed: %1").arg(res.error().message), 3);
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
