#pragma once

#include "modules/compress_pdf/CompressPdfWidget.hpp"
#include "modules/convert_pdf/ConvertDocumentWidget.hpp"
#include "modules/image_to_pdf/ImageToPdfWidget.hpp"
#include "modules/merge_pdf/MergePdfWidget.hpp"
#include "modules/metadata/MetadataWidget.hpp"
#include "modules/page_organizer/PageOrganizerWidget.hpp"
#include "modules/pdf_to_images/PdfToImagesWidget.hpp"
#include "modules/protect_pdf/ProtectPdfWidget.hpp"
#include "modules/rotate_crop/RotateCropWidget.hpp"
#include "modules/split_pdf/SplitPdfWidget.hpp"
#include "modules/stamp_pdf/StampPdfWidget.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QVector>
#include <QWidget>
#include <functional>

namespace pdfstudio {

enum class PdfToolId : int {
    Hub = 0,
    ImageToPdf = 1,
    MergePdf = 2,
    SplitPdf = 3,
    PageOrganizer = 4,
    PdfToImages = 5,
    CompressPdf = 6,
    RotateCrop = 7,
    Metadata = 8,
    StampPdf = 9,
    ProtectPdf = 10,
    ConvertDocument = 11
};

class ToolsHubWidget : public QWidget {
    Q_OBJECT
public:
    ToolsHubWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

    void openTool(PdfToolId tool);
    void openToolWithPdf(PdfToolId tool, const QString& pdfPath);
    [[nodiscard]] int currentToolId() const { return m_stack ? m_stack->currentIndex() : 0; }
    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void setCloseOpenFileFn(std::function<bool(const QString&)> fn);
    void setPdfResolverFn(std::function<QString(const QString&)> fn);
    void setSaveBackFn(std::function<QString(const QString&)> fn);
    bool handleOpenShortcut();
    bool handleSaveShortcut();
    bool handleUndoShortcut();
    bool handleRedoShortcut();

protected:
    void showEvent(QShowEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

signals:
    void currentToolChanged(int toolId);
    void openGeneratedPdfRequested(const QString& pdfPath);
    void outputFileCreated(const QString& path, const QString& subtitle);
    void notifyRequested(const QString& message, int level);

private:
    QWidget* buildHubPage();
    void reflowHubGrid();
    void filterTools(const QString& query);

    struct ToolCardEntry {
        QWidget* card = nullptr;
        QString searchText; // lowercase title + desc + keywords
    };

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<QString(const QString&)> m_resolvePdfFn;
    QStackedWidget* m_stack = nullptr;
    QGridLayout* m_hubGrid = nullptr;
    QScrollArea* m_hubScroll = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QLabel* m_noResultsLabel = nullptr;
    QVector<ToolCardEntry> m_hubCards;
    int m_hubCols = 0;

    QLabel* m_imgIcon = nullptr;
    QLabel* m_mergeIcon = nullptr;
    QLabel* m_splitIcon = nullptr;
    QLabel* m_orgIcon = nullptr;
    QLabel* m_pdfToImgIcon = nullptr;
    QLabel* m_compressIcon = nullptr;
    QLabel* m_rotateCropIcon = nullptr;
    QLabel* m_metadataIcon = nullptr;
    QLabel* m_stampIcon = nullptr;
    QLabel* m_protectIcon = nullptr;
    QLabel* m_convertIcon = nullptr;

    ImageToPdfWidget* m_imageToPdf = nullptr;
    MergePdfWidget* m_mergePdf = nullptr;
    SplitPdfWidget* m_splitPdf = nullptr;
    PageOrganizerWidget* m_pageOrganizer = nullptr;
    PdfToImagesWidget* m_pdfToImages = nullptr;
    CompressPdfWidget* m_compressPdf = nullptr;
    RotateCropWidget* m_rotateCrop = nullptr;
    MetadataWidget* m_metadata = nullptr;
    StampPdfWidget* m_stampPdf = nullptr;
    ProtectPdfWidget* m_protectPdf = nullptr;
    ConvertDocumentWidget* m_convertDoc = nullptr;
};

} // namespace pdfstudio
