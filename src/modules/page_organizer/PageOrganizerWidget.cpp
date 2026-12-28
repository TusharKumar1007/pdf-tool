#include "modules/page_organizer/PageOrganizerWidget.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

namespace {
constexpr int kRoleOrigIndex = Qt::UserRole;
constexpr int kRoleRotation = Qt::UserRole + 1;
constexpr const char* kMimePages = "application/x-pdfstudio-organizer-pages";

constexpr int kThumbW = 136;
constexpr int kThumbH = 178;

QImage rotateThumb(const QImage& base, int degrees) {
    const int norm = ((degrees % 360) + 360) % 360;
    if (norm == 0 || base.isNull()) return base;
    QTransform tr;
    tr.rotate(norm);
    return base.transformed(tr, Qt::SmoothTransformation);
}

QIcon makeUniformThumbIcon(const QImage& base, int degrees) {
    QPixmap canvas(kThumbW, kThumbH);
    canvas.fill(Qt::transparent);
    const QImage rotated = rotateThumb(base, degrees);
    if (!rotated.isNull()) {
        const QImage scaled = rotated.scaled(kThumbW, kThumbH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QPainter p(&canvas);
        const int x = (kThumbW - scaled.width()) / 2;
        const int y = (kThumbH - scaled.height()) / 2;
        p.drawImage(x, y, scaled);
    }
    return QIcon(canvas);
}

QIcon makePlaceholderIcon() {
    QPixmap canvas(kThumbW, kThumbH);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(232, 236, 243));
    p.drawRoundedRect(QRect(4, 4, kThumbW - 8, kThumbH - 8), 4, 4);
    return QIcon(canvas);
}
} // namespace

/**
 * Custom reflowing drag-and-drop grid for Page Organizer.
 * Uses an explicit custom QDrag + live insertion bar so single or multi-page drags
 * NEVER show Qt's disabled circle-slash cursor and ALWAYS reflow tightly left-to-right.
 */
class OrganizerGridWidget : public QListWidget {
public:
    explicit OrganizerGridWidget(QWidget* parent = nullptr) : QListWidget(parent) {
        setObjectName("ThumbnailList");
        setViewMode(QListView::IconMode);
        setFlow(QListView::LeftToRight);
        setWrapping(true);
        setResizeMode(QListView::Adjust);
        setIconSize(QSize(136, 178));
        setGridSize(QSize(172, 232));
        setSpacing(10);
        setMovement(QListView::Static);
        setDragEnabled(true);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
        setDropIndicatorShown(false);
        setSelectionMode(QAbstractItemView::ExtendedSelection);

        m_autoScrollTimer.setInterval(16);
        connect(&m_autoScrollTimer, &QTimer::timeout, this, [this] {
            if (m_autoScrollDelta == 0) {
                m_autoScrollTimer.stop();
                return;
            }
            auto* sb = verticalScrollBar();
            sb->setValue(sb->value() + m_autoScrollDelta);
            m_dropInsertIndex = computeInsertIndex(m_lastDragPos);
            viewport()->update();
        });
    }

    std::function<void()> onAboutToReorder;
    std::function<void()> onReordered;
    QColor indicatorColor = QColor("#2563EB");

protected:
    void updateAutoScroll(const QPoint& pos) {
        m_lastDragPos = pos;
        constexpr int kZone = 68;
        const int h = viewport()->height();
        if (pos.y() < kZone) {
            const double t = 1.0 - std::clamp(static_cast<double>(pos.y()) / kZone, 0.0, 1.0);
            m_autoScrollDelta = -std::max(4, static_cast<int>(t * 28.0));
            if (!m_autoScrollTimer.isActive()) m_autoScrollTimer.start();
        } else if (pos.y() > h - kZone) {
            const double t = 1.0 - std::clamp(static_cast<double>(h - pos.y()) / kZone, 0.0, 1.0);
            m_autoScrollDelta = std::max(4, static_cast<int>(t * 28.0));
            if (!m_autoScrollTimer.isActive()) m_autoScrollTimer.start();
        } else {
            m_autoScrollDelta = 0;
            m_autoScrollTimer.stop();
        }
    }

    void stopAutoScroll() {
        m_autoScrollDelta = 0;
        m_autoScrollTimer.stop();
    }

