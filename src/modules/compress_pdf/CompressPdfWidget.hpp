#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QFrame>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVector>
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
    void selectLevel(int levelIndex);
    void refreshLevelCardStyles();
    void runCompress();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Dark;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<QString(const QString&)> m_resolvePdfFn;
    std::atomic<bool> m_cancelFlag{false};

    QString m_sourcePath;
    QString m_lastOutputPath;
    int m_pageCount = 0;
    qint64 m_sourceBytes = 0;
    int m_selectedLevel = 1; // 0 = HighQuality, 1 = Balanced, 2 = Smallest

    ToolHeaderBar* m_header = nullptr;
    QLabel* m_previewLabel = nullptr;

    QFrame* m_compareCard = nullptr;
    QLabel* m_origSizeVal = nullptr;
    QLabel* m_newSizeCap = nullptr;
    QLabel* m_newSizeVal = nullptr;
    QLabel* m_savingsBadge = nullptr;
    QProgressBar* m_ratioBar = nullptr;

    QFrame* m_rightPanel = nullptr;
    QVector<QFrame*> m_levelCards;
    QVector<QLabel*> m_levelBadges;

    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_compressBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;
    QPushButton* m_openResultBtn = nullptr;
};

} // namespace pdfstudio
