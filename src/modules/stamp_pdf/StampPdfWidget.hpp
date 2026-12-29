#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QColor>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QSpinBox>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class StampPreviewWidget;
class StampRoundSlider;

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

private:
    void updateModeUi();
    void updatePreview();
    void runApply();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;

    QString m_sourcePath;
    int m_pageCount = 0;
    QSizeF m_firstPageSizePt{612.0, 792.0};
    QColor m_watermarkColor = QColor(180, 40, 40);
    QColor m_numberColor = QColor(50, 55, 65);

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_chooseBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;
    QPushButton* m_wmColorBtn = nullptr;
    QPushButton* m_numColorBtn = nullptr;

    QLabel* m_fileLabel = nullptr;
    QLabel* m_opacityLabel = nullptr;
    StampPreviewWidget* m_preview = nullptr;

    QRadioButton* m_watermarkRadio = nullptr;
    QRadioButton* m_pageNumRadio = nullptr;
    QWidget* m_wmPanel = nullptr;
    QWidget* m_numPanel = nullptr;

    QLineEdit* m_rangeEdit = nullptr;

    // Watermark controls
    QLineEdit* m_wmTextEdit = nullptr;
    QDoubleSpinBox* m_wmSizeSpin = nullptr;
    QDoubleSpinBox* m_wmAngleSpin = nullptr;
    StampRoundSlider* m_wmOpacitySlider = nullptr;

    // Page number controls
    QComboBox* m_numFormatCombo = nullptr;
    QComboBox* m_numPosCombo = nullptr;
    QDoubleSpinBox* m_numSizeSpin = nullptr;
    QDoubleSpinBox* m_numMarginSpin = nullptr;
    QSpinBox* m_numStartSpin = nullptr;

    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
