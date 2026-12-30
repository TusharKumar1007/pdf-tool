#include "modules/reader/PrintDialog.hpp"
#include "core/PageRangeParser.hpp"
#include "settings/ThemeService.hpp"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QPrinterInfo>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

namespace pdfstudio {

PrintDialog::PrintDialog(const QString& fileName,
                         int totalPages,
                         int currentPageOneBased,
                         AppTheme theme,
                         QWidget* parent)
    : QDialog(parent),
      m_totalPages(std::max(1, totalPages)),
      m_currentPage(std::clamp(currentPageOneBased, 1, std::max(1, totalPages))) {
    setWindowTitle("Print PDF");
    setModal(true);
    setMinimumWidth(460);
    setObjectName("PrintDialog");

    const ThemePalette p = ThemeService::paletteFor(theme);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 22, 24, 20);
    root->setSpacing(12);
    root->setSizeConstraint(QLayout::SetFixedSize);

    auto* titleLbl = new QLabel("Print Document", this);
    titleLbl->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    titleLbl->setStyleSheet(QString("font-size: 16px; font-weight: 600; color: %1; background: transparent;")
                                .arg(p.textPrimary.name()));
    root->addWidget(titleLbl);

    auto* fileLbl = new QLabel(QString("%1  ·  %2 page(s)").arg(fileName).arg(m_totalPages), this);
    fileLbl->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    fileLbl->setStyleSheet(QString("font-size: 12.5px; color: %1; background: transparent;")
                               .arg(p.textSecondary.name()));
    fileLbl->setWordWrap(true);
    root->addWidget(fileLbl);

    // Printer selector — prefer Microsoft Print to PDF when available (avoids defaulting to Fax)
    auto* form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(12);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_printerCombo = new QComboBox(this);
    m_printerCombo->setMinimumWidth(290);
    const QStringList printers = QPrinterInfo::availablePrinterNames();
    m_printerCombo->addItems(printers);
    int preferredIdx = -1;
    for (int i = 0; i < printers.size(); ++i) {
        if (printers[i].contains("Microsoft Print to PDF", Qt::CaseInsensitive)) {
            preferredIdx = i;
            break;
        }
    }
    if (preferredIdx < 0) {
        const QString defaultName = QPrinterInfo::defaultPrinterName();
        if (!defaultName.isEmpty()) {
            preferredIdx = m_printerCombo->findText(defaultName);
        }
    }
    if (preferredIdx >= 0) {
        m_printerCombo->setCurrentIndex(preferredIdx);
    }
    form->addRow("Printer:", m_printerCombo);

    m_orientationCombo = new QComboBox(this);
    m_orientationCombo->addItems({"Portrait", "Landscape"});
    form->addRow("Orientation:", m_orientationCombo);

    m_copiesSpin = new QSpinBox(this);
    m_copiesSpin->setRange(1, 99);
    m_copiesSpin->setValue(1);
    m_copiesSpin->setFixedWidth(90);
    form->addRow("Copies:", m_copiesSpin);

    root->addLayout(form);

    // Page range group
    auto* rangeCard = new QFrame(this);
    rangeCard->setObjectName("PrintRangeCard");
    auto* rcLayout = new QVBoxLayout(rangeCard);
    rcLayout->setContentsMargins(14, 12, 14, 12);
    rcLayout->setSpacing(8);

    auto* rangeHeader = new QLabel("PAGES TO PRINT", rangeCard);
    rangeHeader->setStyleSheet(QString("font-size: 10.5px; font-weight: 600; letter-spacing: 0.6px; color: %1; background: transparent;")
                                   .arg(p.textSecondary.name()));
    rcLayout->addWidget(rangeHeader);

    m_allPagesRadio = new QRadioButton(QString("All pages (1–%1)").arg(m_totalPages), rangeCard);
    m_allPagesRadio->setChecked(true);
    m_currentPageRadio = new QRadioButton(QString("Current page (Page %1)").arg(m_currentPage), rangeCard);
    m_customRangeRadio = new QRadioButton("Custom range:", rangeCard);

    m_rangeEdit = new QLineEdit(rangeCard);
    m_rangeEdit->setPlaceholderText(QString("e.g. 1-3, 5, 8-%1").arg(m_totalPages));
    m_rangeEdit->setEnabled(false);

    auto* customRow = new QHBoxLayout();
    customRow->setSpacing(10);
    customRow->addWidget(m_customRangeRadio);
    customRow->addWidget(m_rangeEdit, 1);

    rcLayout->addWidget(m_allPagesRadio);
    rcLayout->addWidget(m_currentPageRadio);
    rcLayout->addLayout(customRow);

    root->addWidget(rangeCard);

    m_errorLabel = new QLabel(this);
    m_errorLabel->setStyleSheet("color: #DC2626; font-size: 12px; background: transparent;");
    m_errorLabel->hide();
    root->addWidget(m_errorLabel);

    // Buttons row
    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);

    auto* sysBtn = new QPushButton("System dialog…", this);
    sysBtn->setObjectName("SecondaryButton");
    sysBtn->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(sysBtn);
    btnRow->addStretch(1);

    auto* cancelBtn = new QPushButton("Cancel", this);
    cancelBtn->setObjectName("SecondaryButton");
    cancelBtn->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(cancelBtn);

    auto* printBtn = new QPushButton("Print", this);
    printBtn->setObjectName("PrimaryButton");
    printBtn->setDefault(true);
    printBtn->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(printBtn);

    root->addLayout(btnRow);

    setStyleSheet(QString(
        "QDialog#PrintDialog { background: %1; }"
        "QFrame#PrintRangeCard { background: %2; border: 1px solid %3; border-radius: 10px; }"
    ).arg(p.surfaceBg.name(), p.surfaceAltBg.name(), p.border.name()));

    connect(m_customRangeRadio, &QRadioButton::toggled, this, [this](bool on) {
        m_rangeEdit->setEnabled(on);
        if (on) m_rangeEdit->setFocus();
    });
    connect(sysBtn, &QPushButton::clicked, this, [this] {
        m_result.useSystemDialog = true;
        accept();
    });
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(printBtn, &QPushButton::clicked, this, &PrintDialog::acceptWithValidation);
}

void PrintDialog::acceptWithValidation() {
    m_errorLabel->hide();
    m_result = PrintJobSettings{};
    m_result.printerName = m_printerCombo->currentText();
    m_result.copies = m_copiesSpin->value();
    m_result.orientation = (m_orientationCombo->currentIndex() == 1)
        ? QPageLayout::Landscape
        : QPageLayout::Portrait;

    if (m_allPagesRadio->isChecked()) {
        m_result.pageIndices.reserve(m_totalPages);
        for (int i = 0; i < m_totalPages; ++i) {
            m_result.pageIndices.append(i);
        }
    } else if (m_currentPageRadio->isChecked()) {
        m_result.pageIndices.append(m_currentPage - 1);
    } else {
        const auto parsed = PageRangeParser::parsePageList(m_rangeEdit->text().trimmed(), m_totalPages);
        if (parsed.isErr()) {
            m_errorLabel->setText(parsed.error().message);
            m_errorLabel->show();
            return;
        }
        m_result.pageIndices = parsed.value();
    }

    if (m_result.pageIndices.isEmpty()) {
        m_errorLabel->setText("Please select at least one page to print.");
        m_errorLabel->show();
        return;
    }

    accept();
}

} // namespace pdfstudio
