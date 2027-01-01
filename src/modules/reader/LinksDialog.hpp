#pragma once

#include "engines/pdf/PdfFormEngine.hpp"
#include "settings/SettingsService.hpp"
#include "ui/ToolTheme.hpp"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QVector>

namespace pdfstudio {

class LinksDialog : public QDialog {
    Q_OBJECT
public:
    LinksDialog(const QVector<PdfLinkInfo>& links,
                int currentPageOneBased,
                int totalPages,
                AppTheme theme = AppTheme::Dark,
                QWidget* parent = nullptr);

    QVector<PdfLinkInfo> links() const { return m_links; }

private:
    void refreshList();
    void updateKindUi();
    void addLink();
    void removeSelectedLink();

    QVector<PdfLinkInfo> m_links;
    int m_currentPage = 1;
    int m_totalPages = 1;
    AppTheme m_theme = AppTheme::Dark;

    QListWidget* m_list = nullptr;
    ToolSegmentedControl* m_kindSeg = nullptr;
    QSpinBox* m_srcPageSpin = nullptr;
    QLineEdit* m_labelEdit = nullptr;
    QLineEdit* m_uriEdit = nullptr;
    QSpinBox* m_targetPageSpin = nullptr;
    QPushButton* m_addBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
};

} // namespace pdfstudio
