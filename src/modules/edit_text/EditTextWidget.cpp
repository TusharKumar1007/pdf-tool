#include "modules/edit_text/EditTextWidget.hpp"
#include "ui/Icons.hpp"

#include <QApplication>
#include <QColorDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QListView>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QRegularExpression>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <cmath>

namespace pdfstudio {

namespace {

QRectF ocrWordToPdfRect(const OcrWord& w, int imgW, int imgH, const QSizeF& pagePts) {
    if (imgW <= 0 || imgH <= 0 || pagePts.width() <= 0 || pagePts.height() <= 0) return {};
    const double sx = pagePts.width() / static_cast<double>(imgW);
    const double sy = pagePts.height() / static_cast<double>(imgH);
    const double left = w.rectPx.left() * sx;
    const double width = w.rectPx.width() * sx;
    const double height = w.rectPx.height() * sy;
    const double bottom = pagePts.height() - (w.rectPx.bottom() * sy);
    return QRectF(left, bottom, width, height);
}

QRectF findEnclosingLinePdfRect(const CachedScanPage& cache, const OcrWord& w, const QSizeF& pagePts) {
    const QPointF center = w.rectPx.center();
    for (const auto& line : cache.ocr.lines) {
        if (line.rectPx.adjusted(-3, -3, 3, 3).contains(center) &&
            cache.ocr.imageWidth > 0 && cache.ocr.imageHeight > 0) {
            const double sx = pagePts.width() / static_cast<double>(cache.ocr.imageWidth);
            const double sy = pagePts.height() / static_cast<double>(cache.ocr.imageHeight);
            const double left = line.rectPx.left() * sx;
            const double width = line.rectPx.width() * sx;
            const double height = line.rectPx.height() * sy;
            const double bottom = pagePts.height() - (line.rectPx.bottom() * sy);
            return QRectF(left, bottom, width, height);
        }
    }
    return {};
}

QRectF paddedPathHitRect(const QRectF& r) {
    // Make thin 0.5pt horizontal/vertical lines effortless to hover and click
    const double padX = (r.width() < 8.0) ? 4.5 : 2.0;
    const double padY = (r.height() < 8.0) ? 4.5 : 2.0;
    return r.adjusted(-padX, -padY, padX, padY);
}

} // namespace

class EditTextCanvas : public QWidget {
public:
    explicit EditTextCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    void setPageState(const QImage& img,
                      const QSizeF& pagePts,
                      const QVector<PdfTextObjectInfo>& objects,
                      const QVector<PdfPathObjectInfo>& paths,
                      const QVector<OcrWord>& ocrWords,
                      const QSize& ocrImgSize,
                      const QVector<PdfTextEditOp>& allEdits,
                      int pageIndex,
                      int zoomPercent,
                      EditorMode mode) {
        m_pageImg = img;
        m_pagePts = (pagePts.width() > 1 && pagePts.height() > 1) ? pagePts : QSizeF(612, 792);
        m_objects = objects;
        m_paths = paths;
        m_ocrWords = ocrWords;
        m_ocrImgSize = ocrImgSize;
        m_edits = allEdits;
        m_pageIndex = pageIndex;
        m_mode = mode;
        m_zoom = std::clamp(zoomPercent, 50, 250) / 100.0;
        const QSize target(
            std::max(100, qRound(m_pagePts.width() * (96.0 / 72.0) * m_zoom)),
            std::max(100, qRound(m_pagePts.height() * (96.0 / 72.0) * m_zoom)));
        setFixedSize(target);
        update();
    }

    void setSelection(int objIdx, int pathIdx, int scanWordIdx, int addEditIdx) {
        m_selObjIdx = objIdx;
        m_selPathIdx = pathIdx;
        m_selScanWordIdx = scanWordIdx;
        m_selAddIdx = addEditIdx;
        update();
    }

    void setBlockBox(const QRectF& pdfRect, int count) {
        m_blockBoxPdf = pdfRect;
        m_blockCount = count;
        update();
    }

    std::function<void(int objIdx, int pathIdx, int scanWordIdx, int addEditIdx)> onSelect;
    std::function<void(int objIdx, int pathIdx, int addEditIdx, double newOriginX, double newOriginY)> onMoved;
    std::function<int(int scanWordIdx, double newOriginX, double newOriginY)> onPromoteScanWordDrag;
    std::function<void(const QRectF& marqueePdf)> onBlockMarqueeFinished;
    std::function<void(double dx, double dy, bool firstStep)> onBlockDragged;

protected:
    double pxPerPt() const {
        return (m_pagePts.width() > 0) ? (width() / m_pagePts.width()) : 1.0;
    }

    QRectF pdfToScreen(const QRectF& pr) const {
        const double s = pxPerPt();
        // In Qt, QRectF(l, pdfBottom, w, h) stores pdfBottom in .top() and pdfTop in .bottom()
        return QRectF(pr.left() * s,
                      (m_pagePts.height() - pr.bottom()) * s,
                      pr.width() * s,
                      pr.height() * s);
    }

    QPointF screenToPdf(const QPointF& sp) const {
        const double s = pxPerPt();
        return QPointF(sp.x() / s, m_pagePts.height() - (sp.y() / s));
    }

    QRectF wordPdfRect(int idx) const {
        if (idx < 0 || idx >= m_ocrWords.size()) return {};
        return ocrWordToPdfRect(m_ocrWords[idx], m_ocrImgSize.width(), m_ocrImgSize.height(), m_pagePts);
    }

    const PdfTextEditOp* findObjEdit(int objIdx) const {
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            const auto& e = m_edits[i];
            if (e.pageIndex == m_pageIndex &&
                e.kind != TextEditKind::Add &&
                e.kind != TextEditKind::ScanReplace &&
                e.objectIndex == objIdx) {
                return &e;
            }
        }
        return nullptr;
    }

