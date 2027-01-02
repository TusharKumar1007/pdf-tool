#include "modules/reader/PdfViewport.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QApplication>
#include <QClipboard>
#include <QEasingCurve>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QColorDialog>
#include <QDesktopServices>
#include <QDialog>
#include <QFontMetricsF>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollBar>
#include <QSpinBox>
#include <QToolTip>
#include <QUuid>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace pdfstudio {

PdfViewport::PdfViewport(DocumentManager* docManager, QWidget* parent)
    : QAbstractScrollArea(parent), m_docManager(docManager) {
    setObjectName("PdfScrollArea");
    viewport()->setAutoFillBackground(false);
    viewport()->setMouseTracking(true);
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
    m_links.clear();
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
    // Cap effective render scale at 3.0x to prevent single-page bitmap RAM spikes
    // (e.g. 400% zoom on a 200% DPI screen would otherwise allocate ~160 MB for one page).
    return std::min(pageZoom * (96.0 / 72.0) * dpr, 3.0);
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

        // Draw unsaved interactive annotation overlays & live drag preview
        if (item.pageIndex < m_doc.pageSizesPts.size() &&
            (!m_pendingAnnotations.isEmpty() || (m_drawingAnnot && m_drawPageIndex == item.pageIndex))) {
            const double pageHeightPts = m_doc.pageSizesPts[item.pageIndex].height();
            auto toScreen = [&](const QPointF& pdfPt) {
                return QPointF(screenRect.left() + pdfPt.x() * baseFactor,
                               screenRect.top() + (pageHeightPts - pdfPt.y()) * baseFactor);
            };
            auto toScreenRect = [&](const QRectF& pdfR) {
                const QPointF p1 = toScreen(QPointF(pdfR.left(), pdfR.bottom()));
                const QPointF p2 = toScreen(QPointF(pdfR.right(), pdfR.top()));
                return QRectF(p1, p2).normalized();
            };
            auto drawOneAnnot = [&](const PdfAnnotation& ann) {
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing, true);
                QColor col = ann.color;
                const double penW = std::max(1.0, ann.borderWidth * baseFactor);

                switch (ann.type) {
                case AnnotationType::Highlight: {
                    if (!matchedDarkPage) {
                        painter.setCompositionMode(QPainter::CompositionMode_Multiply);
                        col.setAlphaF(static_cast<float>(std::clamp(ann.opacity, 0.35, 0.85)));
                    } else {
                        col.setAlphaF(static_cast<float>(std::clamp(ann.opacity, 0.18, 0.50)));
                    }
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(col);
                    const auto rects = ann.quadRects.isEmpty() ? QVector<QRectF>{ann.rect} : ann.quadRects;
                    for (const QRectF& r : rects) {
                        painter.drawRoundedRect(toScreenRect(r), 2.0, 2.0);
                    }
                    break;
                }
                case AnnotationType::Underline: {
                    painter.setPen(QPen(col, std::max(1.5, penW), Qt::SolidLine, Qt::RoundCap));
                    const auto rects = ann.quadRects.isEmpty() ? QVector<QRectF>{ann.rect} : ann.quadRects;
                    for (const QRectF& r : rects) {
                        const QRectF sr = toScreenRect(r);
                        const double uy = sr.bottom() + 2.2; // Crisp breathing gap below text
                        painter.drawLine(QPointF(sr.left(), uy), QPointF(sr.right(), uy));
                    }
                    break;
                }
                case AnnotationType::Strikethrough: {
                    painter.setPen(QPen(col, std::max(1.5, penW), Qt::SolidLine, Qt::RoundCap));
                    const auto rects = ann.quadRects.isEmpty() ? QVector<QRectF>{ann.rect} : ann.quadRects;
                    for (const QRectF& r : rects) {
                        const QRectF sr = toScreenRect(r);
                        const double my = sr.center().y();
                        painter.drawLine(QPointF(sr.left(), my), QPointF(sr.right(), my));
                    }
                    break;
                }
                case AnnotationType::Rectangle: {
                    painter.setPen(QPen(col, penW));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawRect(toScreenRect(ann.rect));
                    break;
                }
                case AnnotationType::Ellipse: {
                    painter.setPen(QPen(col, penW));
                    painter.setBrush(Qt::NoBrush);
                    painter.drawEllipse(toScreenRect(ann.rect));
                    break;
                }
                case AnnotationType::Line: {
                    painter.setPen(QPen(col, penW, Qt::SolidLine, Qt::RoundCap));
                    painter.drawLine(toScreen(ann.lineStart), toScreen(ann.lineEnd));
                    break;
                }
                case AnnotationType::Ink: {
                    painter.setPen(QPen(col, penW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    painter.setBrush(Qt::NoBrush);
                    for (const auto& path : ann.inkPaths) {
                        if (path.size() < 2) continue;
                        QPolygonF poly;
                        poly.reserve(path.size());
                        for (const QPointF& pt : path) poly.append(toScreen(pt));
                        painter.drawPolyline(poly);
                    }
                    break;
                }
                case AnnotationType::StickyNote: {
                    const QRectF sr = toScreenRect(ann.rect);
                    painter.setPen(QPen(QColor(90, 65, 10), 1.0));
                    painter.setBrush(col);
                    painter.drawRoundedRect(sr, 3.0, 3.0);
                    painter.setPen(QPen(QColor(90, 65, 10), 1.2));
                    painter.drawLine(QPointF(sr.left() + sr.width() * 0.22, sr.top() + sr.height() * 0.35),
                                     QPointF(sr.right() - sr.width() * 0.22, sr.top() + sr.height() * 0.35));
                    painter.drawLine(QPointF(sr.left() + sr.width() * 0.22, sr.top() + sr.height() * 0.58),
                                     QPointF(sr.right() - sr.width() * 0.35, sr.top() + sr.height() * 0.58));
                    break;
                }
                case AnnotationType::FreeText: {
                    const QRectF sr = toScreenRect(ann.rect);
                    QFont f = painter.font();
                    f.setPointSizeF(std::max(8.0, ann.fontSize * item.zoom));
                    f.setBold(ann.bold);
                    f.setItalic(ann.italic);
                    f.setUnderline(ann.underline);
                    painter.setFont(f);
                    painter.setPen(col);
                    Qt::Alignment align = Qt::AlignLeft | Qt::AlignTop;
                    if (ann.textAlign == 1) align = Qt::AlignHCenter | Qt::AlignTop;
                    else if (ann.textAlign == 2) align = Qt::AlignRight | Qt::AlignTop;
                    painter.drawText(sr.adjusted(2, 2, -2, -2), Qt::TextWordWrap | align, ann.contents);
                    break;
                }
                }
                painter.restore();
            };

            for (const auto& ann : m_pendingAnnotations) {
                if (ann.pageIndex == item.pageIndex) {
                    drawOneAnnot(ann);
                }
            }

            if (m_drawingAnnot && m_drawPageIndex == item.pageIndex) {
                PdfAnnotation preview;
                preview.pageIndex = m_drawPageIndex;
                preview.color = m_annotColor;
                preview.borderWidth = m_annotStrokeWidth;
                preview.opacity = 0.45;
                const QRectF dragPdfRect = QRectF(m_drawStartPdf, m_drawCurPdf).normalized();
                switch (m_annotTool) {
                case AnnotationTool::Highlight:     preview.type = AnnotationType::Highlight; preview.quadRects = {dragPdfRect}; break;
                case AnnotationTool::Underline:     preview.type = AnnotationType::Underline; preview.quadRects = {dragPdfRect}; break;
                case AnnotationTool::Strikethrough: preview.type = AnnotationType::Strikethrough; preview.quadRects = {dragPdfRect}; break;
                case AnnotationTool::Rectangle:     preview.type = AnnotationType::Rectangle; preview.rect = dragPdfRect; break;
                case AnnotationTool::Ellipse:       preview.type = AnnotationType::Ellipse; preview.rect = dragPdfRect; break;
                case AnnotationTool::Line:          preview.type = AnnotationType::Line; preview.lineStart = m_drawStartPdf; preview.lineEnd = m_drawCurPdf; break;
                case AnnotationTool::Ink:           preview.type = AnnotationType::Ink; preview.inkPaths = {m_drawInkPts}; break;
                default: break;
                }
                if (m_annotTool != AnnotationTool::None) {
                    drawOneAnnot(preview);
                }
            }
        }

        // Draw crisp PDFium text selection highlight (PDFgear-style)
        if (!m_activeSelection.quadRects.isEmpty() &&
            m_activeSelection.pageIndex == item.pageIndex &&
            item.pageIndex < m_doc.pageSizesPts.size()) {
            const double pageHeightPts = m_doc.pageSizesPts[item.pageIndex].height();
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing, true);
            const QColor selCol = matchedDarkPage
                ? QColor(59, 130, 246, 110)
                : QColor(59, 130, 246, 85);
            painter.setPen(Qt::NoPen);
            painter.setBrush(selCol);
            for (const QRectF& pr : m_activeSelection.quadRects) {
                const double lx = screenRect.left() + pr.left() * baseFactor;
                const double ty = screenRect.top() + (pageHeightPts - pr.bottom()) * baseFactor;
                const double rw = pr.width() * baseFactor;
                const double rh = std::abs(pr.height()) * baseFactor;
                painter.drawRoundedRect(QRectF(lx, ty, rw, rh).adjusted(-1.0, -0.5, 1.0, 0.5), 2.0, 2.0);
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

void PdfViewport::setAnnotationTool(AnnotationTool tool) {
    m_annotTool = tool;
    m_drawingAnnot = false;
    m_drawInkPts.clear();
    if (tool == AnnotationTool::None) {
        const bool scrollable = horizontalScrollBar()->maximum() > 0 ||
                                verticalScrollBar()->maximum() > 0;
        viewport()->setCursor(scrollable ? Qt::OpenHandCursor : Qt::ArrowCursor);
    } else if (tool == AnnotationTool::FreeText) {
        viewport()->setCursor(Qt::IBeamCursor);
    } else if (tool == AnnotationTool::StickyNote) {
        viewport()->setCursor(Qt::PointingHandCursor);
    } else if (tool == AnnotationTool::Ink) {
        const QPixmap pm = Icons::get(IconId::Pen, m_annotColor, 22).pixmap(22, 22);
        viewport()->setCursor(QCursor(pm, 2, 20));
    } else if (tool == AnnotationTool::Eraser) {
        const ThemePalette p = ThemeService::paletteFor(m_theme);
        const QPixmap pm = Icons::get(IconId::Eraser, p.textPrimary, 22).pixmap(22, 22);
        viewport()->setCursor(QCursor(pm, 10, 12));
    } else {
        viewport()->setCursor(Qt::CrossCursor);
    }
}

void PdfViewport::setAnnotationColor(const QColor& color) {
    if (color.isValid()) {
        m_annotColor = color;
        if (m_annotTool == AnnotationTool::Ink) {
            const QPixmap pm = Icons::get(IconId::Pen, m_annotColor, 22).pixmap(22, 22);
            viewport()->setCursor(QCursor(pm, 2, 20));
        }
    }
}

void PdfViewport::setAnnotationStrokeWidth(double widthPts) {
    m_annotStrokeWidth = std::clamp(widthPts, 0.5, 12.0);
}

void PdfViewport::setPendingAnnotations(const QVector<PdfAnnotation>& pending) {
    m_pendingAnnotations = pending;
    viewport()->update();
}

void PdfViewport::setLinks(const QVector<PdfLinkInfo>& links) {
    m_links = links;
}

const PdfLinkInfo* PdfViewport::linkAtPdfPoint(int pageIndex, const QPointF& pdfPt) const {
    for (int i = static_cast<int>(m_links.size()) - 1; i >= 0; --i) {
        const auto& l = m_links[i];
        if (l.pageIndex == pageIndex && l.rectPdf.contains(pdfPt)) {
            return &l;
        }
    }
    return nullptr;
}

void PdfViewport::setTheme(AppTheme theme) {
    m_theme = theme;
}

void PdfViewport::eraseAtPdfPoint(int pageIndex, const QPointF& pdfPt) {
    constexpr double kHitTol = 8.0;
    auto pointToSegDist = [](const QPointF& p, const QPointF& a, const QPointF& b) {
        const double dx = b.x() - a.x();
        const double dy = b.y() - a.y();
        const double lenSq = dx * dx + dy * dy;
        if (lenSq < 1e-6) return QLineF(p, a).length();
        const double t = std::clamp(((p.x() - a.x()) * dx + (p.y() - a.y()) * dy) / lenSq, 0.0, 1.0);
        return QLineF(p, QPointF(a.x() + t * dx, a.y() + t * dy)).length();
    };

    for (int i = static_cast<int>(m_pendingAnnotations.size()) - 1; i >= 0; --i) {
        const auto& a = m_pendingAnnotations[i];
        if (a.pageIndex != pageIndex) continue;
        bool hit = false;
        if (a.type == AnnotationType::Ink) {
            for (const auto& path : a.inkPaths) {
                for (int k = 1; k < path.size(); ++k) {
                    if (pointToSegDist(pdfPt, path[k - 1], path[k]) <= kHitTol + a.borderWidth) {
                        hit = true;
                        break;
                    }
                }
                if (hit) break;
            }
        } else if (a.type == AnnotationType::Line) {
            hit = pointToSegDist(pdfPt, a.lineStart, a.lineEnd) <= kHitTol + a.borderWidth;
        } else if (a.type == AnnotationType::Rectangle || a.type == AnnotationType::Ellipse) {
            hit = a.rect.adjusted(-kHitTol, -kHitTol, kHitTol, kHitTol).contains(pdfPt);
        }
        if (hit) {
            const QString id = a.id;
            m_pendingAnnotations.removeAt(i);
            viewport()->update();
            emit deleteAnnotationRequested(id);
            return;
        }
    }
}

void PdfViewport::showSelectionMenu(const QPoint& globalPos) {
    if (m_activeSelection.quadRects.isEmpty() || m_activeSelection.charCount < 1) {
        return;
    }

    const ThemePalette p = ThemeService::paletteFor(m_theme);
    QString accentSoft = "#E8F0FE";
    if (m_theme == AppTheme::Dark) accentSoft = "#1F2F4C";
    else if (m_theme == AppTheme::EyeComfort) accentSoft = "#E4D4BE";

    auto* popup = new QFrame(this, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    popup->setAttribute(Qt::WA_DeleteOnClose, true);
    popup->setAttribute(Qt::WA_TranslucentBackground, true);
    popup->setObjectName("SelectionPopupHost");
    popup->setStyleSheet("QFrame#SelectionPopupHost { background: transparent; border: none; }");

    auto* hostLay = new QVBoxLayout(popup);
    hostLay->setContentsMargins(0, 0, 0, 0);
    hostLay->setSpacing(0);

    auto* card = new QFrame(popup);
    card->setObjectName("SelectionPopup");
    card->setStyleSheet(QString(
        "QFrame#SelectionPopup {"
        "  background: %1; border: 1px solid %2; border-radius: 10px;"
        "}"
        "QPushButton#SelActionBtn {"
        "  background: transparent; border: none; border-radius: 6px;"
        "  color: %3; font-size: 12.5px; text-align: left; padding: 6px 10px;"
        "}"
        "QPushButton#SelActionBtn:hover { background: %4; color: %5; }"
        "QPushButton#SelRemoveBtn {"
        "  background: transparent; border: none; border-radius: 6px;"
        "  color: #DC2626; font-size: 12.5px; text-align: left; padding: 6px 10px;"
        "}"
        "QPushButton#SelRemoveBtn:hover { background: rgba(220, 38, 38, 0.14); }"
        "QFrame#SelDiv { background: %2; max-height: 1px; min-height: 1px; margin: 2px 6px; }"
    ).arg(p.surfaceBg.name(), p.border.name(), p.textPrimary.name(), accentSoft, p.accent.name()));
    hostLay->addWidget(card);

    auto* lay = new QVBoxLayout(card);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(2);

    auto makeMarkup = [this, popup](AnnotationType type, const QColor& col) {
        PdfAnnotation ann;
        ann.id = QString("pdfstudio_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
        ann.pageIndex = m_activeSelection.pageIndex;
        ann.type = type;
        ann.quadRects = m_activeSelection.quadRects;
        ann.color = col;
        ann.borderWidth = 1.6;
        ann.opacity = (type == AnnotationType::Highlight) ? 0.50 : 1.0;
        ann.contents = m_activeSelection.text.simplified().left(80);
        emit annotationCreated(ann);
        m_activeSelection = TextSelectionInfo{};
        viewport()->update();
        popup->close();
    };

    // Copy row
    auto* copyBtn = new QPushButton("Copy", card);
    copyBtn->setObjectName("SelActionBtn");
    copyBtn->setCursor(Qt::PointingHandCursor);
    connect(copyBtn, &QPushButton::clicked, popup, [this, popup] {
        copySelectedText();
        popup->close();
    });
    lay->addWidget(copyBtn);

    auto* div1 = new QFrame(card);
    div1->setObjectName("SelDiv");
    lay->addWidget(div1);

    // Helper: label applies current color; clickable dot opens custom color picker!
    auto addMarkupRow = [&](const QString& label, AnnotationType type, QColor* storedColor) {
        auto* row = new QHBoxLayout();
        row->setContentsMargins(0, 0, 4, 0);
        row->setSpacing(6);

        auto* actBtn = new QPushButton(label, card);
        actBtn->setObjectName("SelActionBtn");
        actBtn->setCursor(Qt::PointingHandCursor);
        actBtn->setMinimumWidth(116);
        connect(actBtn, &QPushButton::clicked, popup, [makeMarkup, type, storedColor] {
            makeMarkup(type, *storedColor);
        });

        auto* dot = new QPushButton(card);
        dot->setFixedSize(16, 16);
        dot->setCursor(Qt::PointingHandCursor);
        dot->setToolTip("Pick custom color");
        dot->setStyleSheet(QString(
            "QPushButton { background: %1; border-radius: 8px; border: 1.5px solid %2; padding: 0; }"
            "QPushButton:hover { border-color: %3; }")
                               .arg(storedColor->name(), p.border.name(), p.accent.name()));
        connect(dot, &QPushButton::clicked, popup, [this, dot, storedColor, p, makeMarkup, type] {
            const QColor picked = QColorDialog::getColor(*storedColor, this, "Choose Color");
            if (picked.isValid()) {
                *storedColor = picked;
                dot->setStyleSheet(QString(
                    "QPushButton { background: %1; border-radius: 8px; border: 1.5px solid %2; padding: 0; }"
                    "QPushButton:hover { border-color: %3; }")
                                       .arg(picked.name(), p.border.name(), p.accent.name()));
                makeMarkup(type, picked);
            }
        });

        row->addWidget(actBtn, 1);
        row->addWidget(dot, 0, Qt::AlignVCenter);
        lay->addLayout(row);
    };

    addMarkupRow("Highlight", AnnotationType::Highlight, &m_hlColor);
    addMarkupRow("Underline", AnnotationType::Underline, &m_ulColor);
    addMarkupRow("Strikethrough", AnnotationType::Strikethrough, &m_stColor);

    // Detect any overlapping Highlight/Underline/Strikethrough annotations to offer "Remove Markup"
    QStringList overlappingIds;
    for (const auto& a : m_pendingAnnotations) {
        if (a.pageIndex != m_activeSelection.pageIndex) continue;
        if (a.type != AnnotationType::Highlight &&
            a.type != AnnotationType::Underline &&
            a.type != AnnotationType::Strikethrough) {
            continue;
        }
        bool overlaps = false;
        const auto aRects = a.quadRects.isEmpty() ? QVector<QRectF>{a.rect} : a.quadRects;
        for (const QRectF& sr : m_activeSelection.quadRects) {
            for (const QRectF& ar : aRects) {
                if (sr.adjusted(-2, -2, 2, 2).intersects(ar.adjusted(-2, -2, 2, 2))) {
                    overlaps = true;
                    break;
                }
            }
            if (overlaps) break;
        }
        if (overlaps) overlappingIds.append(a.id);
    }

    if (!overlappingIds.isEmpty()) {
        auto* div2 = new QFrame(card);
        div2->setObjectName("SelDiv");
        lay->addWidget(div2);

        auto* remBtn = new QPushButton("Remove Markup", card);
        remBtn->setObjectName("SelRemoveBtn");
        remBtn->setCursor(Qt::PointingHandCursor);
        connect(remBtn, &QPushButton::clicked, popup, [this, popup, overlappingIds] {
            for (const QString& id : overlappingIds) {
                emit deleteAnnotationRequested(id);
            }
            m_activeSelection = TextSelectionInfo{};
            viewport()->update();
            popup->close();
        });
        lay->addWidget(remBtn);
    }

    popup->adjustSize();

    // Clamp popup inside visible viewport & screen bounds; flip above cursor if near bottom.
    QRect bounds;
    if (QScreen* screen = QGuiApplication::screenAt(globalPos)) {
        bounds = screen->availableGeometry();
    } else if (QScreen* primary = QGuiApplication::primaryScreen()) {
        bounds = primary->availableGeometry();
    }
    const QRect vpGlobal(viewport()->mapToGlobal(QPoint(0, 0)), viewport()->size());
    if (bounds.isValid()) {
        bounds = bounds.intersected(vpGlobal);
    } else {
        bounds = vpGlobal;
    }

    QPoint pos = globalPos;
    const QSize sz = popup->sizeHint();
    constexpr int pad = 10;
    if (pos.y() + sz.height() > bounds.bottom() - pad) {
        pos.setY(globalPos.y() - sz.height() - 26);
    }
    if (pos.x() + sz.width() > bounds.right() - pad) {
        pos.setX(bounds.right() - sz.width() - pad);
    }
    if (pos.x() < bounds.left() + pad) {
        pos.setX(bounds.left() + pad);
    }
    if (pos.y() < bounds.top() + pad) {
        pos.setY(bounds.top() + pad);
    }

    popup->installEventFilter(this);
    popup->move(pos);
    popup->show();
}

bool PdfViewport::eventFilter(QObject* watched, QEvent* event) {
    if (watched && watched->objectName() == "SelectionPopupHost" && event->type() == QEvent::Wheel) {
        auto* we = static_cast<QWheelEvent*>(event);
        if (auto* popup = qobject_cast<QWidget*>(watched)) {
            popup->close();
        }
        wheelEvent(we);
        return true;
    }
    return QAbstractScrollArea::eventFilter(watched, event);
}

bool PdfViewport::copySelectedText() {
    if (m_activeSelection.text.isEmpty()) {
        return false;
    }
    if (QClipboard* cb = QApplication::clipboard()) {
        cb->setText(m_activeSelection.text);

        // Sleek floating bottom-center toast pill with checkmark (never shifts layout)
        auto* pill = new QFrame(this);
        pill->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        pill->setAttribute(Qt::WA_DeleteOnClose, true);
        pill->setStyleSheet(
            "QFrame { background: rgba(15, 23, 42, 0.94); border: 1px solid rgba(16, 185, 129, 0.55);"
            "  border-radius: 18px; }"
            "QLabel { color: #F8FAFC; font-size: 12.5px; font-weight: 600; background: transparent; border: none; }");
        auto* lay = new QHBoxLayout(pill);
        lay->setContentsMargins(14, 8, 16, 8);
        lay->setSpacing(8);
        auto* dot = new QLabel("✓", pill);
        dot->setFixedSize(20, 20);
        dot->setAlignment(Qt::AlignCenter);
        dot->setStyleSheet(
            "background: #10B981; color: #FFFFFF; border-radius: 10px; font-size: 12px; font-weight: 700;");
        auto* txt = new QLabel("Copied text", pill);
        lay->addWidget(dot);
        lay->addWidget(txt);
        pill->adjustSize();

        const int x = (width() - pill->width()) / 2;
        const int endY = height() - pill->height() - 28;
        const int startY = endY + 26;
        pill->move(x, startY);

        auto* eff = new QGraphicsOpacityEffect(pill);
        eff->setOpacity(0.0);
        pill->setGraphicsEffect(eff);
        pill->show();
        pill->raise();

        auto* slideIn = new QPropertyAnimation(pill, "pos", pill);
        slideIn->setDuration(190);
        slideIn->setStartValue(QPoint(x, startY));
        slideIn->setEndValue(QPoint(x, endY));
        slideIn->setEasingCurve(QEasingCurve::OutCubic);
        slideIn->start(QAbstractAnimation::DeleteWhenStopped);

        auto* fadeIn = new QPropertyAnimation(eff, "opacity", pill);
        fadeIn->setDuration(170);
        fadeIn->setStartValue(0.0);
        fadeIn->setEndValue(1.0);
        fadeIn->start(QAbstractAnimation::DeleteWhenStopped);

        QTimer::singleShot(1700, pill, [pill, eff, x, endY] {
            auto* fadeOut = new QPropertyAnimation(eff, "opacity", pill);
            fadeOut->setDuration(240);
            fadeOut->setStartValue(1.0);
            fadeOut->setEndValue(0.0);
            auto* slideOut = new QPropertyAnimation(pill, "pos", pill);
            slideOut->setDuration(240);
            slideOut->setStartValue(QPoint(x, endY));
            slideOut->setEndValue(QPoint(x, endY + 18));
            slideOut->setEasingCurve(QEasingCurve::InCubic);
            connect(fadeOut, &QPropertyAnimation::finished, pill, &QWidget::close);
            fadeOut->start(QAbstractAnimation::DeleteWhenStopped);
            slideOut->start(QAbstractAnimation::DeleteWhenStopped);
        });
        return true;
    }
    return false;
}

void PdfViewport::mousePressEvent(QMouseEvent* event) {
    m_pressPos = event->pos();
    // Right-click on selected text opens the floating Copy / Markup / Remove popup
    if (event->button() == Qt::RightButton && !m_activeSelection.quadRects.isEmpty()) {
        showSelectionMenu(viewport()->mapToGlobal(event->pos() + QPoint(8, 10)));
        event->accept();
        return;
    }

    // Ctrl + Left-Click drags/pans anywhere on the page (even over selectable text)
    const bool scrollable = horizontalScrollBar()->maximum() > 0 ||
                            verticalScrollBar()->maximum() > 0;
    if (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ControlModifier) && scrollable) {
        m_panning = true;
        m_lastPanPos = event->globalPosition().toPoint();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_annotTool == AnnotationTool::Eraser) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);
        for (const auto& item : m_pageItems) {
            if (!item.rect.contains(contentPos) || item.pageIndex >= m_doc.pageSizesPts.size()) continue;
            const double baseFactor = item.zoom * (96.0 / 72.0);
            const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
            const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                                pageH - ((contentPos.y() - item.rect.top()) / baseFactor));
            m_erasing = true;
            m_drawPageIndex = item.pageIndex;
            eraseAtPdfPoint(item.pageIndex, pdfPt);
            event->accept();
            return;
        }
    }

    if (event->button() == Qt::LeftButton) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);

        // First: allow moving an existing StickyNote / FreeText WITHOUT switching mode!
        if ((m_annotTool == AnnotationTool::None ||
             m_annotTool == AnnotationTool::FreeText ||
             m_annotTool == AnnotationTool::StickyNote) &&
            !m_pendingAnnotations.isEmpty()) {
            for (const auto& item : m_pageItems) {
                if (!item.rect.contains(contentPos) || item.pageIndex >= m_doc.pageSizesPts.size()) {
                    continue;
                }
                const double baseFactor = item.zoom * (96.0 / 72.0);
                const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
                const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                                    pageH - ((contentPos.y() - item.rect.top()) / baseFactor));
                for (int i = static_cast<int>(m_pendingAnnotations.size()) - 1; i >= 0; --i) {
                    const auto& a = m_pendingAnnotations[i];
                    if (a.pageIndex == item.pageIndex &&
                        (a.type == AnnotationType::StickyNote || a.type == AnnotationType::FreeText) &&
                        a.rect.adjusted(-4, -4, 4, 4).contains(pdfPt)) {
                        m_draggingAnnot = true;
                        m_dragAnnotIndex = i;
                        m_dragOrigRect = a.rect;
                        m_dragStartPdfOffset = pdfPt - a.rect.topLeft();
                        viewport()->setCursor(Qt::SizeAllCursor);
                        event->accept();
                        return;
                    }
                }
                break;
            }
        }

        const bool isTextMarkupTool = (m_annotTool == AnnotationTool::None ||
                                       m_annotTool == AnnotationTool::Highlight ||
                                       m_annotTool == AnnotationTool::Underline ||
                                       m_annotTool == AnnotationTool::Strikethrough);

        // Try real PDFium text selection first (PDFgear-style crisp I-beam selection!)
        if (isTextMarkupTool && m_doc.docId != 0) {
            for (const auto& item : m_pageItems) {
                if (!item.rect.contains(contentPos) || item.pageIndex >= m_doc.pageSizesPts.size()) {
                    continue;
                }
                const double baseFactor = item.zoom * (96.0 / 72.0);
                const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
                const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                                    pageH - ((contentPos.y() - item.rect.top()) / baseFactor));
                const int charIdx = m_docManager->renderEngine()->charIndexAtPos(
                    m_doc.docId, item.pageIndex, pdfPt, 8.0);
                if (charIdx >= 0) {
                    m_selectingText = true;
                    m_selPageIndex = item.pageIndex;
                    m_selAnchorChar = charIdx;
                    m_activeSelection = TextSelectionInfo{};
                    viewport()->update();
                    event->accept();
                    return;
                }
                break;
            }
        }

        // Clear any old text selection when clicking outside text
        if (!m_activeSelection.quadRects.isEmpty()) {
            m_activeSelection = TextSelectionInfo{};
            viewport()->update();
        }
    }

    if (event->button() == Qt::LeftButton && m_annotTool != AnnotationTool::None) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);
        for (const auto& item : m_pageItems) {
            if (!item.rect.contains(contentPos) || item.pageIndex >= m_doc.pageSizesPts.size()) {
                continue;
            }
            const double baseFactor = item.zoom * (96.0 / 72.0);
            const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
            const double pdfX = (contentPos.x() - item.rect.left()) / baseFactor;
            const double pdfY = pageH - ((contentPos.y() - item.rect.top()) / baseFactor);
            const QPointF pdfPt(pdfX, pdfY);

            if (m_annotTool == AnnotationTool::StickyNote) {
                bool ok = false;
                const QString text = QInputDialog::getMultiLineText(
                    this, "Add Sticky Note", "Note text:", QString(), &ok);
                if (ok && !text.trimmed().isEmpty()) {
                    PdfAnnotation ann;
                    ann.id = QString("pdfstudio_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
                    ann.pageIndex = item.pageIndex;
                    ann.type = AnnotationType::StickyNote;
                    ann.rect = QRectF(pdfPt.x(), std::max(0.0, pdfPt.y() - 22.0), 22.0, 22.0);
                    ann.color = m_annotColor.isValid() ? m_annotColor : QColor("#FBBF24");
                    ann.opacity = 1.0;
                    ann.contents = text.trimmed();
                    emit annotationCreated(ann);
                }
                event->accept();
                return;
            }
            if (m_annotTool == AnnotationTool::FreeText) {
                const ThemePalette p = ThemeService::paletteFor(m_theme);
                QDialog dlg(this);
                dlg.setWindowTitle("Add Text Box");
                dlg.setMinimumWidth(360);
                dlg.setStyleSheet(QString("QDialog { background: %1; }").arg(p.surfaceBg.name()));
                auto* dl = new QVBoxLayout(&dlg);
                dl->setContentsMargins(16, 14, 16, 14);
                dl->setSpacing(10);

                // Style bar: size, B, I, U, align, color
                auto* bar = new QHBoxLayout();
                bar->setSpacing(6);
                auto* sizeSpin = new QSpinBox(&dlg);
                sizeSpin->setRange(8, 48);
                sizeSpin->setValue(12);
                sizeSpin->setSuffix(" pt");
                sizeSpin->setFixedWidth(74);
                bar->addWidget(sizeSpin);

                auto makeToggle = [&](const QString& txt, const QString& tip) {
                    auto* b = new QPushButton(txt, &dlg);
                    b->setObjectName("IconButton");
                    b->setCheckable(true);
                    b->setFixedSize(28, 28);
                    b->setToolTip(tip);
                    b->setCursor(Qt::PointingHandCursor);
                    return b;
                };
                auto* boldBtn = makeToggle("B", "Bold");
                boldBtn->setStyleSheet("font-weight: 700;");
                auto* italicBtn = makeToggle("I", "Italic");
                italicBtn->setStyleSheet("font-style: italic;");
                auto* ulBtn = makeToggle("U", "Underline");
                ulBtn->setStyleSheet("text-decoration: underline;");
                bar->addWidget(boldBtn);
                bar->addWidget(italicBtn);
                bar->addWidget(ulBtn);

                auto* alignL = makeToggle("L", "Align Left");
                auto* alignC = makeToggle("C", "Align Center");
                auto* alignR = makeToggle("R", "Align Right");
                alignL->setChecked(true);
                connect(alignL, &QPushButton::clicked, &dlg, [&] { alignL->setChecked(true); alignC->setChecked(false); alignR->setChecked(false); });
                connect(alignC, &QPushButton::clicked, &dlg, [&] { alignL->setChecked(false); alignC->setChecked(true); alignR->setChecked(false); });
                connect(alignR, &QPushButton::clicked, &dlg, [&] { alignL->setChecked(false); alignC->setChecked(false); alignR->setChecked(true); });
                bar->addWidget(alignL);
                bar->addWidget(alignC);
                bar->addWidget(alignR);

                QColor chosenColor = (m_annotColor == QColor("#FFE066")) ? QColor("#111827") : m_annotColor;
                auto* colBtn = new QPushButton(&dlg);
                colBtn->setFixedSize(24, 24);
                colBtn->setCursor(Qt::PointingHandCursor);
                colBtn->setToolTip("Text color");
                auto refreshCol = [&] {
                    colBtn->setStyleSheet(QString("QPushButton { background: %1; border-radius: 12px; border: 1.5px solid %2; }")
                                              .arg(chosenColor.name(), p.border.name()));
                };
                refreshCol();
                connect(colBtn, &QPushButton::clicked, &dlg, [&] {
                    const QColor c = QColorDialog::getColor(chosenColor, &dlg, "Text Color");
                    if (c.isValid()) { chosenColor = c; refreshCol(); }
                });
                bar->addStretch(1);
                bar->addWidget(colBtn);
                dl->addLayout(bar);

                auto* editor = new QPlainTextEdit(&dlg);
                editor->setPlaceholderText("Type text…");
                editor->setMinimumHeight(88);
                dl->addWidget(editor);

                auto* btnRow = new QHBoxLayout();
                btnRow->addStretch(1);
                auto* cancelBtn = new QPushButton("Cancel", &dlg);
                cancelBtn->setObjectName("SecondaryButton");
                auto* okBtn = new QPushButton("Add Text", &dlg);
                okBtn->setObjectName("PrimaryButton");
                okBtn->setDefault(true);
                btnRow->addWidget(cancelBtn);
                btnRow->addWidget(okBtn);
                dl->addLayout(btnRow);
                connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
                connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
                editor->setFocus();

                if (dlg.exec() == QDialog::Accepted && !editor->toPlainText().trimmed().isEmpty()) {
                    const QString trimmed = editor->toPlainText().trimmed();
                    const double fs = sizeSpin->value();
                    QFont f;
                    f.setPointSizeF(fs);
                    f.setBold(boldBtn->isChecked());
                    f.setItalic(italicBtn->isChecked());
                    f.setUnderline(ulBtn->isChecked());
                    const QFontMetricsF fm(f);
                    const QStringList lines = trimmed.split('\n');
                    double maxLineW = 40.0;
                    for (const QString& ln : lines) {
                        maxLineW = std::max(maxLineW, fm.horizontalAdvance(ln));
                    }
                    const double pageW = m_doc.pageSizesPts[item.pageIndex].width();
                    const double boxW = std::min(pageW - 12.0, maxLineW + 14.0);
                    const double boxH = std::max(fs + 10.0, lines.size() * (fm.height() + 2.0) + 6.0);
                    const double x = std::clamp(pdfPt.x(), 4.0, std::max(4.0, pageW - boxW - 4.0));

                    PdfAnnotation ann;
                    ann.id = QString("pdfstudio_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
                    ann.pageIndex = item.pageIndex;
                    ann.type = AnnotationType::FreeText;
                    ann.rect = QRectF(x, std::max(0.0, pdfPt.y() - boxH), boxW, boxH);
                    ann.color = chosenColor;
                    ann.fontSize = fs;
                    ann.bold = boldBtn->isChecked();
                    ann.italic = italicBtn->isChecked();
                    ann.underline = ulBtn->isChecked();
                    ann.textAlign = alignC->isChecked() ? 1 : (alignR->isChecked() ? 2 : 0);
                    ann.opacity = 1.0;
                    ann.contents = trimmed;
                    emit annotationCreated(ann);
                }
                event->accept();
                return;
            }

            m_drawingAnnot = true;
            m_drawPageIndex = item.pageIndex;
            m_drawStartPdf = pdfPt;
            m_drawCurPdf = pdfPt;
            m_drawInkPts = {pdfPt};
            event->accept();
            return;
        }
    }

    if (event->button() == Qt::LeftButton && m_annotTool == AnnotationTool::None && scrollable) {
        QAbstractScrollArea::mousePressEvent(event);
        return;
    }
    QAbstractScrollArea::mousePressEvent(event);
}

