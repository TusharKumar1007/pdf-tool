#pragma once

#include "engines/ocr/OcrEngine.hpp"
#include "engines/pdf/PdfFormEngine.hpp"
#include "engines/pdf/PdfTextEditEngine.hpp"
#include "engines/pdf/PdfiumEngine.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QColor>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFutureWatcher>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class EditTextCanvas;

enum class EditorMode {
    Text = 0,
    Shapes = 1,
    ScannedText = 2,
    BlockSelect = 3
};

struct CachedScanPage {
    OcrPageResult ocr;
    QImage image;
    QSizeF pagePts{612.0, 792.0};
    qint64 bytesEstimate = 0;
};

struct PendingBlockScanWord {
    QString text;
    QRectF maskRectPdf;
    ScannedRegionColors colors;
    double fontSize = 12.0;
    double originX = 0.0;
    double originY = 0.0;
};

class EditTextWidget : public QWidget {
    Q_OBJECT
public:
    EditTextWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);
    ~EditTextWidget() override;

    void applyTheme(AppTheme theme);
    void setPdfPath(const QString& path);
    void closeFileIfOpen(const QString& path);
    void setPdfResolverFn(std::function<QString(const QString&)> fn) { m_resolvePdf = std::move(fn); }
    void setCloseOpenFileFn(std::function<bool(const QString&)> fn) { m_closeOpenFile = std::move(fn); }
    bool openPrompt();
    void undo();
    void redo();
    void saveInPlace();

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
    void loadPdfFile(const QString& path);
    void loadCurrentPage(bool forceRender = false);
    void pushUndoSnapshot();
    void syncEditorFromSelection();
    void applyCurrentEditorChange();
    void deleteSelectedObject();
    void addNewTextObject();
    void saveEditedPdf(bool inPlace);
    void updatePendingSummary();
    void setEditorMode(EditorMode mode);
    void triggerScanForCurrentPage();
    void evictScanCacheToBudget();
    void updateColorSwatchButton(QPushButton* btn, const QColor& color);
    void moveBlockBy(double dx, double dy, bool pushUndo);

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<QString(const QString&)> m_resolvePdf;
    std::function<bool(const QString&)> m_closeOpenFile;
    AppTheme m_theme = AppTheme::Dark;
    EditorMode m_mode = EditorMode::Text;

    QString m_inputPath;
    QString m_displayPath;
    int m_pageCount = 0;
    int m_currentPage = 0;
    int m_zoomPercent = 100;

    PdfiumEngine m_previewEngine;
    uint64_t m_previewDocId = 0;
    int m_cachedPageIdx = -1;
    int m_cachedScaleKey = -1;
    QImage m_cachedImage;
    QVector<QSizeF> m_pageSizesPts;
    QSizeF m_pageSizePts{612.0, 792.0};

    QVector<PdfTextObjectInfo> m_pageObjects;
    QVector<PdfPathObjectInfo> m_pagePaths;
    QVector<PdfLinkInfo> m_allLinks;
    QVector<PdfTextEditOp> m_edits;
    QVector<QVector<PdfTextEditOp>> m_undoStack;
    QVector<QVector<PdfTextEditOp>> m_redoStack;

    // LRU cache for scanned-page OCR results & sampling images, bounded by SettingsService::editorCacheMB()
    QHash<int, CachedScanPage> m_scanCache;
    QList<int> m_scanCacheOrder;
    qint64 m_scanCacheBytes = 0;
    QFutureWatcher<Result<CachedScanPage>>* m_scanWatcher = nullptr;
    int m_scanningPageIdx = -1;
    uint64_t m_scanDocToken = 0;

    // Selection state:
    // - Text mode: m_selectedObjIdx (native text objectIndex) or m_selectedAddEditIdx (Add edit)
    // - Shapes mode: m_selectedPathIdx (vector path objectIndex)
    // - ScannedText mode: m_selectedScanWordIdx (index in current page's OCR words) or m_selectedAddEditIdx (ScanReplace edit)
    int m_selectedObjIdx = -1;
    int m_selectedPathIdx = -1;
    int m_selectedScanWordIdx = -1;
    int m_selectedAddEditIdx = -1;
    QColor m_activeColor = Qt::black;
    QColor m_activeBgColor = Qt::white;
    bool m_updatingEditor = false;

    ToolHeaderBar* m_header = nullptr;
    QFrame* m_mainCard = nullptr;
    QFrame* m_settingsCard = nullptr;
    QStackedWidget* m_centerStack = nullptr;
    QPushButton* m_dropZone = nullptr;
    QScrollArea* m_canvasScroll = nullptr;
    EditTextCanvas* m_canvas = nullptr;
    ToolPreviewBar* m_previewBar = nullptr;

    QVector<int> m_blockObjIndices;
    QVector<int> m_blockPathIndices;
    QVector<int> m_blockEditIndices;
    QVector<PendingBlockScanWord> m_blockScanWords;
    QFutureWatcher<Result<QVector<PendingBlockScanWord>>>* m_blockOcrWatcher = nullptr;
    uint64_t m_blockOcrToken = 0;
    QRectF m_pendingBlockBaseBox;
    int m_pendingBlockBaseCount = 0;

    QPushButton* m_modeTextBtn = nullptr;
    QPushButton* m_modeShapesBtn = nullptr;
    QPushButton* m_modeScanBtn = nullptr;
    QPushButton* m_modeBlockBtn = nullptr;
    QLabel* m_scanStatusLbl = nullptr;
    QPushButton* m_scanActionBtn = nullptr;

    QLabel* m_selBadge = nullptr;
    QLabel* m_subsetNote = nullptr;
    QPlainTextEdit* m_textEdit = nullptr;
    QComboBox* m_fontCombo = nullptr;
    QDoubleSpinBox* m_sizeSpin = nullptr;
    QPushButton* m_colorBtn = nullptr;
    QWidget* m_bgColorRow = nullptr;
    QPushButton* m_bgColorBtn = nullptr;
    QPushButton* m_boldBtn = nullptr;
    QPushButton* m_italicBtn = nullptr;
    QLineEdit* m_linkEdit = nullptr;
    QPushButton* m_applyBtn = nullptr;
    QPushButton* m_deleteBtn = nullptr;
    QPushButton* m_addBtn = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QPushButton* m_redoBtn = nullptr;
    QLabel* m_pendingLbl = nullptr;
    QPushButton* m_saveInPlaceBtn = nullptr;
    QPushButton* m_saveBtn = nullptr;
};

} // namespace pdfstudio
