#pragma once

#include "services/DocumentManager.hpp"
#include "settings/SettingsService.hpp"

#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QWidget>
#include <functional>

namespace pdfstudio {

class ProtectPdfWidget : public QWidget {
    Q_OBJECT
public:
    ProtectPdfWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent = nullptr);

    void applyTheme(AppTheme theme);
    void setFileOpenChecker(std::function<bool(const QString&)> fn);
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
    void updateEchoModes();
    void runAction();

    DocumentManager* m_docManager = nullptr;
    SettingsService* m_settings = nullptr;
    std::function<bool(const QString&)> m_isFileOpenFn;

    QString m_sourcePath;
    bool m_sourceEncrypted = false;

    QPushButton* m_backBtn = nullptr;
    QPushButton* m_chooseBtn = nullptr;
    QPushButton* m_actionBtn = nullptr;

    QLabel* m_fileLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_previewLabel = nullptr;

    QRadioButton* m_protectRadio = nullptr;
    QRadioButton* m_unlockRadio = nullptr;
    QWidget* m_protectPanel = nullptr;
    QWidget* m_unlockPanel = nullptr;

    QLineEdit* m_userPwEdit = nullptr;
    QLineEdit* m_confirmPwEdit = nullptr;
    QLineEdit* m_ownerPwEdit = nullptr;
    QCheckBox* m_allowPrintCheck = nullptr;
    QCheckBox* m_allowCopyCheck = nullptr;
    QCheckBox* m_allowModifyCheck = nullptr;
    QCheckBox* m_showProtectPwCheck = nullptr;

    QLineEdit* m_unlockPwEdit = nullptr;
    QCheckBox* m_showUnlockPwCheck = nullptr;

    QProgressBar* m_progressBar = nullptr;
};

} // namespace pdfstudio
