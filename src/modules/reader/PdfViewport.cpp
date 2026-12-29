#include "modules/reader/PdfViewport.hpp"
#include "settings/ThemeService.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QScrollBar>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace pdfstudio {

PdfViewport::PdfViewport(DocumentManager* docManager, QWidget* parent)
    : QAbstractScrollArea(parent), m_docManager(docManager) {
    setObjectName("PdfScrollArea");
    viewport()->setAutoFillBackground(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    // Debounce PDFium re-renders during window resize for silky 60 FPS resizing
    m_resizeRenderTimer.setSingleShot(true);
    m_resizeRenderTimer.setInterval(120);
    connect(&m_resizeRenderTimer, &QTimer::timeout, this, [this] {
        ++m_generation;
        if (m_doc.docId != 0) {
            m_docManager->setActiveGeneration(m_doc.docId, m_generation, false);
        }
        requestVisiblePages();
        viewport()->update();
    });
}

void PdfViewport::setDocument(const DocumentInfo& info) {
    m_doc = info;
    m_currentPage = 0;
    m_searchMatches.clear();
    m_activeMatchIndex = -1;
    ++m_generation;
    recomputeLayout();
    verticalScrollBar()->setValue(0);
    horizontalScrollBar()->setValue(0);
    requestVisiblePages();
    viewport()->update();
    emit currentPageChanged(0);
}

void PdfViewport::clearDocument() {
    m_doc = DocumentInfo{};
    m_pageItems.clear();
    m_contentSize = QSizeF();
    m_currentPage = 0;
    updateScrollBars();
    viewport()->update();
}

void PdfViewport::goToPage(int pageIndex) {
    if (m_doc.pageCount <= 0) {
        return;
    }
    const int clamped = std::clamp(pageIndex, 0, m_doc.pageCount - 1);
    const bool changed = (clamped != m_currentPage);
    m_currentPage = clamped;

    if (m_layout != ViewLayout::Continuous) {
        recomputeLayout();
        verticalScrollBar()->setValue(0);
    } else {
        for (const auto& item : m_pageItems) {
            if (item.pageIndex == clamped) {
                verticalScrollBar()->setValue(static_cast<int>(std::max(0.0, item.rect.top() - kMargin)));
                break;
            }
        }
    }
    requestVisiblePages();
    viewport()->update();
    if (changed) {
        emit currentPageChanged(m_currentPage);
    }
}

void PdfViewport::setZoom(double zoom) {
    const double clamped = std::clamp(zoom, 0.25, 4.0);
    const bool modeWasFit = (m_fitMode != FitMode::Manual);
    m_fitMode = FitMode::Manual;
    if (modeWasFit) {
        emit fitModeChanged(m_fitMode);
    }
    if (std::abs(clamped - m_zoom) < 0.005) {
        return;
    }
    const double oldY = m_contentSize.height() > 1.0
        ? (verticalScrollBar()->value() / m_contentSize.height())
        : 0.0;
    m_zoom = clamped;
    ++m_generation;
    if (m_doc.docId != 0) {
        m_docManager->setActiveGeneration(m_doc.docId, m_generation, false);
    }
    recomputeLayout();
    verticalScrollBar()->setValue(static_cast<int>(oldY * m_contentSize.height()));
    requestVisiblePages();
    viewport()->update();
    emit zoomChanged(m_zoom);
}

double PdfViewport::computeFitZoomForPage(int pageIndex, FitMode mode) const {
    if (m_doc.pageCount <= 0 || pageIndex < 0 || pageIndex >= m_doc.pageSizesPts.size()) {
        return m_zoom;
    }
    const QSizeF pts = m_doc.pageSizesPts[pageIndex];
    const double availW = std::max(100.0, static_cast<double>(viewport()->width()) - 2.0 * kMargin - 12.0);
    const double availH = std::max(100.0, static_cast<double>(viewport()->height()) - 2.0 * kMargin);
    if (mode == FitMode::FitWidth) {
        const double divisor = (m_layout == ViewLayout::TwoPage) ? (pts.width() * 2.0 + kPageGap) : pts.width();
        return divisor > 0.0 ? std::clamp((availW / divisor) * (72.0 / 96.0), 0.25, 4.0) : m_zoom;
    }
    if (mode == FitMode::FitPage) {
        const double zx = availW / (pts.width() * (96.0 / 72.0));
        const double zy = availH / (pts.height() * (96.0 / 72.0));
        return std::clamp(std::min(zx, zy), 0.25, 4.0);
    }
    return m_zoom;
}

void PdfViewport::fitWidth() {
    m_fitMode = FitMode::FitWidth;
    emit fitModeChanged(m_fitMode);
    ++m_generation;
    if (m_doc.docId != 0) {
        m_docManager->setActiveGeneration(m_doc.docId, m_generation, false);
    }
    recomputeLayout();
    requestVisiblePages();
    viewport()->update();
    emit zoomChanged(m_zoom);
}

void PdfViewport::fitPage() {
    m_fitMode = FitMode::FitPage;
    emit fitModeChanged(m_fitMode);
    ++m_generation;
    if (m_doc.docId != 0) {
        m_docManager->setActiveGeneration(m_doc.docId, m_generation, false);
    }
    recomputeLayout();
    requestVisiblePages();
    viewport()->update();
    emit zoomChanged(m_zoom);
}

void PdfViewport::setViewLayout(ViewLayout layout) {
    if (m_layout == layout) {
        return;
    }
    m_layout = layout;
    ++m_generation;
    recomputeLayout();
    verticalScrollBar()->setValue(0);
    requestVisiblePages();
    viewport()->update();
}

void PdfViewport::setReadingMode(ReadingMode mode) {
    if (m_readingMode == mode) {
        return;
    }
    m_readingMode = mode;
    ++m_generation;
    if (m_doc.docId != 0) {
        m_docManager->setActiveGeneration(m_doc.docId, m_generation, false);
    }
    requestVisiblePages();
    viewport()->update();
}

void PdfViewport::setSearchMatches(const QVector<SearchMatch>& matches, int activeIndex) {
    m_searchMatches = matches;
    m_activeMatchIndex = activeIndex;
    if (activeIndex >= 0 && activeIndex < m_searchMatches.size()) {
        const auto& match = m_searchMatches[activeIndex];
        const int targetPage = match.pageIndex;
        if (m_layout != ViewLayout::Continuous && targetPage != m_currentPage) {
            goToPage(targetPage);
        }

        // Scroll directly to center the exact active match rect (works even at 200%+ zoom!)
        bool scrolledToRect = false;
        if (!match.pageRects.isEmpty() && targetPage >= 0 && targetPage < m_doc.pageSizesPts.size()) {
            const double pageHeightPts = m_doc.pageSizesPts[targetPage].height();
            for (const auto& item : m_pageItems) {
                if (item.pageIndex != targetPage) continue;
                const double baseFactor = item.zoom * (96.0 / 72.0);
                const QRectF& pr = match.pageRects.first();
                const double matchCenterX = item.rect.left() + pr.center().x() * baseFactor;
                const double matchCenterY = item.rect.top() + (pageHeightPts - pr.center().y()) * baseFactor;

                const int targetX = static_cast<int>(matchCenterX - viewport()->width() * 0.5);
                const int targetY = static_cast<int>(matchCenterY - viewport()->height() * 0.5);
                horizontalScrollBar()->setValue(std::clamp(targetX, horizontalScrollBar()->minimum(), horizontalScrollBar()->maximum()));
                verticalScrollBar()->setValue(std::clamp(targetY, verticalScrollBar()->minimum(), verticalScrollBar()->maximum()));

                if (m_currentPage != targetPage) {
                    m_currentPage = targetPage;
                    emit currentPageChanged(m_currentPage);
                }
                scrolledToRect = true;
                break;
            }
        }
        if (!scrolledToRect) {
            goToPage(targetPage);
        }
    }
    requestVisiblePages();
    viewport()->update();
}

double PdfViewport::effectiveRenderScaleForZoom(double pageZoom) const {
    const double dpr = viewport()->devicePixelRatioF();
    return pageZoom * (96.0 / 72.0) * dpr;
}

int PdfViewport::renderScaleKeyForZoom(double pageZoom) const {
    return static_cast<int>(std::lround(effectiveRenderScaleForZoom(pageZoom) * 100.0));
}

double PdfViewport::effectiveRenderScale() const {
    return effectiveRenderScaleForZoom(m_zoom);
}

int PdfViewport::renderScaleKey() const {
    return renderScaleKeyForZoom(m_zoom);
}

void PdfViewport::recomputeLayout() {
    m_pageItems.clear();
    if (m_doc.pageCount <= 0) {
        m_contentSize = QSizeF();
        updateScrollBars();
        return;
    }

    const double vw = std::max(200.0, static_cast<double>(viewport()->width()));
    double maxW = 0.0;
    double y = kMargin;

    if (m_layout == ViewLayout::SinglePage) {
        const int p = std::clamp(m_currentPage, 0, m_doc.pageCount - 1);
        const double pZoom = (m_fitMode == FitMode::Manual) ? m_zoom : computeFitZoomForPage(p, m_fitMode);
        m_zoom = pZoom;
        const QSizeF sz = m_doc.pageSizesPts[p] * (pZoom * (96.0 / 72.0));
        const double x = std::max(kMargin, (vw - sz.width()) * 0.5);
        m_pageItems.append({p, QRectF(x, y, sz.width(), sz.height()), pZoom});
        maxW = std::max(maxW, sz.width() + 2.0 * kMargin);
        y += sz.height() + kMargin;
    } else if (m_layout == ViewLayout::TwoPage) {
        const int first = (m_currentPage / 2) * 2;
        const int second = first + 1;
        const double pZoom = (m_fitMode == FitMode::Manual) ? m_zoom : computeFitZoomForPage(first, m_fitMode);
        m_zoom = pZoom;
        const double baseFactor = pZoom * (96.0 / 72.0);
        const QSizeF sz1 = m_doc.pageSizesPts[first] * baseFactor;
        double rowW = sz1.width();
        double rowH = sz1.height();
        if (second < m_doc.pageCount) {
            const QSizeF sz2 = m_doc.pageSizesPts[second] * baseFactor;
            rowW += kPageGap + sz2.width();
            rowH = std::max(rowH, sz2.height());
            const double startX = std::max(kMargin, (vw - rowW) * 0.5);
            m_pageItems.append({first, QRectF(startX, y, sz1.width(), sz1.height()), pZoom});
            m_pageItems.append({second, QRectF(startX + sz1.width() + kPageGap, y, sz2.width(), sz2.height()), pZoom});
        } else {
            const double startX = std::max(kMargin, (vw - rowW) * 0.5);
            m_pageItems.append({first, QRectF(startX, y, sz1.width(), sz1.height()), pZoom});
        }
        maxW = std::max(maxW, rowW + 2.0 * kMargin);
        y += rowH + kMargin;
    } else {
        // Continuous scrolling — when FitWidth/FitPage is active, fit EVERY page to its own dimensions!
        for (int i = 0; i < m_doc.pageCount; ++i) {
            const double pZoom = (m_fitMode == FitMode::Manual) ? m_zoom : computeFitZoomForPage(i, m_fitMode);
            if (i == m_currentPage) m_zoom = pZoom;
            const QSizeF sz = m_doc.pageSizesPts[i] * (pZoom * (96.0 / 72.0));
            const double x = std::max(kMargin, (vw - sz.width()) * 0.5);
            m_pageItems.append({i, QRectF(x, y, sz.width(), sz.height()), pZoom});
            maxW = std::max(maxW, sz.width() + 2.0 * kMargin);
            y += sz.height() + kPageGap;
        }
        y = y - kPageGap + kMargin;
    }

    m_contentSize = QSizeF(maxW, y);
    updateScrollBars();
}

void PdfViewport::updateScrollBars() {
    const int vw = viewport()->width();
    const int vh = viewport()->height();
    horizontalScrollBar()->setRange(0, std::max(0, static_cast<int>(std::ceil(m_contentSize.width())) - vw));
    horizontalScrollBar()->setPageStep(vw);
    verticalScrollBar()->setRange(0, std::max(0, static_cast<int>(std::ceil(m_contentSize.height())) - vh));
    verticalScrollBar()->setPageStep(vh);
    verticalScrollBar()->setSingleStep(48);

    if (!m_panning) {
        const bool scrollable = horizontalScrollBar()->maximum() > 0 ||
                                verticalScrollBar()->maximum() > 0;
        viewport()->setCursor(scrollable ? Qt::OpenHandCursor : Qt::ArrowCursor);
    }
}

void PdfViewport::requestVisiblePages() {
    if (m_doc.docId == 0 || m_pageItems.isEmpty()) {
        return;
    }
    const QRectF visibleRect(horizontalScrollBar()->value(),
                             verticalScrollBar()->value(),
                             viewport()->width(),
                             viewport()->height());

    int firstVisible = -1;
    int lastVisible = -1;
    for (int i = 0; i < m_pageItems.size(); ++i) {
        if (m_pageItems[i].rect.intersects(visibleRect)) {
            if (firstVisible < 0) {
                firstVisible = i;
            }
            lastVisible = i;
            RenderJob job;
            job.docId = m_doc.docId;
            job.pageIndex = m_pageItems[i].pageIndex;
            job.scale = effectiveRenderScaleForZoom(m_pageItems[i].zoom);
            job.scaleKey = renderScaleKeyForZoom(m_pageItems[i].zoom);
            job.mode = m_readingMode;
            job.isThumbnail = false;
            job.priority = RenderPriority::Visible;
            job.generation = m_generation;
            m_docManager->requestRender(job);
        }
    }

    // Prefetch 1 page before and 2 pages after viewport
    if (firstVisible >= 0) {
        const int startPre = std::max(0, firstVisible - 1);
        const int endPre = std::min(static_cast<int>(m_pageItems.size()) - 1, lastVisible + 2);
        for (int i = startPre; i <= endPre; ++i) {
            if (i >= firstVisible && i <= lastVisible) {
                continue;
            }
            RenderJob job;
            job.docId = m_doc.docId;
            job.pageIndex = m_pageItems[i].pageIndex;
            job.scale = effectiveRenderScaleForZoom(m_pageItems[i].zoom);
            job.scaleKey = renderScaleKeyForZoom(m_pageItems[i].zoom);
            job.mode = m_readingMode;
            job.isThumbnail = false;
            job.priority = RenderPriority::Prefetch;
            job.generation = m_generation;
            m_docManager->requestRender(job);
        }
    }
}

void PdfViewport::updateCurrentPageFromScroll() {
    if (m_layout != ViewLayout::Continuous || m_pageItems.isEmpty()) {
        return;
    }
    const double midY = verticalScrollBar()->value() + viewport()->height() * 0.35;
    int best = m_currentPage;
    double bestZoom = m_zoom;
    for (const auto& item : m_pageItems) {
        if (item.rect.top() <= midY && item.rect.bottom() >= midY) {
            best = item.pageIndex;
            bestZoom = item.zoom;
            break;
        }
    }
    if (best != m_currentPage) {
        m_currentPage = best;
        if (m_fitMode != FitMode::Manual && std::abs(bestZoom - m_zoom) > 0.005) {
            m_zoom = bestZoom;
            emit zoomChanged(m_zoom);
        }
        emit currentPageChanged(m_currentPage);
    }
}

void PdfViewport::onPageRendered(uint64_t docId, int /*pageIndex*/, int /*scaleKey*/, ReadingMode mode, bool isThumbnail) {
    if (isThumbnail || docId != m_doc.docId || mode != m_readingMode) {
        return;
    }
    viewport()->update();
}

void PdfViewport::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const int sx = horizontalScrollBar()->value();
    const int sy = verticalScrollBar()->value();
    const QRectF visibleRect(sx, sy, viewport()->width(), viewport()->height());

    // Seamless backdrop: match current rendered page's edge color (eliminates jarring white/gray bars behind dark PDFs)
    QColor canvasBg = m_readingMode == ReadingMode::Dark
        ? QColor("#0F1013")
        : (m_readingMode == ReadingMode::EyeComfort ? QColor("#DDD0B8") : QColor("#181A1F"));
    bool matchedDarkPage = (m_readingMode == ReadingMode::Dark);
    if (m_doc.docId != 0 && !m_pageItems.isEmpty()) {
        double curZoom = m_zoom;
        for (const auto& it : m_pageItems) {
            if (it.pageIndex == m_currentPage) { curZoom = it.zoom; break; }
        }
        PageCacheKey curKey{m_doc.docId, std::clamp(m_currentPage, 0, m_doc.pageCount - 1), renderScaleKeyForZoom(curZoom), m_readingMode, false};
        if (auto curImg = m_docManager->cachedPage(curKey); curImg.has_value() && !curImg->isNull()) {
            const int iw = curImg->width();
            const int ih = curImg->height();
            const QColor c1 = curImg->pixelColor(std::min(4, iw - 1), std::min(4, ih - 1));
            const QColor c2 = curImg->pixelColor(std::max(0, iw - 5), std::min(4, ih - 1));
            const QColor c3 = curImg->pixelColor(std::min(4, iw - 1), std::max(0, ih - 5));
            const QColor c4 = curImg->pixelColor(std::max(0, iw - 5), std::max(0, ih - 5));
            const int avgR = (c1.red() + c2.red() + c3.red() + c4.red()) / 4;
            const int avgG = (c1.green() + c2.green() + c3.green() + c4.green()) / 4;
            const int avgB = (c1.blue() + c2.blue() + c3.blue() + c4.blue()) / 4;
            canvasBg = QColor(avgR, avgG, avgB);
            matchedDarkPage = ((avgR + avgG + avgB) / 3) < 90;
        }
    }
    painter.fillRect(viewport()->rect(), canvasBg);

    if (m_doc.docId == 0 || m_pageItems.isEmpty()) {
        painter.setPen(matchedDarkPage ? QColor("#8B93A3") : QColor("#5A6577"));
        painter.drawText(viewport()->rect(), Qt::AlignCenter, "Open a PDF to start reading");
        return;
    }

    for (const auto& item : m_pageItems) {
        if (!item.rect.intersects(visibleRect)) {
            continue;
        }
        const QRectF screenRect = item.rect.translated(-sx, -sy);
        const int sKey = renderScaleKeyForZoom(item.zoom);
        const double baseFactor = item.zoom * (96.0 / 72.0);

        // When canvas seamlessly matches the page's outer edge, avoid harsh shadows
        if (!matchedDarkPage) {
            painter.setPen(QColor(0, 0, 0, 26));
            painter.drawRect(screenRect.adjusted(-0.5, -0.5, 0.5, 0.5));
        }

        PageCacheKey key{m_doc.docId, item.pageIndex, sKey, m_readingMode, false};
        if (auto cached = m_docManager->cachedPage(key); cached.has_value()) {
            painter.drawImage(screenRect, *cached);
        } else {
            // Non-blocking placeholder until background render arrives
            const QColor placeholder = m_readingMode == ReadingMode::Dark
                ? QColor("#23262C")
                : (m_readingMode == ReadingMode::EyeComfort ? QColor("#F6EBD4") : Qt::white);
            painter.fillRect(screenRect, placeholder);
            painter.setPen(QColor("#888888"));
            painter.drawText(screenRect, Qt::AlignCenter, QString("Rendering page %1…").arg(item.pageIndex + 1));
        }

        // Draw crisp, readable search highlight overlays (single merged rect per word/line)
        if (!m_searchMatches.isEmpty() && item.pageIndex < m_doc.pageSizesPts.size()) {
            const double pageHeightPts = m_doc.pageSizesPts[item.pageIndex].height();
            painter.save();
            if (!matchedDarkPage) {
                // Multiply keeps black PDF text 100% razor-sharp right through the highlighter
                painter.setCompositionMode(QPainter::CompositionMode_Multiply);
            }
            painter.setRenderHint(QPainter::Antialiasing, true);
            for (int mIdx = 0; mIdx < m_searchMatches.size(); ++mIdx) {
                const auto& match = m_searchMatches[mIdx];
                if (match.pageIndex != item.pageIndex) {
                    continue;
                }
                const bool active = (mIdx == m_activeMatchIndex);
                const QColor fill = matchedDarkPage
                    ? (active ? QColor(255, 165, 30, 125) : QColor(255, 225, 60, 80))
                    : (active ? QColor(255, 175, 70, 210) : QColor(255, 240, 120, 195));
                painter.setPen(Qt::NoPen);
                painter.setBrush(fill);
                for (const QRectF& pr : match.pageRects) {
                    const double lx = screenRect.left() + pr.left() * baseFactor;
                    const double ty = screenRect.top() + (pageHeightPts - pr.bottom()) * baseFactor;
                    const double rw = pr.width() * baseFactor;
                    const double rh = std::abs(pr.height()) * baseFactor;
                    const QRectF r = QRectF(lx, ty, rw, rh).adjusted(-1.5, -1.0, 1.5, 1.0);
                    painter.drawRoundedRect(r, 2.5, 2.5);
                }
            }
            painter.restore();
        }
    }
}

