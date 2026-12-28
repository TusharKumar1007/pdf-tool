#pragma once

#include "modules/image_to_pdf/ImageToPdfWidget.hpp"
#include "modules/merge_pdf/MergePdfWidget.hpp"
#include "modules/page_organizer/PageOrganizerWidget.hpp"
#include "modules/split_pdf/SplitPdfWidget.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QWidget>
#include <functional>

namespace pdfstudio {

enum class PdfToolId : int {
    Hub = 0,
    ImageToPdf = 1,
    MergePdf = 2,
    SplitPdf = 3,
    PageOrganizer = 4
};

class ToolsHubWidget : public QWidget {
    Q_OBJECT
public:
    ToolsHubWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

    void openTool(PdfToolId tool);
    void openToolWithPdf(PdfToolId tool, const QString& pdfPath);
    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void setCloseOpenFileFn(std::function<bool(const QString&)> fn);
    bool handleOpenShortcut();
    bool handleSaveShortcut();
    bool handleUndoShortcut();
    bool handleRedoShortcut();

signals:
    void openGeneratedPdfRequested(const QString& pdfPath);
    void notifyRequested(const QString& message, int level);

private:
    QWidget* buildHubPage();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    QStackedWidget* m_stack = nullptr;

    QLabel* m_imgIcon = nullptr;
    QLabel* m_mergeIcon = nullptr;
    QLabel* m_splitIcon = nullptr;
    QLabel* m_orgIcon = nullptr;

    ImageToPdfWidget* m_imageToPdf = nullptr;
    MergePdfWidget* m_mergePdf = nullptr;
    SplitPdfWidget* m_splitPdf = nullptr;
    PageOrganizerWidget* m_pageOrganizer = nullptr;
};

} // namespace pdfstudio