    int hitAddOrScanEdit(const QPointF& pdfPt) const {
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            const auto& e = m_edits[i];
            if (e.pageIndex != m_pageIndex) continue;
            if (e.kind != TextEditKind::Add && e.kind != TextEditKind::ScanReplace) continue;
            QRectF r = e.previewBoundsPdf;
            if (r.isEmpty()) {
                if (e.kind == TextEditKind::ScanReplace && !e.newText.isEmpty()) {
                    const double estW = std::max(24.0, e.newText.size() * e.fontSize * 0.55);
                    r = QRectF(e.originX, e.originY - e.fontSize * 0.25, estW, e.fontSize * 1.25);
                } else if (e.kind == TextEditKind::ScanReplace) {
                    r = e.maskRectPdf;
                } else {
                    r = QRectF(e.originX, e.originY,
                               std::max(40.0, e.newText.size() * e.fontSize * 0.55), e.fontSize * 1.25);
                }
            }
            if (e.kind == TextEditKind::ScanReplace && !e.maskRectPdf.isEmpty()) {
                r = r.united(e.maskRectPdf);
            }
            if (r.adjusted(-3, -3, 3, 3).contains(pdfPt)) return i;
        }
        return -1;
    }

    int hitObject(const QPointF& pdfPt) const {
        for (int i = m_objects.size() - 1; i >= 0; --i) {
            const auto& o = m_objects[i];
            QRectF hitRect = o.boundsPdf;
            if (const auto* ed = findObjEdit(o.objectIndex)) {
                if (ed->kind == TextEditKind::Delete) continue;
                if (ed->kind == TextEditKind::Replace || ed->kind == TextEditKind::Move) {
                    const double estW = std::max(24.0, ed->newText.size() * ed->fontSize * 0.56);
                    hitRect = QRectF(ed->originX, ed->originY - ed->fontSize * 0.25, estW, ed->fontSize * 1.25);
                }
            }
            if (hitRect.adjusted(-2, -2, 2, 2).contains(pdfPt)) {
                return o.objectIndex;
            }
        }
        return -1;
    }

    int hitPath(const QPointF& pdfPt) const {
        // Prefer smaller/thinner shapes first so clicking a line inside a box selects the line
        int bestIdx = -1;
        double bestArea = 1e18;
        for (int i = m_paths.size() - 1; i >= 0; --i) {
            const auto& p = m_paths[i];
            QRectF r = p.boundsPdf;
            if (const auto* ed = findObjEdit(p.objectIndex)) {
                if (ed->kind == TextEditKind::Delete || ed->kind == TextEditKind::PathDelete) continue;
                if (ed->kind == TextEditKind::PathMove) {
                    r.moveTopLeft(QPointF(ed->originX, ed->originY));
                }
            }
            if (paddedPathHitRect(r).contains(pdfPt)) {
                const double area = std::max(1.0, r.width() * std::max(1.0, r.height()));
                if (area < bestArea) {
                    bestArea = area;
                    bestIdx = p.objectIndex;
                }
            }
        }
        return bestIdx;
    }

    int hitScanWord(const QPointF& pdfPt) const {
        for (int i = 0; i < m_ocrWords.size(); ++i) {
            const QRectF r = wordPdfRect(i);
            if (!r.isEmpty() && r.adjusted(-2, -2, 2, 2).contains(pdfPt)) {
                return i;
            }
        }
        return -1;
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF pdfPt = screenToPdf(event->position());
#else
        const QPointF pdfPt = screenToPdf(event->localPos());
#endif

        if (m_mode == EditorMode::BlockSelect) {
            if (m_blockCount > 0 && !m_blockBoxPdf.isEmpty() && m_blockBoxPdf.adjusted(-6, -6, 6, 6).contains(pdfPt)) {
                m_draggingBlock = true;
                m_blockFirstDragStep = true;
                m_dragStartPdf = pdfPt;
                setCursor(Qt::SizeAllCursor);
            } else {
                m_drawingMarquee = true;
                m_marqueeStartPdf = pdfPt;
                m_marqueeEndPdf = pdfPt;
                m_blockBoxPdf = QRectF();
                m_blockCount = 0;
            }
            update();
            return;
        }

        if (m_mode == EditorMode::Shapes) {
            const int hp = hitPath(pdfPt);
            m_selObjIdx = -1;
            m_selPathIdx = hp;
            m_selScanWordIdx = -1;
            m_selAddIdx = -1;
            if (hp >= 0) {
                double ox = 0, oy = 0;
                if (const auto* ed = findObjEdit(hp)) {
                    ox = ed->originX;
                    oy = ed->originY;
                } else {
                    for (const auto& p : m_paths) {
                        if (p.objectIndex == hp) {
                            ox = p.boundsPdf.left();
                            oy = p.boundsPdf.top(); // PDF bottom Y stored in QRectF::top()
                            break;
                        }
                    }
                }
                m_dragging = true;
                m_dragStartPdf = pdfPt;
                m_dragStartOrigin = QPointF(ox, oy);
            }
            if (onSelect) onSelect(-1, m_selPathIdx, -1, -1);
            update();
            return;
        }

        // In Text or ScannedText mode, allow clicking/dragging any added or scan-replaced item first
        const int hitAdd = hitAddOrScanEdit(pdfPt);
        if (hitAdd >= 0) {
            m_selObjIdx = -1;
            m_selPathIdx = -1;
            m_selScanWordIdx = -1;
            m_selAddIdx = hitAdd;
            m_dragging = true;
            m_dragStartPdf = pdfPt;
            m_dragStartOrigin = QPointF(m_edits[hitAdd].originX, m_edits[hitAdd].originY);
            if (onSelect) onSelect(-1, -1, -1, hitAdd);
            update();
            return;
        }

        if (m_mode == EditorMode::ScannedText) {
            // If this spot already has a visible native text object (including a previously saved
            // ScanReplace replacement), select that object directly so editing its color/text
            // replaces it cleanly with zero double-layer overlap.
            const int hitEditedObj = hitObject(pdfPt);
            if (hitEditedObj >= 0) {
                m_selObjIdx = hitEditedObj;
                m_selPathIdx = -1;
                m_selScanWordIdx = -1;
                m_selAddIdx = -1;
                m_dragging = false;
                if (onSelect) onSelect(m_selObjIdx, -1, -1, -1);
                update();
                return;
            }
            const int hw = hitScanWord(pdfPt);
            m_selObjIdx = -1;
            m_selPathIdx = -1;
            m_selScanWordIdx = hw;
            m_selAddIdx = -1;
            m_dragging = (hw >= 0);
            m_dragScanWordIdx = hw;
            if (hw >= 0) {
                const QRectF wr = wordPdfRect(hw);
                m_dragStartPdf = pdfPt;
                m_dragStartOrigin = QPointF(wr.left(), wr.top() + wr.height() * 0.16);
            }
            if (onSelect) onSelect(-1, -1, hw, -1);
            update();
            return;
        }

        // Native Text mode
        const int hitObj = hitObject(pdfPt);
        // If this native text object is covered by a ScanReplace edit on this page,
        // select that ScanReplace edit instead of exposing the old pre-edit text underneath.
        if (hitObj >= 0) {
            for (const auto& o : m_objects) {
                if (o.objectIndex == hitObj) {
                    for (int i = m_edits.size() - 1; i >= 0; --i) {
                        const auto& ed = m_edits[i];
                        if (ed.pageIndex == m_pageIndex && ed.kind == TextEditKind::ScanReplace &&
                            !ed.maskRectPdf.isEmpty() && ed.maskRectPdf.intersects(o.boundsPdf)) {
                            m_selObjIdx = -1;
                            m_selPathIdx = -1;
                            m_selScanWordIdx = -1;
                            m_selAddIdx = i;
                            m_dragging = true;
                            m_dragStartPdf = pdfPt;
                            m_dragStartOrigin = QPointF(ed.originX, ed.originY);
                            if (onSelect) onSelect(-1, -1, -1, i);
                            update();
                            return;
                        }
                    }
                    break;
                }
            }
        }
        m_selObjIdx = hitObj;
        m_selPathIdx = -1;
        m_selScanWordIdx = -1;
        m_selAddIdx = -1;
        if (hitObj >= 0) {
            double ox = 0, oy = 0;
            if (const auto* ed = findObjEdit(hitObj)) {
                ox = ed->originX;
                oy = ed->originY;
            } else {
                for (const auto& o : m_objects) {
                    if (o.objectIndex == hitObj) { ox = o.originX; oy = o.originY; break; }
                }
            }
            m_dragging = true;
            m_dragStartPdf = pdfPt;
            m_dragStartOrigin = QPointF(ox, oy);
        }
        if (onSelect) onSelect(m_selObjIdx, -1, -1, -1);
        update();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF pdfPt = screenToPdf(event->position());
#else
        const QPointF pdfPt = screenToPdf(event->localPos());
#endif
        if (m_mode == EditorMode::BlockSelect) {
            if (m_draggingBlock && onBlockDragged) {
                const double dx = pdfPt.x() - m_dragStartPdf.x();
                const double dy = pdfPt.y() - m_dragStartPdf.y();
                if (std::abs(dx) > 0.1 || std::abs(dy) > 0.1) {
                    m_dragStartPdf = pdfPt;
                    m_blockBoxPdf.translate(dx, dy);
                    onBlockDragged(dx, dy, m_blockFirstDragStep);
                    m_blockFirstDragStep = false;
                    update();
                }
            } else if (m_drawingMarquee) {
                m_marqueeEndPdf = pdfPt;
                update();
            } else if (m_blockCount > 0 && !m_blockBoxPdf.isEmpty() && m_blockBoxPdf.adjusted(-6, -6, 6, 6).contains(pdfPt)) {
                setCursor(Qt::SizeAllCursor);
            } else {
                setCursor(Qt::CrossCursor);
            }
            return;
        }
        if (m_dragging) {
            const QPointF delta = pdfPt - m_dragStartPdf;
            if (delta.manhattanLength() > 1.5) {
                setCursor(Qt::SizeAllCursor);
                double nx = m_dragStartOrigin.x() + delta.x();
                double ny = m_dragStartOrigin.y() + delta.y();

                // Promote a raw OCR scanned word into a movable ScanReplace edit on first drag!
                if (m_dragScanWordIdx >= 0 && m_selAddIdx < 0 && onPromoteScanWordDrag) {
                    const int newAddIdx = onPromoteScanWordDrag(m_dragScanWordIdx, nx, ny);
                    m_dragScanWordIdx = -1;
                    if (newAddIdx >= 0) {
                        m_selScanWordIdx = -1;
                        m_selAddIdx = newAddIdx;
                    } else {
                        m_dragging = false;
                        return;
                    }
                }
                if (!onMoved) return;

                // Smart alignment snapping (hold Alt to disable snapping for free pixel-precise dragging)
                const bool disableSnap = (event->modifiers() & Qt::AltModifier);
                const bool draggingShape = (m_selPathIdx >= 0);
                const double kSnapTol = draggingShape ? 2.5 : 5.0;
                m_hasSnapX = false;
                m_hasSnapY = false;
                double bestDx = kSnapTol + 1.0;
                double bestDy = kSnapTol + 1.0;

                auto trySnapX = [&](double candidateX) {
                    const double d = std::abs(nx - candidateX);
                    if (d <= kSnapTol && d < bestDx) {
                        bestDx = d;
                        nx = candidateX;
                        m_snapX = candidateX;
                        m_hasSnapX = true;
                    }
                };
                auto trySnapY = [&](double candidateY) {
                    const double d = std::abs(ny - candidateY);
                    if (d <= kSnapTol && d < bestDy) {
                        bestDy = d;
                        ny = candidateY;
                        m_snapY = candidateY;
                        m_hasSnapY = true;
                    }
                };

                if (!disableSnap) {
                    if (draggingShape) {
                        // Snap lines/shapes only to other lines/shapes with tight tolerance
                        for (const auto& p : m_paths) {
                            if (p.objectIndex == m_selPathIdx) continue;
                            double px = p.boundsPdf.left();
                            double py = p.boundsPdf.top();
                            if (const auto* ed = findObjEdit(p.objectIndex)) {
                                if (ed->kind == TextEditKind::PathDelete) continue;
                                if (ed->kind == TextEditKind::PathMove) { px = ed->originX; py = ed->originY; }
                            }
                            trySnapX(px);
                            trySnapY(py);
                        }
                    } else {
                        trySnapX(72.0);
                        trySnapY(m_pagePts.height() * 0.5);
                        for (const auto& o : m_objects) {
                            if (o.objectIndex == m_selObjIdx && m_selAddIdx < 0) continue;
                            double ox = o.originX;
                            double oy = o.originY;
                            if (const auto* ed = findObjEdit(o.objectIndex)) {
                                if (ed->kind == TextEditKind::Delete) continue;
                                ox = ed->originX;
                                oy = ed->originY;
                            }
                            trySnapX(ox);
                            trySnapY(oy);
                        }
                        for (int i = 0; i < m_edits.size(); ++i) {
                            if (i == m_selAddIdx) continue;
                            const auto& ed = m_edits[i];
                            if (ed.pageIndex != m_pageIndex ||
                                (ed.kind != TextEditKind::Add && ed.kind != TextEditKind::ScanReplace)) continue;
                            trySnapX(ed.originX);
                            trySnapY(ed.originY);
                        }
                        // Also snap dragged scanned-text replacements to neighboring OCR words
                        if (m_mode == EditorMode::ScannedText && !m_ocrWords.isEmpty()) {
                            for (int i = 0; i < m_ocrWords.size(); ++i) {
                                const QRectF wr = wordPdfRect(i);
                                if (wr.isEmpty()) continue;
                                trySnapX(wr.left());
                                trySnapY(wr.top() + wr.height() * 0.16);
                            }
                        }
                    }
                }

                onMoved(m_selObjIdx, m_selPathIdx, m_selAddIdx, nx, ny);
                update();
            }
            return;
        }

        if (m_mode == EditorMode::BlockSelect) {
            if (m_blockCount > 0 && !m_blockBoxPdf.isEmpty() && m_blockBoxPdf.adjusted(-6, -6, 6, 6).contains(pdfPt)) {
                m_draggingBlock = true;
                m_blockFirstDragStep = true;
                m_dragStartPdf = pdfPt;
                setCursor(Qt::SizeAllCursor);
            } else {
                m_drawingMarquee = true;
                m_marqueeStartPdf = pdfPt;
                m_marqueeEndPdf = pdfPt;
                m_blockBoxPdf = QRectF();
                m_blockCount = 0;
            }
            update();
            return;
        }

        if (m_mode == EditorMode::Shapes) {
            const int hp = hitPath(pdfPt);
            if (hp != m_hoverPathIdx) {
                m_hoverPathIdx = hp;
                m_hoverObjIdx = -1;
                m_hoverScanWordIdx = -1;
                m_hoverAddIdx = -1;
                setCursor(hp >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
                update();
            }
            return;
        }

        const int hAdd = hitAddOrScanEdit(pdfPt);
        const int hObj = (m_mode == EditorMode::Text && hAdd < 0) ? hitObject(pdfPt) : -1;
        const int hWord = (m_mode == EditorMode::ScannedText && hAdd < 0) ? hitScanWord(pdfPt) : -1;
        if (hAdd != m_hoverAddIdx || hObj != m_hoverObjIdx || hWord != m_hoverScanWordIdx || m_hoverPathIdx != -1) {
            m_hoverAddIdx = hAdd;
            m_hoverObjIdx = hObj;
            m_hoverScanWordIdx = hWord;
            m_hoverPathIdx = -1;
            setCursor((hAdd >= 0 || hObj >= 0 || hWord >= 0) ? Qt::IBeamCursor : Qt::ArrowCursor);
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent*) override {
        if (m_mode == EditorMode::BlockSelect) {
            if (m_drawingMarquee) {
                m_drawingMarquee = false;
                const QRectF raw(QPointF(std::min(m_marqueeStartPdf.x(), m_marqueeEndPdf.x()),
                                         std::min(m_marqueeStartPdf.y(), m_marqueeEndPdf.y())),
                                 QPointF(std::max(m_marqueeStartPdf.x(), m_marqueeEndPdf.x()),
                                         std::max(m_marqueeStartPdf.y(), m_marqueeEndPdf.y())));
                if (raw.width() > 3.0 && raw.height() > 3.0 && onBlockMarqueeFinished) {
                    onBlockMarqueeFinished(raw);
                }
                update();
            }
            m_draggingBlock = false;
            m_blockFirstDragStep = false;
            return;
        }
        m_dragging = false;
        m_dragScanWordIdx = -1;
        m_hasSnapX = false;
        m_hasSnapY = false;
        if (m_mode == EditorMode::Shapes) {
            setCursor(m_hoverPathIdx >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        } else {
            setCursor((m_hoverAddIdx >= 0 || m_hoverObjIdx >= 0 || m_hoverScanWordIdx >= 0)
                          ? Qt::IBeamCursor
                          : Qt::ArrowCursor);
        }
        update();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        if (!m_pageImg.isNull()) {
            p.drawImage(rect(), m_pageImg);
        } else {
            p.fillRect(rect(), Qt::white);
        }

        const double s = pxPerPt();

        auto makePreviewFont = [s](const QString& stdFont, double sizePt) {
            QString family = "Arial";
            if (stdFont.startsWith("Times", Qt::CaseInsensitive)) family = "Times New Roman";
            else if (stdFont.startsWith("Courier", Qt::CaseInsensitive)) family = "Courier New";
            QFont f(family);
            f.setPixelSize(std::max(8, qRound(sizePt * s)));
            f.setBold(stdFont.contains("Bold", Qt::CaseInsensitive));
            f.setItalic(stdFont.contains("Italic", Qt::CaseInsensitive) ||
                        stdFont.contains("Oblique", Qt::CaseInsensitive));
            return f;
        };

        // Pass 1: erase ALL original bounding boxes & draw ScanReplace background-matched masks FIRST
        for (const auto& obj : m_objects) {
            const auto* ed = findObjEdit(obj.objectIndex);
            if (!ed) continue;
            const QRectF sr = pdfToScreen(obj.boundsPdf);
            if (ed->kind == TextEditKind::Delete) {
                p.fillRect(sr.adjusted(-1, -1, 1, 1), QColor(255, 255, 255, 250));
            } else if (ed->kind == TextEditKind::Replace || ed->kind == TextEditKind::Move) {
                p.fillRect(sr.adjusted(-1, -1, 1, 1), QColor(255, 255, 255, 245));
            }
        }
        for (const auto& path : m_paths) {
            const auto* ed = findObjEdit(path.objectIndex);
            if (!ed) continue;
            // Use the tight actual path bounds (not hit-test padding) so nearby text above lines is never clipped
            const double pad = std::max(0.8, path.strokeWidth * 0.65);
            const QRectF sr = pdfToScreen(path.boundsPdf.adjusted(-pad, -pad, pad, pad));
            if (ed->kind == TextEditKind::PathDelete || ed->kind == TextEditKind::PathMove) {
                p.fillRect(sr, QColor(255, 255, 255, 250));
            }
        }
        for (const auto& ed : m_edits) {
            if (ed.pageIndex != m_pageIndex || ed.kind != TextEditKind::ScanReplace) continue;
            const QRectF mr = ed.maskRectPdf.adjusted(-0.75, -0.75, 0.75, 0.75);
            if (!mr.isEmpty()) {
                p.fillRect(pdfToScreen(mr), ed.bgColor);
            }
        }

        // Pass 2: draw all live moved/replaced native text strings and hover/selection outlines
        for (const auto& obj : m_objects) {
            const auto* ed = findObjEdit(obj.objectIndex);
            const QRectF sr = pdfToScreen(obj.boundsPdf);
            const bool isSel = (obj.objectIndex == m_selObjIdx);
            const bool isHover = (obj.objectIndex == m_hoverObjIdx && !isSel);

            QRectF selRect = sr;
            if (ed && (ed->kind == TextEditKind::Replace || ed->kind == TextEditKind::Move)) {
                const QFont f = makePreviewFont(ed->stdFont, ed->fontSize);
                p.setFont(f);
                p.setPen(ed->color);
                const QPointF baseline(ed->originX * s, (m_pagePts.height() - ed->originY) * s);
                p.drawText(baseline, ed->newText);
                const QFontMetricsF fm(f);
                selRect = QRectF(baseline.x(), baseline.y() - fm.ascent(),
                                 std::max(18.0, fm.horizontalAdvance(ed->newText)), fm.height());
            }

            if (isSel) {
                p.setPen(QPen(QColor("#8B5CF6"), 2.0));
                p.setBrush(QColor(139, 92, 246, 22));
                p.drawRoundedRect(selRect.adjusted(-2, -2, 2, 2), 3, 3);
            } else if (isHover && m_mode == EditorMode::Text) {
                p.setPen(QPen(QColor(139, 92, 246, 150), 1.2, Qt::DashLine));
                p.setBrush(QColor(139, 92, 246, 12));
                p.drawRoundedRect(selRect.adjusted(-1, -1, 1, 1), 2, 2);
            }
        }

        // Draw vector paths preview in Shapes mode (and moved shapes in all modes)
        for (const auto& path : m_paths) {
            const auto* ed = findObjEdit(path.objectIndex);
            QRectF drawPdf = path.boundsPdf;
            if (ed && ed->kind == TextEditKind::PathMove) {
                drawPdf.moveTopLeft(QPointF(ed->originX, ed->originY));
                const QRectF dst = pdfToScreen(drawPdf);
                if (path.hasFill) p.fillRect(dst, path.fillColor);
                if (path.hasStroke) {
                    p.setPen(QPen(path.strokeColor, std::max(1.0, path.strokeWidth * s)));
                    if (path.isHorizontalLine) {
                        const double midY = dst.center().y();
                        p.drawLine(QPointF(dst.left(), midY), QPointF(dst.right(), midY));
                    } else if (path.isVerticalLine) {
                        const double midX = dst.center().x();
                        p.drawLine(QPointF(midX, dst.top()), QPointF(midX, dst.bottom()));
                    } else {
                        p.drawRect(dst);
                    }
                }
            }

            if (m_mode == EditorMode::Shapes && (!ed || ed->kind != TextEditKind::PathDelete)) {
                const bool isSel = (path.objectIndex == m_selPathIdx);
                const bool isHover = (path.objectIndex == m_hoverPathIdx && !isSel);
                const QRectF sr = pdfToScreen(paddedPathHitRect(drawPdf));
                if (isSel) {
                    p.setPen(QPen(QColor("#06B6D4"), 2.0));
                    p.setBrush(QColor(6, 182, 212, 28));
                    p.drawRoundedRect(sr, 3, 3);
                } else if (isHover) {
                    p.setPen(QPen(QColor(6, 182, 212, 185), 1.4, Qt::DashLine));
                    p.setBrush(QColor(6, 182, 212, 18));
                    p.drawRoundedRect(sr, 3, 3);
                } else {
                    // Subtle resting outline so users can immediately see editable lines/underlines
                    p.setPen(QPen(QColor(6, 182, 212, 65), 1.0, Qt::DotLine));
                    p.setBrush(Qt::NoBrush);
                    p.drawRect(sr);
                }
            }
        }

        // Draw OCR scanned-word overlays in ScannedText mode
        if (m_mode == EditorMode::ScannedText) {
            for (int i = 0; i < m_ocrWords.size(); ++i) {
                const QRectF pr = wordPdfRect(i);
                if (pr.isEmpty()) continue;
                const QRectF sr = pdfToScreen(pr);
                const bool isSel = (i == m_selScanWordIdx);
                const bool isHover = (i == m_hoverScanWordIdx && !isSel);
                if (isSel) {
                    p.setPen(QPen(QColor("#10B981"), 2.0));
                    p.setBrush(QColor(16, 185, 129, 28));
                    p.drawRoundedRect(sr.adjusted(-2, -2, 2, 2), 3, 3);
                } else if (isHover) {
                    p.setPen(QPen(QColor(16, 185, 129, 190), 1.4));
                    p.setBrush(QColor(16, 185, 129, 18));
                    p.drawRoundedRect(sr.adjusted(-1, -1, 1, 1), 2, 2);
                }
            }
        }

        // Draw newly added & scan-replaced vector text previews
        for (int i = 0; i < m_edits.size(); ++i) {
            const auto& ed = m_edits[i];
            if (ed.pageIndex != m_pageIndex) continue;
            if (ed.kind != TextEditKind::Add && ed.kind != TextEditKind::ScanReplace) continue;

            QRectF br;
            if (!ed.newText.isEmpty()) {
                p.setFont(makePreviewFont(ed.stdFont, ed.fontSize));
                p.setPen(ed.color);
                const QPointF baseline(ed.originX * s, (m_pagePts.height() - ed.originY) * s);
                p.drawText(baseline, ed.newText);
                const QFontMetricsF fm(p.font());
                br = QRectF(baseline.x(), baseline.y() - fm.ascent(),
                            std::max(24.0, fm.horizontalAdvance(ed.newText)), fm.height());
            } else {
                br = pdfToScreen(ed.maskRectPdf);
            }

            const bool isSel = (i == m_selAddIdx);
            const bool isHover = (i == m_hoverAddIdx && !isSel);
            if (isSel || isHover) {
                const QColor accent = (ed.kind == TextEditKind::ScanReplace) ? QColor("#10B981") : QColor("#8B5CF6");
                p.setPen(QPen(accent, isSel ? 2.0 : 1.2, isSel ? Qt::SolidLine : Qt::DashLine));
                p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), isSel ? 22 : 10));
                p.drawRoundedRect(br.adjusted(-2, -2, 2, 2), 3, 3);
            }
        }

        // Draw Block Select snipping marquee or selected block bounding box
        if (m_mode == EditorMode::BlockSelect) {
            if (m_drawingMarquee) {
                const QRectF raw(QPointF(std::min(m_marqueeStartPdf.x(), m_marqueeEndPdf.x()),
                                         std::min(m_marqueeStartPdf.y(), m_marqueeEndPdf.y())),
                                 QPointF(std::max(m_marqueeStartPdf.x(), m_marqueeEndPdf.x()),
                                         std::max(m_marqueeStartPdf.y(), m_marqueeEndPdf.y())));
                p.setPen(QPen(QColor("#6366F1"), 1.6, Qt::DashLine));
                p.setBrush(QColor(99, 102, 241, 34));
                p.drawRect(pdfToScreen(raw));
            } else if (m_blockCount > 0 && !m_blockBoxPdf.isEmpty()) {
                const QRectF sr = pdfToScreen(m_blockBoxPdf).adjusted(-4, -4, 4, 4);
                p.setPen(QPen(QColor("#6366F1"), 2.0, Qt::DashLine));
                p.setBrush(QColor(99, 102, 241, 24));
                p.drawRoundedRect(sr, 4, 4);
                const QString tag = QString("%1 item%2").arg(m_blockCount).arg(m_blockCount == 1 ? "" : "s");
                p.setFont(QFont("Segoe UI", 9, QFont::DemiBold));
                const QFontMetrics fm(p.font());
                const QRect pill(qRound(sr.left()), qMax(2, qRound(sr.top()) - 22), fm.horizontalAdvance(tag) + 14, 20);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor("#6366F1"));
                p.drawRoundedRect(pill, 6, 6);
                p.setPen(Qt::white);
                p.drawText(pill, Qt::AlignCenter, tag);
            }
        }

        // Draw crisp magenta alignment snap guides while dragging
        if (m_dragging && (m_hasSnapX || m_hasSnapY)) {
            p.setPen(QPen(QColor("#EC4899"), 1.2, Qt::DashLine));
            if (m_hasSnapX) {
                const double sx = m_snapX * s;
                p.drawLine(QPointF(sx, 0), QPointF(sx, height()));
            }
            if (m_hasSnapY) {
                const double sy = (m_pagePts.height() - m_snapY) * s;
                p.drawLine(QPointF(0, sy), QPointF(width(), sy));
            }
        }
    }

