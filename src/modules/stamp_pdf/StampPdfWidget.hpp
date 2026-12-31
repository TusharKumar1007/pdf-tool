#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QButtonGroup>
#include <QColor>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class StampPreviewWidget;

class StampPdfWidget : public QWidget {
    Q_OBJECT
public:
    StampPdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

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
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateModeUi();
    void updatePreview();
    void updatePreviewSize();
    void setPreviewZoom(int percent);
    void renderPreviewPage(int pageIndex);
    void refreshAccentTheme();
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
    QColor m_watermarkColor = QColor("#B42828");
    QColor m_numberColor = QColor("#323741");

    ToolHeaderBar* m_header = nullptr;
    ToolSegmentedControl* m_modeSeg = nullptr;
    QFrame* m_settingsPanel = nullptr;
    ToolPreviewBar* m_previewBar = nullptr;
    QScrollArea* m_previewScroll = nullptr;
    StampPreviewWidget* m_preview = nullptr;

    QWidget* m_wmPanel = nullptr;
    QWidget* m_numPanel = nullptr;
    QLineEdit* m_rangeEdit = nullptr;

    // Watermark controls (#E8467C)
    QLineEdit* m_wmTextEdit = nullptr;
    ToolValueSlider* m_wmSizeSlider = nullptr;
    ToolValueSlider* m_wmAngleSlider = nullptr;
    ToolValueSlider* m_wmOpacitySlider = nullptr;
    ToolColorSwatches* m_wmColors = nullptr;

    // Page number controls (#8B5CF6)
    QComboBox* m_numFormatCombo = nullptr;
    QButtonGroup* m_posGroup = nullptr;
    int m_numPosIndex = 0;
    QDoubleSpinBox* m_numSizeSpin = nullptr;
    QDoubleSpinBox* m_numMarginSpin = nullptr;
    QSpinBox* m_numStartSpin = nullptr;
    ToolColorSwatches* m_numColors = nullptr;

    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_applyBtn = nullptr;
};

} // namespace pdfstudio