    void startDrag(Qt::DropActions /*supportedActions*/) override {
        QList<int> selRows;
        for (int i = 0; i < count(); ++i) {
            if (item(i)->isSelected()) selRows.append(i);
        }
        if (selRows.isEmpty()) return;

        QByteArray payload;
        QDataStream stream(&payload, QIODevice::WriteOnly);
        stream << selRows;

        auto* mime = new QMimeData();
        mime->setData(kMimePages, payload);

        auto* drag = new QDrag(this);
        drag->setMimeData(mime);

        // Clean compact drag preview pixmap
        QPixmap preview = item(selRows.first())->icon().pixmap(96, 128);
        if (selRows.size() > 1) {
            QPainter p(&preview);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setBrush(indicatorColor);
            p.setPen(Qt::white);
            p.drawEllipse(preview.width() - 28, 4, 24, 24);
            p.drawText(QRect(preview.width() - 28, 4, 24, 24),
                       Qt::AlignCenter, QString::number(selRows.size()));
        }
        drag->setPixmap(preview);
        drag->setHotSpot(QPoint(preview.width() / 2, preview.height() / 2));

        drag->exec(Qt::MoveAction);
        stopAutoScroll();
        m_dropInsertIndex = -1;
        viewport()->update();
    }

    int computeInsertIndex(const QPoint& pos) const {
        if (count() == 0) return 0;
        for (int i = 0; i < count(); ++i) {
            const QRect r = visualItemRect(item(i));
            if (r.contains(pos)) {
                return (pos.x() < r.center().x()) ? i : (i + 1);
            }
        }
        // If dropping in empty space at the right edge of a row or below grid
        int best = count();
        int minDist = INT_MAX;
        for (int i = 0; i < count(); ++i) {
            const QRect r = visualItemRect(item(i));
            if (pos.y() >= r.top() - 12 && pos.y() <= r.bottom() + 12) {
                if (pos.x() > r.right()) {
                    best = i + 1;
                    minDist = 0;
                } else if (minDist > 0) {
                    const int d = std::abs(pos.x() - r.center().x());
                    if (d < minDist) {
                        minDist = d;
                        best = (pos.x() < r.center().x()) ? i : (i + 1);
                    }
                }
            }
        }
        return std::clamp(best, 0, count());
    }

    void dragEnterEvent(QDragEnterEvent* event) override {
        if (event->mimeData()->hasFormat(kMimePages)) {
            event->setDropAction(Qt::MoveAction);
            event->accept();
            m_dropInsertIndex = computeInsertIndex(event->position().toPoint());
            updateAutoScroll(event->position().toPoint());
            viewport()->update();
        } else {
            event->ignore();
        }
    }

    void dragMoveEvent(QDragMoveEvent* event) override {
        if (event->mimeData()->hasFormat(kMimePages)) {
            event->setDropAction(Qt::MoveAction);
            event->accept();
            m_dropInsertIndex = computeInsertIndex(event->position().toPoint());
            updateAutoScroll(event->position().toPoint());
            viewport()->update();
        } else {
            event->ignore();
        }
    }

    void dragLeaveEvent(QDragLeaveEvent* /*event*/) override {
        stopAutoScroll();
        m_dropInsertIndex = -1;
        viewport()->update();
    }

    void dropEvent(QDropEvent* event) override {
        stopAutoScroll();
        if (!event->mimeData()->hasFormat(kMimePages)) {
            event->ignore();
            return;
        }

        QList<int> selRows;
        QByteArray payload = event->mimeData()->data(kMimePages);
        QDataStream stream(&payload, QIODevice::ReadOnly);
        stream >> selRows;
        std::sort(selRows.begin(), selRows.end());

        int insertRow = computeInsertIndex(event->position().toPoint());
        m_dropInsertIndex = -1;

        if (selRows.isEmpty()) {
            viewport()->update();
            event->ignore();
            return;
        }
        if (onAboutToReorder) onAboutToReorder();

        QList<QListWidgetItem*> moving;
        moving.reserve(selRows.size());
        for (int i = selRows.size() - 1; i >= 0; --i) {
            const int r = selRows[i];
            if (r < 0 || r >= count()) continue;
            if (r < insertRow) --insertRow;
            moving.prepend(takeItem(r));
        }
        insertRow = std::clamp(insertRow, 0, count());

        clearSelection();
        for (int i = 0; i < moving.size(); ++i) {
            insertItem(insertRow + i, moving[i]);
            moving[i]->setSelected(true);
        }
        if (!moving.isEmpty()) {
            setCurrentItem(moving.first(), QItemSelectionModel::Select);
        }

        doItemsLayout();
        viewport()->update();
        if (onReordered) onReordered();

        event->setDropAction(Qt::MoveAction);
        event->accept();
    }