private:
    QImage m_pageImg;
    QSizeF m_pagePts{612, 792};
    QVector<PdfTextObjectInfo> m_objects;
    QVector<PdfPathObjectInfo> m_paths;
    QVector<OcrWord> m_ocrWords;
    QSize m_ocrImgSize;
    QVector<PdfTextEditOp> m_edits;
    int m_pageIndex = 0;
    EditorMode m_mode = EditorMode::Text;
    double m_zoom = 1.0;
    int m_selObjIdx = -1;
    int m_selPathIdx = -1;
    int m_selScanWordIdx = -1;
    int m_selAddIdx = -1;
    int m_hoverObjIdx = -1;
    int m_hoverPathIdx = -1;
    int m_hoverScanWordIdx = -1;
    int m_hoverAddIdx = -1;
    int m_dragScanWordIdx = -1;
    bool m_dragging = false;
    bool m_drawingMarquee = false;
    bool m_draggingBlock = false;
    bool m_blockFirstDragStep = false;
    QPointF m_marqueeStartPdf;
    QPointF m_marqueeEndPdf;
    QRectF m_blockBoxPdf;
    int m_blockCount = 0;
    bool m_hasSnapX = false;
    bool m_hasSnapY = false;
    double m_snapX = 0.0;
    double m_snapY = 0.0;
    QPointF m_dragStartPdf;
    QPointF m_dragStartOrigin;
};

