#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QWidget>
#include <atomic>
#include <functional>

namespace pdfstudio {

class CompressPdfWidget : public QWidget {
    Q_OBJECT
public:
    CompressPdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);
    ~CompressPdfWidget() override;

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
    void runCompress();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;
    std::atomic<bool> m_cancelFlag{false};

    QString m_sourcePath;
    QString m_lastOutputPath;
    int m_pageCount = 0;
    qint64 m_sourceBytes = 0;

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_chooseBtn = nullptr;
    QPushButton* m_compressBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_openResultBtn = nullptr;

    QLabel* m_fileLabel = nullptr;
    QLabel* m_resultLabel = nullptr;
    QLabel* m_previewLabel = nullptr;

    QRadioButton* m_highQualityRadio = nullptr;
    QRadioButton* m_balancedRadio = nullptr;
    QRadioButton* m_smallestRadio = nullptr;
    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
