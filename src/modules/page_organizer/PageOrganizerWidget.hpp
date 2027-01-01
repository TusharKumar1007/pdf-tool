#pragma once

#include "core/UndoStack.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QFrame>
#include <QFuture>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QVector>
#include <QWidget>
#include <atomic>
#include <functional>

namespace pdfstudio {

class OrganizerGridWidget;

class PageOrganizerWidget : public QWidget {
    Q_OBJECT
public:
    PageOrganizerWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void setCloseOpenFileFn(std::function<bool(const QString&)> fn);
    void setPdfResolverFn(std::function<QString(const QString&)> fn);
    void setSaveBackFn(std::function<QString(const QString&)> fn);
    void openSourcePdf();
    void loadPdfPath(const QString& path);
    void promptAddPdfPages();
    void appendPdfPages(const QString& path);
    void saveInPlace();
    void undo();
    void redo();

signals:
    void backRequested();
    void openGeneratedPdfRequested(const QString& pdfPath);
    void notifyRequested(const QString& message, int level);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct PageState {
        QString sourcePath;
        int origIndex = 0;
        int rotation = 0;
    };
    using OrganizerSnapshot = QVector<PageState>;

    static QString thumbCacheKey(const QString& path, int origIndex);
    void startThumbnailRender(const QString& path, int pageCount);
    void cancelThumbnailWorkers(bool waitForExit);
    OrganizerSnapshot captureState() const;
    void pushUndoSnapshot();
    void restoreState(const OrganizerSnapshot& state);
    void updateUndoRedoButtons();

    void rebuildGridFromOriginal();
    void relabelAllPages();
    void moveSelectedBy(int delta);
    void moveSelectedToPosition();
    void previewItem(QListWidgetItem* item);
    void rotateSelected(int deltaDegrees);
    void deleteSelected();
    void extractSelected();
    void saveOrganizedPdf();
    void selectByPreset(int mode);
    void selectByRangeText(const QString& text);
    void updateSelectionBar();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Dark;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<bool(const QString&)> m_closeOpenFileFn;
    std::function<QString(const QString&)> m_resolvePdfFn;
    std::function<QString(const QString&)> m_saveBackFn;

    QString m_sourcePath;
    int m_origPageCount = 0;
    QHash<QString, QImage> m_thumbCache; // "path#origPageIndex" -> base thumbnail QImage (instant rotate!)
    std::atomic<uint64_t> m_thumbGen{0};
    QVector<QFuture<void>> m_thumbFutures;
    UndoStack<OrganizerSnapshot> m_undoStack;

    ToolHeaderBar* m_header = nullptr;
    QPushButton* m_addPdfBtn = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QPushButton* m_redoBtn = nullptr;
    QPushButton* m_moveLeftBtn = nullptr;
    QPushButton* m_moveRightBtn = nullptr;
    QPushButton* m_moveToBtn = nullptr;
    QPushButton* m_rotLeftBtn = nullptr;
    QPushButton* m_rotRightBtn = nullptr;
    QPushButton* m_deleteBtn = nullptr;
    QPushButton* m_extractBtn = nullptr;
    QPushButton* m_resetBtn = nullptr;
    QPushButton* m_saveInPlaceBtn = nullptr;
    QPushButton* m_saveBtn = nullptr;

    QFrame* m_actionBar = nullptr;
    QLabel* m_selectedCountLbl = nullptr;
    QFrame* m_rightPanel = nullptr;
    ToolSegmentedControl* m_selectSeg = nullptr;
    QLineEdit* m_rangeSelectEdit = nullptr;
    QFrame* m_resultCard = nullptr;
    QLabel* m_resultPagesLbl = nullptr;

    QLabel* m_statusLabel = nullptr;
    OrganizerGridWidget* m_grid = nullptr;
    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