EditTextWidget::EditTextWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("EditTextScreen");
    setAcceptDrops(true);
    setFocusPolicy(Qt::StrongFocus);

    m_scanWatcher = new QFutureWatcher<Result<CachedScanPage>>(this);
    connect(m_scanWatcher, &QFutureWatcher<Result<CachedScanPage>>::finished, this, [this] {
        const auto res = m_scanWatcher->result();
        const int pageIdx = m_scanningPageIdx;
        m_scanningPageIdx = -1;
        if (m_inputPath.isEmpty() || pageIdx < 0) return;

        if (res.isErr()) {
            m_scanStatusLbl->setText("Scan failed");
            emit notifyRequested(res.error().message, 3);
            return;
        }
        CachedScanPage entry = res.value();
        if (m_scanCache.contains(pageIdx)) {
            m_scanCacheBytes -= m_scanCache[pageIdx].bytesEstimate;
        }
        m_scanCache.insert(pageIdx, entry);
        m_scanCacheOrder.removeAll(pageIdx);
        m_scanCacheOrder.append(pageIdx);
        m_scanCacheBytes += entry.bytesEstimate;
        evictScanCacheToBudget();

        if (pageIdx == m_currentPage) {
            m_scanStatusLbl->setText(QString("%1 word%2 detected")
                                         .arg(entry.ocr.words.size())
                                         .arg(entry.ocr.words.size() == 1 ? "" : "s"));
            loadCurrentPage(false);
            syncEditorFromSelection();
        }
    });

    m_blockOcrWatcher = new QFutureWatcher<Result<QVector<PendingBlockScanWord>>>(this);
    connect(m_blockOcrWatcher, &QFutureWatcher<Result<QVector<PendingBlockScanWord>>>::finished, this, [this] {
        const auto res = m_blockOcrWatcher->result();
        const uint64_t tok = m_blockOcrWatcher->property("tok").toULongLong();
        if (tok != m_blockOcrToken || m_mode != EditorMode::BlockSelect || m_inputPath.isEmpty()) return;

        if (res.isErr() || res.value().isEmpty()) {
            if (m_pendingBlockBaseCount == 0) {
                m_scanStatusLbl->setText("No text detected in selected box");
                m_selBadge->setText("No editable or scanned text found in that region.");
            }
            return;
        }
        m_blockScanWords = res.value();
        QRectF groupBounds = m_pendingBlockBaseBox;
        for (const auto& bw : m_blockScanWords) {
            groupBounds = groupBounds.isEmpty() ? bw.maskRectPdf : groupBounds.united(bw.maskRectPdf);
        }
        const int total = m_pendingBlockBaseCount + static_cast<int>(m_blockScanWords.size());
        m_pendingBlockBaseBox = groupBounds;
        m_pendingBlockBaseCount = total;
        m_canvas->setBlockBox(groupBounds, total);
        m_scanStatusLbl->setText(QString("%1 item%2 selected — drag or use Arrow keys")
                                     .arg(total).arg(total == 1 ? "" : "s"));
        m_selBadge->setText(QString("Block selection: %1 item%2\nDrag the box or use Arrow keys (Shift = fine 0.25 pt nudge).")
                                .arg(total).arg(total == 1 ? "" : "s"));
    });

    if (m_settings) {
        connect(m_settings, &SettingsService::editorCacheLimitChanged, this, [this](int) {
            evictScanCacheToBudget();
        });
    }

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 14, 20, 18);
    root->setSpacing(12);

    m_header = new ToolHeaderBar("Edit PDF Text", IconId::TypeText, "Choose file…", this);
    connect(m_header, &ToolHeaderBar::backClicked, this, &EditTextWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, [this] { openPrompt(); });

    m_undoBtn = new QPushButton("Undo", m_header);
    m_undoBtn->setObjectName("EditHeaderBtn");
    m_undoBtn->setEnabled(false);
    m_undoBtn->setCursor(Qt::PointingHandCursor);
    m_redoBtn = new QPushButton("Redo", m_header);
    m_redoBtn->setObjectName("EditHeaderBtn");
    m_redoBtn->setEnabled(false);
    m_redoBtn->setCursor(Qt::PointingHandCursor);
    connect(m_undoBtn, &QPushButton::clicked, this, &EditTextWidget::undo);
    connect(m_redoBtn, &QPushButton::clicked, this, &EditTextWidget::redo);
    m_header->addRightWidget(m_undoBtn);
    m_header->addRightWidget(m_redoBtn);
    root->addWidget(m_header);

    auto* body = new QHBoxLayout();
    body->setSpacing(16);

    // Center interactive canvas card
    m_mainCard = new QFrame(this);
    m_mainCard->setObjectName("ToolGlassPanel");
    auto* mcLay = new QVBoxLayout(m_mainCard);
    mcLay->setContentsMargins(16, 14, 16, 14);
    mcLay->setSpacing(10);

    // Mode bar: Text | Lines & Shapes | Scanned Text (OCR)
    auto* modeRow = new QHBoxLayout();
    modeRow->setSpacing(8);
    auto* modeGroup = new QFrame(m_mainCard);
    modeGroup->setObjectName("EditModeBar");
    auto* mgLay = new QHBoxLayout(modeGroup);
    mgLay->setContentsMargins(4, 4, 4, 4);
    mgLay->setSpacing(4);

    auto makeModeBtn = [&](const QString& label) {
        auto* b = new QPushButton(label, modeGroup);
        b->setObjectName("EditModeBtn");
        b->setCheckable(true);
        b->setCursor(Qt::PointingHandCursor);
        b->setMinimumHeight(30);
        return b;
    };
    m_modeTextBtn = makeModeBtn("Text");
    m_modeShapesBtn = makeModeBtn("Lines && Shapes");
    m_modeScanBtn = makeModeBtn("Scanned Text");
    m_modeBlockBtn = makeModeBtn("Block Select");
    m_modeTextBtn->setChecked(true);
    mgLay->addWidget(m_modeTextBtn);
    mgLay->addWidget(m_modeShapesBtn);
    mgLay->addWidget(m_modeScanBtn);
    mgLay->addWidget(m_modeBlockBtn);
    modeRow->addWidget(modeGroup);

    m_scanStatusLbl = new QLabel("", m_mainCard);
    m_scanStatusLbl->setObjectName("EditSubtleNote");
    modeRow->addStretch(1);
    modeRow->addWidget(m_scanStatusLbl);

    m_scanActionBtn = new QPushButton("Scan Page", m_mainCard);
    m_scanActionBtn->setObjectName("EditHeaderBtn");
    m_scanActionBtn->setCursor(Qt::PointingHandCursor);
    m_scanActionBtn->setToolTip("Re-run OCR detection on the current page");
    m_scanActionBtn->hide();
    connect(m_scanActionBtn, &QPushButton::clicked, this, [this] {
        if (m_scanCache.contains(m_currentPage)) {
            m_scanCacheBytes = std::max<qint64>(0, m_scanCacheBytes - m_scanCache[m_currentPage].bytesEstimate);
            m_scanCache.remove(m_currentPage);
        }
        m_scanCacheOrder.removeAll(m_currentPage);
        triggerScanForCurrentPage();
    });
    modeRow->addWidget(m_scanActionBtn);
    mcLay->addLayout(modeRow);

    connect(m_modeTextBtn, &QPushButton::clicked, this, [this] { setEditorMode(EditorMode::Text); });
    connect(m_modeShapesBtn, &QPushButton::clicked, this, [this] { setEditorMode(EditorMode::Shapes); });
    connect(m_modeScanBtn, &QPushButton::clicked, this, [this] { setEditorMode(EditorMode::ScannedText); });
    connect(m_modeBlockBtn, &QPushButton::clicked, this, [this] { setEditorMode(EditorMode::BlockSelect); });

    m_centerStack = new QStackedWidget(m_mainCard);
    m_dropZone = new QPushButton(
        "Drop a PDF here to edit text, lines, shapes, or scanned pages\n\n"
        "Click any text line, vector underline, or scanned word to edit or delete it\n"
        "100% offline processing",
        m_centerStack);
    m_dropZone->setObjectName("EditDropZone");
    m_dropZone->setCursor(Qt::PointingHandCursor);
    m_dropZone->setMinimumHeight(320);
    connect(m_dropZone, &QPushButton::clicked, this, [this] { openPrompt(); });
    m_centerStack->addWidget(m_dropZone);

    auto* canvasPage = new QWidget(m_centerStack);
    auto* cpLay = new QVBoxLayout(canvasPage);
    cpLay->setContentsMargins(0, 0, 0, 0);
    cpLay->setSpacing(10);

    m_canvasScroll = new QScrollArea(canvasPage);
    m_canvasScroll->setObjectName("EditCanvasScroll");
    m_canvasScroll->setWidgetResizable(false);
    m_canvasScroll->setFrameShape(QFrame::NoFrame);
    m_canvasScroll->setAlignment(Qt::AlignCenter);
    m_canvasScroll->viewport()->installEventFilter(this);

    m_canvas = new EditTextCanvas(m_canvasScroll);
    m_canvasScroll->setWidget(m_canvas);
    cpLay->addWidget(m_canvasScroll, 1);

    m_previewBar = new ToolPreviewBar(canvasPage);
    auto* pbRow = new QHBoxLayout();
    pbRow->setContentsMargins(0, 2, 0, 8);
    pbRow->addStretch(1);
    pbRow->addWidget(m_previewBar);
    pbRow->addStretch(1);
    cpLay->addLayout(pbRow);
    m_centerStack->addWidget(canvasPage);

    mcLay->addWidget(m_centerStack, 1);
    body->addWidget(m_mainCard, 1);

    // Right inspector panel
    m_settingsCard = new QFrame(this);
    m_settingsCard->setObjectName("ToolGlassPanel");
    m_settingsCard->setFixedWidth(318);
    auto* sr = new QVBoxLayout(m_settingsCard);
    sr->setContentsMargins(0, 0, 0, 0);
    sr->setSpacing(0);

    auto* scroll = new QScrollArea(m_settingsCard);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* inner = new QWidget(scroll);
    inner->setObjectName("ToolScrollInner");
    auto* sl = new QVBoxLayout(inner);
    sl->setContentsMargins(18, 16, 18, 12);
    sl->setSpacing(10);

    auto* phRow = new QHBoxLayout();
    phRow->setSpacing(10);
    auto* phIcon = new QLabel(inner);
    phIcon->setFixedSize(34, 34);
    phIcon->setAlignment(Qt::AlignCenter);
    phIcon->setStyleSheet("background: rgba(139,92,246,0.18); border: 1px solid rgba(139,92,246,0.35); border-radius: 9px;");
    phIcon->setPixmap(Icons::get(IconId::TypeText, QColor("#C4B5FD"), 17).pixmap(17, 17));
    auto* phTextCol = new QVBoxLayout();
    phTextCol->setSpacing(1);
    auto* phTitle = new QLabel("Edit Inspector", inner);
    phTitle->setObjectName("EditPanelTitle");
    m_selBadge = new QLabel("Click any text on the page to edit", inner);
    m_selBadge->setObjectName("EditSubtleNote");
    m_selBadge->setWordWrap(true);
    phTextCol->addWidget(phTitle);
    phTextCol->addWidget(m_selBadge);
    phRow->addWidget(phIcon, 0, Qt::AlignTop);
    phRow->addLayout(phTextCol, 1);
    sl->addLayout(phRow);

    m_subsetNote = new QLabel(inner);
    m_subsetNote->setObjectName("EditSubsetNote");
    m_subsetNote->setWordWrap(true);
    m_subsetNote->hide();
    sl->addWidget(m_subsetNote);

    auto* txtLbl = new QLabel("Text Content", inner);
    txtLbl->setObjectName("EditSectionHdr");
    m_textEdit = new QPlainTextEdit(inner);
    m_textEdit->setObjectName("EditTextInput");
    m_textEdit->setFixedHeight(84);
    m_textEdit->setPlaceholderText("Select text on the page or click Add new text…");
    sl->addWidget(txtLbl);
    sl->addWidget(m_textEdit);

    auto* typoLbl = new QLabel("Typography", inner);
    typoLbl->setObjectName("EditSectionHdr");
    sl->addWidget(typoLbl);

    auto* fontLbl = new QLabel("Font Family", inner);
    fontLbl->setObjectName("ToolFieldLabel");
    m_fontCombo = new QComboBox(inner);
    m_fontCombo->setObjectName("ToolInput");
    auto* fv = new QListView(m_fontCombo);
    fv->setFrameShape(QFrame::NoFrame);
    m_fontCombo->setView(fv);
    m_fontCombo->addItems({
        "Helvetica", "Helvetica-Bold", "Helvetica-Oblique", "Helvetica-BoldOblique",
        "Times-Roman", "Times-Bold", "Times-Italic", "Times-BoldItalic",
        "Courier", "Courier-Bold", "Courier-Oblique", "Courier-BoldOblique"
    });
    sl->addWidget(fontLbl);
    sl->addWidget(m_fontCombo);

    auto* rowSC = new QHBoxLayout();
    rowSC->setSpacing(10);
    auto* szCol = new QVBoxLayout();
    szCol->setSpacing(4);
    auto* szLbl = new QLabel("Size (pt)", inner);
    szLbl->setObjectName("ToolFieldLabel");
    m_sizeSpin = new QDoubleSpinBox(inner);
    m_sizeSpin->setObjectName("ToolInput");
    m_sizeSpin->setRange(4.0, 144.0);
    m_sizeSpin->setSingleStep(0.5);
    m_sizeSpin->setValue(16.0);
    szCol->addWidget(szLbl);
    szCol->addWidget(m_sizeSpin);

    auto* colCol = new QVBoxLayout();
    colCol->setSpacing(4);
    auto* colLbl = new QLabel("Ink Color", inner);
    colLbl->setObjectName("ToolFieldLabel");
    m_colorBtn = new QPushButton(inner);
    m_colorBtn->setObjectName("EditColorChip");
    m_colorBtn->setMinimumHeight(38);
    m_colorBtn->setMinimumWidth(116);
    m_colorBtn->setCursor(Qt::PointingHandCursor);
    m_colorBtn->setToolTip("Pick text color");
    colCol->addWidget(colLbl);
    colCol->addWidget(m_colorBtn);

    rowSC->addLayout(szCol, 1);
    rowSC->addLayout(colCol, 1);
    sl->addLayout(rowSC);

    // Background cover color chip (visible in Scanned Text mode)
    m_bgColorRow = new QWidget(inner);
    m_bgColorRow->setObjectName("EditFooter");
    auto* bgLay = new QVBoxLayout(m_bgColorRow);
    bgLay->setContentsMargins(0, 0, 0, 0);
    bgLay->setSpacing(4);
    auto* bgLbl = new QLabel("Paper Background Match", m_bgColorRow);
    bgLbl->setObjectName("ToolFieldLabel");
    m_bgColorBtn = new QPushButton(m_bgColorRow);
    m_bgColorBtn->setObjectName("EditColorChip");
    m_bgColorBtn->setMinimumHeight(36);
    m_bgColorBtn->setCursor(Qt::PointingHandCursor);
    m_bgColorBtn->setToolTip("Auto-sampled paper color behind scanned word (click to adjust)");
    bgLay->addWidget(bgLbl);
    bgLay->addWidget(m_bgColorBtn);
    m_bgColorRow->hide();
    sl->addWidget(m_bgColorRow);

    auto* biRow = new QHBoxLayout();
    biRow->setSpacing(6);
    m_boldBtn = new QPushButton("B", inner);
    m_boldBtn->setObjectName("EditStyleToggle");
    m_boldBtn->setCheckable(true);
    m_boldBtn->setFixedSize(36, 32);
    m_boldBtn->setToolTip("Bold");
    m_boldBtn->setStyleSheet("font-weight: 700;");
    m_boldBtn->setCursor(Qt::PointingHandCursor);
    m_italicBtn = new QPushButton("I", inner);
    m_italicBtn->setObjectName("EditStyleToggle");
    m_italicBtn->setCheckable(true);
    m_italicBtn->setFixedSize(36, 32);
    m_italicBtn->setToolTip("Italic");
    m_italicBtn->setStyleSheet("font-style: italic;");
    m_italicBtn->setCursor(Qt::PointingHandCursor);
    biRow->addWidget(m_boldBtn);
    biRow->addWidget(m_italicBtn);
    biRow->addStretch(1);
    sl->addLayout(biRow);

    auto* linkHdr = new QLabel("Link", inner);
    linkHdr->setObjectName("EditSectionHdr");
    auto* linkLbl = new QLabel("Link URL or page:N (optional)", inner);
    linkLbl->setObjectName("ToolFieldLabel");
    m_linkEdit = new QLineEdit(inner);
    m_linkEdit->setObjectName("ToolInput");
    m_linkEdit->setPlaceholderText("https://example.com or page:5");
    sl->addWidget(linkHdr);
    sl->addWidget(linkLbl);
    sl->addWidget(m_linkEdit);

    auto* actionRow = new QHBoxLayout();
    actionRow->setSpacing(8);
    m_applyBtn = new QPushButton("Apply Edit", inner);
    m_applyBtn->setObjectName("EditAccentBtn");
    m_applyBtn->setFixedHeight(36);
    m_applyBtn->setCursor(Qt::PointingHandCursor);
    m_deleteBtn = new QPushButton("Delete", inner);
    m_deleteBtn->setObjectName("EditDangerBtn");
    m_deleteBtn->setFixedHeight(36);
    m_deleteBtn->setCursor(Qt::PointingHandCursor);
    actionRow->addWidget(m_applyBtn, 1);
    actionRow->addWidget(m_deleteBtn, 1);
    sl->addLayout(actionRow);

    m_addBtn = new QPushButton("+ Add new text on page", inner);
    m_addBtn->setObjectName("EditAddDashedBtn");
    m_addBtn->setMinimumHeight(38);
    m_addBtn->setCursor(Qt::PointingHandCursor);
    sl->addWidget(m_addBtn);
    sl->addStretch(1);

    scroll->setWidget(inner);
    sr->addWidget(scroll, 1);

    auto* foot = new QWidget(m_settingsCard);
    foot->setObjectName("EditFooter");
    auto* fl = new QVBoxLayout(foot);
    fl->setContentsMargins(18, 10, 18, 18);
    fl->setSpacing(8);

    m_pendingLbl = new QLabel("No unsaved edits", foot);
    m_pendingLbl->setObjectName("EditSubtleNote");
    auto* saveRow = new QHBoxLayout();
    saveRow->setSpacing(8);
    m_saveInPlaceBtn = new QPushButton("Save", foot);
    m_saveInPlaceBtn->setObjectName("ToolGhostBtn");
    m_saveInPlaceBtn->setMinimumHeight(42);
    m_saveInPlaceBtn->setToolTip("Save edits directly into this PDF (Ctrl+S)");
    m_saveInPlaceBtn->setCursor(Qt::PointingHandCursor);
    m_saveInPlaceBtn->setEnabled(false);
    m_saveBtn = new QPushButton("Save As…", foot);
    m_saveBtn->setObjectName("ToolPrimaryBtn");
    m_saveBtn->setMinimumHeight(42);
    m_saveBtn->setCursor(Qt::PointingHandCursor);
    m_saveBtn->setEnabled(false);
    saveRow->addWidget(m_saveInPlaceBtn, 1);
    saveRow->addWidget(m_saveBtn, 2);

    fl->addWidget(m_pendingLbl);
    fl->addLayout(saveRow);
    sr->addWidget(foot);

    body->addWidget(m_settingsCard, 0);
    root->addLayout(body, 1);

    // Wire Block Select snipping marquee & group drag
    m_canvas->onBlockMarqueeFinished = [this](const QRectF& marqueePdf) {
        ++m_blockOcrToken;
        m_blockObjIndices.clear();
        m_blockPathIndices.clear();
        m_blockEditIndices.clear();
        m_blockScanWords.clear();
        QRectF groupBounds;

        for (const auto& o : m_pageObjects) {
            bool isDeleted = false;
            QRectF b = o.boundsPdf;
            for (int i = m_edits.size() - 1; i >= 0; --i) {
                if (m_edits[i].pageIndex == m_currentPage &&
                    m_edits[i].kind != TextEditKind::Add &&
                    m_edits[i].kind != TextEditKind::ScanReplace &&
                    m_edits[i].objectIndex == o.objectIndex) {
                    if (m_edits[i].kind == TextEditKind::Delete) isDeleted = true;
                    else b.moveTopLeft(QPointF(m_edits[i].originX, m_edits[i].originY));
                    break;
                }
            }
            if (!isDeleted && marqueePdf.intersects(b)) {
                m_blockObjIndices.append(o.objectIndex);
                groupBounds = groupBounds.isEmpty() ? b : groupBounds.united(b);
            }
        }
        for (const auto& p : m_pagePaths) {
            bool isDeleted = false;
            QRectF b = p.boundsPdf;
            for (int i = m_edits.size() - 1; i >= 0; --i) {
                if (m_edits[i].pageIndex == m_currentPage && m_edits[i].objectIndex == p.objectIndex) {
                    if (m_edits[i].kind == TextEditKind::PathDelete) isDeleted = true;
                    else if (m_edits[i].kind == TextEditKind::PathMove) b.moveTopLeft(QPointF(m_edits[i].originX, m_edits[i].originY));
                    break;
                }
            }
            if (!isDeleted && marqueePdf.intersects(b)) {
                m_blockPathIndices.append(p.objectIndex);
                groupBounds = groupBounds.isEmpty() ? b : groupBounds.united(b);
            }
        }
        for (int i = 0; i < m_edits.size(); ++i) {
            const auto& ed = m_edits[i];
            if (ed.pageIndex != m_currentPage) continue;
            if (ed.kind != TextEditKind::Add && ed.kind != TextEditKind::ScanReplace) continue;
            const double estW = std::max(24.0, ed.newText.size() * ed.fontSize * 0.55);
            const QRectF b(ed.originX, ed.originY - ed.fontSize * 0.2, estW, ed.fontSize * 1.25);
            if (marqueePdf.intersects(b)) {
                m_blockEditIndices.append(i);
                groupBounds = groupBounds.isEmpty() ? b : groupBounds.united(b);
            }
        }

        // Helper: check if a scanned word overlaps an already-selected native text or existing ScanReplace
        auto isWordCoveredByExisting = [&](const QRectF& wr) {
            for (int objIdx : m_blockObjIndices) {
                for (const auto& o : m_pageObjects) {
                    if (o.objectIndex == objIdx && o.boundsPdf.intersects(wr)) return true;
                }
            }
            for (const auto& ed : m_edits) {
                if (ed.pageIndex == m_currentPage && ed.kind == TextEditKind::ScanReplace &&
                    !ed.maskRectPdf.isEmpty() && ed.maskRectPdf.intersects(wr)) {
                    return true;
                }
            }
            return false;
        };

        // If this page is already OCR-cached, capture matching unscanned OCR words immediately
        if (m_scanCache.contains(m_currentPage)) {
            const auto& cache = m_scanCache[m_currentPage];
            for (const auto& w : cache.ocr.words) {
                const QRectF wr = ocrWordToPdfRect(w, cache.ocr.imageWidth, cache.ocr.imageHeight, m_pageSizePts);
                if (wr.isEmpty() || !marqueePdf.intersects(wr) || isWordCoveredByExisting(wr)) continue;
                const QRectF linePdf = findEnclosingLinePdfRect(cache, w, m_pageSizePts);
                PendingBlockScanWord bw;
                bw.text = w.text;
                bw.maskRectPdf = wr;
                bw.colors = PdfTextEditEngine::sampleRegionColors(cache.image, m_pageSizePts, wr, linePdf);
                const bool hasDesc = w.text.contains(QRegularExpression("[gjpqy]"));
                bw.fontSize = std::clamp(wr.height() * (hasDesc ? 1.08 : 1.28), 6.0, 96.0);
                bw.originX = wr.left();
                bw.originY = wr.top() + wr.height() * 0.16;
                m_blockScanWords.append(bw);
                groupBounds = groupBounds.isEmpty() ? wr : groupBounds.united(wr);
            }
        }

        const int total = static_cast<int>(m_blockObjIndices.size() + m_blockPathIndices.size() +
                                           m_blockEditIndices.size() + m_blockScanWords.size());
        m_pendingBlockBaseBox = groupBounds;
        m_pendingBlockBaseCount = total;
        m_canvas->setBlockBox(groupBounds, total);

        // If no native text or cached OCR words were inside the marquee, run fast region-only OCR
        // on just the snipped rectangle so unscanned text becomes immediately movable as a block!
        if (m_blockObjIndices.isEmpty() && m_blockScanWords.isEmpty() &&
            !m_scanCache.contains(m_currentPage) && OcrEngine::isAvailable() &&
            !m_cachedImage.isNull() && m_pageSizePts.width() > 0 && m_pageSizePts.height() > 0) {
            const double sx = m_cachedImage.width() / m_pageSizePts.width();
            const double sy = m_cachedImage.height() / m_pageSizePts.height();
            const QRect cropPx = QRectF(marqueePdf.left() * sx,
                                        (m_pageSizePts.height() - marqueePdf.bottom()) * sy,
                                        marqueePdf.width() * sx,
                                        marqueePdf.height() * sy)
                                     .toAlignedRect()
                                     .intersected(m_cachedImage.rect());
            if (cropPx.width() >= 12 && cropPx.height() >= 8) {
                QImage crop = m_cachedImage.copy(cropPx);
                const bool upscaled = (crop.height() < 120);
                if (upscaled) {
                    crop = crop.scaled(crop.width() * 2, crop.height() * 2,
                                       Qt::KeepAspectRatio, Qt::SmoothTransformation);
                }
                const double scaleBackX = static_cast<double>(cropPx.width()) / std::max(1, crop.width());
                const double scaleBackY = static_cast<double>(cropPx.height()) / std::max(1, crop.height());
                const QImage pageSnapshot = m_cachedImage;
                const QSizeF pagePts = m_pageSizePts;
                const uint64_t tok = m_blockOcrToken;

                m_scanStatusLbl->setText("Detecting unscanned text in selection…");
                m_blockOcrWatcher->setProperty("tok", QVariant::fromValue<qulonglong>(tok));
                m_blockOcrWatcher->setFuture(QtConcurrent::run(
                    [crop, pageSnapshot, pagePts, cropPx, sx, sy, scaleBackX, scaleBackY]()
                        -> Result<QVector<PendingBlockScanWord>> {
                        auto ocrR = OcrEngine::recognizeImage(crop);
                        if (ocrR.isErr()) return Result<QVector<PendingBlockScanWord>>::err(ocrR.error());
                        QVector<PendingBlockScanWord> out;
                        for (const auto& w : ocrR.value().words) {
                            const double pxL = cropPx.left() + w.rectPx.left() * scaleBackX;
                            const double pxT = cropPx.top() + w.rectPx.top() * scaleBackY;
                            const double pxW = w.rectPx.width() * scaleBackX;
                            const double pxH = w.rectPx.height() * scaleBackY;
                            const double pdfL = pxL / sx;
                            const double pdfW = pxW / sx;
                            const double pdfH = pxH / sy;
                            const double pdfBottom = pagePts.height() - ((pxT + pxH) / sy);
                            const QRectF wr(pdfL, pdfBottom, pdfW, pdfH);
                            if (wr.width() < 0.5 || wr.height() < 0.5) continue;

                            PendingBlockScanWord bw;
                            bw.text = w.text;
                            bw.maskRectPdf = wr;
                            bw.colors = PdfTextEditEngine::sampleRegionColors(pageSnapshot, pagePts, wr);
                            const bool hasDesc = w.text.contains(QRegularExpression("[gjpqy]"));
                            bw.fontSize = std::clamp(wr.height() * (hasDesc ? 1.08 : 1.28), 6.0, 96.0);
                            bw.originX = wr.left();
                            bw.originY = wr.top() + wr.height() * 0.16;
                            out.append(bw);
                        }
                        return Result<QVector<PendingBlockScanWord>>::ok(std::move(out));
                    }));
                return;
            }
        }

        m_scanStatusLbl->setText(total > 0
            ? QString("%1 item%2 selected — drag or use Arrow keys").arg(total).arg(total == 1 ? "" : "s")
            : "Draw a box around text/lines to move together");
        m_selBadge->setText(total > 0
            ? QString("Block selection: %1 item%2\nDrag the box or use Arrow keys (Shift = fine 0.25 pt nudge).")
                  .arg(total).arg(total == 1 ? "" : "s")
            : "Drag a selection box over any block of text or lines to move them together.");
    };
    m_canvas->onBlockDragged = [this](double dx, double dy, bool firstStep) {
        moveBlockBy(dx, dy, firstStep);
    };
    // Wire canvas selection
    m_canvas->onSelect = [this](int objIdx, int pathIdx, int scanWordIdx, int addEditIdx) {
        m_selectedObjIdx = objIdx;
        m_selectedPathIdx = pathIdx;
        m_selectedScanWordIdx = scanWordIdx;
        m_selectedAddEditIdx = addEditIdx;
        syncEditorFromSelection();
    };
    // Promote any unedited OCR word into a draggable ScanReplace edit when the user drags it
    m_canvas->onPromoteScanWordDrag = [this](int scanWordIdx, double nx, double ny) -> int {
        if (!m_scanCache.contains(m_currentPage)) return -1;
        const auto& cache = m_scanCache[m_currentPage];
        if (scanWordIdx < 0 || scanWordIdx >= cache.ocr.words.size()) return -1;
        const auto& w = cache.ocr.words[scanWordIdx];
        const QRectF maskPdf = ocrWordToPdfRect(w, cache.ocr.imageWidth, cache.ocr.imageHeight, m_pageSizePts);
        const QRectF linePdf = findEnclosingLinePdfRect(cache, w, m_pageSizePts);
        const ScannedRegionColors colors = PdfTextEditEngine::sampleRegionColors(cache.image, m_pageSizePts, maskPdf, linePdf);
        const bool hasDescender = w.text.contains(QRegularExpression("[gjpqy]"));
        const double sizeFactor = hasDescender ? 1.08 : 1.28;

        pushUndoSnapshot();
        PdfTextEditOp op;
        op.kind = TextEditKind::ScanReplace;
        op.pageIndex = m_currentPage;
        op.newText = w.text;
        op.stdFont = colors.suggestedFont;
        op.fontSize = std::clamp(maskPdf.height() * sizeFactor, 6.0, 96.0);
        op.color = colors.foreground;
        op.bgColor = colors.background;
        op.maskRectPdf = maskPdf;
        op.originX = nx;
        op.originY = ny;
        m_edits.append(op);
        const int idx = static_cast<int>(m_edits.size()) - 1;
        m_selectedScanWordIdx = -1;
        m_selectedAddEditIdx = idx;
        syncEditorFromSelection();
        loadCurrentPage(false);
        updatePendingSummary();
        return idx;
    };
    // Wire canvas drag-to-move
    m_canvas->onMoved = [this](int objIdx, int pathIdx, int addEditIdx, double nx, double ny) {
        if (addEditIdx >= 0 && addEditIdx < m_edits.size()) {
            m_edits[addEditIdx].originX = nx;
            m_edits[addEditIdx].originY = ny;
        } else if (pathIdx >= 0) {
            bool found = false;
            for (int i = m_edits.size() - 1; i >= 0; --i) {
                if (m_edits[i].pageIndex == m_currentPage &&
                    m_edits[i].kind == TextEditKind::PathMove &&
                    m_edits[i].objectIndex == pathIdx) {
                    m_edits[i].originX = nx;
                    m_edits[i].originY = ny;
                    found = true;
                    break;
                }
            }
            if (!found) {
                PdfTextEditOp op;
                op.kind = TextEditKind::PathMove;
                op.pageIndex = m_currentPage;
                op.objectIndex = pathIdx;
                op.originX = nx;
                op.originY = ny;
                m_edits.append(op);
            }
        } else if (objIdx >= 0) {
            bool found = false;
            for (int i = m_edits.size() - 1; i >= 0; --i) {
                if (m_edits[i].pageIndex == m_currentPage &&
                    m_edits[i].kind != TextEditKind::Add &&
                    m_edits[i].kind != TextEditKind::ScanReplace &&
                    m_edits[i].objectIndex == objIdx) {
                    m_edits[i].originX = nx;
                    m_edits[i].originY = ny;
                    found = true;
                    break;
                }
            }
            if (!found) {
                for (const auto& o : m_pageObjects) {
                    if (o.objectIndex == objIdx) {
                        PdfTextEditOp op;
                        op.kind = TextEditKind::Move;
                        op.pageIndex = m_currentPage;
                        op.objectIndex = objIdx;
                        op.newText = o.text;
                        op.stdFont = o.matchedStdFont;
                        op.fontSize = o.fontSize;
                        op.color = o.color;
                        op.originX = nx;
                        op.originY = ny;
                        m_edits.append(op);
                        break;
                    }
                }
            }
        }
        loadCurrentPage(false);
        updatePendingSummary();
    };

    connect(m_previewBar, &ToolPreviewBar::prevPageRequested, this, [this] {
        if (m_currentPage > 0) { --m_currentPage; loadCurrentPage(true); if (m_mode == EditorMode::ScannedText) triggerScanForCurrentPage(); }
    });
    connect(m_previewBar, &ToolPreviewBar::nextPageRequested, this, [this] {
        if (m_currentPage + 1 < m_pageCount) { ++m_currentPage; loadCurrentPage(true); if (m_mode == EditorMode::ScannedText) triggerScanForCurrentPage(); }
    });
    connect(m_previewBar, &ToolPreviewBar::zoomOutRequested, this, [this] {
        m_zoomPercent = std::max(50, m_zoomPercent - 15);
        loadCurrentPage(false);
    });
    connect(m_previewBar, &ToolPreviewBar::zoomInRequested, this, [this] {
        m_zoomPercent = std::min(250, m_zoomPercent + 15);
        loadCurrentPage(false);
    });

    auto syncFontFromBI = [this] {
        const QString cur = m_fontCombo->currentText();
        const bool isTimes = cur.startsWith("Times");
        const bool isCourier = cur.startsWith("Courier");
        const bool b = m_boldBtn->isChecked();
        const bool i = m_italicBtn->isChecked();
        QString next;
        if (isTimes) {
            next = (b && i) ? "Times-BoldItalic" : (b ? "Times-Bold" : (i ? "Times-Italic" : "Times-Roman"));
        } else if (isCourier) {
            next = (b && i) ? "Courier-BoldOblique" : (b ? "Courier-Bold" : (i ? "Courier-Oblique" : "Courier"));
        } else {
            next = (b && i) ? "Helvetica-BoldOblique" : (b ? "Helvetica-Bold" : (i ? "Helvetica-Oblique" : "Helvetica"));
        }
        m_fontCombo->setCurrentText(next);
    };
    connect(m_boldBtn, &QPushButton::clicked, this, syncFontFromBI);
    connect(m_italicBtn, &QPushButton::clicked, this, syncFontFromBI);
    connect(m_fontCombo, &QComboBox::currentTextChanged, this, [this](const QString& f) {
        m_boldBtn->setChecked(f.contains("Bold"));
        m_italicBtn->setChecked(f.contains("Italic") || f.contains("Oblique"));
    });

    connect(m_colorBtn, &QPushButton::clicked, this, [this] {
        const QColor startColor = (m_activeColor.value() == 0) ? QColor("#2563EB") : m_activeColor;
        const QColor picked = QColorDialog::getColor(startColor, this, "Text Ink Color");
        if (picked.isValid()) {
            m_activeColor = picked;
            updateColorSwatchButton(m_colorBtn, m_activeColor);
        }
    });
    connect(m_bgColorBtn, &QPushButton::clicked, this, [this] {
        const QColor picked = QColorDialog::getColor(m_activeBgColor, this, "Paper Background Color");
        if (picked.isValid()) {
            m_activeBgColor = picked;
            updateColorSwatchButton(m_bgColorBtn, m_activeBgColor);
        }
    });
    connect(m_applyBtn, &QPushButton::clicked, this, &EditTextWidget::applyCurrentEditorChange);
    connect(m_deleteBtn, &QPushButton::clicked, this, &EditTextWidget::deleteSelectedObject);
    connect(m_addBtn, &QPushButton::clicked, this, &EditTextWidget::addNewTextObject);
    connect(m_saveInPlaceBtn, &QPushButton::clicked, this, [this] { saveEditedPdf(true); });
    connect(m_saveBtn, &QPushButton::clicked, this, [this] { saveEditedPdf(false); });

    m_mainCard->installEventFilter(this);
    m_canvasScroll->installEventFilter(this);
    this->installEventFilter(this);

    applyTheme(m_settings ? m_settings->theme() : AppTheme::Dark);
    syncEditorFromSelection();
    updatePendingSummary();
}

