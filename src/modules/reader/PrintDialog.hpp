#pragma once

#include "settings/SettingsService.hpp"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPageLayout>
#include <QRadioButton>
#include <QSpinBox>
#include <QVector>

namespace pdfstudio {

struct PrintJobSettings {
    QString printerName;
    QVector<int> pageIndices; // 0-based page indices
    int copies = 1;
    QPageLayout::Orientation orientation = QPageLayout::Portrait;
    bool useSystemDialog = false;
};

/**
 * Modern, theme-aware Print dialog that always exposes All Pages, Current Page,
 * and Custom Range (unlike Windows 11's native XAML dialog which hides Current Page).
 */
class PrintDialog : public QDialog {
    Q_OBJECT
public:
    PrintDialog(const QString& fileName,
                int totalPages,
                int currentPageOneBased,
                AppTheme theme,
                QWidget* parent = nullptr);

    [[nodiscard]] PrintJobSettings resultSettings() const { return m_result; }

private:
    void acceptWithValidation();

    int m_totalPages = 1;
    int m_currentPage = 1;
    PrintJobSettings m_result;

    QComboBox* m_printerCombo = nullptr;
    QRadioButton* m_allPagesRadio = nullptr;
    QRadioButton* m_currentPageRadio = nullptr;
    QRadioButton* m_customRangeRadio = nullptr;
    QLineEdit* m_rangeEdit = nullptr;
    QComboBox* m_orientationCombo = nullptr;
    QSpinBox* m_copiesSpin = nullptr;
    QLabel* m_errorLabel = nullptr;
};

} // namespace pdfstudio