void PdfViewport::mouseMoveEvent(QMouseEvent* event) {
    if (m_erasing) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);
        for (const auto& item : m_pageItems) {
            if (item.pageIndex != m_drawPageIndex || item.pageIndex >= m_doc.pageSizesPts.size()) continue;
            const double baseFactor = item.zoom * (96.0 / 72.0);
            const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
            const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                                pageH - ((contentPos.y() - item.rect.top()) / baseFactor));
            eraseAtPdfPoint(item.pageIndex, pdfPt);
            event->accept();
            return;
        }
    }

    if (m_draggingAnnot && m_dragAnnotIndex >= 0 && m_dragAnnotIndex < m_pendingAnnotations.size()) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);
        auto& ann = m_pendingAnnotations[m_dragAnnotIndex];
        for (const auto& item : m_pageItems) {
            if (item.pageIndex != ann.pageIndex || item.pageIndex >= m_doc.pageSizesPts.size()) {
                continue;
            }
            const double baseFactor = item.zoom * (96.0 / 72.0);
            const QSizeF sz = m_doc.pageSizesPts[item.pageIndex];
            const double pdfX = (contentPos.x() - item.rect.left()) / baseFactor;
            const double pdfY = sz.height() - ((contentPos.y() - item.rect.top()) / baseFactor);
            const double newX = std::clamp(pdfX - m_dragStartPdfOffset.x(), 0.0, std::max(0.0, sz.width() - ann.rect.width()));
            const double newY = std::clamp(pdfY - m_dragStartPdfOffset.y(), 0.0, std::max(0.0, sz.height() - ann.rect.height()));
            ann.rect.moveTo(newX, newY);
            viewport()->update();
            event->accept();
            return;
        }
    }

    if (m_selectingText && m_doc.docId != 0) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);
        for (const auto& item : m_pageItems) {
            if (item.pageIndex != m_selPageIndex || item.pageIndex >= m_doc.pageSizesPts.size()) {
                continue;
            }
            const double baseFactor = item.zoom * (96.0 / 72.0);
            const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
            const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                                pageH - ((contentPos.y() - item.rect.top()) / baseFactor));
            const int curIdx = m_docManager->renderEngine()->charIndexAtPos(
                m_doc.docId, item.pageIndex, pdfPt, 14.0);
            if (curIdx >= 0) {
                m_activeSelection = m_docManager->renderEngine()->getTextSelection(
                    m_doc.docId, item.pageIndex, m_selAnchorChar, curIdx);
                viewport()->update();
            }
            event->accept();
            return;
        }
    }

    if (m_drawingAnnot) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);
        for (const auto& item : m_pageItems) {
            if (item.pageIndex != m_drawPageIndex || item.pageIndex >= m_doc.pageSizesPts.size()) {
                continue;
            }
            const double baseFactor = item.zoom * (96.0 / 72.0);
            const QSizeF sz = m_doc.pageSizesPts[item.pageIndex];
            const double pdfX = std::clamp((contentPos.x() - item.rect.left()) / baseFactor, 0.0, sz.width());
            const double pdfY = std::clamp(sz.height() - ((contentPos.y() - item.rect.top()) / baseFactor), 0.0, sz.height());
            m_drawCurPdf = QPointF(pdfX, pdfY);
            if (m_annotTool == AnnotationTool::Ink) {
                if (m_drawInkPts.isEmpty() ||
                    QLineF(m_drawInkPts.last(), m_drawCurPdf).length() >= 1.8) {
                    m_drawInkPts.append(m_drawCurPdf);
                }
            }
            viewport()->update();
            event->accept();
            return;
        }
    }

    if (m_panning) {
        const QPoint cur = event->globalPosition().toPoint();
        const QPoint delta = cur - m_lastPanPos;
        m_lastPanPos = cur;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }

    // Dynamic hover cursor: move cursor over StickyNote/FreeText (+ note tooltip), I-beam over text
    if (m_annotTool == AnnotationTool::None && m_doc.docId != 0 && event->buttons() == Qt::NoButton) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);
        bool overMovable = false;
        bool overLink = false;
        bool overText = false;
        for (const auto& item : m_pageItems) {
            if (!item.rect.contains(contentPos) || item.pageIndex >= m_doc.pageSizesPts.size()) {
                continue;
            }
            const double baseFactor = item.zoom * (96.0 / 72.0);
            const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
            const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                                pageH - ((contentPos.y() - item.rect.top()) / baseFactor));

            for (int i = static_cast<int>(m_pendingAnnotations.size()) - 1; i >= 0; --i) {
                const auto& a = m_pendingAnnotations[i];
                if (a.pageIndex == item.pageIndex &&
                    (a.type == AnnotationType::StickyNote || a.type == AnnotationType::FreeText) &&
                    a.rect.adjusted(-4, -4, 4, 4).contains(pdfPt)) {
                    overMovable = true;
                    if (a.type == AnnotationType::StickyNote && !a.contents.isEmpty()) {
                        QToolTip::showText(event->globalPosition().toPoint(), a.contents, viewport());
                    }
                    break;
                }
            }
            if (!overMovable) {
                if (const PdfLinkInfo* lnk = linkAtPdfPoint(item.pageIndex, pdfPt)) {
                    overLink = true;
                    const QString tip = (lnk->kind == PdfLinkKind::Uri)
                        ? QString("Open link: %1").arg(lnk->uri)
                        : QString("Go to page %1").arg(lnk->targetPageIndex + 1);
                    QToolTip::showText(event->globalPosition().toPoint(), tip, viewport());
                } else {
                    QToolTip::hideText();
                    overText = m_docManager->renderEngine()->charIndexAtPos(
                                   m_doc.docId, item.pageIndex, pdfPt, 5.0) >= 0;
                }
            }
            break;
        }
        const bool ctrlHeld = (event->modifiers() & Qt::ControlModifier) != 0;
        const bool scrollable = horizontalScrollBar()->maximum() > 0 ||
                                verticalScrollBar()->maximum() > 0;
        if (ctrlHeld && scrollable) {
            viewport()->setCursor(Qt::OpenHandCursor);
        } else if (overMovable) {
            viewport()->setCursor(Qt::SizeAllCursor);
        } else if (overLink) {
            viewport()->setCursor(Qt::PointingHandCursor);
        } else if (overText) {
            viewport()->setCursor(Qt::IBeamCursor);
        } else {
            viewport()->setCursor(Qt::ArrowCursor);
        }
    }

    QAbstractScrollArea::mouseMoveEvent(event);
}

