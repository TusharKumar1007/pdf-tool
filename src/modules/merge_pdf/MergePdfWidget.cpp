#include "modules/merge_pdf/MergePdfWidget.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QMimeData>
#include <QPixmap>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

namespace {
constexpr int kRolePath = Qt::UserRole;
constexpr int kRolePages = Qt::UserRole + 1;
constexpr int kRoleSize = Qt::UserRole + 2;

QString fmtSize(qint64 bytes) {
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QString("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}
} // namespace

MergePdfWidget::MergePdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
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
    hl->setSpacing(8);

    m_backBtn = new QPushButton("  Tools", header);
    m_backBtn->setObjectName("ToolbarChip");
    m_backBtn->setIconSize(QSize(16, 16));
    m_backBtn->setCursor(Qt::PointingHandCursor);

    auto* title = new QLabel("Merge PDFs", header);
    title->setObjectName("SectionTitle");

    m_summaryLabel = new QLabel("0 files · 0 pages", header);
    m_summaryLabel->setObjectName("SecondaryText");

    m_upBtn = new QPushButton(header);
    m_upBtn->setObjectName("IconButton");
    m_upBtn->setIconSize(QSize(16, 16));
    m_upBtn->setToolTip("Move up");
    m_upBtn->setCursor(Qt::PointingHandCursor);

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

    m_downBtn = new QPushButton(header);
    m_downBtn->setObjectName("IconButton");
    m_downBtn->setIconSize(QSize(16, 16));
    m_downBtn->setToolTip("Move down");
    m_downBtn->setCursor(Qt::PointingHandCursor);

    m_removeBtn = new QPushButton(header);
    m_removeBtn->setObjectName("IconButton");
    m_removeBtn->setIconSize(QSize(16, 16));
    m_removeBtn->setToolTip("Remove selected PDF");
    m_removeBtn->setCursor(Qt::PointingHandCursor);

    m_clearBtn = new QPushButton("  Clear", header);
    m_clearBtn->setObjectName("ToolbarChip");
    m_clearBtn->setIconSize(QSize(14, 14));
    m_clearBtn->setCursor(Qt::PointingHandCursor);

    m_addBtn = new QPushButton("  Add PDFs", header);
    m_addBtn->setObjectName("PrimaryButton");
    m_addBtn->setIconSize(QSize(15, 15));
    m_addBtn->setCursor(Qt::PointingHandCursor);

    hl->addWidget(m_backBtn);
    hl->addWidget(title);
    hl->addSpacing(8);
    hl->addWidget(m_summaryLabel);
    hl->addStretch(1);
    hl->addWidget(m_undoBtn);
    hl->addWidget(m_redoBtn);
    hl->addWidget(m_upBtn);
    hl->addWidget(m_downBtn);
    hl->addWidget(m_removeBtn);
    hl->addWidget(m_clearBtn);
    hl->addSpacing(6);
    hl->addWidget(m_addBtn);
    root->addWidget(header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(20, 20, 20, 20);
    body->setSpacing(18);

    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(10);
    auto* hint = new QLabel("Drag rows to control merge order (lossless QPDF merge)", this);
    hint->setObjectName("SecondaryText");
    hint->setStyleSheet("font-size: 12px;");

    m_list = new QListWidget(this);
    m_list->setObjectName("RecentList");
    m_list->setIconSize(QSize(22, 22));
    m_list->setDragEnabled(true);
    m_list->setAcceptDrops(true);
    m_list->setDropIndicatorShown(true);
    m_list->setDragDropMode(QAbstractItemView::InternalMove);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();

    m_mergeBtn = new QPushButton("Merge PDFs…", this);
    m_mergeBtn->setObjectName("PrimaryButton");
    m_mergeBtn->setMinimumHeight(42);
    m_mergeBtn->setCursor(Qt::PointingHandCursor);

    leftCol->addWidget(hint);
    leftCol->addWidget(m_list, 1);
    leftCol->addWidget(m_progressBar);
    leftCol->addWidget(m_mergeBtn);
    body->addLayout(leftCol, 3);

    // Right preview panel
    auto* prevCard = new QFrame(this);
    prevCard->setObjectName("Card");
    prevCard->setMinimumWidth(180);
    prevCard->setMaximumWidth(300);
    auto* pl = new QVBoxLayout(prevCard);
    pl->setContentsMargins(16, 16, 16, 14);
    pl->setSpacing(10);

    auto* pt = new QLabel("Selected Preview", prevCard);
    pt->setObjectName("SectionTitle");
    m_previewLabel = new QLabel("Select a PDF from the list to preview its first page.", prevCard);
    m_previewLabel->setObjectName("SecondaryText");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setWordWrap(true);
    m_previewCaption = new QLabel("", prevCard);
    m_previewCaption->setObjectName("SecondaryText");
    m_previewCaption->setAlignment(Qt::AlignCenter);
    m_previewCaption->setStyleSheet("font-size: 12px;");

    pl->addWidget(pt);
    pl->addWidget(m_previewLabel, 1);
    pl->addWidget(m_previewCaption);
    body->addWidget(prevCard);

    root->addLayout(body, 1);

    connect(m_backBtn, &QPushButton::clicked, this, &MergePdfWidget::backRequested);
    connect(m_addBtn, &QPushButton::clicked, this, &MergePdfWidget::promptAddPdfs);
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
    connect(m_removeBtn, &QPushButton::clicked, this, [this] {
        const int r = m_list->currentRow();
        if (r >= 0) {
            const auto before = captureState();
            delete m_list->takeItem(r);
            commitStateChange(before);
        }
        updateSummaryAndPreview();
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
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_addBtn->setIcon(Icons::get(IconId::Plus, p.accentText, 15));
    m_undoBtn->setIcon(Icons::get(IconId::Undo, p.textPrimary, 16));
    m_redoBtn->setIcon(Icons::get(IconId::Redo, p.textPrimary, 16));
    m_upBtn->setIcon(Icons::get(IconId::ArrowUp, p.textPrimary, 16));
    m_downBtn->setIcon(Icons::get(IconId::ArrowDown, p.textPrimary, 16));
    m_removeBtn->setIcon(Icons::get(IconId::Trash, p.danger, 16));
    m_clearBtn->setIcon(Icons::get(IconId::Close, p.textSecondary, 14));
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

void MergePdfWidget::restoreState(const MergeListSnapshot& state) {
    const ThemePalette p = ThemeService::paletteFor(m_settings->theme());
    const QIcon icon = Icons::get(IconId::FilePdf, p.accent, 20);
    m_list->clear();
    for (const auto& e : state) {
        const QFileInfo fi(e.path);
        const QString label = QString("%1\n%2 page%3  ·  %4")
                                  .arg(fi.fileName())
                                  .arg(e.pages)
                                  .arg(e.pages == 1 ? "" : "s")
                                  .arg(fmtSize(e.fileSize));
        auto* item = new QListWidgetItem(icon, label);
        item->setData(kRolePath, e.path);
        item->setData(kRolePages, e.pages);
        item->setData(kRoleSize, e.fileSize);
        item->setToolTip(e.path);
        m_list->addItem(item);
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

void MergePdfWidget::addPdfFiles(const QStringList& paths) {
    if (paths.isEmpty()) return;
    const auto before = captureState();
    int added = 0;
    const ThemePalette p = ThemeService::paletteFor(m_settings->theme());
    const QIcon icon = Icons::get(IconId::FilePdf, p.accent, 20);
    for (const QString& path : paths) {
        const QFileInfo fi(path);
        QpdfEngine qpdf;
        const auto pcRes = qpdf.getPageCount(path);
        if (pcRes.isErr()) {
            emit notifyRequested(
                QString("Skipped \"%1\": %2").arg(fi.fileName(), pcRes.error().message), 3);
            continue;
        }
        const int pages = pcRes.value();
        const QString label = QString("%1\n%2 page%3  ·  %4")
                                  .arg(fi.fileName())
                                  .arg(pages)
                                  .arg(pages == 1 ? "" : "s")
                                  .arg(fmtSize(fi.size()));
        auto* item = new QListWidgetItem(icon, label);
        item->setData(kRolePath, path);
        item->setData(kRolePages, pages);
        item->setData(kRoleSize, fi.size());
        item->setToolTip(path);
        m_list->addItem(item);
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
    m_summaryLabel->setText(QString("%1 file%2 · %3 page%4")
                                .arg(m_list->count())
                                .arg(m_list->count() == 1 ? "" : "s")
                                .arg(totalPages)
                                .arg(totalPages == 1 ? "" : "s"));

    auto* item = m_list->currentItem();
    if (!item) {
        m_previewLabel->setPixmap(QPixmap());
        m_previewLabel->setText("Select a PDF from the list to preview its first page.");
        m_previewCaption->clear();
        return;
    }

    const QString path = item->data(kRolePath).toString();
    m_previewCaption->setText(QString("%1 · %2 page(s)")
                                  .arg(QFileInfo(path).fileName())
                                  .arg(item->data(kRolePages).toInt()));
    m_previewLabel->setText("Loading preview…");

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) {
            return;
        }
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, 0, 0.45, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, img = std::move(img)]() {
                if (auto* cur = m_list->currentItem(); cur && cur->data(kRolePath).toString() == path) {
                    const QPixmap pm = QPixmap::fromImage(img).scaled(
                        256, 360, Qt::KeepAspectRatio, Qt::SmoothTransformation);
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
