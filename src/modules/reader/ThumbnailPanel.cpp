#include "modules/reader/ThumbnailPanel.hpp"

#include <QIcon>
#include <QPixmap>
#include <QResizeEvent>
#include <algorithm>

namespace pdfstudio {

ThumbnailPanel::ThumbnailPanel(DocumentManager* docManager, QWidget* parent)
    : QListWidget(parent), m_docManager(docManager) {
    setObjectName("ThumbnailList");
    setMinimumWidth(190);
    setMaximumWidth(480);
    setViewMode(QListView::IconMode);
    setFlow(QListView::TopToBottom);
    setWrapping(false);
    setResizeMode(QListView::Adjust);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setIconSize(QSize(124, 164));
    setGridSize(QSize(168, 206));
    setSpacing(6);
    setUniformItemSizes(false);
    setMovement(QListView::Static);

    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (item) {
            emit pageSelected(item->data(Qt::UserRole).toInt());
        }
    });
    connect(this, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        if (item) {
            emit pageSelected(item->data(Qt::UserRole).toInt());
        }
    });
}

void ThumbnailPanel::setDocument(const DocumentInfo& info) {
    m_doc = info;
    ++m_generation;
    clear();

    QPixmap placeholder(116, 154);
    placeholder.fill(QColor(235, 238, 243));
    const QIcon placeholderIcon(placeholder);

    for (int i = 0; i < info.pageCount; ++i) {
        auto* item = new QListWidgetItem(placeholderIcon, QString("Page %1").arg(i + 1));
        item->setData(Qt::UserRole, i);
        item->setSizeHint(QSize(164, 200));
        item->setTextAlignment(Qt::AlignHCenter);
        addItem(item);
    }
    requestVisibleThumbnails();
}

void ThumbnailPanel::setCurrentPage(int pageIndex) {
    if (pageIndex >= 0 && pageIndex < count()) {
        blockSignals(true);
        setCurrentRow(pageIndex);
        blockSignals(false);
        scrollToItem(item(pageIndex));
    }
}

void ThumbnailPanel::onPageRendered(uint64_t docId, int pageIndex, int scaleKey, ReadingMode /*mode*/, bool isThumbnail) {
    if (!isThumbnail || docId != m_doc.docId || scaleKey != kThumbScaleKey) {
        return;
    }
    if (pageIndex < 0 || pageIndex >= count()) {
        return;
    }
    PageCacheKey key{docId, pageIndex, kThumbScaleKey, ReadingMode::Light, true};
    if (auto img = m_docManager->cachedPage(key); img.has_value()) {
        item(pageIndex)->setIcon(QIcon(QPixmap::fromImage(*img)));
    }
}

void ThumbnailPanel::scrollContentsBy(int dx, int dy) {
    QListWidget::scrollContentsBy(dx, dy);
    requestVisibleThumbnails();
}

void ThumbnailPanel::resizeEvent(QResizeEvent* event) {
    QListWidget::resizeEvent(event);
    requestVisibleThumbnails();
}

void ThumbnailPanel::requestVisibleThumbnails() {
    if (m_doc.docId == 0 || count() == 0) {
        return;
    }
    const QRect vr = viewport()->rect();
    for (int i = 0; i < count(); ++i) {
        const QRect r = visualItemRect(item(i));
        if (!r.intersects(vr)) {
            continue;
        }
        PageCacheKey key{m_doc.docId, i, kThumbScaleKey, ReadingMode::Light, true};
        if (auto img = m_docManager->cachedPage(key); img.has_value()) {
            item(i)->setIcon(QIcon(QPixmap::fromImage(*img)));
            continue;
        }
        RenderJob job;
        job.docId = m_doc.docId;
        job.pageIndex = i;
        job.scale = kThumbScale;
        job.scaleKey = kThumbScaleKey;
        job.mode = ReadingMode::Light;
        job.isThumbnail = true;
        job.priority = RenderPriority::Thumbnail;
        job.generation = m_generation;
        m_docManager->requestRender(job);
    }
}

} // namespace pdfstudio
