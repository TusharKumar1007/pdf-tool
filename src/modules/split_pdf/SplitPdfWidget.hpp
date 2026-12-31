#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QVector>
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

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void setMode(int mode);
    void refreshModeCardStyles();
    void updateOutputPreview();
    void runSplit();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Dark;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;

    QString m_sourcePath;
    int m_pageCount = 0;
    int m_mode = 0; // 0 = Extract, 1 = ByRange, 2 = EveryN

    ToolHeaderBar* m_header = nullptr;
    QVector<QFrame*> m_modeCards;
    QLineEdit* m_extractRangeEdit = nullptr;
    QLineEdit* m_groupRangeEdit = nullptr;
    QSpinBox* m_everyNSpin = nullptr;

    QFrame* m_multiOutCard = nullptr;
    QLineEdit* m_prefixEdit = nullptr;
    QLineEdit* m_outputDirEdit = nullptr;
    QPushButton* m_browseOutBtn = nullptr;

    QFrame* m_outputPreviewCard = nullptr;
    QLabel* m_outputPreviewTitle = nullptr;
    QLabel* m_outputPreviewBody = nullptr;

    QFrame* m_rightPanel = nullptr;
    QLabel* m_previewLabel = nullptr;
    QLabel* m_outputHint = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_splitBtn = nullptr;
};

} // namespace pdfstudio