    void paintEvent(QPaintEvent* event) override {
        QListWidget::paintEvent(event);
        if (m_dropInsertIndex >= 0 && count() > 0) {
            QPainter p(viewport());
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(indicatorColor, 3.5, Qt::SolidLine, Qt::RoundCap));
            if (m_dropInsertIndex < count()) {
                const QRect r = visualItemRect(item(m_dropInsertIndex));
                const int x = r.left() - 4;
                p.drawLine(x, r.top() + 6, x, r.bottom() - 6);
            } else {
                const QRect r = visualItemRect(item(count() - 1));
                const int x = r.right() + 4;
                p.drawLine(x, r.top() + 6, x, r.bottom() - 6);
            }
        }
    }

private:
    int m_dropInsertIndex = -1;
    int m_autoScrollDelta = 0;
    QPoint m_lastDragPos;
    QTimer m_autoScrollTimer;
};

PageOrganizerWidget::PageOrganizerWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* header = new QWidget(this);
    header->setObjectName("Toolbar");
    header->setFixedHeight(52);
    auto* hl = new QHBoxLayout(header);
    hl->setContentsMargins(12, 6, 16, 6);
    hl->setSpacing(6);

    m_backBtn = new QPushButton("  Tools", header);
    m_backBtn->setObjectName("ToolbarChip");
    m_backBtn->setIconSize(QSize(16, 16));
    m_backBtn->setCursor(Qt::PointingHandCursor);

    auto* title = new QLabel("Page Organizer", header);
    title->setObjectName("SectionTitle");

    m_openBtn = new QPushButton("  Open PDF", header);
    m_openBtn->setObjectName("PrimaryButton");
    m_openBtn->setIconSize(QSize(15, 15));
    m_openBtn->setCursor(Qt::PointingHandCursor);

    m_undoBtn = new QPushButton(header);
    m_undoBtn->setObjectName("IconButton");
    m_undoBtn->setIconSize(QSize(16, 16));
    m_undoBtn->setToolTip("Undo (Ctrl+Z)");
    m_undoBtn->setEnabled(false);
    m_undoBtn->setCursor(Qt::PointingHandCursor);

    m_redoBtn = new QPushButton(header);
    m_redoBtn->setObjectName("IconButton");
    m_redoBtn->setIconSize(QSize(16, 16));
    m_redoBtn->setToolTip("Redo (Ctrl+Y)");
    m_redoBtn->setEnabled(false);
    m_redoBtn->setCursor(Qt::PointingHandCursor);

    m_moveLeftBtn = new QPushButton(header);
    m_moveLeftBtn->setObjectName("IconButton");
    m_moveLeftBtn->setIconSize(QSize(16, 16));
    m_moveLeftBtn->setToolTip("Move selected page(s) earlier");
    m_moveLeftBtn->setCursor(Qt::PointingHandCursor);

    m_moveRightBtn = new QPushButton(header);
    m_moveRightBtn->setObjectName("IconButton");
    m_moveRightBtn->setIconSize(QSize(16, 16));
    m_moveRightBtn->setToolTip("Move selected page(s) later");
    m_moveRightBtn->setCursor(Qt::PointingHandCursor);

    m_moveToBtn = new QPushButton("Move to…", header);
    m_moveToBtn->setObjectName("ToolbarChip");
    m_moveToBtn->setToolTip("Jump selected page(s) directly to a page position (e.g. 1)");
    m_moveToBtn->setCursor(Qt::PointingHandCursor);

    m_rotLeftBtn = new QPushButton(header);
    m_rotLeftBtn->setObjectName("IconButton");
    m_rotLeftBtn->setIconSize(QSize(16, 16));
    m_rotLeftBtn->setToolTip("Rotate selected left 90°");
    m_rotLeftBtn->setCursor(Qt::PointingHandCursor);

    m_rotRightBtn = new QPushButton(header);
    m_rotRightBtn->setObjectName("IconButton");
    m_rotRightBtn->setIconSize(QSize(16, 16));
    m_rotRightBtn->setToolTip("Rotate selected right 90°");
    m_rotRightBtn->setCursor(Qt::PointingHandCursor);

    m_deleteBtn = new QPushButton(header);
    m_deleteBtn->setObjectName("IconButton");
    m_deleteBtn->setIconSize(QSize(16, 16));
    m_deleteBtn->setToolTip("Delete selected pages");
    m_deleteBtn->setCursor(Qt::PointingHandCursor);

    m_extractBtn = new QPushButton("Extract Selected", header);
    m_extractBtn->setObjectName("SecondaryButton");
    m_extractBtn->setCursor(Qt::PointingHandCursor);

    m_resetBtn = new QPushButton("Reset", header);
    m_resetBtn->setObjectName("ToolbarChip");
    m_resetBtn->setCursor(Qt::PointingHandCursor);

    m_saveInPlaceBtn = new QPushButton("Save", header);
    m_saveInPlaceBtn->setObjectName("SecondaryButton");
    m_saveInPlaceBtn->setToolTip("Overwrite original PDF in place (Ctrl+S, asks confirmation)");
    m_saveInPlaceBtn->setCursor(Qt::PointingHandCursor);

    m_saveBtn = new QPushButton("Save As…", header);
    m_saveBtn->setObjectName("PrimaryButton");
    m_saveBtn->setToolTip("Save organized pages as a new PDF file");
    m_saveBtn->setCursor(Qt::PointingHandCursor);

    hl->addWidget(m_backBtn);
    hl->addWidget(title);
    hl->addSpacing(8);
    hl->addWidget(m_openBtn);
    hl->addStretch(1);
    hl->addWidget(m_undoBtn);
    hl->addWidget(m_redoBtn);
    hl->addWidget(m_moveLeftBtn);
    hl->addWidget(m_moveRightBtn);
    hl->addWidget(m_moveToBtn);
    hl->addWidget(m_rotLeftBtn);
    hl->addWidget(m_rotRightBtn);
    hl->addWidget(m_deleteBtn);
    hl->addSpacing(4);
    hl->addWidget(m_extractBtn);
    hl->addWidget(m_resetBtn);
    hl->addSpacing(4);
    hl->addWidget(m_saveInPlaceBtn);
    hl->addWidget(m_saveBtn);
    auto* headerScroll = new QScrollArea(this);
    headerScroll->setWidgetResizable(true);
    headerScroll->setFrameShape(QFrame::NoFrame);
    headerScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    headerScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    headerScroll->setFixedHeight(52);
    headerScroll->setWidget(header);
    root->addWidget(headerScroll);

    auto* subBar = new QHBoxLayout();
    subBar->setContentsMargins(20, 10, 20, 6);
    m_statusLabel = new QLabel(
        "Click \"Open PDF\" (or drop a PDF here). Drag pages onto another page slot — or use ◀ / ▶ buttons — to reorder. Ctrl+Click selects multiple.",
        this);
    m_statusLabel->setObjectName("SecondaryText");
    m_statusLabel->setStyleSheet("font-size: 12px;");
    m_statusLabel->setWordWrap(true);
    subBar->addWidget(m_statusLabel, 1);
    root->addLayout(subBar);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    root->addWidget(m_progressBar);

    m_grid = new OrganizerGridWidget(this);
    m_grid->onAboutToReorder = [this] { pushUndoSnapshot(); };
    m_grid->onReordered = [this] { relabelAllPages(); };
    root->addWidget(m_grid, 1);

    connect(m_backBtn, &QPushButton::clicked, this, &PageOrganizerWidget::backRequested);
    connect(m_openBtn, &QPushButton::clicked, this, &PageOrganizerWidget::openSourcePdf);
    connect(m_undoBtn, &QPushButton::clicked, this, &PageOrganizerWidget::undo);
    connect(m_redoBtn, &QPushButton::clicked, this, &PageOrganizerWidget::redo);
    connect(m_moveLeftBtn, &QPushButton::clicked, this, [this] { moveSelectedBy(-1); });
    connect(m_moveRightBtn, &QPushButton::clicked, this, [this] { moveSelectedBy(1); });
    connect(m_moveToBtn, &QPushButton::clicked, this, &PageOrganizerWidget::moveSelectedToPosition);
    connect(m_rotLeftBtn, &QPushButton::clicked, this, [this] { rotateSelected(-90); });
    connect(m_rotRightBtn, &QPushButton::clicked, this, [this] { rotateSelected(90); });
    connect(m_deleteBtn, &QPushButton::clicked, this, &PageOrganizerWidget::deleteSelected);
    connect(m_extractBtn, &QPushButton::clicked, this, &PageOrganizerWidget::extractSelected);
    connect(m_resetBtn, &QPushButton::clicked, this, [this] {
        if (m_grid->count() > 0) pushUndoSnapshot();
        rebuildGridFromOriginal();
    });
    connect(m_saveInPlaceBtn, &QPushButton::clicked, this, &PageOrganizerWidget::saveInPlace);
    connect(m_saveBtn, &QPushButton::clicked, this, &PageOrganizerWidget::saveOrganizedPdf);

    applyTheme(m_settings->theme());
}

void PageOrganizerWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void PageOrganizerWidget::setCloseOpenFileFn(std::function<bool(const QString&)> fn) {
    m_closeOpenFileFn = std::move(fn);
}

void PageOrganizerWidget::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_openBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 15));
    m_undoBtn->setIcon(Icons::get(IconId::Undo, p.textPrimary, 16));
    m_redoBtn->setIcon(Icons::get(IconId::Redo, p.textPrimary, 16));
    m_moveLeftBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_moveRightBtn->setIcon(Icons::get(IconId::ChevronRight, p.textPrimary, 16));
    m_rotLeftBtn->setIcon(Icons::get(IconId::RotateCcw, p.textPrimary, 16));
    m_rotRightBtn->setIcon(Icons::get(IconId::RotateCw, p.textPrimary, 16));
    m_deleteBtn->setIcon(Icons::get(IconId::Trash, p.danger, 16));
    m_grid->indicatorColor = p.accent;
}

void PageOrganizerWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void PageOrganizerWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            loadPdfPath(u.toLocalFile());
            return;
        }
    }
}

void PageOrganizerWidget::openSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Open PDF to Organize", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadPdfPath(path);
}

void PageOrganizerWidget::loadPdfPath(const QString& path) {
    QpdfEngine qpdf;
    const auto pcRes = qpdf.getPageCount(path);
    if (pcRes.isErr()) {
        emit notifyRequested(QString("Could not open PDF: %1").arg(pcRes.error().message), 3);
        return;
    }
    m_sourcePath = path;
    m_origPageCount = pcRes.value();
    m_thumbCache.clear();
    m_undoStack.clear();
    updateUndoRedoButtons();
    rebuildGridFromOriginal();
}