EditTextWidget::~EditTextWidget() {
    ++m_scanDocToken;
    closePreviewDoc();
}

void EditTextWidget::updateColorSwatchButton(QPushButton* btn, const QColor& color) {
    if (!btn) return;
    btn->setText("  " + color.name().toUpper());
    QPixmap dot(14, 14);
    dot.fill(Qt::transparent);
    QPainter dp(&dot);
    dp.setRenderHint(QPainter::Antialiasing, true);
    dp.setPen(QPen(QColor(255, 255, 255, 110), 1.0));
    dp.setBrush(color);
    dp.drawEllipse(1, 1, 12, 12);
    btn->setIcon(QIcon(dot));
}

void EditTextWidget::evictScanCacheToBudget() {
    const qint64 maxBytes = static_cast<qint64>(m_settings ? m_settings->editorCacheMB() : 128) * 1024LL * 1024LL;
    while (m_scanCacheBytes > maxBytes && !m_scanCacheOrder.isEmpty()) {
        const int evictPage = m_scanCacheOrder.takeFirst();
        if (m_scanCache.contains(evictPage)) {
            m_scanCacheBytes -= m_scanCache[evictPage].bytesEstimate;
            m_scanCache.remove(evictPage);
        }
    }
    if (m_scanCacheBytes < 0) m_scanCacheBytes = 0;
}

void EditTextWidget::closePreviewDoc() {
    ++m_scanDocToken;
    if (m_previewDocId != 0) {
        m_previewEngine.closeDocument(m_previewDocId);
        m_previewDocId = 0;
    }
    m_cachedPageIdx = -1;
    m_cachedScaleKey = -1;
    m_cachedImage = QImage();
    m_scanCache.clear();
    m_scanCacheOrder.clear();
    m_scanCacheBytes = 0;
    m_scanningPageIdx = -1;
    ++m_blockOcrToken;
    m_blockScanWords.clear();
}

void EditTextWidget::moveBlockBy(double dx, double dy, bool pushUndo) {
    if (m_blockObjIndices.isEmpty() && m_blockPathIndices.isEmpty() &&
        m_blockEditIndices.isEmpty() && m_blockScanWords.isEmpty()) return;
    if (pushUndo) pushUndoSnapshot();

    // Promote any newly OCR-detected unscanned words in the block into ScanReplace edits on first move!
    if (!m_blockScanWords.isEmpty()) {
        for (const auto& bw : m_blockScanWords) {
            PdfTextEditOp op;
            op.kind = TextEditKind::ScanReplace;
            op.pageIndex = m_currentPage;
            op.newText = bw.text;
            op.stdFont = bw.colors.suggestedFont;
            op.fontSize = bw.fontSize;
            op.color = bw.colors.foreground;
            op.bgColor = bw.colors.background;
            op.maskRectPdf = bw.maskRectPdf;
            op.originX = bw.originX;
            op.originY = bw.originY;
            m_edits.append(op);
            m_blockEditIndices.append(static_cast<int>(m_edits.size()) - 1);
        }
        m_blockScanWords.clear();
    }

    for (int idx : m_blockEditIndices) {
        if (idx >= 0 && idx < m_edits.size()) {
            m_edits[idx].originX += dx;
            m_edits[idx].originY += dy;
        }
    }
    for (int pathIdx : m_blockPathIndices) {
        bool found = false;
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            if (m_edits[i].pageIndex == m_currentPage &&
                m_edits[i].kind == TextEditKind::PathMove &&
                m_edits[i].objectIndex == pathIdx) {
                m_edits[i].originX += dx;
                m_edits[i].originY += dy;
                found = true;
                break;
            }
        }
        if (!found) {
            for (const auto& p : m_pagePaths) {
                if (p.objectIndex == pathIdx) {
                    PdfTextEditOp op;
                    op.kind = TextEditKind::PathMove;
                    op.pageIndex = m_currentPage;
                    op.objectIndex = pathIdx;
                    op.originX = p.boundsPdf.left() + dx;
                    op.originY = p.boundsPdf.top() + dy;
                    m_edits.append(op);
                    break;
                }
            }
        }
    }
    for (int objIdx : m_blockObjIndices) {
        bool found = false;
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            if (m_edits[i].pageIndex == m_currentPage &&
                m_edits[i].kind != TextEditKind::Add &&
                m_edits[i].kind != TextEditKind::ScanReplace &&
                m_edits[i].objectIndex == objIdx) {
                m_edits[i].originX += dx;
                m_edits[i].originY += dy;
                found = true;
                break;
            }
        }
        if (!found) {
            for (const auto& o : m_pageObjects) {
                if (o.objectIndex == objIdx) {
                    PdfTextEditOp op;
                    op.kind = TextEditKind::Move;
                    op.pageIndex = m_currentPage;
                    op.objectIndex = objIdx;
                    op.newText = o.text;
                    op.stdFont = o.matchedStdFont;
                    op.fontSize = o.fontSize;
                    op.color = o.color;
                    op.originX = o.originX + dx;
                    op.originY = o.originY + dy;
                    m_edits.append(op);
                    break;
                }
            }
        }
    }
    loadCurrentPage(false);
    updatePendingSummary();
}

