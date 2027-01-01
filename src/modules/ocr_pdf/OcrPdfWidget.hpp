#pragma once

#include "engines/pdf/PdfiumEngine.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFutureWatcher>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QWidget>
#include <atomic>
#include <functional>

namespace pdfstudio {

class OcrPdfWidget : public QWidget {
    Q_OBJECT
public:
    OcrPdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);
    ~OcrPdfWidget() override;

    void applyTheme(AppTheme theme);
    void setPdfPath(const QString& path);
    void setPdfResolverFn(std::function<QString(const QString&)> fn) { m_resolvePdf = std::move(fn); }
    void setCloseOpenFileFn(std::function<bool(const QString&)> fn) { m_closeOpenFile = std::move(fn); }
    bool openPrompt();

signals:
    void backRequested();
    void openGeneratedPdfRequested(const QString& path);
    void outputFileCreated(const QString& path, const QString& subtitle);
    void notifyRequested(const QString& message, int level);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void closePreviewDoc();
    void loadInputFile(const QString& path);
    void updateModeUi();
    void updateViewBarUi();
    void updatePagesSummary();
    void updatePreview(bool forceRender = false);
    void renderFormattedText();
    void updateSearchHighlights(int delta = 0);
    void startOcr();
    void cancelOcr();
    void setBusy(bool busy);

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<QString(const QString&)> m_resolvePdf;
    std::function<bool(const QString&)> m_closeOpenFile;
    AppTheme m_theme = AppTheme::Dark;

    QString m_inputPath;
    QString m_displayPath;
    bool m_isPdf = false;
    int m_pageCount = 0;
    int m_previewPage = 0;
    int m_previewZoom = 100;

    // Single reusable preview document & single-page image cache (low RAM, zero re-open lag)
    PdfiumEngine m_previewEngine;
    uint64_t m_previewDocId = 0;
    int m_cachedPageIdx = -1;
    int m_cachedScaleKey = -1;
    QImage m_cachedImage;

    // Extracted text cache (formatted on demand with/without original line breaks)
    QString m_rawExtractedText;
    bool m_hasExtractedOnce = false;
    bool m_sideBySide = false;
    int m_searchMatchCount = 0;
    int m_searchCurrentIdx = -1;

    // Layout widgets
    ToolHeaderBar* m_header = nullptr;
    QFrame* m_mainCard = nullptr;
    QFrame* m_settingsCard = nullptr;

    QWidget* m_cardTopBar = nullptr;
    QWidget* m_textSubBar = nullptr;
    ToolSegmentedControl* m_viewSeg = nullptr;
    ToolPreviewBar* m_previewBar = nullptr;
    ToolPreviewBar* m_sidePreviewBar = nullptr;
    QWidget* m_textActionsBar = nullptr;
    QLabel* m_wordsPill = nullptr;
    QLineEdit* m_findEdit = nullptr;
    QLabel* m_findCountLbl = nullptr;
    QPushButton* m_findPrevBtn = nullptr;
    QPushButton* m_findNextBtn = nullptr;
    QPushButton* m_sideBySideBtn = nullptr;
    QPushButton* m_copyTextBtn = nullptr;
    QPushButton* m_saveTxtBtn = nullptr;

    QStackedWidget* m_centerStack = nullptr;
    QPushButton* m_dropZone = nullptr;
    QSplitter* m_contentSplitter = nullptr;
    QScrollArea* m_previewScroll = nullptr;
    QLabel* m_previewLabel = nullptr;
    QWidget* m_textContainer = nullptr;
    QTextBrowser* m_textBrowser = nullptr;

    // Settings panel widgets
    ToolSegmentedControl* m_modeSeg = nullptr;
    QComboBox* m_langCombo = nullptr;
    QWidget* m_pagesGroup = nullptr;
    QLineEdit* m_pagesEdit = nullptr;
    QLabel* m_pagesSummaryLbl = nullptr;
    ToolSegmentedControl* m_dpiSeg = nullptr;
    QWidget* m_lineBreaksRow = nullptr;
    QCheckBox* m_keepLineBreaksCheck = nullptr;
    QLabel* m_availNote = nullptr;

    // Pinned footer
    QWidget* m_busyBox = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_percentLabel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_runBtn = nullptr;

    std::atomic_bool m_cancelFlag{false};
    QFutureWatcher<void>* m_watcher = nullptr;
    bool m_busy = false;
};

} // namespace pdfstudio