PageOrganizerWidget::OrganizerSnapshot PageOrganizerWidget::captureState() const {
    OrganizerSnapshot snap;
    snap.reserve(m_grid->count());
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* it = m_grid->item(i);
        snap.append(PageState{it->data(kRoleOrigIndex).toInt(), it->data(kRoleRotation).toInt()});
    }
    return snap;
}

void PageOrganizerWidget::pushUndoSnapshot() {
    m_undoStack.push(captureState());
    updateUndoRedoButtons();
}

void PageOrganizerWidget::updateUndoRedoButtons() {
    if (m_undoBtn) m_undoBtn->setEnabled(m_undoStack.canUndo());
    if (m_redoBtn) m_redoBtn->setEnabled(m_undoStack.canRedo());
}

void PageOrganizerWidget::restoreState(const OrganizerSnapshot& state) {
    m_grid->clear();
    const QIcon phIcon = makePlaceholderIcon();
    for (const PageState& ps : state) {
        auto* item = new QListWidgetItem(phIcon, QString("Page %1").arg(ps.origIndex + 1));
        item->setData(kRoleOrigIndex, ps.origIndex);
        item->setData(kRoleRotation, ps.rotation);
        item->setTextAlignment(Qt::AlignHCenter);
        if (m_thumbCache.contains(ps.origIndex)) {
            item->setIcon(makeUniformThumbIcon(m_thumbCache[ps.origIndex], ps.rotation));
        }
        m_grid->addItem(item);
    }
    m_grid->doItemsLayout();
    relabelAllPages();
    updateUndoRedoButtons();
}

