#pragma once

#include "engines/pdf/IPdfRenderEngine.hpp"
#include "engines/pdf/PdfAnnotationEngine.hpp"
#include "engines/pdf/PdfFormEngine.hpp"
#include "modules/reader/AnnotationToolbar.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QAbstractScrollArea>
#include <QRectF>
#include <QTimer>
#include <QVector>

namespace pdfstudio {

enum class ViewLayout {
    Continuous = 0,
    SinglePage = 1,
    TwoPage = 2
};

enum class FitMode {
    Manual = 0,
    FitWidth = 1,
    FitPage = 2
};

class PdfViewport : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit PdfViewport(DocumentManager* docManager, QWidget* parent = nullptr);

    void setDocument(const DocumentInfo& info);
    void clearDocument();

    [[nodiscard]] uint64_t docId() const noexcept { return m_doc.docId; }
    [[nodiscard]] int pageCount() const noexcept { return m_doc.pageCount; }
    [[nodiscard]] int currentPage() const noexcept { return m_currentPage; }
    [[nodiscard]] double zoom() const noexcept { return m_zoom; }
    [[nodiscard]] ViewLayout viewLayout() const noexcept { return m_layout; }
    [[nodiscard]] FitMode fitMode() const noexcept { return m_fitMode; }
    [[nodiscard]] ReadingMode readingMode() const noexcept { return m_readingMode; }

    void goToPage(int pageIndex);
    void setZoom(double zoom);
    void fitWidth();
    void fitPage();
    void setViewLayout(ViewLayout layout);
    void setReadingMode(ReadingMode mode);

    void setSearchMatches(const QVector<SearchMatch>& matches, int activeIndex);
    void setAnnotationTool(AnnotationTool tool);
    void setAnnotationColor(const QColor& color);
    void setAnnotationStrokeWidth(double widthPts);
    void setPendingAnnotations(const QVector<PdfAnnotation>& pending);
    void setLinks(const QVector<PdfLinkInfo>& links);
    void setTheme(AppTheme theme);
    bool copySelectedText();
    void onPageRendered(uint64_t docId, int pageIndex, int scaleKey, ReadingMode mode, bool isThumbnail);

signals:
    void currentPageChanged(int pageIndex);
    void zoomChanged(double zoom);
    void fitModeChanged(pdfstudio::FitMode mode);
    void annotationCreated(pdfstudio::PdfAnnotation annotation);
    void annotationUpdated(pdfstudio::PdfAnnotation annotation);
    void deleteAnnotationRequested(const QString& annotationId);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void scrollContentsBy(int dx, int dy) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    struct PageRectItem {
        int pageIndex = 0;
        QRectF rect;   // Logical content coordinates
        double zoom = 1.0; // Effective page zoom (differs per page when FitWidth is active in Continuous mode)
    };

    void recomputeLayout();
    void updateScrollBars();
    void requestVisiblePages();
    void updateCurrentPageFromScroll();
    double computeFitZoomForPage(int pageIndex, FitMode mode) const;
    double effectiveRenderScaleForZoom(double pageZoom) const;
    int renderScaleKeyForZoom(double pageZoom) const;
    double effectiveRenderScale() const;
    int renderScaleKey() const;

    DocumentManager* m_docManager = nullptr;
    DocumentInfo m_doc;
    double m_zoom = 1.0;
    ViewLayout m_layout = ViewLayout::Continuous;
    FitMode m_fitMode = FitMode::Manual;
    ReadingMode m_readingMode = ReadingMode::Light;
    int m_currentPage = 0;
    uint64_t m_generation = 0;

    QVector<PageRectItem> m_pageItems;
    QSizeF m_contentSize;

    QVector<SearchMatch> m_searchMatches;
    int m_activeMatchIndex = -1;
    QVector<PdfLinkInfo> m_links;
    QPoint m_pressPos;
    const PdfLinkInfo* linkAtPdfPoint(int pageIndex, const QPointF& pdfPt) const;
    QTimer m_resizeRenderTimer;
    bool m_panning = false;
    QPoint m_lastPanPos;

    // Lightweight interactive annotation state (zero cost when m_annotTool == None)
    AnnotationTool m_annotTool = AnnotationTool::None;
    QColor m_annotColor = QColor("#FFE066");
    double m_annotStrokeWidth = 2.0;
    QVector<PdfAnnotation> m_pendingAnnotations;
    bool m_drawingAnnot = false;
    int m_drawPageIndex = -1;
    QPointF m_drawStartPdf;
    QPointF m_drawCurPdf;
    QVector<QPointF> m_drawInkPts;

    // On-demand PDFium text selection state (zero permanent text cache)
    bool m_selectingText = false;
    int m_selPageIndex = -1;
    int m_selAnchorChar = -1;
    TextSelectionInfo m_activeSelection;

    void showSelectionMenu(const QPoint& globalPos);
    void eraseAtPdfPoint(int pageIndex, const QPointF& pdfPt);

    // Drag-to-move state for StickyNote and FreeText annotations
    bool m_draggingAnnot = false;
    int m_dragAnnotIndex = -1;
    QPointF m_dragStartPdfOffset;
    QRectF m_dragOrigRect;

    // Remembered floating-popup markup colors & theme
    AppTheme m_theme = AppTheme::Light;
    QColor m_hlColor = QColor("#FFE066");
    QColor m_ulColor = QColor("#22C55E");
    QColor m_stColor = QColor("#EF4444");
    bool m_erasing = false;

    static constexpr double kPageGap = 18.0;
    static constexpr double kMargin = 24.0;
};

} // namespace pdfstudio
