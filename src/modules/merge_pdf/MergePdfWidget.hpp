#pragma once

#include "core/UndoStack.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QVector>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class MergeRowDelegate;

class MergePdfWidget : public QWidget {
    Q_OBJECT
public:
    MergePdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void promptAddPdfs();
    void addPdfFiles(const QStringList& paths);
    void undo();
    void redo();

signals:
    void backRequested();
    void openGeneratedPdfRequested(const QString& pdfPath);
    void notifyRequested(const QString& message, int level);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct MergeEntryState {
        QString path;
        int pages = 0;
        qint64 fileSize = 0;
    };
    using MergeListSnapshot = QVector<MergeEntryState>;

    MergeListSnapshot captureState() const;
    void commitStateChange(const MergeListSnapshot& before);
    void restoreState(const MergeListSnapshot& state);
    void updateUndoRedoButtons();
    void removeRow(int row);
    void requestThumbnail(const QString& path);

    void updateSummaryAndPreview();
    void startMerge();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Dark;
    std::function<bool(const QString&)> m_isFileOpenFn;
    UndoStack<MergeListSnapshot> m_undoStack;
    MergeListSnapshot m_lastState;

    ToolHeaderBar* m_header = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QPushButton* m_redoBtn = nullptr;
    QPushButton* m_upBtn = nullptr;
    QPushButton* m_downBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QPushButton* m_addBtn = nullptr;

    QListWidget* m_list = nullptr;
    MergeRowDelegate* m_delegate = nullptr;
    QPushButton* m_dropZone = nullptr;

    QFrame* m_rightPanel = nullptr;
    QLabel* m_previewLabel = nullptr;
    QLabel* m_previewName = nullptr;
    QLabel* m_previewMeta = nullptr;
    QLabel* m_outputPagesLbl = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_mergeBtn = nullptr;
};

} // namespace pdfstudio