void PageOrganizerWidget::undo() {
    if (auto prev = m_undoStack.undo(captureState()); prev.has_value()) {
        restoreState(*prev);
    }
}

void PageOrganizerWidget::redo() {
    if (auto next = m_undoStack.redo(captureState()); next.has_value()) {
        restoreState(*next);
    }
}

void PageOrganizerWidget::relabelAllPages() {
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* item = m_grid->item(i);
        const int orig = item->data(kRoleOrigIndex).toInt();
        const int rot = item->data(kRoleRotation).toInt();
        QString lbl = QString("%1 · Page %2").arg(i + 1).arg(orig + 1);
        if (rot != 0) lbl += QString(" (%1°)").arg(rot);
        item->setText(lbl);
    }
    if (!m_sourcePath.isEmpty()) {
        m_statusLabel->setText(
            QString("%1  ·  %2 page(s) in order  ·  Drag pages or use ◀/▶ to reorder, Ctrl+Click for multi-select")
                .arg(QFileInfo(m_sourcePath).fileName())
                .arg(m_grid->count()));
    }
}

void PageOrganizerWidget::rebuildGridFromOriginal() {
    m_grid->clear();
    if (m_sourcePath.isEmpty() || m_origPageCount <= 0) return;

    const QIcon phIcon = makePlaceholderIcon();

    for (int i = 0; i < m_origPageCount; ++i) {
        auto* item = new QListWidgetItem(phIcon, QString("%1 · Page %2").arg(i + 1).arg(i + 1));
        item->setData(kRoleOrigIndex, i);
        item->setData(kRoleRotation, 0);
        item->setTextAlignment(Qt::AlignHCenter);
        if (m_thumbCache.contains(i)) {
            item->setIcon(makeUniformThumbIcon(m_thumbCache[i], 0));
        }
        m_grid->addItem(item);
    }
    relabelAllPages();

    if (m_thumbCache.size() == m_origPageCount) return;

    const QString path = m_sourcePath;
    const int count = m_origPageCount;
    (void)QtConcurrent::run([this, path, count]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        for (int i = 0; i < count; ++i) {
            auto imgRes = engine->renderPage(id, i, 0.24, ReadingMode::Light);
            if (imgRes.isOk()) {
                QImage img = std::move(imgRes).value();
                QMetaObject::invokeMethod(this, [this, path, i, img = std::move(img)]() {
                    if (m_sourcePath != path) return;
                    m_thumbCache.insert(i, img);
                    for (int row = 0; row < m_grid->count(); ++row) {
                        auto* item = m_grid->item(row);
                        if (item->data(kRoleOrigIndex).toInt() == i) {
                            const int rot = item->data(kRoleRotation).toInt();
                            item->setIcon(makeUniformThumbIcon(img, rot));
                        }
                    }
                    m_grid->viewport()->update();
                }, Qt::QueuedConnection);
            }
        }
        engine->closeDocument(id);
    });
}

void PageOrganizerWidget::moveSelectedBy(int delta) {
    QList<int> sel;
    for (int i = 0; i < m_grid->count(); ++i) {
        if (m_grid->item(i)->isSelected()) sel.append(i);
    }
    if (sel.isEmpty()) return;
    pushUndoSnapshot();

    if (delta < 0) {
        for (int r : sel) {
            if (r > 0 && !m_grid->item(r - 1)->isSelected()) {
                auto* it = m_grid->takeItem(r);
                m_grid->insertItem(r - 1, it);
                it->setSelected(true);
            }
        }
    } else {
        for (int i = sel.size() - 1; i >= 0; --i) {
            const int r = sel[i];
            if (r < m_grid->count() - 1 && !m_grid->item(r + 1)->isSelected()) {
                auto* it = m_grid->takeItem(r);
                m_grid->insertItem(r + 1, it);
                it->setSelected(true);
            }
        }
    }
    m_grid->doItemsLayout();
    relabelAllPages();
}