void EditTextWidget::setEditorMode(EditorMode mode) {
    if (m_mode == mode) return;
    m_mode = mode;
    m_modeTextBtn->setChecked(mode == EditorMode::Text);
    m_modeShapesBtn->setChecked(mode == EditorMode::Shapes);
    m_modeScanBtn->setChecked(mode == EditorMode::ScannedText);
    m_modeBlockBtn->setChecked(mode == EditorMode::BlockSelect);
    m_blockObjIndices.clear();
    m_blockPathIndices.clear();
    m_blockEditIndices.clear();
    m_blockScanWords.clear();
    ++m_blockOcrToken;
    if (m_canvas) m_canvas->setBlockBox(QRectF(), 0);
    m_bgColorRow->setVisible(mode == EditorMode::ScannedText);
    m_scanActionBtn->setVisible(mode == EditorMode::ScannedText && !m_inputPath.isEmpty());

    m_selectedObjIdx = -1;
    m_selectedPathIdx = -1;
    m_selectedScanWordIdx = -1;
    m_selectedAddEditIdx = -1;

    if (mode == EditorMode::BlockSelect) {
        m_scanStatusLbl->setText("Drag a box around text/lines to move together");
    } else if (mode == EditorMode::ScannedText) {
        if (m_scanCache.contains(m_currentPage)) {
            const auto& entry = m_scanCache[m_currentPage];
            m_scanStatusLbl->setText(QString("%1 word%2 detected")
                                         .arg(entry.ocr.words.size())
                                         .arg(entry.ocr.words.size() == 1 ? "" : "s"));
        } else {
            triggerScanForCurrentPage();
        }
    } else if (mode == EditorMode::Shapes) {
        m_scanStatusLbl->setText(QString("%1 vector shape%2")
                                     .arg(m_pagePaths.size())
                                     .arg(m_pagePaths.size() == 1 ? "" : "s"));
    } else {
        m_scanStatusLbl->clear();
    }

    syncEditorFromSelection();
    loadCurrentPage(false);
}

void EditTextWidget::triggerScanForCurrentPage() {
    if (m_inputPath.isEmpty() || m_previewDocId == 0) return;
    if (!OcrEngine::isAvailable()) {
        m_scanStatusLbl->setText("Offline OCR unavailable on this system");
        return;
    }
    if (m_scanCache.contains(m_currentPage)) {
        // Touch MRU
        m_scanCacheOrder.removeAll(m_currentPage);
        m_scanCacheOrder.append(m_currentPage);
        const auto& entry = m_scanCache[m_currentPage];
        m_scanStatusLbl->setText(QString("%1 word%2 detected")
                                     .arg(entry.ocr.words.size())
                                     .arg(entry.ocr.words.size() == 1 ? "" : "s"));
        loadCurrentPage(false);
        return;
    }
    if (m_scanWatcher->isRunning()) return;

    m_scanningPageIdx = m_currentPage;
    m_scanStatusLbl->setText("Scanning page with offline OCR…");
    const QString pdfPath = m_inputPath;
    const int pageIdx = m_currentPage;
    const QSizeF pagePts = m_pageSizePts;

    auto fut = QtConcurrent::run([pdfPath, pageIdx, pagePts]() -> Result<CachedScanPage> {
        PdfiumEngine worker;
        auto openR = worker.openDocument(pdfPath);
        if (openR.isErr()) return Result<CachedScanPage>::err(openR.error());
        const uint64_t docId = openR.value().docId;
        // Render at ~200 DPI (200/72 ≈ 2.78x) for crisp OCR & accurate pixel color sampling
        auto imgR = worker.renderPage(docId, pageIdx, 200.0 / 72.0, ReadingMode::Light);
        worker.closeDocument(docId);
        if (imgR.isErr()) return Result<CachedScanPage>::err(imgR.error());

        QImage pageImg = imgR.value();
        auto ocrR = OcrEngine::recognizeImage(pageImg);
        if (ocrR.isErr()) return Result<CachedScanPage>::err(ocrR.error());

        CachedScanPage entry;
        entry.ocr = std::move(ocrR.value());
        entry.image = std::move(pageImg);
        entry.pagePts = pagePts;
        entry.bytesEstimate = static_cast<qint64>(entry.image.sizeInBytes()) +
                              static_cast<qint64>(entry.ocr.words.size()) * 128LL;
        return Result<CachedScanPage>::ok(std::move(entry));
    });
    m_scanWatcher->setFuture(fut);
}

void EditTextWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ToolTokens t = ToolTokens::forTheme(theme, QColor("#8B5CF6"), QColor("#3B82F6"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.12)" : t.border.name();
    const QString canvasBg = t.isDark ? "#0D1229" : t.inputBg.name();
    const QString popupBg = t.isDark ? "#141A33" : t.panel.name();
    const QString popupHover = t.isDark ? "#1F294D" : t.panelHover.name();

    setStyleSheet(buildToolScreenQss("EditTextScreen", t) + QString(
        "QWidget#EditFooter { background: transparent; border: none; }"
        "QFrame#EditModeBar { background: %1; border: 1px solid %3; border-radius: 10px; }"
        "QPushButton#EditModeBtn {"
        "  background: transparent; color: %2; border: none; border-radius: 7px;"
        "  padding: 0 14px; font-size: 12.5px; font-weight: 600;"
        "}"
        "QPushButton#EditModeBtn:hover { color: %4; background: rgba(139,92,246,0.12); }"
        "QPushButton#EditModeBtn:checked {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #7C3AED, stop:1 #4F46E5);"
        "  color: #FFFFFF;"
        "}"
        "QScrollArea#EditCanvasScroll { background: %5; border: 1px solid %3; border-radius: 14px; }"
        "QPushButton#EditDropZone {"
        "  background: %1; color: %2; border: 2px dashed %3; border-radius: 16px;"
        "  font-size: 13.5px; font-weight: 500; padding: 32px;"
        "}"
        "QPushButton#EditDropZone:hover { border-color: #8B5CF6; background: rgba(139,92,246,0.08); }"
        "QLabel#EditPanelTitle { color: %4; font-size: 14.5px; font-weight: 700; background: transparent; }"
        "QLabel#EditSectionHdr { color: %4; font-size: 12.5px; font-weight: 600; background: transparent; padding-top: 4px; }"
        "QLabel#EditSubsetNote { color: #FBBF24; font-size: 11px; background: rgba(245,158,11,0.12); border-radius: 8px; padding: 6px 8px; }"
        "QLabel#EditSubtleNote { color: %2; font-size: 11.5px; background: transparent; }"
        "QPlainTextEdit#EditTextInput {"
        "  background: %1; color: %4; border: 1px solid %3; border-radius: 10px;"
        "  padding: 8px 10px; font-size: 13px;"
        "}"
        "QPlainTextEdit#EditTextInput:focus { border: 1.5px solid #8B5CF6; }"
        "QPushButton#EditColorChip {"
        "  background: %1; color: %4; border: 1px solid %3; border-radius: 10px;"
        "  font-size: 12px; font-weight: 600; padding: 0 10px; text-align: left;"
        "}"
        "QPushButton#EditColorChip:hover { border-color: #8B5CF6; }"
        "QPushButton#EditStyleToggle {"
        "  background: %1; color: %2; border: 1px solid %3; border-radius: 8px; font-size: 13px;"
        "}"
        "QPushButton#EditStyleToggle:hover { border-color: #8B5CF6; color: %4; }"
        "QPushButton#EditStyleToggle:checked { background: rgba(139,92,246,0.28); color: #FFFFFF; border-color: #8B5CF6; }"
        "QPushButton#EditAccentBtn {"
        "  background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #7C3AED, stop:1 #4F46E5);"
        "  color: #FFFFFF; border: none; border-radius: 9px; font-size: 12.5px; font-weight: 600;"
        "}"
        "QPushButton#EditAccentBtn:hover { background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #8B5CF6, stop:1 #6366F1); }"
        "QPushButton#EditAccentBtn:disabled { background: rgba(148,163,184,0.22); color: %2; }"
        "QPushButton#EditDangerBtn {"
        "  background: rgba(239,68,68,0.14); color: #F87171; border: 1px solid rgba(239,68,68,0.38);"
        "  border-radius: 9px; font-size: 12.5px; font-weight: 600;"
        "}"
        "QPushButton#EditDangerBtn:hover { background: rgba(239,68,68,0.24); }"
        "QPushButton#EditHeaderBtn {"
        "  background: transparent; color: %4; border: 1px solid %3; border-radius: 9px;"
        "  min-height: 34px; padding: 0 14px; font-size: 12.5px; font-weight: 500;"
        "}"
        "QPushButton#EditHeaderBtn:hover:enabled { background: rgba(139,92,246,0.18); border-color: #8B5CF6; color: #FFFFFF; }"
        "QPushButton#EditHeaderBtn:pressed:enabled { background: rgba(139,92,246,0.32); }"
        "QPushButton#EditHeaderBtn:disabled { color: rgba(148,163,184,0.40); border-color: rgba(255,255,255,0.08); }"
        "QPushButton#EditAddDashedBtn {"
        "  background: transparent; color: %4; border: 1.5px dashed %3; border-radius: 10px;"
        "  font-size: 12.5px; font-weight: 500;"
        "}"
        "QPushButton#EditAddDashedBtn:hover { border-color: #8B5CF6; background: rgba(139,92,246,0.08); }"
    ).arg(t.inputBg.name(), t.textSecondary.name(), borderCss, t.textPrimary.name(), canvasBg));

    if (m_fontCombo && m_fontCombo->view()) {
        m_fontCombo->view()->setAutoFillBackground(true);
        m_fontCombo->view()->setStyleSheet(QString(
            "QListView { background-color: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 4px; }"
            "QListView::item { background-color: %1; color: %2; padding: 6px 10px; border-radius: 6px; }"
            "QListView::item:hover { background-color: %4; }"
            "QListView::item:selected { background-color: #8B5CF6; color: #FFFFFF; }"
        ).arg(popupBg, t.textPrimary.name(), borderCss, popupHover));
    }

    updateColorSwatchButton(m_colorBtn, m_activeColor);
    updateColorSwatchButton(m_bgColorBtn, m_activeBgColor);
    m_header->applyTokens(t);
    m_previewBar->applyTokens(t);
}

void EditTextWidget::setPdfPath(const QString& path) {
    loadPdfFile(path);
}

void EditTextWidget::closeFileIfOpen(const QString& path) {
    if (path.isEmpty() || m_inputPath.isEmpty()) return;
    const QString target = QFileInfo(path).absoluteFilePath();
    const QString curIn = QFileInfo(m_inputPath).absoluteFilePath();
    const QString curDisp = m_displayPath.isEmpty() ? QString{} : QFileInfo(m_displayPath).absoluteFilePath();
    if (target.compare(curIn, Qt::CaseInsensitive) == 0 ||
        (!curDisp.isEmpty() && target.compare(curDisp, Qt::CaseInsensitive) == 0)) {
        closePreviewDoc();
        m_inputPath.clear();
        m_displayPath.clear();
        m_pageCount = 0;
        m_edits.clear();
        m_centerStack->setCurrentIndex(0);
        m_header->setFileChip("Choose file…");
        updatePendingSummary();
    }
}

bool EditTextWidget::openPrompt() {
    const QString path = QFileDialog::getOpenFileName(this, "Open PDF to Edit", {}, "PDF Files (*.pdf)");
    if (path.isEmpty()) return false;
    loadPdfFile(path);
    return true;
}

void EditTextWidget::loadPdfFile(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    QString effective = path;
    if (m_resolvePdf) {
        const QString resolved = m_resolvePdf(path);
        if (resolved.isEmpty()) return;
        effective = resolved;
    }

    closePreviewDoc();
    m_displayPath = path;
    m_inputPath = effective;
    m_edits.clear();
    m_undoStack.clear();
    m_redoStack.clear();
    m_selectedObjIdx = -1;
    m_selectedPathIdx = -1;
    m_selectedScanWordIdx = -1;
    m_selectedAddEditIdx = -1;
    m_currentPage = 0;
    m_zoomPercent = 100;

    auto openRes = m_previewEngine.openDocument(m_inputPath);
    if (openRes.isErr()) {
        emit notifyRequested(openRes.error().message, 3);
        return;
    }
    m_previewDocId = openRes.value().docId;
    m_pageCount = openRes.value().pageCount;
    m_pageSizesPts = openRes.value().pageSizesPts;
    if (auto lr = PdfFormEngine::readLinks(m_inputPath); lr.isOk()) {
        m_allLinks = lr.value();
    } else {
        m_allLinks.clear();
    }
    m_header->setFileChip(QString("%1 · %2 %3")
                              .arg(QFileInfo(path).fileName())
                              .arg(m_pageCount)
                              .arg(m_pageCount == 1 ? "page" : "pages"));
    m_centerStack->setCurrentIndex(1);

    loadCurrentPage(true);
    if (m_mode == EditorMode::ScannedText) {
        m_scanActionBtn->show();
        triggerScanForCurrentPage();
    } else if (m_pageObjects.isEmpty() && OcrEngine::isAvailable()) {
        // Auto-suggest Scanned Text mode when a page has zero native vector text objects
        m_scanStatusLbl->setText("Scanned page detected — click Scanned Text to edit");
    } else {
        m_scanStatusLbl->clear();
    }
    syncEditorFromSelection();
    updatePendingSummary();
}

void EditTextWidget::loadCurrentPage(bool forceRender) {
    if (m_inputPath.isEmpty() || m_previewDocId == 0) return;
    m_currentPage = std::clamp(m_currentPage, 0, std::max(0, m_pageCount - 1));

    const int scaleKey = (m_zoomPercent <= 100) ? 150 : (m_zoomPercent <= 160 ? 200 : 250);
    if (forceRender || m_cachedPageIdx != m_currentPage || m_cachedScaleKey != scaleKey) {
        auto r = m_previewEngine.renderPage(m_previewDocId, m_currentPage, scaleKey / 100.0, ReadingMode::Light);
        if (r.isOk()) {
            m_cachedImage = r.value();
            m_cachedPageIdx = m_currentPage;
            m_cachedScaleKey = scaleKey;
        }
        if (m_currentPage >= 0 && m_currentPage < m_pageSizesPts.size()) {
            m_pageSizePts = m_pageSizesPts[m_currentPage];
        }
        auto objs = PdfTextEditEngine::readTextObjects(m_inputPath, m_currentPage);
        m_pageObjects = objs.isOk() ? objs.value() : QVector<PdfTextObjectInfo>{};
        auto paths = PdfTextEditEngine::readPathObjects(m_inputPath, m_currentPage);
        m_pagePaths = paths.isOk() ? paths.value() : QVector<PdfPathObjectInfo>{};

        if (m_mode == EditorMode::Shapes) {
            m_scanStatusLbl->setText(QString("%1 vector shape%2")
                                         .arg(m_pagePaths.size())
                                         .arg(m_pagePaths.size() == 1 ? "" : "s"));
        }
    }

    QVector<OcrWord> words;
    QSize ocrSize;
    if (m_scanCache.contains(m_currentPage)) {
        const auto& entry = m_scanCache[m_currentPage];
        words = entry.ocr.words;
        ocrSize = QSize(entry.ocr.imageWidth, entry.ocr.imageHeight);
    }

    m_previewBar->setPageState(m_currentPage + 1, std::max(1, m_pageCount));
    m_previewBar->setZoomPercent(m_zoomPercent);
    m_canvas->setPageState(m_cachedImage, m_pageSizePts, m_pageObjects, m_pagePaths,
                           words, ocrSize, m_edits, m_currentPage, m_zoomPercent, m_mode);
    m_canvas->setSelection(m_selectedObjIdx, m_selectedPathIdx, m_selectedScanWordIdx, m_selectedAddEditIdx);
}

