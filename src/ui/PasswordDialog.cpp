#include "ui/PasswordDialog.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QCheckBox>
#include <QDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace pdfstudio {

QString promptForPdfPassword(QWidget* parent,
                             const QString& fileName,
                             AppTheme theme,
                             const QString& errorMessage,
                             bool* accepted,
                             const QString& subtitleText) {
    if (accepted) *accepted = false;

    const ThemePalette p = ThemeService::paletteFor(theme);
    QDialog dlg(parent);
    dlg.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dlg.setAttribute(Qt::WA_TranslucentBackground, true);
    dlg.setModal(true);
    dlg.setFixedWidth(430);

    auto* outer = new QVBoxLayout(&dlg);
    outer->setContentsMargins(0, 0, 0, 0);

    auto* card = new QFrame(&dlg);
    card->setObjectName("PwCard");
    card->setStyleSheet(QString(
        "QFrame#PwCard { background-color: %1; border: 1px solid %2; border-radius: 14px; }")
        .arg(p.surfaceBg.name(), p.border.name()));
    outer->addWidget(card);

    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(24, 20, 24, 20);
    layout->setSpacing(12);

    auto* headerRow = new QHBoxLayout();
    auto* title = new QLabel("Password Protected PDF", card);
    title->setStyleSheet(QString("background: transparent; color: %1; font-size: 16px; font-weight: 600;")
                             .arg(p.textPrimary.name()));
    auto* closeBtn = new QPushButton(card);
    closeBtn->setIcon(Icons::get(IconId::Close, p.textSecondary, 13));
    closeBtn->setIconSize(QSize(13, 13));
    closeBtn->setFixedSize(28, 28);
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setStyleSheet(QString(
        "QPushButton { background: transparent; border: none; border-radius: 14px; padding: 0;"
        " min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; }"
        "QPushButton:hover { background-color: %1; }")
        .arg(p.surfaceAltBg.name()));
    headerRow->addWidget(title, 1);
    headerRow->addWidget(closeBtn);
    layout->addLayout(headerRow);

    const QString subMsg = subtitleText.isEmpty()
        ? QString("Enter the password to open:\n%1").arg(fileName)
        : subtitleText;
    auto* sub = new QLabel(subMsg, card);
    sub->setWordWrap(true);
    sub->setStyleSheet(QString("background: transparent; color: %1; font-size: 12.5px;")
                           .arg(p.textSecondary.name()));
    layout->addWidget(sub);

    auto* pwEdit = new QLineEdit(card);
    pwEdit->setEchoMode(QLineEdit::Password);
    pwEdit->setPlaceholderText("Password");
    pwEdit->setMinimumHeight(38);
    layout->addWidget(pwEdit);

    if (!errorMessage.isEmpty()) {
        auto* errLabel = new QLabel(errorMessage, card);
        errLabel->setWordWrap(true);
        errLabel->setStyleSheet(QString(
            "QLabel { background-color: %1; color: %2; border: 1px solid %3;"
            " border-radius: 8px; padding: 8px 10px; font-size: 12.5px; font-weight: 500; }")
            .arg(p.isDark ? "#2D1618" : "#FEF2F2",
                 p.isDark ? "#F87171" : "#DC2626",
                 p.isDark ? "#5C262B" : "#FECACA"));
        layout->addWidget(errLabel);
    }

    auto* showCheck = new QCheckBox("Show password", card);
    layout->addWidget(showCheck);
    QObject::connect(showCheck, &QCheckBox::toggled, &dlg, [pwEdit](bool checked) {
        pwEdit->setEchoMode(checked ? QLineEdit::Normal : QLineEdit::Password);
    });

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);
    btnRow->addStretch(1);

    auto* cancelBtn = new QPushButton("Cancel", card);
    cancelBtn->setObjectName("SecondaryButton");
    cancelBtn->setMinimumHeight(36);
    cancelBtn->setMinimumWidth(86);
    cancelBtn->setCursor(Qt::PointingHandCursor);

    auto* okBtn = new QPushButton("Unlock", card);
    okBtn->setObjectName("PrimaryButton");
    okBtn->setMinimumHeight(36);
    okBtn->setMinimumWidth(96);
    okBtn->setDefault(true);
    okBtn->setCursor(Qt::PointingHandCursor);

    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(okBtn);
    layout->addSpacing(4);
    layout->addLayout(btnRow);

    QObject::connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(pwEdit, &QLineEdit::returnPressed, &dlg, &QDialog::accept);

    pwEdit->setFocus();
    if (dlg.exec() == QDialog::Accepted) {
        if (accepted) *accepted = true;
        return pwEdit->text();
    }
    return {};
}

} // namespace pdfstudio
