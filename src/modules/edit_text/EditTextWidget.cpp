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
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

namespace pdfstudio {

class EditTextCanvas : public QWidget {
public:
    explicit EditTextCanvas(QWidget* parent = nullptr) : QWidget(parent) {
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    void setPageState(const QImage& img,
                      const QSizeF& pagePts,
                      const QVector<PdfTextObjectInfo>& objects,
                      const QVector<PdfTextEditOp>& allEdits,
                      int pageIndex,
                      int zoomPercent) {
        m_pageImg = img;
        m_pagePts = (pagePts.width() > 1 && pagePts.height() > 1) ? pagePts : QSizeF(612, 792);
        m_objects = objects;
        m_edits = allEdits;
        m_pageIndex = pageIndex;
        m_zoom = std::clamp(zoomPercent, 50, 250) / 100.0;
        const QSize target(
            std::max(100, qRound(m_pagePts.width() * (96.0 / 72.0) * m_zoom)),
            std::max(100, qRound(m_pagePts.height() * (96.0 / 72.0) * m_zoom)));
        setFixedSize(target);
        update();
    }

    void setSelection(int objIdx, int addEditIdx) {
        m_selObjIdx = objIdx;
        m_selAddIdx = addEditIdx;
        update();
    }

    std::function<void(int objIdx, int addEditIdx)> onSelect;
    std::function<void(int objIdx, int addEditIdx, double newOriginX, double newOriginY)> onMoved;

protected:
    double pxPerPt() const {
        return (m_pagePts.width() > 0) ? (width() / m_pagePts.width()) : 1.0;
    }

    QRectF pdfToScreen(const QRectF& pr) const {
        const double s = pxPerPt();
        return QRectF(pr.left() * s,
                      (m_pagePts.height() - pr.bottom()) * s,
                      pr.width() * s,
                      pr.height() * s);
    }

    QPointF screenToPdf(const QPointF& sp) const {
        const double s = pxPerPt();
        return QPointF(sp.x() / s, m_pagePts.height() - (sp.y() / s));
    }

    const PdfTextEditOp* findObjEdit(int objIdx) const {
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            const auto& e = m_edits[i];
            if (e.pageIndex == m_pageIndex && e.kind != TextEditKind::Add && e.objectIndex == objIdx) {
                return &e;
            }
        }
        return nullptr;
    }

    int hitAddEdit(const QPointF& pdfPt) const {
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            const auto& e = m_edits[i];
            if (e.pageIndex != m_pageIndex || e.kind != TextEditKind::Add) continue;
            QRectF r = e.previewBoundsPdf;
            if (r.isEmpty()) r = QRectF(e.originX, e.originY, std::max(40.0, e.newText.size() * e.fontSize * 0.55), e.fontSize * 1.25);
            if (r.adjusted(-3, -3, 3, 3).contains(pdfPt)) return i;
        }
        return -1;
    }