void PdfViewport::resizeEvent(QResizeEvent* event) {
    QAbstractScrollArea::resizeEvent(event);
    recomputeLayout();
    viewport()->update();
    if (m_fitMode != FitMode::Manual) {
        m_resizeRenderTimer.start();
    } else {
        requestVisiblePages();
    }
}

void PdfViewport::scrollContentsBy(int dx, int dy) {
    Q_UNUSED(dx);
    Q_UNUSED(dy);
    updateCurrentPageFromScroll();
    requestVisiblePages();
    viewport()->update();
}

void PdfViewport::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {
        const double delta = event->angleDelta().y() > 0 ? 1.15 : (1.0 / 1.15);
        setZoom(m_zoom * delta);
        event->accept();
        return;
    }
    QAbstractScrollArea::wheelEvent(event);
}

void PdfViewport::mousePressEvent(QMouseEvent* event) {
    const bool scrollable = horizontalScrollBar()->maximum() > 0 ||
                            verticalScrollBar()->maximum() > 0;
    if (event->button() == Qt::LeftButton && scrollable) {
        m_panning = true;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        m_lastPanPos = event->globalPosition().toPoint();
#else
        m_lastPanPos = event->globalPos();
#endif
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QAbstractScrollArea::mousePressEvent(event);
}

void PdfViewport::mouseMoveEvent(QMouseEvent* event) {
    if (m_panning) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPoint cur = event->globalPosition().toPoint();
#else
        const QPoint cur = event->globalPos();
#endif
        const QPoint delta = cur - m_lastPanPos;
        m_lastPanPos = cur;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }
    QAbstractScrollArea::mouseMoveEvent(event);
}

void PdfViewport::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_panning) {
        m_panning = false;
        const bool scrollable = horizontalScrollBar()->maximum() > 0 ||
                                verticalScrollBar()->maximum() > 0;
        viewport()->setCursor(scrollable ? Qt::OpenHandCursor : Qt::ArrowCursor);
        event->accept();
        return;
    }
    QAbstractScrollArea::mouseReleaseEvent(event);
}

} // namespace pdfstudio
