#pragma once

#include "engines/pdf/IPdfRenderEngine.hpp"
#include "services/DocumentManager.hpp"

#include <QListWidget>

namespace pdfstudio {

/**
 * Lazy thumbnail sidebar: requests PDFium renders ONLY for thumbnails visible in the list viewport.
 */
class ThumbnailPanel : public QListWidget {
    Q_OBJECT
public:
    explicit ThumbnailPanel(DocumentManager* docManager, QWidget* parent = nullptr);

    void setDocument(const DocumentInfo& info);
    void setCurrentPage(int pageIndex);
    void onPageRendered(uint64_t docId, int pageIndex, int scaleKey, ReadingMode mode, bool isThumbnail);

signals:
    void pageSelected(int pageIndex);

protected:
    void scrollContentsBy(int dx, int dy) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void requestVisibleThumbnails();

    DocumentManager* m_docManager = nullptr;
    DocumentInfo m_doc;
    uint64_t m_generation = 0;
    static constexpr double kThumbScale = 0.22;
    static constexpr int kThumbScaleKey = 22;
};

} // namespace pdfstudio
