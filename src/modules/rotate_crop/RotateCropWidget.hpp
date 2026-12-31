#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QDoubleSpinBox>
#include <QFrame>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class CropPreviewLabel;

class RotateCropWidget : public QWidget {
    Q_OBJECT
public:
    RotateCropWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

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
    void updateCropPreview();
    void renderPreviewPage(int pageIndex);
    void updatePreviewSize();
    void setPreviewZoom(int percent);
    void runApply();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Dark;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;

    QString m_sourcePath;
    int m_pageCount = 0;
    int m_previewPage = 0;
    int m_previewZoom = 100;
    QSizeF m_firstPageSizePt{612.0, 792.0};

    ToolHeaderBar* m_header = nullptr;
    QScrollArea* m_previewScroll = nullptr;
    CropPreviewLabel* m_previewLabel = nullptr;
    ToolPreviewBar* m_previewBar = nullptr;

    QFrame* m_settingsPanel = nullptr;
    ToolSegmentedControl* m_modeSeg = nullptr;
    QWidget* m_rotatePanel = nullptr;
    QWidget* m_cropPanel = nullptr;
    ToolSegmentedControl* m_angleSeg = nullptr;

    QDoubleSpinBox* m_topSpin = nullptr;
    QDoubleSpinBox* m_bottomSpin = nullptr;
    QDoubleSpinBox* m_leftSpin = nullptr;
    QDoubleSpinBox* m_rightSpin = nullptr;
    QPushButton* m_resetCropBtn = nullptr;

    QLineEdit* m_rangeEdit = nullptr;
    QLabel* m_hintLabel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_applyBtn = nullptr;
};

} // namespace pdfstudio