    int hitObject(const QPointF& pdfPt) const {
        for (int i = m_objects.size() - 1; i >= 0; --i) {
            const auto& o = m_objects[i];
            QRectF hitRect = o.boundsPdf;
            if (const auto* ed = findObjEdit(o.objectIndex)) {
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

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF pdfPt = screenToPdf(event->position());
#else
        const QPointF pdfPt = screenToPdf(event->localPos());
#endif

        const int hitAdd = hitAddEdit(pdfPt);
        if (hitAdd >= 0) {
            m_selObjIdx = -1;
            m_selAddIdx = hitAdd;
            m_dragging = true;
            m_dragStartPdf = pdfPt;
            m_dragStartOrigin = QPointF(m_edits[hitAdd].originX, m_edits[hitAdd].originY);
            if (onSelect) onSelect(-1, hitAdd);
            update();
            return;
        }

        const int hitObj = hitObject(pdfPt);
        m_selObjIdx = hitObj;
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
        if (onSelect) onSelect(m_selObjIdx, m_selAddIdx);
        update();
    }

    void mouseMoveEvent(QMouseEvent* event) override {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF pdfPt = screenToPdf(event->position());
#else
        const QPointF pdfPt = screenToPdf(event->localPos());
#endif
        if (m_dragging) {
            const QPointF delta = pdfPt - m_dragStartPdf;
            if (delta.manhattanLength() > 1.5 && onMoved) {
                setCursor(Qt::SizeAllCursor);
                double nx = m_dragStartOrigin.x() + delta.x();
                double ny = m_dragStartOrigin.y() + delta.y();

                // Smart horizontal & vertical alignment snapping (within 5 pt tolerance)
                constexpr double kSnapTol = 5.0;
                m_hasSnapX = false;
                m_hasSnapY = false;
                double bestDx = kSnapTol + 1.0;
                double bestDy = kSnapTol + 1.0;

                // Snap left edge to page margins or other text objects' left edge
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
                    if (ed.pageIndex != m_pageIndex || ed.kind != TextEditKind::Add) continue;
                    trySnapX(ed.originX);
                    trySnapY(ed.originY);
                }

                onMoved(m_selObjIdx, m_selAddIdx, nx, ny);
                update();
            }
            return;
        }
        const int hAdd = hitAddEdit(pdfPt);
        const int hObj = (hAdd >= 0) ? -1 : hitObject(pdfPt);
        if (hAdd != m_hoverAddIdx || hObj != m_hoverObjIdx) {
            m_hoverAddIdx = hAdd;
            m_hoverObjIdx = hObj;
            setCursor((hAdd >= 0 || hObj >= 0) ? Qt::IBeamCursor : Qt::ArrowCursor);
            update();
        }
    }

    void mouseReleaseEvent(QMouseEvent*) override {
        m_dragging = false;
        m_hasSnapX = false;
        m_hasSnapY = false;
        setCursor((m_hoverAddIdx >= 0 || m_hoverObjIdx >= 0) ? Qt::IBeamCursor : Qt::ArrowCursor);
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

        // Pass 1: erase ALL original bounding boxes FIRST so a neighboring object's
        // white cover box never clips moved/replaced text drawn in Pass 2!
        for (const auto& obj : m_objects) {
            const auto* ed = findObjEdit(obj.objectIndex);
            if (!ed) continue;
            const QRectF sr = pdfToScreen(obj.boundsPdf);
            if (ed->kind == TextEditKind::Delete) {
                p.fillRect(sr.adjusted(-1, -1, 1, 1), QColor(255, 255, 255, 240));
                p.setPen(QPen(QColor(239, 68, 68, 190), 1.3, Qt::DashLine));
                p.drawRect(sr);
            } else if (ed->kind == TextEditKind::Replace || ed->kind == TextEditKind::Move) {
                p.fillRect(sr.adjusted(-1, -1, 1, 1), QColor(255, 255, 255, 245));
            }
        }

        // Pass 2: draw all live moved/replaced text strings and hover/selection outlines ON TOP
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
            } else if (isHover) {
                p.setPen(QPen(QColor(139, 92, 246, 150), 1.2, Qt::DashLine));
                p.setBrush(QColor(139, 92, 246, 12));
                p.drawRoundedRect(selRect.adjusted(-1, -1, 1, 1), 2, 2);
            }
        }