void PageOrganizerWidget::moveSelectedToPosition() {
    QList<int> sel;
    for (int i = 0; i < m_grid->count(); ++i) {
        if (m_grid->item(i)->isSelected()) sel.append(i);
    }
    if (sel.isEmpty()) {
        emit notifyRequested("Select one or more pages first.", 2);
        return;
    }
    bool ok = false;
    const int targetPos1 = QInputDialog::getInt(
        this,
        "Move Selected Pages",
        QString("Move %1 selected page(s) to position (1–%2):").arg(sel.size()).arg(m_grid->count()),
        1, 1, m_grid->count(), 1, &ok);
    if (!ok) return;
    pushUndoSnapshot();

    int insertRow = targetPos1 - 1;
    QList<QListWidgetItem*> moving;
    moving.reserve(sel.size());
    for (int i = sel.size() - 1; i >= 0; --i) {
        const int r = sel[i];
        moving.prepend(m_grid->takeItem(r));
    }
    insertRow = std::clamp(insertRow, 0, m_grid->count());
    m_grid->clearSelection();
    for (int i = 0; i < moving.size(); ++i) {
        m_grid->insertItem(insertRow + i, moving[i]);
        moving[i]->setSelected(true);
    }
    m_grid->doItemsLayout();
    if (!moving.isEmpty()) m_grid->scrollToItem(moving.first());
    relabelAllPages();
}

void PageOrganizerWidget::rotateSelected(int deltaDegrees) {
    const auto selected = m_grid->selectedItems();
    if (selected.isEmpty()) return;
    pushUndoSnapshot();
    for (auto* item : selected) {
        const int orig = item->data(kRoleOrigIndex).toInt();
        const int newRot = (item->data(kRoleRotation).toInt() + deltaDegrees + 360) % 360;
        item->setData(kRoleRotation, newRot);
        if (m_thumbCache.contains(orig)) {
            item->setIcon(makeUniformThumbIcon(m_thumbCache[orig], newRot));
        }
    }
    relabelAllPages();
}

void PageOrganizerWidget::deleteSelected() {
    const auto selected = m_grid->selectedItems();
    if (selected.isEmpty()) return;
    if (selected.size() >= m_grid->count()) {
        emit notifyRequested("Cannot delete every page from the document.", 2);
        return;
    }
    pushUndoSnapshot();
    for (auto* item : selected) delete item;
    m_grid->doItemsLayout();
    relabelAllPages();
}

void PageOrganizerWidget::extractSelected() {
    const auto selected = m_grid->selectedItems();
    if (selected.isEmpty() || m_sourcePath.isEmpty()) {
        emit notifyRequested("Select one or more pages to extract.", 2);
        return;
    }
    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    QString savePath = QFileDialog::getSaveFileName(
        this, "Extract Selected Pages As", m_settings->defaultOutputFolder() + "/" + base + "_selected.pdf", "PDF Files (*.pdf)");
    if (savePath.isEmpty()) return;
    if (!savePath.endsWith(".pdf", Qt::CaseInsensitive)) savePath += ".pdf";

    if (m_isFileOpenFn && m_isFileOpenFn(savePath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                .arg(QFileInfo(savePath).fileName()),
            2);
        return;
    }

    QVector<PageSpec> specs;
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* item = m_grid->item(i);
        if (item->isSelected()) {
            specs.append(PageSpec{item->data(kRoleOrigIndex).toInt(), item->data(kRoleRotation).toInt()});
        }
    }

    m_progressBar->show();
    const QString src = m_sourcePath;
    (void)QtConcurrent::run([this, src, specs, savePath]() {
        QpdfEngine qpdf;
        const auto res = qpdf.extractPages(src, specs, savePath);
        const int n = static_cast<int>(specs.size());
        QMetaObject::invokeMethod(this, [this, res, savePath, n]() {
            m_progressBar->hide();
            if (res.isOk()) {
                emit notifyRequested(QString("Extracted %1 page(s) to %2").arg(n).arg(QFileInfo(savePath).fileName()), 1);
                emit openGeneratedPdfRequested(savePath);
            } else {
                emit notifyRequested(QString("Extract failed: %1").arg(res.error().message), 3);
            }
        }, Qt::QueuedConnection);
    });
}