void EditTextWidget::pushUndoSnapshot() {
    m_undoStack.append(m_edits);
    if (m_undoStack.size() > 30) m_undoStack.removeFirst();
    m_redoStack.clear();
    m_undoBtn->setEnabled(!m_undoStack.isEmpty());
    m_redoBtn->setEnabled(false);
}

void EditTextWidget::undo() {
    if (m_undoStack.isEmpty()) return;
    m_redoStack.append(m_edits);
    m_edits = m_undoStack.takeLast();
    m_undoBtn->setEnabled(!m_undoStack.isEmpty());
    m_redoBtn->setEnabled(!m_redoStack.isEmpty());
    m_selectedObjIdx = -1;
    m_selectedPathIdx = -1;
    m_selectedScanWordIdx = -1;
    m_selectedAddEditIdx = -1;
    m_blockObjIndices.clear();
    m_blockPathIndices.clear();
    m_blockEditIndices.clear();
    m_blockScanWords.clear();
    if (m_canvas) m_canvas->setBlockBox(QRectF(), 0);
    syncEditorFromSelection();
    loadCurrentPage(false);
    updatePendingSummary();
}

void EditTextWidget::redo() {
    if (m_redoStack.isEmpty()) return;
    m_undoStack.append(m_edits);
    m_edits = m_redoStack.takeLast();
    m_undoBtn->setEnabled(!m_undoStack.isEmpty());
    m_redoBtn->setEnabled(!m_redoStack.isEmpty());
    m_blockObjIndices.clear();
    m_blockPathIndices.clear();
    m_blockEditIndices.clear();
    m_blockScanWords.clear();
    if (m_canvas) m_canvas->setBlockBox(QRectF(), 0);
    syncEditorFromSelection();
    loadCurrentPage(false);
    updatePendingSummary();
}

void EditTextWidget::syncEditorFromSelection() {
    m_updatingEditor = true;
    const bool hasPath = (m_selectedPathIdx >= 0);
    const bool hasScanWord = (m_selectedScanWordIdx >= 0 && m_scanCache.contains(m_currentPage) &&
                              m_selectedScanWordIdx < m_scanCache[m_currentPage].ocr.words.size());
    const bool hasAddOrScanEdit = (m_selectedAddEditIdx >= 0 && m_selectedAddEditIdx < m_edits.size());
    const bool hasTextObj = (m_selectedObjIdx >= 0);

    const bool textControlsEnabled = !hasPath;
    m_textEdit->setEnabled(textControlsEnabled);
    m_fontCombo->setEnabled(textControlsEnabled);
    m_sizeSpin->setEnabled(textControlsEnabled);
    m_colorBtn->setEnabled(textControlsEnabled);
    m_boldBtn->setEnabled(textControlsEnabled);
    m_italicBtn->setEnabled(textControlsEnabled);
    m_linkEdit->setEnabled(textControlsEnabled);

    m_applyBtn->setEnabled(hasTextObj || hasScanWord || hasAddOrScanEdit);
    m_deleteBtn->setEnabled(hasTextObj || hasPath || hasScanWord || hasAddOrScanEdit);
    m_deleteBtn->setText(hasPath ? "Delete Shape" : (hasScanWord ? "Erase Word" : "Delete Text"));
    m_subsetNote->hide();

    if (hasPath) {
        const PdfPathObjectInfo* orig = nullptr;
        for (const auto& p : m_pagePaths) {
            if (p.objectIndex == m_selectedPathIdx) { orig = &p; break; }
        }
        if (orig) {
            m_selBadge->setText(QString("%1 (#%2) · %3×%4 pt\nDrag to move or click Delete Shape.")
                                    .arg(orig->label)
                                    .arg(orig->objectIndex)
                                    .arg(QString::number(orig->boundsPdf.width(), 'f', 1))
                                    .arg(QString::number(orig->boundsPdf.height(), 'f', 1)));
        }
        m_textEdit->clear();
        m_linkEdit->clear();
    } else if (hasScanWord) {
        const auto& cache = m_scanCache[m_currentPage];
        const auto& w = cache.ocr.words[m_selectedScanWordIdx];
        const QRectF pdfRect = ocrWordToPdfRect(w, cache.ocr.imageWidth, cache.ocr.imageHeight, m_pageSizePts);
        const QRectF linePdf = findEnclosingLinePdfRect(cache, w, m_pageSizePts);
        const ScannedRegionColors colors = PdfTextEditEngine::sampleRegionColors(cache.image, m_pageSizePts, pdfRect, linePdf);
        const bool hasDescender = w.text.contains(QRegularExpression("[gjpqy]"));
        const double sizeFactor = hasDescender ? 1.08 : 1.28;
        m_selBadge->setText("Scanned word · Background, ink & font matched");
        m_textEdit->setPlainText(w.text);
        m_fontCombo->setCurrentText(colors.suggestedFont);
        m_sizeSpin->setValue(std::clamp(pdfRect.height() * sizeFactor, 6.0, 96.0));
        m_activeColor = colors.foreground;
        m_activeBgColor = colors.background;
        m_subsetNote->setText(QString("Matched %1 · paper %2 · ink %3")
                                  .arg(colors.suggestedFont,
                                       m_activeBgColor.name().toUpper(),
                                       m_activeColor.name().toUpper()));
        m_subsetNote->show();
        m_linkEdit->clear();
    } else if (hasAddOrScanEdit) {
        const auto& e = m_edits[m_selectedAddEditIdx];
        m_selBadge->setText(e.kind == TextEditKind::ScanReplace
                                ? "Editing scanned-text replacement"
                                : "Editing new text object");
        m_textEdit->setPlainText(e.newText);
        m_fontCombo->setCurrentText(e.stdFont);
        m_sizeSpin->setValue(e.fontSize);
        m_activeColor = e.color;
        if (e.kind == TextEditKind::ScanReplace) m_activeBgColor = e.bgColor;
        m_linkEdit->setText(e.linkTarget);
    } else if (hasTextObj) {
        const PdfTextObjectInfo* orig = nullptr;
        for (const auto& o : m_pageObjects) {
            if (o.objectIndex == m_selectedObjIdx) { orig = &o; break; }
        }
        const PdfTextEditOp* latest = nullptr;
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            if (m_edits[i].pageIndex == m_currentPage &&
                m_edits[i].kind != TextEditKind::Add &&
                m_edits[i].kind != TextEditKind::ScanReplace &&
                m_edits[i].objectIndex == m_selectedObjIdx) {
                latest = &m_edits[i];
                break;
            }
        }
        if (orig) {
            m_selBadge->setText(QString("Native text object #%1").arg(orig->objectIndex));
            m_textEdit->setPlainText(latest && latest->kind == TextEditKind::Replace ? latest->newText : orig->text);
            m_fontCombo->setCurrentText(latest ? latest->stdFont : orig->matchedStdFont);
            m_sizeSpin->setValue(latest ? latest->fontSize : orig->fontSize);
            m_activeColor = latest ? latest->color : orig->color;
            const QString rawName = orig->fontName.isEmpty() ? "Unknown" : orig->fontName;
            if (orig->isSubsetted) {
                m_subsetNote->setText(QString("Detected subset font: %1 → matched %2")
                                          .arg(rawName, orig->matchedStdFont));
            } else {
                m_subsetNote->setText(QString("Detected font: %1 → %2")
                                          .arg(rawName, orig->matchedStdFont));
            }
            m_subsetNote->show();
            if (latest && latest->hasLinkOverride) {
                m_linkEdit->setText(latest->linkTarget);
            } else {
                QString existingLink;
                for (const auto& lnk : m_allLinks) {
                    if (lnk.pageIndex == m_currentPage && lnk.rectPdf.intersects(orig->boundsPdf.adjusted(-2, -2, 2, 2))) {
                        existingLink = (lnk.kind == PdfLinkKind::Uri)
                            ? lnk.uri
                            : QString("page:%1").arg(lnk.targetPageIndex + 1);
                        break;
                    }
                }
                m_linkEdit->setText(existingLink);
            }
        }
    } else {
        if (m_mode == EditorMode::Shapes) {
            m_selBadge->setText(m_pagePaths.isEmpty() && !m_inputPath.isEmpty()
                ? "No vector lines or shapes found on this page."
                : "Click any underline, divider, or shape to select, move, or delete it.");
        } else if (m_mode == EditorMode::ScannedText) {
            m_selBadge->setText("Click any highlighted scanned word to edit with matched paper background.");
        } else {
            m_selBadge->setText(m_pageObjects.isEmpty() && !m_inputPath.isEmpty()
                ? "No editable vector text on this page. Switch to Scanned Text to edit printed pages."
                : "Click any text on the page to edit");
        }
        m_textEdit->clear();
        m_linkEdit->clear();
    }

    updateColorSwatchButton(m_colorBtn, m_activeColor);
    updateColorSwatchButton(m_bgColorBtn, m_activeBgColor);
    const QString cf = m_fontCombo->currentText();
    m_boldBtn->setChecked(cf.contains("Bold"));
    m_italicBtn->setChecked(cf.contains("Italic") || cf.contains("Oblique"));
    m_updatingEditor = false;
}

void EditTextWidget::applyCurrentEditorChange() {
    if (m_updatingEditor) return;
    const QString txt = m_textEdit->toPlainText();

    if (m_selectedScanWordIdx >= 0 && m_scanCache.contains(m_currentPage) &&
        m_selectedScanWordIdx < m_scanCache[m_currentPage].ocr.words.size()) {
        const auto& cache = m_scanCache[m_currentPage];
        const auto& w = cache.ocr.words[m_selectedScanWordIdx];
        const QRectF maskPdf = ocrWordToPdfRect(w, cache.ocr.imageWidth, cache.ocr.imageHeight, m_pageSizePts);
        pushUndoSnapshot();
        PdfTextEditOp op;
        op.kind = TextEditKind::ScanReplace;
        op.pageIndex = m_currentPage;
        op.newText = txt;
        op.stdFont = m_fontCombo->currentText();
        op.fontSize = m_sizeSpin->value();
        op.color = m_activeColor;
        op.bgColor = m_activeBgColor;
        op.maskRectPdf = maskPdf;
        op.originX = maskPdf.left();
        op.originY = maskPdf.top() + maskPdf.height() * 0.16;
        op.linkTarget = m_linkEdit->text().trimmed();
        op.hasLinkOverride = !op.linkTarget.isEmpty();
        m_edits.append(op);
        m_selectedScanWordIdx = -1;
        m_selectedAddEditIdx = static_cast<int>(m_edits.size()) - 1;
        syncEditorFromSelection();
        loadCurrentPage(false);
        updatePendingSummary();
        return;
    }

    if (m_selectedAddEditIdx >= 0 && m_selectedAddEditIdx < m_edits.size()) {
        pushUndoSnapshot();
        auto& e = m_edits[m_selectedAddEditIdx];
        e.newText = txt;
        e.stdFont = m_fontCombo->currentText();
        e.fontSize = m_sizeSpin->value();
        e.color = m_activeColor;
        if (e.kind == TextEditKind::ScanReplace) e.bgColor = m_activeBgColor;
        e.linkTarget = m_linkEdit->text().trimmed();
        e.hasLinkOverride = true;
        loadCurrentPage(false);
        updatePendingSummary();
        return;
    }

    if (m_selectedObjIdx < 0) return;
    const PdfTextObjectInfo* orig = nullptr;
    for (const auto& o : m_pageObjects) {
        if (o.objectIndex == m_selectedObjIdx) { orig = &o; break; }
    }
    if (!orig) return;

    pushUndoSnapshot();
    PdfTextEditOp op;
    op.kind = txt.isEmpty() ? TextEditKind::Delete : TextEditKind::Replace;
    op.pageIndex = m_currentPage;
    op.objectIndex = m_selectedObjIdx;
    op.newText = txt;
    op.stdFont = m_fontCombo->currentText();
    op.fontSize = m_sizeSpin->value();
    op.color = m_activeColor;
    op.linkTarget = m_linkEdit->text().trimmed();
    op.hasLinkOverride = true;
    op.originX = orig->originX;
    op.originY = orig->originY;
    for (int i = m_edits.size() - 1; i >= 0; --i) {
        if (m_edits[i].pageIndex == m_currentPage &&
            m_edits[i].kind != TextEditKind::Add &&
            m_edits[i].kind != TextEditKind::ScanReplace &&
            m_edits[i].objectIndex == m_selectedObjIdx) {
            op.originX = m_edits[i].originX;
            op.originY = m_edits[i].originY;
            break;
        }
    }
    m_edits.append(op);
    loadCurrentPage(false);
    updatePendingSummary();
}

void EditTextWidget::deleteSelectedObject() {
    if (m_selectedPathIdx >= 0) {
        pushUndoSnapshot();
        PdfTextEditOp op;
        op.kind = TextEditKind::PathDelete;
        op.pageIndex = m_currentPage;
        op.objectIndex = m_selectedPathIdx;
        m_edits.append(op);
        m_selectedPathIdx = -1;
        syncEditorFromSelection();
        loadCurrentPage(false);
        updatePendingSummary();
        return;
    }
    if (m_selectedScanWordIdx >= 0 && m_scanCache.contains(m_currentPage) &&
        m_selectedScanWordIdx < m_scanCache[m_currentPage].ocr.words.size()) {
        const auto& cache = m_scanCache[m_currentPage];
        const auto& w = cache.ocr.words[m_selectedScanWordIdx];
        const QRectF maskPdf = ocrWordToPdfRect(w, cache.ocr.imageWidth, cache.ocr.imageHeight, m_pageSizePts);
        pushUndoSnapshot();
        PdfTextEditOp op;
        op.kind = TextEditKind::ScanReplace;
        op.pageIndex = m_currentPage;
        op.newText.clear(); // Pure background-matched erase patch
        op.bgColor = m_activeBgColor;
        op.maskRectPdf = maskPdf;
        op.originX = maskPdf.left();
        op.originY = maskPdf.top();
        m_edits.append(op);
        m_selectedScanWordIdx = -1;
        syncEditorFromSelection();
        loadCurrentPage(false);
        updatePendingSummary();
        return;
    }
    if (m_selectedAddEditIdx >= 0 && m_selectedAddEditIdx < m_edits.size()) {
        pushUndoSnapshot();
        m_edits.removeAt(m_selectedAddEditIdx);
        m_selectedAddEditIdx = -1;
        syncEditorFromSelection();
        loadCurrentPage(false);
        updatePendingSummary();
        return;
    }
    if (m_selectedObjIdx < 0) return;
    pushUndoSnapshot();
    PdfTextEditOp op;
    op.kind = TextEditKind::Delete;
    op.pageIndex = m_currentPage;
    op.objectIndex = m_selectedObjIdx;
    m_edits.append(op);
    loadCurrentPage(false);
    updatePendingSummary();
}