        // Draw newly added vector text previews
        for (int i = 0; i < m_edits.size(); ++i) {
            const auto& ed = m_edits[i];
            if (ed.pageIndex != m_pageIndex || ed.kind != TextEditKind::Add) continue;
            p.setFont(makePreviewFont(ed.stdFont, ed.fontSize));
            p.setPen(ed.color);
            const QPointF baseline(ed.originX * s, (m_pagePts.height() - ed.originY) * s);
            p.drawText(baseline, ed.newText);

            const QFontMetricsF fm(p.font());
            const QRectF br = QRectF(baseline.x(), baseline.y() - fm.ascent(),
                                     std::max(24.0, fm.horizontalAdvance(ed.newText)), fm.height());
            const bool isSel = (i == m_selAddIdx);
            const bool isHover = (i == m_hoverAddIdx && !isSel);
            if (isSel || isHover) {
                p.setPen(QPen(QColor("#8B5CF6"), isSel ? 2.0 : 1.2, isSel ? Qt::SolidLine : Qt::DashLine));
                p.setBrush(QColor(139, 92, 246, isSel ? 20 : 10));
                p.drawRoundedRect(br.adjusted(-2, -2, 2, 2), 3, 3);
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
    QVector<PdfTextEditOp> m_edits;
    int m_pageIndex = 0;
    double m_zoom = 1.0;
    int m_selObjIdx = -1;
    int m_selAddIdx = -1;
    int m_hoverObjIdx = -1;
    int m_hoverAddIdx = -1;
    bool m_dragging = false;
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

    m_centerStack = new QStackedWidget(m_mainCard);
    m_dropZone = new QPushButton(
        "Drop a PDF here to edit its native text\n\nClick any text line to replace, move, restyle, or delete it\n100% offline processing",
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

    // Sleek panel header matching our reference design
    auto* phRow = new QHBoxLayout();
    phRow->setSpacing(10);
    auto* phIcon = new QLabel(inner);
    phIcon->setFixedSize(34, 34);
    phIcon->setAlignment(Qt::AlignCenter);
    phIcon->setStyleSheet("background: rgba(139,92,246,0.18); border: 1px solid rgba(139,92,246,0.35); border-radius: 9px;");
    phIcon->setPixmap(Icons::get(IconId::TypeText, QColor("#C4B5FD"), 17).pixmap(17, 17));
    auto* phTextCol = new QVBoxLayout();
    phTextCol->setSpacing(1);
    auto* phTitle = new QLabel("Edit Text", inner);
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
    auto* colLbl = new QLabel("Color", inner);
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

    // Compact Bold / Italic toggles synced to the active Standard-14 font family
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
    m_deleteBtn = new QPushButton("Delete Text", inner);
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

    // Wire canvas
    m_canvas->onSelect = [this](int objIdx, int addEditIdx) {
        m_selectedObjIdx = objIdx;
        m_selectedAddEditIdx = addEditIdx;
        syncEditorFromSelection();
    };
    m_canvas->onMoved = [this](int objIdx, int addEditIdx, double nx, double ny) {
        if (addEditIdx >= 0 && addEditIdx < m_edits.size()) {
            m_edits[addEditIdx].originX = nx;
            m_edits[addEditIdx].originY = ny;
        } else if (objIdx >= 0) {
            // Find existing edit or create Replace edit with original text
            bool found = false;
            for (int i = m_edits.size() - 1; i >= 0; --i) {
                if (m_edits[i].pageIndex == m_currentPage && m_edits[i].kind != TextEditKind::Add &&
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
                        // Move-only preserves the original embedded font, kerning, glyphs, and color!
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
        m_canvas->setPageState(m_cachedImage, m_pageSizePts, m_pageObjects, m_edits, m_currentPage, m_zoomPercent);
        updatePendingSummary();
    };

    connect(m_previewBar, &ToolPreviewBar::prevPageRequested, this, [this] {
        if (m_currentPage > 0) { --m_currentPage; loadCurrentPage(); }
    });
    connect(m_previewBar, &ToolPreviewBar::nextPageRequested, this, [this] {
        if (m_currentPage + 1 < m_pageCount) { ++m_currentPage; loadCurrentPage(); }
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
        // When current color is pure black (Value=0), open picker with a bright default so dragging works on first click
        const QColor startColor = (m_activeColor.value() == 0) ? QColor("#2563EB") : m_activeColor;
        const QColor picked = QColorDialog::getColor(startColor, this, "Text Color");
        if (picked.isValid()) {
            m_activeColor = picked;
            m_colorBtn->setText("  " + m_activeColor.name().toUpper());
            QPixmap dot(14, 14);
            dot.fill(Qt::transparent);
            QPainter dp(&dot);
            dp.setRenderHint(QPainter::Antialiasing, true);
            dp.setPen(QPen(QColor(255, 255, 255, 110), 1.0));
            dp.setBrush(m_activeColor);
            dp.drawEllipse(1, 1, 12, 12);
            m_colorBtn->setIcon(QIcon(dot));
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
    closePreviewDoc();
}

void EditTextWidget::closePreviewDoc() {
    if (m_previewDocId != 0) {
        m_previewEngine.closeDocument(m_previewDocId);
        m_previewDocId = 0;
    }
    m_cachedPageIdx = -1;
    m_cachedScaleKey = -1;
    m_cachedImage = QImage();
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

    m_colorBtn->setText("  " + m_activeColor.name().toUpper());
    {
        QPixmap dot(14, 14);
        dot.fill(Qt::transparent);
        QPainter dp(&dot);
        dp.setRenderHint(QPainter::Antialiasing, true);
        dp.setPen(QPen(QColor(255, 255, 255, 110), 1.0));
        dp.setBrush(m_activeColor);
        dp.drawEllipse(1, 1, 12, 12);
        m_colorBtn->setIcon(QIcon(dot));
    }
    m_header->applyTokens(t);
    m_previewBar->applyTokens(t);
}

void EditTextWidget::setPdfPath(const QString& path) {
    loadPdfFile(path);
}

bool EditTextWidget::openPrompt() {
    const QString path = QFileDialog::getOpenFileName(this, "Open PDF to Edit Text", {}, "PDF Files (*.pdf)");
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
    }

    m_previewBar->setPageState(m_currentPage + 1, std::max(1, m_pageCount));
    m_previewBar->setZoomPercent(m_zoomPercent);
    m_canvas->setPageState(m_cachedImage, m_pageSizePts, m_pageObjects, m_edits, m_currentPage, m_zoomPercent);
    m_canvas->setSelection(m_selectedObjIdx, m_selectedAddEditIdx);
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
    m_selectedAddEditIdx = -1;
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
    syncEditorFromSelection();
    loadCurrentPage(false);
    updatePendingSummary();
}

void EditTextWidget::syncEditorFromSelection() {
    m_updatingEditor = true;
    const bool hasSel = (m_selectedObjIdx >= 0) || (m_selectedAddEditIdx >= 0 && m_selectedAddEditIdx < m_edits.size());
    m_applyBtn->setEnabled(hasSel);
    m_deleteBtn->setEnabled(hasSel);
    m_subsetNote->hide();

    if (m_selectedAddEditIdx >= 0 && m_selectedAddEditIdx < m_edits.size()) {
        const auto& e = m_edits[m_selectedAddEditIdx];
        m_selBadge->setText("Editing new text object");
        m_textEdit->setPlainText(e.newText);
        m_fontCombo->setCurrentText(e.stdFont);
        m_sizeSpin->setValue(e.fontSize);
        m_activeColor = e.color;
        m_linkEdit->setText(e.linkTarget);
    } else if (m_selectedObjIdx >= 0) {
        const PdfTextObjectInfo* orig = nullptr;
        for (const auto& o : m_pageObjects) {
            if (o.objectIndex == m_selectedObjIdx) { orig = &o; break; }
        }
        const PdfTextEditOp* latest = nullptr;
        for (int i = m_edits.size() - 1; i >= 0; --i) {
            if (m_edits[i].pageIndex == m_currentPage && m_edits[i].kind != TextEditKind::Add &&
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
            // Always show the real detected PDF font name!
            const QString rawName = orig->fontName.isEmpty() ? "Unknown" : orig->fontName;
            if (orig->isSubsetted) {
                m_subsetNote->setText(QString("Detected subset font: %1 → matched %2")
                                          .arg(rawName, orig->matchedStdFont));
            } else {
                m_subsetNote->setText(QString("Detected font: %1 → %2")
                                          .arg(rawName, orig->matchedStdFont));
            }
            m_subsetNote->show();
            // Pre-fill any overlapping /Link URL or internal page jump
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
        m_selBadge->setText(m_pageObjects.isEmpty() && !m_inputPath.isEmpty()
            ? "No editable vector text on this page (try OCR for scanned pages)."
            : "Click any text on the page to edit");
        m_textEdit->clear();
        m_linkEdit->clear();
    }

    m_colorBtn->setText("  " + m_activeColor.name().toUpper());
    {
        QPixmap dot(14, 14);
        dot.fill(Qt::transparent);
        QPainter dp(&dot);
        dp.setRenderHint(QPainter::Antialiasing, true);
        dp.setPen(QPen(QColor(255, 255, 255, 110), 1.0));
        dp.setBrush(m_activeColor);
        dp.drawEllipse(1, 1, 12, 12);
        m_colorBtn->setIcon(QIcon(dot));
    }
    const QString cf = m_fontCombo->currentText();
    m_boldBtn->setChecked(cf.contains("Bold"));
    m_italicBtn->setChecked(cf.contains("Italic") || cf.contains("Oblique"));
    m_updatingEditor = false;
}

void EditTextWidget::applyCurrentEditorChange() {
    if (m_updatingEditor) return;
    const QString txt = m_textEdit->toPlainText();

    if (m_selectedAddEditIdx >= 0 && m_selectedAddEditIdx < m_edits.size()) {
        pushUndoSnapshot();
        auto& e = m_edits[m_selectedAddEditIdx];
        e.newText = txt;
        e.stdFont = m_fontCombo->currentText();
        e.fontSize = m_sizeSpin->value();
        e.color = m_activeColor;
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
        if (m_edits[i].pageIndex == m_currentPage && m_edits[i].kind != TextEditKind::Add &&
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
    if (m_inputPath.isEmpty() || m_edits.isEmpty()) return;

    const QFileInfo fi(m_displayPath.isEmpty() ? m_inputPath : m_displayPath);
    QString outPath = m_inputPath;
    bool overwriteOriginal = inPlace;

    if (inPlace) {
        const auto reply = QMessageBox::question(
            this,
            "Save Changes In-Place",
            QString("Save %1 text edit(s) directly into:\n%2\n\nThis will overwrite the original file.")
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
    // Release our own preview handle before replacing the file on disk
    if (overwriteOriginal) {
        closePreviewDoc();
    }

    auto res = PdfTextEditEngine::applyEdits(m_inputPath, outPath, m_edits, overwriteOriginal);
    if (res.isErr()) {
        if (overwriteOriginal) loadPdfFile(m_displayPath);
        emit notifyRequested(res.error().message, 3);
        return;
    }

    // Apply any inline link additions/updates/removals saved with text edits
    bool linksChanged = false;
    QVector<PdfLinkInfo> updatedLinks = m_allLinks;
    for (const auto& op : m_edits) {
        if (!op.hasLinkOverride) continue;
        // Estimate bounding rect for the link hitbox over the edited/new text
        const double estW = std::max(24.0, op.newText.size() * op.fontSize * 0.54);
        const QRectF targetRect(op.originX, op.originY - op.fontSize * 0.2, estW, op.fontSize * 1.2);
        // Remove any previous overlapping link on that page
        updatedLinks.erase(std::remove_if(updatedLinks.begin(), updatedLinks.end(),
            [&](const PdfLinkInfo& l) {
                return l.pageIndex == op.pageIndex && l.rectPdf.intersects(targetRect.adjusted(-2, -2, 2, 2));
            }), updatedLinks.end());
        linksChanged = true;

        const QString lt = op.linkTarget.trimmed();
        if (!lt.isEmpty() && op.kind != TextEditKind::Delete) {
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
    emit notifyRequested(QString("Saved %1 native text edit(s) → %2").arg(res.value()).arg(QFileInfo(outPath).fileName()), 1);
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
    if (m_pageCount > 1 && m_centerStack->currentIndex() == 1 &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        QWidget* fw = QApplication::focusWidget();
        const bool typing = fw && (qobject_cast<QPlainTextEdit*>(fw) || qobject_cast<QDoubleSpinBox*>(fw));
        if (!typing) {
            auto* ke = static_cast<QKeyEvent*>(event);
            const int k = ke->key();
            if (k == Qt::Key_Left || k == Qt::Key_PageUp || k == Qt::Key_Right || k == Qt::Key_PageDown) {
                if (event->type() == QEvent::ShortcutOverride) { event->accept(); return true; }
                const int next = (k == Qt::Key_Left || k == Qt::Key_PageUp)
                    ? std::max(0, m_currentPage - 1)
                    : std::min(m_pageCount - 1, m_currentPage + 1);
                if (next != m_currentPage) { m_currentPage = next; loadCurrentPage(true); }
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