void PdfViewport::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && m_erasing) {
        m_erasing = false;
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_draggingAnnot) {
        m_draggingAnnot = false;
        if (m_dragAnnotIndex >= 0 && m_dragAnnotIndex < m_pendingAnnotations.size()) {
            const auto updated = m_pendingAnnotations[m_dragAnnotIndex];
            if (updated.rect != m_dragOrigRect) {
                emit annotationUpdated(updated);
            }
        }
        m_dragAnnotIndex = -1;
        setAnnotationTool(m_annotTool);
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_selectingText) {
        m_selectingText = false;
        const bool isPlainClick = (event->pos() - m_pressPos).manhattanLength() <= 5;
        if (isPlainClick && m_annotTool == AnnotationTool::None && !(event->modifiers() & Qt::ControlModifier)) {
            const int sx = horizontalScrollBar()->value();
            const int sy = verticalScrollBar()->value();
            const QPointF contentPos = event->position() + QPointF(sx, sy);
            for (const auto& item : m_pageItems) {
                if (!item.rect.contains(contentPos) || item.pageIndex >= m_doc.pageSizesPts.size()) continue;
                const double baseFactor = item.zoom * (96.0 / 72.0);
                const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
                const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                                    pageH - ((contentPos.y() - item.rect.top()) / baseFactor));
                if (const PdfLinkInfo* lnk = linkAtPdfPoint(item.pageIndex, pdfPt)) {
                    m_activeSelection = TextSelectionInfo{};
                    viewport()->update();
                    if (lnk->kind == PdfLinkKind::Uri && !lnk->uri.trimmed().isEmpty()) {
                        QDesktopServices::openUrl(QUrl(lnk->uri.trimmed()));
                    } else if (lnk->kind == PdfLinkKind::InternalPage && lnk->targetPageIndex >= 0) {
                        goToPage(lnk->targetPageIndex);
                    }
                    event->accept();
                    return;
                }
                break;
            }
        }
        if (!m_activeSelection.quadRects.isEmpty() && m_activeSelection.charCount >= 1) {
            auto makeMarkupFromSelection = [this](AnnotationType type, const QColor& col) {
                PdfAnnotation ann;
                ann.id = QString("pdfstudio_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
                ann.pageIndex = m_activeSelection.pageIndex;
                ann.type = type;
                ann.quadRects = m_activeSelection.quadRects;
                ann.color = col;
                ann.borderWidth = 1.6;
                ann.opacity = (type == AnnotationType::Highlight) ? 0.50 : 1.0;
                ann.contents = m_activeSelection.text.simplified().left(80);
                emit annotationCreated(ann);
            };

            if (m_annotTool == AnnotationTool::Highlight) {
                makeMarkupFromSelection(AnnotationType::Highlight, m_annotColor);
                m_activeSelection = TextSelectionInfo{};
                viewport()->update();
            } else if (m_annotTool == AnnotationTool::Underline) {
                makeMarkupFromSelection(AnnotationType::Underline, m_annotColor);
                m_activeSelection = TextSelectionInfo{};
                viewport()->update();
            } else if (m_annotTool == AnnotationTool::Strikethrough) {
                makeMarkupFromSelection(AnnotationType::Strikethrough, m_annotColor);
                m_activeSelection = TextSelectionInfo{};
                viewport()->update();
            } else {
                showSelectionMenu(viewport()->mapToGlobal(event->pos() + QPoint(8, 10)));
            }
        }
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_drawingAnnot) {
        m_drawingAnnot = false;
        const QRectF dragRect = QRectF(m_drawStartPdf, m_drawCurPdf).normalized();
        PdfAnnotation ann;
        ann.id = QString("pdfstudio_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(12));
        ann.pageIndex = m_drawPageIndex;
        ann.color = m_annotColor;
        ann.borderWidth = m_annotStrokeWidth;
        ann.opacity = (m_annotTool == AnnotationTool::Highlight) ? 0.38 : 1.0;

        bool valid = false;
        switch (m_annotTool) {
        case AnnotationTool::Highlight:
            ann.type = AnnotationType::Highlight;
            if (dragRect.width() > 3.0 && dragRect.height() > 2.0) {
                ann.quadRects = {dragRect};
                ann.rect = dragRect;
                valid = true;
            }
            break;
        case AnnotationTool::Underline:
            ann.type = AnnotationType::Underline;
            if (dragRect.width() > 3.0) {
                ann.quadRects = {QRectF(dragRect.left(), dragRect.top(), dragRect.width(), std::max(2.0, dragRect.height()))};
                ann.rect = ann.quadRects.first();
                valid = true;
            }
            break;
        case AnnotationTool::Strikethrough:
            ann.type = AnnotationType::Strikethrough;
            if (dragRect.width() > 3.0) {
                ann.quadRects = {QRectF(dragRect.left(), dragRect.top(), dragRect.width(), std::max(2.0, dragRect.height()))};
                ann.rect = ann.quadRects.first();
                valid = true;
            }
            break;
        case AnnotationTool::Rectangle:
            ann.type = AnnotationType::Rectangle;
            if (dragRect.width() > 3.0 && dragRect.height() > 3.0) {
                ann.rect = dragRect;
                valid = true;
            }
            break;
        case AnnotationTool::Ellipse:
            ann.type = AnnotationType::Ellipse;
            if (dragRect.width() > 3.0 && dragRect.height() > 3.0) {
                ann.rect = dragRect;
                valid = true;
            }
            break;
        case AnnotationTool::Line:
            ann.type = AnnotationType::Line;
            if (QLineF(m_drawStartPdf, m_drawCurPdf).length() > 3.0) {
                ann.lineStart = m_drawStartPdf;
                ann.lineEnd = m_drawCurPdf;
                valid = true;
            }
            break;
        case AnnotationTool::Ink:
            ann.type = AnnotationType::Ink;
            if (m_drawInkPts.size() >= 2) {
                ann.inkPaths = {m_drawInkPts};
                valid = true;
            }
            break;
        default:
            break;
        }
        m_drawInkPts.clear();
        if (valid) {
            emit annotationCreated(ann);
        }
        viewport()->update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && m_panning) {
        m_panning = false;
        const bool ctrlHeld = (event->modifiers() & Qt::ControlModifier) != 0;
        const bool scrollable = horizontalScrollBar()->maximum() > 0 ||
                                verticalScrollBar()->maximum() > 0;
        viewport()->setCursor((ctrlHeld && scrollable) ? Qt::OpenHandCursor : Qt::ArrowCursor);
        event->accept();
        return;
    }

    // Handle plain left-click on PDF /Link annotations that have no selectable text beneath them
    if (event->button() == Qt::LeftButton &&
        m_annotTool == AnnotationTool::None &&
        !(event->modifiers() & Qt::ControlModifier) &&
        (event->pos() - m_pressPos).manhattanLength() <= 5 &&
        !m_links.isEmpty()) {
        const int sx = horizontalScrollBar()->value();
        const int sy = verticalScrollBar()->value();
        const QPointF contentPos = event->position() + QPointF(sx, sy);
        for (const auto& item : m_pageItems) {
            if (!item.rect.contains(contentPos) || item.pageIndex >= m_doc.pageSizesPts.size()) continue;
            const double baseFactor = item.zoom * (96.0 / 72.0);
            const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
            const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                                pageH - ((contentPos.y() - item.rect.top()) / baseFactor));
            if (const PdfLinkInfo* lnk = linkAtPdfPoint(item.pageIndex, pdfPt)) {
                if (lnk->kind == PdfLinkKind::Uri && !lnk->uri.trimmed().isEmpty()) {
                    QDesktopServices::openUrl(QUrl(lnk->uri.trimmed()));
                } else if (lnk->kind == PdfLinkKind::InternalPage && lnk->targetPageIndex >= 0) {
                    goToPage(lnk->targetPageIndex);
                }
                event->accept();
                return;
            }
            break;
        }
    }

    QAbstractScrollArea::mouseReleaseEvent(event);
}

