#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class MetadataPreviewWidget;

class MetadataWidget : public QWidget {
    Q_OBJECT
public:
    MetadataWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
    void setCloseOpenFileFn(std::function<bool(const QString&)> fn);
    void setPdfResolverFn(std::function<QString(const QString&)> fn);
    void setSaveBackFn(std::function<QString(const QString&)> fn);
    void chooseSourcePdf();
    void loadSourcePdf(const QString& path);
    void saveInPlace();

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
    void renderPreviewPage(int pageIndex);
    void updatePreviewSize();
    void setPreviewZoom(int percent);
    void saveAsNew();
    void runWrite(const QString& outPath, bool allowInPlace);

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    AppTheme m_theme = AppTheme::Dark;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<bool(const QString&)> m_closeOpenFileFn;
    std::function<QString(const QString&)> m_resolvePdfFn;
    std::function<QString(const QString&)> m_saveBackFn;

    QString m_sourcePath;
    int m_pageCount = 0;
    int m_previewPage = 0;
    int m_previewZoom = 100;

    ToolHeaderBar* m_header = nullptr;
    QScrollArea* m_previewScroll = nullptr;
    MetadataPreviewWidget* m_preview = nullptr;
    ToolPreviewBar* m_previewBar = nullptr;

    QFrame* m_settingsPanel = nullptr;
    QVector<QFrame*> m_statCards;
    QLabel* m_statPagesVal = nullptr;
    QLabel* m_statVersionVal = nullptr;
    QLabel* m_statSizeVal = nullptr;

    QLineEdit* m_titleEdit = nullptr;
    QLineEdit* m_authorEdit = nullptr;
    QLineEdit* m_subjectEdit = nullptr;
    QLineEdit* m_keywordsEdit = nullptr;
    QLineEdit* m_creatorEdit = nullptr;
    QLineEdit* m_producerEdit = nullptr;

    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QPushButton* m_saveInPlaceBtn = nullptr;
    QPushButton* m_saveAsBtn = nullptr;
};

} // namespace pdfstudio
