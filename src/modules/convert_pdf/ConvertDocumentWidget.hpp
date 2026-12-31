#pragma once

#include "engines/convert/PdfDocumentConvertEngine.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QFutureWatcher>
#include <QStringList>
#include <QWidget>
#include <atomic>
#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QSpinBox;

namespace pdfstudio {

class ConvertDocumentWidget : public QWidget {
    Q_OBJECT

public:
    explicit ConvertDocumentWidget(SettingsService* settings, QWidget* parent = nullptr);
    ~ConvertDocumentWidget() override;

    void applyTheme(AppTheme theme);
    void setPdfResolverFn(std::function<QString(const QString&)> fn);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);

    void addFiles(const QStringList& paths);
    void promptAddFiles();
    void loadSourcePdf(const QString& pdfPath, ConvertFormat targetFormat = ConvertFormat::Docx);

signals:
    void backRequested();
    void openGeneratedPdfRequested(const QString& path);
    void outputFileCreated(const QString& path, const QString& subtitle);
    void notifyRequested(const QString& message, int level);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    struct QueueItem {
        QString inputPath;
        QString effectivePath; // Resolved decrypted path if encrypted PDF
        QString statusText = "Ready";
        bool isError = false;
        bool isDone = false;
        QString outputPath;
    };

    void setDirection(bool fromPdf);
    void setFormat(ConvertFormat fmt);
    void rebuildFormatCards();
    void refreshFormatCardStyles();
    void updateOptionsVisibility();
    void updateEmptyOrQueueState();
    void refreshQueueList();
    void startBatchConvert();
    void cancelBatchConvert();
    void setBusy(bool busy);

    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Dark;
    std::function<QString(const QString&)> m_resolvePdfFn;
    std::function<bool(const QString&)> m_isFileOpenFn;

    bool m_fromPdf = true;
    ConvertFormat m_format = ConvertFormat::Docx;
    QVector<QueueItem> m_items;

    ToolHeaderBar* m_header = nullptr;
    ToolSegmentedControl* m_dirSeg = nullptr;
    QLabel* m_formatPrompt = nullptr;
    QHBoxLayout* m_formatRow = nullptr;

    struct FormatCardInfo {
        QFrame* card = nullptr;
        ConvertFormat format = ConvertFormat::Docx;
    };
    QVector<FormatCardInfo> m_formatCards;

    QFrame* m_dropZone = nullptr;
    QLabel* m_dropIconTile = nullptr;
    QLabel* m_dropTitle = nullptr;
    QPushButton* m_browseBtn = nullptr;

    QWidget* m_queueBody = nullptr;
    QListWidget* m_queueList = nullptr;
    QPushButton* m_addBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;

    QFrame* m_optsPanel = nullptr;
    QLabel* m_noticeLabel = nullptr;
    QWidget* m_fromPdfOptsWidget = nullptr;
    QLineEdit* m_pageRangeEdit = nullptr;
    QCheckBox* m_pageMarkersCheck = nullptr;
    QCheckBox* m_separateSheetsCheck = nullptr;

    QWidget* m_toPdfOptsWidget = nullptr;
    QComboBox* m_pageSizeCombo = nullptr;
    QComboBox* m_orientCombo = nullptr;
    QDoubleSpinBox* m_marginSpin = nullptr;
    QSpinBox* m_fontSizeSpin = nullptr;
    QCheckBox* m_monospaceCheck = nullptr;

    QLineEdit* m_outputDirEdit = nullptr;
    QPushButton* m_browseOutBtn = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_convertBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;

    std::atomic_bool m_cancelFlag{false};
    bool m_running = false;
    int m_activeIndex = -1;
    QString m_lastOutputPath;
    QString m_singleOutputOverride;
    QFutureWatcher<Result<ConvertSummary>>* m_watcher = nullptr;
};

} // namespace pdfstudio
