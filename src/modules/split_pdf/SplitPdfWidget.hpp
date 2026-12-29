#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class SplitPdfWidget : public QWidget {
    Q_OBJECT
public:
    SplitPdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void setPdfResolverFn(std::function<QString(const QString&)> fn);
    void chooseSourcePdf();
    void loadSourcePdf(const QString& path);

signals:
    void backRequested();
    void openGeneratedPdfRequested(const QString& pdfPath);
    void notifyRequested(const QString& message, int level);

private:
    void updateModeUi();
    void runSplit();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;

    QString m_sourcePath;
    int m_pageCount = 0;

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_chooseBtn = nullptr;
    QPushButton* m_browseOutBtn = nullptr;
    QPushButton* m_splitBtn = nullptr;
    QLabel* m_fileLabel = nullptr;
    QLabel* m_outputHint = nullptr;
    QLabel* m_previewLabel = nullptr;

    QRadioButton* m_extractRadio = nullptr;
    QRadioButton* m_byRangeRadio = nullptr;
    QRadioButton* m_everyNRadio = nullptr;
    QLineEdit* m_rangeEdit = nullptr;
    QSpinBox* m_everyNSpin = nullptr;
    QWidget* m_multiOutPanel = nullptr;
    QLineEdit* m_prefixEdit = nullptr;
    QLineEdit* m_outputDirEdit = nullptr;
    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
