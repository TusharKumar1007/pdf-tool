#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QWidget>
#include <atomic>
#include <functional>

namespace pdfstudio {

class PdfToImagesPreviewWidget;

class PdfToImagesWidget : public QWidget {
    Q_OBJECT
public:
    PdfToImagesWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);
    ~PdfToImagesWidget() override;

    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void setPdfResolverFn(std::function<QString(const QString&)> fn);
    void chooseSourcePdf();
    void loadSourcePdf(const QString& path);

signals:
    void backRequested();
    void openGeneratedPdfRequested(const QString& pdfPath);
    void notifyRequested(const QString& message, int level);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateModeUi();
    void updateSummary();
    void renderPreviewPage(int pageIndex);
    void updatePreviewSize();
    void setPreviewZoom(int percent);
    void runExport();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Dark;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;
    std::atomic<bool> m_cancelFlag{false};

    QString m_sourcePath;
    QString m_lastOutputDir;
    int m_pageCount = 0;
    int m_previewPage = 0;
    int m_previewZoom = 100;

    ToolHeaderBar* m_header = nullptr;
    QScrollArea* m_previewScroll = nullptr;
    PdfToImagesPreviewWidget* m_preview = nullptr;
    ToolPreviewBar* m_previewBar = nullptr;

    QFrame* m_settingsPanel = nullptr;
    ToolSegmentedControl* m_modeSeg = nullptr;
    QWidget* m_renderOptionsPanel = nullptr;
    ToolSegmentedControl* m_formatSeg = nullptr;
    ToolSegmentedControl* m_dpiSeg = nullptr;
    ToolValueSlider* m_qualitySlider = nullptr;
    QLineEdit* m_rangeEdit = nullptr;

    QLineEdit* m_prefixEdit = nullptr;
    QLineEdit* m_outputDirEdit = nullptr;
    QPushButton* m_browseOutBtn = nullptr;

    QFrame* m_summaryCard = nullptr;
    QLabel* m_summaryTitle = nullptr;
    QLabel* m_summaryDetail = nullptr;

    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_exportBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_openFolderBtn = nullptr;
};

} // namespace pdfstudio
