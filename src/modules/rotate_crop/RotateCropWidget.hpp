#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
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

private:
    void updateModeUi();
    void updateCropPreview();
    void runApply();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;

    QString m_sourcePath;
    int m_pageCount = 0;
    QSizeF m_firstPageSizePt{612.0, 792.0};
    QImage m_previewImage;

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_chooseBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;

    QLabel* m_fileLabel = nullptr;
    QLabel* m_hintLabel = nullptr;
    CropPreviewLabel* m_previewLabel = nullptr;

    QRadioButton* m_rotateRadio = nullptr;
    QRadioButton* m_cropRadio = nullptr;
    QWidget* m_rotatePanel = nullptr;
    QWidget* m_cropPanel = nullptr;

    QComboBox* m_angleCombo = nullptr;
    QLineEdit* m_rangeEdit = nullptr;

    QDoubleSpinBox* m_topSpin = nullptr;
    QDoubleSpinBox* m_bottomSpin = nullptr;
    QDoubleSpinBox* m_leftSpin = nullptr;
    QDoubleSpinBox* m_rightSpin = nullptr;

    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
