#pragma once

#include "engines/pdf/PdfFormEngine.hpp"
#include "engines/pdf/PdfTextEditEngine.hpp"
#include "engines/pdf/PdfiumEngine.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QColor>
#include <QComboBox>
#include <QDoubleSpinBox>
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

class EditTextWidget : public QWidget {
    Q_OBJECT
public:
    EditTextWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);
    ~EditTextWidget() override;

    void applyTheme(AppTheme theme);
    void setPdfPath(const QString& path);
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

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<QString(const QString&)> m_resolvePdf;
    std::function<bool(const QString&)> m_closeOpenFile;
    AppTheme m_theme = AppTheme::Dark;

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
    QVector<PdfLinkInfo> m_allLinks;
    QVector<PdfTextEditOp> m_edits;
    QVector<QVector<PdfTextEditOp>> m_undoStack;
    QVector<QVector<PdfTextEditOp>> m_redoStack;

    // Selection state: either an existing native objectIndex (>= 0) or an Added edit index in m_edits
    int m_selectedObjIdx = -1;
    int m_selectedAddEditIdx = -1;
    QColor m_activeColor = Qt::black;
    bool m_updatingEditor = false;

    ToolHeaderBar* m_header = nullptr;
    QFrame* m_mainCard = nullptr;
    QFrame* m_settingsCard = nullptr;
    QStackedWidget* m_centerStack = nullptr;
    QPushButton* m_dropZone = nullptr;
    QScrollArea* m_canvasScroll = nullptr;
    EditTextCanvas* m_canvas = nullptr;
    ToolPreviewBar* m_previewBar = nullptr;

    QLabel* m_selBadge = nullptr;
    QLabel* m_subsetNote = nullptr;
    QPlainTextEdit* m_textEdit = nullptr;
    QComboBox* m_fontCombo = nullptr;
    QDoubleSpinBox* m_sizeSpin = nullptr;
    QPushButton* m_colorBtn = nullptr;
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
