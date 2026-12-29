#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QWidget>
#include <atomic>
#include <functional>

namespace pdfstudio {

class ExportRoundSlider;

class PdfToImagesWidget : public QWidget {
    Q_OBJECT
public:
    PdfToImagesWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);
    ~PdfToImagesWidget() override;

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
    void runExport();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;
    std::atomic<bool> m_cancelFlag{false};

    QString m_sourcePath;
    QString m_lastOutputDir;
    int m_pageCount = 0;

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_chooseBtn = nullptr;
    QPushButton* m_browseOutBtn = nullptr;
    QPushButton* m_exportBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_openFolderBtn = nullptr;

    QLabel* m_fileLabel = nullptr;
    QLabel* m_hintLabel = nullptr;
    QLabel* m_previewLabel = nullptr;
    QLabel* m_qualityLabel = nullptr;

    QRadioButton* m_renderRadio = nullptr;
    QRadioButton* m_extractRadio = nullptr;
    QWidget* m_renderOptionsPanel = nullptr;

    QComboBox* m_formatCombo = nullptr;
    QComboBox* m_dpiCombo = nullptr;
    QLineEdit* m_rangeEdit = nullptr;
    ExportRoundSlider* m_qualitySlider = nullptr;
    QWidget* m_qualityRow = nullptr;

    QLineEdit* m_prefixEdit = nullptr;
    QLineEdit* m_outputDirEdit = nullptr;
    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
