#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QWidget>
#include <functional>

namespace pdfstudio {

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

private:
    void saveAsNew();
    void runWrite(const QString& outPath, bool allowInPlace);

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<bool(const QString&)> m_isFileOpenFn;
    std::function<bool(const QString&)> m_closeOpenFileFn;
    std::function<QString(const QString&)> m_resolvePdfFn;
    std::function<QString(const QString&)> m_saveBackFn;

    QString m_sourcePath;

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_chooseBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;
    QPushButton* m_saveInPlaceBtn = nullptr;
    QPushButton* m_saveAsBtn = nullptr;

    QLabel* m_fileLabel = nullptr;
    QLabel* m_statsLabel = nullptr;
    QLabel* m_previewLabel = nullptr;

    QLineEdit* m_titleEdit = nullptr;
    QLineEdit* m_authorEdit = nullptr;
    QLineEdit* m_subjectEdit = nullptr;
    QLineEdit* m_keywordsEdit = nullptr;
    QLineEdit* m_creatorEdit = nullptr;
    QLineEdit* m_producerEdit = nullptr;
    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
