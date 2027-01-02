#pragma once

#include "modules/compress_pdf/CompressPdfWidget.hpp"
#include "modules/convert_pdf/ConvertDocumentWidget.hpp"
#include "modules/edit_text/EditTextWidget.hpp"
#include "modules/image_to_pdf/ImageToPdfWidget.hpp"
#include "modules/merge_pdf/MergePdfWidget.hpp"
#include "modules/metadata/MetadataWidget.hpp"
#include "modules/ocr_pdf/OcrPdfWidget.hpp"
#include "modules/page_organizer/PageOrganizerWidget.hpp"
#include "modules/pdf_to_images/PdfToImagesWidget.hpp"
#include "modules/protect_pdf/ProtectPdfWidget.hpp"
#include "modules/rotate_crop/RotateCropWidget.hpp"
#include "modules/split_pdf/SplitPdfWidget.hpp"
#include "modules/stamp_pdf/StampPdfWidget.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/Icons.hpp"

#include <QButtonGroup>
#include <QFrame>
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
    ConvertDocument = 11,
    OcrPdf = 12,
    EditText = 13
};

enum class ToolCategory : int {
    All = 0,
    Convert = 1,
    Organize = 2,
    Edit = 3,
    Enhance = 4,
    Security = 5,
    Create = 6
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
    void releaseFileIfOpen(const QString& path);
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
    struct ToolCardEntry {
        PdfToolId toolId = PdfToolId::Hub;
        ToolCategory category = ToolCategory::All;
        IconId iconId = IconId::Wrench;
        QString badgeColor;
        QString searchText;
        QWidget* gridCard = nullptr;
        QWidget* listRow = nullptr;
        QLabel* gridIconLbl = nullptr;
        QLabel* listIconLbl = nullptr;
    };

    QWidget* buildHubPage();
    void reflowHubGrid();
    void applyFilters();
    void setViewMode(bool listMode);
    void applyThemeToTool(PdfToolId tool, AppTheme theme);
    void ensureToolThemed(PdfToolId tool);

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    AppTheme m_activeTheme = AppTheme::Dark;
    bool m_toolThemeDirty[14] = {};
    std::function<QString(const QString&)> m_resolvePdfFn;
    QStackedWidget* m_stack = nullptr;
    QFrame* m_heroCard = nullptr;
    QFrame* m_tipsCard = nullptr;
    QWidget* m_hubPage = nullptr;
    QGridLayout* m_hubGrid = nullptr;
    QVBoxLayout* m_hubList = nullptr;
    QWidget* m_gridHost = nullptr;
    QWidget* m_listHost = nullptr;
    QScrollArea* m_hubScroll = nullptr;
    QLineEdit* m_searchEdit = nullptr;
    QLabel* m_noResultsLabel = nullptr;
    QButtonGroup* m_catGroup = nullptr;
    QPushButton* m_gridToggleBtn = nullptr;
    QPushButton* m_listToggleBtn = nullptr;
    ToolCategory m_activeCategory = ToolCategory::All;
    bool m_listMode = false;
    QVector<ToolCardEntry> m_hubCards;
    int m_hubCols = 0;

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
    OcrPdfWidget* m_ocrPdf = nullptr;
    EditTextWidget* m_editText = nullptr;
};

} // namespace pdfstudio
