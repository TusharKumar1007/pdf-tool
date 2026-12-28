#pragma once

#include "core/UndoStack.hpp"
#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QVector>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class MergePdfWidget : public QWidget {
    Q_OBJECT
public:
    MergePdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void promptAddPdfs();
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

    void addPdfFiles(const QStringList& paths);
    void updateSummaryAndPreview();
    void startMerge();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<bool(const QString&)> m_isFileOpenFn;
    UndoStack<MergeListSnapshot> m_undoStack;
    MergeListSnapshot m_lastState;

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_addBtn = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QPushButton* m_redoBtn = nullptr;
    QPushButton* m_upBtn = nullptr;
    QPushButton* m_downBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QPushButton* m_mergeBtn = nullptr;

    QListWidget* m_list = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QLabel* m_previewLabel = nullptr;
    QLabel* m_previewCaption = nullptr;
    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