void EditTextWidget::addNewTextObject() {
    if (m_inputPath.isEmpty()) return;
    pushUndoSnapshot();
    PdfTextEditOp op;
    op.kind = TextEditKind::Add;
    op.pageIndex = m_currentPage;
    op.newText = m_textEdit->toPlainText().trimmed().isEmpty() ? "New text" : m_textEdit->toPlainText().trimmed();
    op.stdFont = m_fontCombo->currentText();
    op.fontSize = m_sizeSpin->value();
    op.color = m_activeColor;
    op.originX = 72.0;
    op.originY = std::max(72.0, m_pageSizePts.height() - 96.0);
    m_edits.append(op);
    m_selectedObjIdx = -1;
    m_selectedPathIdx = -1;
    m_selectedScanWordIdx = -1;
    m_selectedAddEditIdx = static_cast<int>(m_edits.size()) - 1;
    syncEditorFromSelection();
    loadCurrentPage(false);
    updatePendingSummary();
}

void EditTextWidget::updatePendingSummary() {
    const int n = static_cast<int>(m_edits.size());
    m_pendingLbl->setText(n == 0 ? "No unsaved edits" : QString("%1 pending edit(s)").arg(n));
    m_saveInPlaceBtn->setEnabled(!m_inputPath.isEmpty() && n > 0);
    m_saveBtn->setEnabled(!m_inputPath.isEmpty() && n > 0);
}

void EditTextWidget::saveInPlace() {
    saveEditedPdf(true);
}

void EditTextWidget::saveEditedPdf(bool inPlace) {
    if (m_inputPath.isEmpty()) return;

    // Auto-apply any unapplied text edit sitting in the inspector before saving
    if (m_selectedAddEditIdx >= 0 && m_selectedAddEditIdx < m_edits.size()) {
        const auto& e = m_edits[m_selectedAddEditIdx];
        if (m_textEdit->toPlainText() != e.newText ||
            m_fontCombo->currentText() != e.stdFont ||
            std::abs(m_sizeSpin->value() - e.fontSize) > 0.01 ||
            m_activeColor != e.color ||
            (e.kind == TextEditKind::ScanReplace && m_activeBgColor != e.bgColor)) {
            applyCurrentEditorChange();
        }
    } else if (m_selectedScanWordIdx >= 0 && m_scanCache.contains(m_currentPage) &&
               m_selectedScanWordIdx < m_scanCache[m_currentPage].ocr.words.size()) {
        applyCurrentEditorChange();
    } else if (m_selectedObjIdx >= 0) {
        QString curText;
        for (const auto& o : m_pageObjects) {
            if (o.objectIndex == m_selectedObjIdx) { curText = o.text; break; }
        }
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            if (m_edits[i].pageIndex == m_currentPage &&
                m_edits[i].kind != TextEditKind::Add &&
                m_edits[i].kind != TextEditKind::ScanReplace &&
                m_edits[i].objectIndex == m_selectedObjIdx) {
                if (m_edits[i].kind == TextEditKind::Replace) curText = m_edits[i].newText;
                break;
            }
        }
        if (m_textEdit->toPlainText() != curText) {
            applyCurrentEditorChange();
        }
    }

    if (m_edits.isEmpty()) return;

    const QFileInfo fi(m_displayPath.isEmpty() ? m_inputPath : m_displayPath);
    QString outPath = m_inputPath;
    bool overwriteOriginal = inPlace;

    if (inPlace) {
        const auto reply = QMessageBox::question(
            this,
            "Save Changes In-Place",
            QString("Save %1 edit(s) directly into:\n%2\n\nThis will overwrite the original file.")
                .arg(m_edits.size())
                .arg(fi.absoluteFilePath()),
            QMessageBox::Save | QMessageBox::Cancel,
            QMessageBox::Save);
        if (reply != QMessageBox::Save) return;
    } else {
        const QString suggested = fi.absolutePath() + "/" + fi.completeBaseName() + "_edited.pdf";
        outPath = QFileDialog::getSaveFileName(this, "Save Edited PDF As", suggested, "PDF Files (*.pdf)");
        if (outPath.isEmpty()) return;
        if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

        if (QFileInfo(outPath).absoluteFilePath().compare(
                QFileInfo(m_inputPath).absoluteFilePath(), Qt::CaseInsensitive) == 0) {
            const auto reply = QMessageBox::question(
                this,
                "Overwrite Original PDF",
                QString("Overwrite the original file?\n%1").arg(outPath),
                QMessageBox::Yes | QMessageBox::Cancel,
                QMessageBox::Cancel);
            if (reply != QMessageBox::Yes) return;
            overwriteOriginal = true;
        }
    }

    if (m_closeOpenFile) {
        m_closeOpenFile(outPath);
    }
    if (overwriteOriginal) {
        closePreviewDoc();
    }

    auto res = PdfTextEditEngine::applyEdits(m_inputPath, outPath, m_edits, overwriteOriginal);
    if (res.isErr()) {
        if (overwriteOriginal) loadPdfFile(m_displayPath);
        emit notifyRequested(res.error().message, 3);
        return;
    }

    bool linksChanged = false;
    QVector<PdfLinkInfo> updatedLinks = m_allLinks;
    for (const auto& op : m_edits) {
        // Move overlapping /Link annotations along with moved/replaced native text
        if ((op.kind == TextEditKind::Move || (op.kind == TextEditKind::Replace && !op.hasLinkOverride)) &&
            op.pageIndex == m_currentPage) {
            for (const auto& obj : m_pageObjects) {
                if (obj.objectIndex == op.objectIndex) {
                    const double dx = op.originX - obj.originX;
                    const double dy = op.originY - obj.originY;
                    if (std::abs(dx) > 0.25 || std::abs(dy) > 0.25) {
                        for (auto& l : updatedLinks) {
                            if (l.pageIndex == op.pageIndex &&
                                l.rectPdf.intersects(obj.boundsPdf.adjusted(-2, -2, 2, 2))) {
                                l.rectPdf.translate(dx, dy);
                                linksChanged = true;
                            }
                        }
                    }
                    break;
                }
            }
        }
        // Also remove any /Link annotation sitting under deleted native text
        if (op.kind == TextEditKind::Delete && op.pageIndex == m_currentPage) {
            for (const auto& obj : m_pageObjects) {
                if (obj.objectIndex == op.objectIndex) {
                    const auto before = updatedLinks.size();
                    updatedLinks.erase(std::remove_if(updatedLinks.begin(), updatedLinks.end(),
                        [&](const PdfLinkInfo& l) {
                            return l.pageIndex == op.pageIndex &&
                                   l.rectPdf.intersects(obj.boundsPdf.adjusted(-2, -2, 2, 2));
                        }), updatedLinks.end());
                    if (updatedLinks.size() != before) linksChanged = true;
                    break;
                }
            }
        }
        if (!op.hasLinkOverride) continue;
        const double estW = std::max(24.0, op.newText.size() * op.fontSize * 0.54);
        const QRectF targetRect(op.originX, op.originY - op.fontSize * 0.2, estW, op.fontSize * 1.2);
        updatedLinks.erase(std::remove_if(updatedLinks.begin(), updatedLinks.end(),
            [&](const PdfLinkInfo& l) {
                return l.pageIndex == op.pageIndex && l.rectPdf.intersects(targetRect.adjusted(-2, -2, 2, 2));
            }), updatedLinks.end());
        linksChanged = true;

        const QString lt = op.linkTarget.trimmed();
        if (!lt.isEmpty() && op.kind != TextEditKind::Delete && op.kind != TextEditKind::PathDelete) {
            PdfLinkInfo nl;
            nl.id = QString("edit_%1").arg(updatedLinks.size() + 1);
            nl.pageIndex = op.pageIndex;
            nl.rectPdf = targetRect;
            if (lt.startsWith("page:", Qt::CaseInsensitive)) {
                bool ok = false;
                const int pNum = lt.mid(5).trimmed().toInt(&ok);
                if (ok && pNum >= 1 && pNum <= m_pageCount) {
                    nl.kind = PdfLinkKind::InternalPage;
                    nl.targetPageIndex = pNum - 1;
                    updatedLinks.append(nl);
                }
            } else {
                nl.kind = PdfLinkKind::Uri;
                nl.uri = lt.contains("://") ? lt : ("https://" + lt);
                updatedLinks.append(nl);
            }
        }
    }
    if (linksChanged) {
        PdfFormEngine::writeLinks(outPath, outPath, updatedLinks, true);
    }

    if (overwriteOriginal) {
        loadPdfFile(m_displayPath);
    }
    emit notifyRequested(QString("Saved %1 edit(s) → %2").arg(res.value()).arg(QFileInfo(outPath).fileName()), 1);
    emit outputFileCreated(outPath, "Edited PDF Saved");
    emit openGeneratedPdfRequested(outPath);
}

void EditTextWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls()) event->acceptProposedAction();
}

void EditTextWidget::dropEvent(QDropEvent* event) {
    const auto urls = event->mimeData()->urls();
    if (!urls.isEmpty()) loadPdfFile(urls.first().toLocalFile());
}

bool EditTextWidget::eventFilter(QObject* watched, QEvent* event) {
    if (m_centerStack->currentIndex() == 1 &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        QWidget* fw = QApplication::focusWidget();
        const bool typing = fw && (qobject_cast<QPlainTextEdit*>(fw) ||
                                   qobject_cast<QLineEdit*>(fw) ||
                                   qobject_cast<QDoubleSpinBox*>(fw));
        if (!typing) {
            auto* ke = static_cast<QKeyEvent*>(event);
            const int k = ke->key();
            if (k == Qt::Key_Delete) {
                const bool hasSel = (m_selectedObjIdx >= 0 || m_selectedPathIdx >= 0 ||
                                     m_selectedScanWordIdx >= 0 || m_selectedAddEditIdx >= 0);
                if (hasSel) {
                    if (event->type() == QEvent::ShortcutOverride) { event->accept(); return true; }
                    deleteSelectedObject();
                    return true;
                }
            }
            // Arrow-key micro-nudge for Block Select, native text, lines/shapes, or added/scanned text
            // (Arrow = 1.0 pt, Shift + Arrow = 0.25 pt fine precision step)
            const bool hasBlock = (m_mode == EditorMode::BlockSelect &&
                                   (!m_blockObjIndices.isEmpty() || !m_blockPathIndices.isEmpty() ||
                                    !m_blockEditIndices.isEmpty() || !m_blockScanWords.isEmpty()));
            if (hasBlock || m_selectedObjIdx >= 0 || m_selectedPathIdx >= 0 || m_selectedAddEditIdx >= 0) {
                if (k == Qt::Key_Up || k == Qt::Key_Down || k == Qt::Key_Left || k == Qt::Key_Right) {
                    if (event->type() == QEvent::ShortcutOverride) { event->accept(); return true; }
                    const double step = (ke->modifiers() & Qt::ShiftModifier) ? 0.25 : 1.0;
                    const double dx = (k == Qt::Key_Right) ? step : ((k == Qt::Key_Left) ? -step : 0.0);
                    const double dy = (k == Qt::Key_Up) ? step : ((k == Qt::Key_Down) ? -step : 0.0);
                    if (hasBlock) {
                        moveBlockBy(dx, dy, true);
                        m_pendingBlockBaseBox.translate(dx, dy);
                        m_canvas->setBlockBox(m_pendingBlockBaseBox, m_pendingBlockBaseCount);
                        return true;
                    }
                    if (m_selectedAddEditIdx >= 0 && m_selectedAddEditIdx < m_edits.size()) {
                        m_edits[m_selectedAddEditIdx].originX += dx;
                        m_edits[m_selectedAddEditIdx].originY += dy;
                    } else if (m_selectedPathIdx >= 0) {
                        bool found = false;
                        for (int i = m_edits.size() - 1; i >= 0; --i) {
                            if (m_edits[i].pageIndex == m_currentPage &&
                                m_edits[i].kind == TextEditKind::PathMove &&
                                m_edits[i].objectIndex == m_selectedPathIdx) {
                                m_edits[i].originX += dx;
                                m_edits[i].originY += dy;
                                found = true;
                                break;
                            }
                        }
                        if (!found) {
                            for (const auto& p : m_pagePaths) {
                                if (p.objectIndex == m_selectedPathIdx) {
                                    PdfTextEditOp op;
                                    op.kind = TextEditKind::PathMove;
                                    op.pageIndex = m_currentPage;
                                    op.objectIndex = m_selectedPathIdx;
                                    op.originX = p.boundsPdf.left() + dx;
                                    op.originY = p.boundsPdf.top() + dy;
                                    m_edits.append(op);
                                    break;
                                }
                            }
                        }
                    } else if (m_selectedObjIdx >= 0) {
                        bool found = false;
                        for (int i = m_edits.size() - 1; i >= 0; --i) {
                            if (m_edits[i].pageIndex == m_currentPage &&
                                m_edits[i].kind != TextEditKind::Add &&
                                m_edits[i].kind != TextEditKind::ScanReplace &&
                                m_edits[i].objectIndex == m_selectedObjIdx) {
                                m_edits[i].originX += dx;
                                m_edits[i].originY += dy;
                                found = true;
                                break;
                            }
                        }
                        if (!found) {
                            for (const auto& o : m_pageObjects) {
                                if (o.objectIndex == m_selectedObjIdx) {
                                    PdfTextEditOp op;
                                    op.kind = TextEditKind::Move;
                                    op.pageIndex = m_currentPage;
                                    op.objectIndex = m_selectedObjIdx;
                                    op.newText = o.text;
                                    op.stdFont = o.matchedStdFont;
                                    op.fontSize = o.fontSize;
                                    op.color = o.color;
                                    op.originX = o.originX + dx;
                                    op.originY = o.originY + dy;
                                    m_edits.append(op);
                                    break;
                                }
                            }
                        }
                    }
                    loadCurrentPage(false);
                    updatePendingSummary();
                    return true;
                }
            }
            if (m_pageCount > 1 &&
                (k == Qt::Key_Left || k == Qt::Key_PageUp || k == Qt::Key_Right || k == Qt::Key_PageDown)) {
                if (event->type() == QEvent::ShortcutOverride) { event->accept(); return true; }
                const int next = (k == Qt::Key_Left || k == Qt::Key_PageUp)
                    ? std::max(0, m_currentPage - 1)
                    : std::min(m_pageCount - 1, m_currentPage + 1);
                if (next != m_currentPage) {
                    m_currentPage = next;
                    loadCurrentPage(true);
                    if (m_mode == EditorMode::ScannedText) triggerScanForCurrentPage();
                }
                return true;
            }
        }
    }
    if (m_canvasScroll && watched == m_canvasScroll->viewport() &&
        event->type() == QEvent::Wheel && m_centerStack->currentIndex() == 1) {
        auto* we = static_cast<QWheelEvent*>(event);
        if (we->modifiers() & Qt::ControlModifier) {
            m_zoomPercent = std::clamp(m_zoomPercent + (we->angleDelta().y() > 0 ? 15 : -15), 50, 250);
            loadCurrentPage(false);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace pdfstudio