void PdfViewport::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton || m_doc.docId == 0) {
        QAbstractScrollArea::mouseDoubleClickEvent(event);
        return;
    }

    const int sx = horizontalScrollBar()->value();
    const int sy = verticalScrollBar()->value();
    const QPointF contentPos = event->position() + QPointF(sx, sy);

    for (const auto& item : m_pageItems) {
        if (!item.rect.contains(contentPos) || item.pageIndex >= m_doc.pageSizesPts.size()) {
            continue;
        }
        const double baseFactor = item.zoom * (96.0 / 72.0);
        const double pageH = m_doc.pageSizesPts[item.pageIndex].height();
        const QPointF pdfPt((contentPos.x() - item.rect.left()) / baseFactor,
                            pageH - ((contentPos.y() - item.rect.top()) / baseFactor));

        // 1. Double-clicking a StickyNote or FreeText edits its text & style in-place!
        for (int i = static_cast<int>(m_pendingAnnotations.size()) - 1; i >= 0; --i) {
            auto a = m_pendingAnnotations[i];
            if (a.pageIndex == item.pageIndex &&
                (a.type == AnnotationType::StickyNote || a.type == AnnotationType::FreeText) &&
                a.rect.adjusted(-4, -4, 4, 4).contains(pdfPt)) {
                if (a.type == AnnotationType::StickyNote) {
                    bool ok = false;
                    const QString updatedText = QInputDialog::getMultiLineText(
                        this, "Edit Sticky Note", "Text:", a.contents, &ok);
                    if (ok) {
                        const QString trimmed = updatedText.trimmed();
                        if (trimmed.isEmpty()) {
                            const QString id = a.id;
                            m_pendingAnnotations.removeAt(i);
                            emit deleteAnnotationRequested(id);
                            viewport()->update();
                        } else {
                            a.contents = trimmed;
                            m_pendingAnnotations[i] = a;
                            emit annotationUpdated(a);
                            viewport()->update();
                        }
                    }
                } else {
                    const ThemePalette p = ThemeService::paletteFor(m_theme);
                    QDialog dlg(this);
                    dlg.setWindowTitle("Edit Text Box");
                    dlg.setMinimumWidth(360);
                    dlg.setStyleSheet(QString("QDialog { background: %1; }").arg(p.surfaceBg.name()));
                    auto* dl = new QVBoxLayout(&dlg);
                    dl->setContentsMargins(16, 14, 16, 14);
                    dl->setSpacing(10);

                    auto* bar = new QHBoxLayout();
                    bar->setSpacing(6);
                    auto* sizeSpin = new QSpinBox(&dlg);
                    sizeSpin->setRange(8, 48);
                    sizeSpin->setValue(qRound(a.fontSize));
                    sizeSpin->setSuffix(" pt");
                    sizeSpin->setFixedWidth(74);
                    bar->addWidget(sizeSpin);

                    auto makeToggle = [&](const QString& txt, const QString& tip, bool checked) {
                        auto* b = new QPushButton(txt, &dlg);
                        b->setObjectName("IconButton");
                        b->setCheckable(true);
                        b->setChecked(checked);
                        b->setFixedSize(28, 28);
                        b->setToolTip(tip);
                        b->setCursor(Qt::PointingHandCursor);
                        return b;
                    };
                    auto* boldBtn = makeToggle("B", "Bold", a.bold);
                    boldBtn->setStyleSheet("font-weight: 700;");
                    auto* italicBtn = makeToggle("I", "Italic", a.italic);
                    italicBtn->setStyleSheet("font-style: italic;");
                    auto* ulBtn = makeToggle("U", "Underline", a.underline);
                    ulBtn->setStyleSheet("text-decoration: underline;");
                    bar->addWidget(boldBtn);
                    bar->addWidget(italicBtn);
                    bar->addWidget(ulBtn);

                    auto* alignL = makeToggle("L", "Align Left", a.textAlign == 0);
                    auto* alignC = makeToggle("C", "Align Center", a.textAlign == 1);
                    auto* alignR = makeToggle("R", "Align Right", a.textAlign == 2);
                    connect(alignL, &QPushButton::clicked, &dlg, [&] { alignL->setChecked(true); alignC->setChecked(false); alignR->setChecked(false); });
                    connect(alignC, &QPushButton::clicked, &dlg, [&] { alignL->setChecked(false); alignC->setChecked(true); alignR->setChecked(false); });
                    connect(alignR, &QPushButton::clicked, &dlg, [&] { alignL->setChecked(false); alignC->setChecked(false); alignR->setChecked(true); });
                    bar->addWidget(alignL);
                    bar->addWidget(alignC);
                    bar->addWidget(alignR);

                    QColor chosenColor = a.color;
                    auto* colBtn = new QPushButton(&dlg);
                    colBtn->setFixedSize(24, 24);
                    colBtn->setCursor(Qt::PointingHandCursor);
                    colBtn->setToolTip("Text color");
                    auto refreshCol = [&] {
                        colBtn->setStyleSheet(QString("QPushButton { background: %1; border-radius: 12px; border: 1.5px solid %2; }")
                                                  .arg(chosenColor.name(), p.border.name()));
                    };
                    refreshCol();
                    connect(colBtn, &QPushButton::clicked, &dlg, [&] {
                        const QColor c = QColorDialog::getColor(chosenColor, &dlg, "Text Color");
                        if (c.isValid()) { chosenColor = c; refreshCol(); }
                    });
                    bar->addStretch(1);
                    bar->addWidget(colBtn);
                    dl->addLayout(bar);

                    auto* editor = new QPlainTextEdit(&dlg);
                    editor->setPlainText(a.contents);
                    editor->setMinimumHeight(88);
                    dl->addWidget(editor);

                    auto* btnRow = new QHBoxLayout();
                    auto* delBtn = new QPushButton("Delete", &dlg);
                    delBtn->setStyleSheet("QPushButton { background: transparent; color: #DC2626; border: 1px solid rgba(220,38,38,0.45); border-radius: 7px; padding: 5px 12px; font-weight: 600; }"
                                          "QPushButton:hover { background: rgba(220,38,38,0.14); }");
                    delBtn->setCursor(Qt::PointingHandCursor);
                    btnRow->addWidget(delBtn);
                    btnRow->addStretch(1);
                    auto* cancelBtn = new QPushButton("Cancel", &dlg);
                    cancelBtn->setObjectName("SecondaryButton");
                    auto* okBtn = new QPushButton("Save", &dlg);
                    okBtn->setObjectName("PrimaryButton");
                    okBtn->setDefault(true);
                    btnRow->addWidget(cancelBtn);
                    btnRow->addWidget(okBtn);
                    dl->addLayout(btnRow);
                    bool deleteRequested = false;
                    connect(delBtn, &QPushButton::clicked, &dlg, [&] { deleteRequested = true; dlg.reject(); });
                    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
                    connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
                    editor->setFocus();

                    const int dlgCode = dlg.exec();
                    if (deleteRequested || (dlgCode == QDialog::Accepted && editor->toPlainText().trimmed().isEmpty())) {
                        const QString id = a.id;
                        m_pendingAnnotations.removeAt(i);
                        emit deleteAnnotationRequested(id);
                        viewport()->update();
                    } else if (dlgCode == QDialog::Accepted) {
                        const QString trimmed = editor->toPlainText().trimmed();
                        const double fs = sizeSpin->value();
                        QFont f;
                        f.setPointSizeF(fs);
                        f.setBold(boldBtn->isChecked());
                        f.setItalic(italicBtn->isChecked());
                        f.setUnderline(ulBtn->isChecked());
                        const QFontMetricsF fm(f);
                        const QStringList lines = trimmed.split('\n');
                        double maxLineW = 40.0;
                        for (const QString& ln : lines) {
                            maxLineW = std::max(maxLineW, fm.horizontalAdvance(ln));
                        }
                        const double pageW = m_doc.pageSizesPts[item.pageIndex].width();
                        const double boxW = std::min(pageW - 12.0, maxLineW + 14.0);
                        const double boxH = std::max(fs + 10.0, lines.size() * (fm.height() + 2.0) + 6.0);
                        const double x = std::clamp(a.rect.left(), 4.0, std::max(4.0, pageW - boxW - 4.0));
                        a.rect = QRectF(x, a.rect.top(), boxW, boxH);
                        a.contents = trimmed;
                        a.color = chosenColor;
                        a.fontSize = fs;
                        a.bold = boldBtn->isChecked();
                        a.italic = italicBtn->isChecked();
                        a.underline = ulBtn->isChecked();
                        a.textAlign = alignC->isChecked() ? 1 : (alignR->isChecked() ? 2 : 0);
                        m_pendingAnnotations[i] = a;
                        emit annotationUpdated(a);
                        viewport()->update();
                    }
                }
                event->accept();
                return;
            }
        }

        // 2. Double-clicking a word selects the entire word & opens floating menu!
        if (m_annotTool == AnnotationTool::None ||
            m_annotTool == AnnotationTool::Highlight ||
            m_annotTool == AnnotationTool::Underline ||
            m_annotTool == AnnotationTool::Strikethrough) {
            const int charIdx = m_docManager->renderEngine()->charIndexAtPos(
                m_doc.docId, item.pageIndex, pdfPt, 8.0);
            if (charIdx >= 0) {
                const auto textRes = m_docManager->renderEngine()->extractPageText(m_doc.docId, item.pageIndex);
                if (textRes.isOk() && !textRes.value().isEmpty()) {
                    const QString& pageText = textRes.value();
                    auto isWordChar = [](QChar ch) {
                        return ch.isLetterOrNumber() || ch == '_' || ch == '-' || ch == '\'';
                    };
                    const int len = static_cast<int>(pageText.size());
                    if (charIdx < len) {
                        int ws = charIdx;
                        int we = charIdx;
                        while (ws > 0 && isWordChar(pageText[ws - 1])) --ws;
                        while (we + 1 < len && isWordChar(pageText[we + 1])) ++we;
                        m_activeSelection = m_docManager->renderEngine()->getTextSelection(
                            m_doc.docId, item.pageIndex, ws, we);
                        viewport()->update();
                        showSelectionMenu(viewport()->mapToGlobal(event->pos() + QPoint(8, 10)));
                        event->accept();
                        return;
                    }
                }
            }
        }
        break;
    }

    QAbstractScrollArea::mouseDoubleClickEvent(event);
}

} // namespace pdfstudio
