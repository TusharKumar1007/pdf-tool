#pragma once

#include "core/UndoStack.hpp"
#include "engines/image/ImageToPdfWriter.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QHash>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QWidget>
#include <atomic>
#include <functional>
#include <memory>

namespace pdfstudio {

class ImageToPdfWidget : public QWidget {
    Q_OBJECT
public:
    explicit ImageToPdfWidget(SettingsService* settings, QWidget* parent = nullptr);
    ~ImageToPdfWidget() override;

    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void promptAddImages();
    void undo();
    void redo();

signals:
    void backRequested();
    void openGeneratedPdfRequested(const QString& pdfPath);
    void notifyRequested(const QString& message, int level);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct CachedImage {
        QImage previewBase; // Bounded <= 1400px longest side for instant zero-lag rotation
        QImage thumbBase;   // Bounded <= 128px longest side
    };
    struct ImageEntryState {
        QString path;
        int rotation = 0;
        int width = 0;
        int height = 0;
        QString format;
        qint64 fileSize = 0;
    };
    using ImageListSnapshot = QVector<ImageEntryState>;

    ImageListSnapshot captureState() const;
    void commitStateChange(const ImageListSnapshot& before);
    void restoreState(const ImageListSnapshot& state);
    void updateUndoRedoButtons();

    void addImageFiles(const QStringList& paths);
    void cacheImage(const QString& path);
    void updatePreview();
    void rotateSelected(int deltaDegrees);
    void removeSelected();
    void startConversion();
    void setBusy(bool busy);
    void updateBgSwatch();
    static bool isSupportedImageFile(const QString& path);

    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Light;
    QColor m_bgColor = Qt::white;
    std::function<bool(const QString&)> m_isFileOpenFn;
    QHash<QString, CachedImage> m_imageCache;
    UndoStack<ImageListSnapshot> m_undoStack;
    ImageListSnapshot m_lastState;

    ToolHeaderBar* m_header = nullptr;
    QPushButton* m_addBtn = nullptr;
    QPushButton* m_undoBtn = nullptr;
    QPushButton* m_redoBtn = nullptr;
    QPushButton* m_rotLeftBtn = nullptr;
    QPushButton* m_rotRightBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QPushButton* m_convertBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_bgColorBtn = nullptr;

    QFrame* m_queuePanel = nullptr;
    QFrame* m_settingsPanel = nullptr;
    QListWidget* m_list = nullptr;
    QLabel* m_previewLabel = nullptr;
    QLabel* m_metaLabel = nullptr;

    QComboBox* m_pageSizeCombo = nullptr;
    QComboBox* m_orientCombo = nullptr;
    QComboBox* m_fitCombo = nullptr;
    QDoubleSpinBox* m_marginSpin = nullptr;
    ToolValueSlider* m_qualitySlider = nullptr;
    QCheckBox* m_onePerPageCheck = nullptr;
    QProgressBar* m_progressBar = nullptr;

    std::shared_ptr<std::atomic<bool>> m_cancelFlag;
};

} // namespace pdfstudio