void PageOrganizerWidget::saveInPlace() {
    if (m_sourcePath.isEmpty() || m_grid->count() == 0) {
        emit notifyRequested("Open a PDF in Page Organizer first.", 2);
        return;
    }

    const QString fileName = QFileInfo(m_sourcePath).fileName();
    const bool isOpen = m_isFileOpenFn && m_isFileOpenFn(m_sourcePath);
    const QString prompt = isOpen
        ? QString("Save changes directly to the original file?\n\n%1\n\nIt is currently open in PDF Reader — choosing Yes will close that tab, safely replace the file, and reload the updated PDF.").arg(fileName)
        : QString("Save changes directly to the original file?\n\n%1\n\nThis will replace the original PDF on disk with your current page order, rotations, and deletions.").arg(fileName);

    const auto ans = QMessageBox::warning(
        this,
        "Confirm Save In Place",
        prompt,
        QMessageBox::Save | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (ans != QMessageBox::Save) {
        return;
    }

    if (isOpen && m_closeOpenFileFn) {
        m_closeOpenFileFn(m_sourcePath);
    }

    QVector<PageSpec> specs;
    specs.reserve(m_grid->count());
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* item = m_grid->item(i);
        specs.append(PageSpec{item->data(kRoleOrigIndex).toInt(), item->data(kRoleRotation).toInt()});
    }

    m_progressBar->show();
    m_saveInPlaceBtn->setEnabled(false);
    m_saveBtn->setEnabled(false);
    const QString src = m_sourcePath;
    (void)QtConcurrent::run([this, src, specs]() {
        QpdfEngine qpdf;
        const auto res = qpdf.extractPages(src, specs, src, true);
        QMetaObject::invokeMethod(this, [this, res, src]() {
            m_progressBar->hide();
            m_saveInPlaceBtn->setEnabled(true);
            m_saveBtn->setEnabled(true);
            if (res.isOk()) {
                emit notifyRequested(QString("Saved changes in place to %1").arg(QFileInfo(src).fileName()), 1);
                loadPdfPath(src);
                emit openGeneratedPdfRequested(src);
            } else {
                emit notifyRequested(QString("Save in place failed: %1").arg(res.error().message), 3);
            }
        }, Qt::QueuedConnection);
    });
}

void PageOrganizerWidget::saveOrganizedPdf() {
    if (m_sourcePath.isEmpty() || m_grid->count() == 0) {
        emit notifyRequested("Open a PDF first.", 2);
        return;
    }
    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    QString savePath = QFileDialog::getSaveFileName(
        this, "Save Organized PDF As", m_settings->defaultOutputFolder() + "/" + base + "_organized.pdf", "PDF Files (*.pdf)");
    if (savePath.isEmpty()) return;
    if (!savePath.endsWith(".pdf", Qt::CaseInsensitive)) savePath += ".pdf";

    if (m_isFileOpenFn && m_isFileOpenFn(savePath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                .arg(QFileInfo(savePath).fileName()),
            2);
        return;
    }

    QVector<PageSpec> specs;
    specs.reserve(m_grid->count());
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* item = m_grid->item(i);
        specs.append(PageSpec{item->data(kRoleOrigIndex).toInt(), item->data(kRoleRotation).toInt()});
    }

    m_progressBar->show();
    m_saveBtn->setEnabled(false);
    const QString src = m_sourcePath;
    (void)QtConcurrent::run([this, src, specs, savePath]() {
        QpdfEngine qpdf;
        const auto res = qpdf.extractPages(src, specs, savePath);
        QMetaObject::invokeMethod(this, [this, res, savePath]() {
            m_progressBar->hide();
            m_saveBtn->setEnabled(true);
            if (res.isOk()) {
                emit notifyRequested(QString("Saved organized PDF to %1").arg(QFileInfo(savePath).fileName()), 1);
                emit openGeneratedPdfRequested(savePath);
            } else {
                emit notifyRequested(QString("Save failed: %1").arg(res.error().message), 3);
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
