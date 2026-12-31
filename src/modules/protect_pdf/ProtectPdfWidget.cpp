#include "modules/protect_pdf/ProtectPdfWidget.hpp"
#include "engines/pdf/PdfSecurityEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QMimeData>
#include <QPixmap>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

ProtectPdfWidget::ProtectPdfWidget(DocumentManager* docManager,
                                   SettingsService* settings,
                                   QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* header = new QWidget(this);
    header->setObjectName("Toolbar");
    header->setFixedHeight(52);
    auto* hl = new QHBoxLayout(header);
    hl->setContentsMargins(14, 6, 14, 6);
    hl->setSpacing(10);

    m_backBtn = new QPushButton(" Tools", header);
    m_backBtn->setObjectName("ToolbarChip");
    m_backBtn->setIconSize(QSize(16, 16));
    m_backBtn->setCursor(Qt::PointingHandCursor);

    auto* title = new QLabel("Protect & Unlock PDF", header);
    title->setObjectName("SectionTitle");
    title->setStyleSheet("font-size: 16px; font-weight: 600;");

    m_chooseBtn = new QPushButton("  Choose PDF", header);
    m_chooseBtn->setObjectName("PrimaryButton");
    m_chooseBtn->setIconSize(QSize(15, 15));
    m_chooseBtn->setCursor(Qt::PointingHandCursor);

    hl->addWidget(m_backBtn);
    hl->addWidget(title);
    hl->addStretch(1);
    hl->addWidget(m_chooseBtn);
    root->addWidget(header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 20, 24, 20);
    body->setSpacing(20);

    auto* cfgCard = new QFrame(this);
    cfgCard->setObjectName("Card");
    auto* cardOuter = new QVBoxLayout(cfgCard);
    cardOuter->setContentsMargins(0, 0, 0, 0);

    auto* scroll = new QScrollArea(cfgCard);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; }");

    auto* scrollContent = new QWidget(scroll);
    scrollContent->setObjectName("ProtectScrollContent");
    scrollContent->setStyleSheet("QWidget#ProtectScrollContent { background: transparent; }");
    auto* cl = new QVBoxLayout(scrollContent);
    cl->setContentsMargins(24, 22, 24, 22);
    cl->setSpacing(14);

    m_fileLabel = new QLabel("No PDF selected — click \"Choose PDF\" or drop a PDF here.", scrollContent);
    m_fileLabel->setObjectName("SectionTitle");
    m_fileLabel->setWordWrap(true);
    cl->addWidget(m_fileLabel);

    m_statusLabel = new QLabel(scrollContent);
    m_statusLabel->setObjectName("SecondaryText");
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setStyleSheet("font-size: 12.5px;");
    m_statusLabel->hide();
    cl->addWidget(m_statusLabel);

    auto* modeHeading = new QLabel("SECURITY MODE", scrollContent);
    modeHeading->setObjectName("SecondaryText");
    modeHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.6px;");
    cl->addWidget(modeHeading);

    m_protectRadio = new QRadioButton("Protect PDF with AES-256 password", scrollContent);
    m_unlockRadio = new QRadioButton("Unlock password-protected PDF", scrollContent);
    m_protectRadio->setChecked(true);
    cl->addWidget(m_protectRadio);
    cl->addWidget(m_unlockRadio);

    // Protect panel
    m_protectPanel = new QWidget(scrollContent);
    auto* pLayout = new QVBoxLayout(m_protectPanel);
    pLayout->setContentsMargins(0, 6, 0, 4);
    pLayout->setSpacing(12);

    auto* pf = new QFormLayout();
    pf->setContentsMargins(0, 0, 0, 0);
    pf->setSpacing(10);
    pf->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_userPwEdit = new QLineEdit(m_protectPanel);
    m_userPwEdit->setEchoMode(QLineEdit::Password);
    m_userPwEdit->setPlaceholderText("Password required to open PDF");

    m_confirmPwEdit = new QLineEdit(m_protectPanel);
    m_confirmPwEdit->setEchoMode(QLineEdit::Password);
    m_confirmPwEdit->setPlaceholderText("Re-enter open password");

    m_ownerPwEdit = new QLineEdit(m_protectPanel);
    m_ownerPwEdit->setEchoMode(QLineEdit::Password);
    m_ownerPwEdit->setPlaceholderText("Optional — defaults to open password");

    pf->addRow("Open password:", m_userPwEdit);
    pf->addRow("Confirm:", m_confirmPwEdit);
    pf->addRow("Owner password:", m_ownerPwEdit);
    pLayout->addLayout(pf);

    m_showProtectPwCheck = new QCheckBox("Show passwords", m_protectPanel);
    pLayout->addWidget(m_showProtectPwCheck);

    auto* permHeading = new QLabel("PERMISSIONS", m_protectPanel);
    permHeading->setObjectName("SecondaryText");
    permHeading->setStyleSheet("font-size: 11px; font-weight: 700; letter-spacing: 0.6px; margin-top: 6px;");
    pLayout->addWidget(permHeading);

    m_allowPrintCheck = new QCheckBox("Allow printing", m_protectPanel);
    m_allowCopyCheck = new QCheckBox("Allow copying text & images", m_protectPanel);
    m_allowModifyCheck = new QCheckBox("Allow modifying pages & annotations", m_protectPanel);
    m_allowPrintCheck->setChecked(true);
    m_allowCopyCheck->setChecked(true);
    m_allowModifyCheck->setChecked(true);
    pLayout->addWidget(m_allowPrintCheck);
    pLayout->addWidget(m_allowCopyCheck);
    pLayout->addWidget(m_allowModifyCheck);

    cl->addWidget(m_protectPanel);

    // Unlock panel
    m_unlockPanel = new QWidget(scrollContent);
    auto* uLayout = new QVBoxLayout(m_unlockPanel);
    uLayout->setContentsMargins(0, 6, 0, 4);
    uLayout->setSpacing(12);

    auto* uf = new QFormLayout();
    uf->setContentsMargins(0, 0, 0, 0);
    uf->setSpacing(10);
    uf->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_unlockPwEdit = new QLineEdit(m_unlockPanel);
    m_unlockPwEdit->setEchoMode(QLineEdit::Password);
    m_unlockPwEdit->setPlaceholderText("Enter current PDF password");
    uf->addRow("Password:", m_unlockPwEdit);
    uLayout->addLayout(uf);

    m_showUnlockPwCheck = new QCheckBox("Show password", m_unlockPanel);
    uLayout->addWidget(m_showUnlockPwCheck);

    cl->addWidget(m_unlockPanel);

    auto* note = new QLabel(
        "100% offline processing. Original PDF files are never overwritten or deleted.",
        scrollContent);
    note->setObjectName("SecondaryText");
    note->setWordWrap(true);
    note->setStyleSheet("font-size: 12px;");
    cl->addWidget(note);

    cl->addStretch(1);

    m_progressBar = new QProgressBar(scrollContent);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    cl->addWidget(m_progressBar);

    m_actionBtn = new QPushButton("Protect & Save As…", scrollContent);
    m_actionBtn->setObjectName("PrimaryButton");
    m_actionBtn->setMinimumHeight(40);
    m_actionBtn->setCursor(Qt::PointingHandCursor);
    cl->addWidget(m_actionBtn);

    scroll->setWidget(scrollContent);
    cardOuter->addWidget(scroll);
    body->addWidget(cfgCard, 3);

    auto* prevCard = new QFrame(this);
    prevCard->setObjectName("Card");
    prevCard->setMinimumWidth(180);
    prevCard->setMaximumWidth(300);
    auto* pl = new QVBoxLayout(prevCard);
    pl->setContentsMargins(18, 18, 18, 18);
    pl->setSpacing(10);
    auto* pt = new QLabel("Document Preview", prevCard);
    pt->setObjectName("SectionTitle");
    m_previewLabel = new QLabel("Select a PDF to preview.", prevCard);
    m_previewLabel->setObjectName("SecondaryText");
    m_previewLabel->setWordWrap(true);
    m_previewLabel->setAlignment(Qt::AlignCenter);
    pl->addWidget(pt);
    pl->addWidget(m_previewLabel, 1);
    body->addWidget(prevCard);

    root->addLayout(body, 1);

    connect(m_backBtn, &QPushButton::clicked, this, &ProtectPdfWidget::backRequested);
    connect(m_chooseBtn, &QPushButton::clicked, this, &ProtectPdfWidget::chooseSourcePdf);
    connect(m_protectRadio, &QRadioButton::toggled, this, &ProtectPdfWidget::updateModeUi);
    connect(m_unlockRadio, &QRadioButton::toggled, this, &ProtectPdfWidget::updateModeUi);
    connect(m_showProtectPwCheck, &QCheckBox::toggled, this, &ProtectPdfWidget::updateEchoModes);
    connect(m_showUnlockPwCheck, &QCheckBox::toggled, this, &ProtectPdfWidget::updateEchoModes);
    connect(m_actionBtn, &QPushButton::clicked, this, &ProtectPdfWidget::runAction);

    updateModeUi();
    applyTheme(m_settings->theme());
}

void ProtectPdfWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void ProtectPdfWidget::applyTheme(AppTheme theme) {
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_chooseBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 15));
}

void ProtectPdfWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void ProtectPdfWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            loadSourcePdf(u.toLocalFile());
            return;
        }
    }
}

void ProtectPdfWidget::updateModeUi() {
    const bool isProtect = m_protectRadio->isChecked();
    m_protectPanel->setVisible(isProtect);
    m_unlockPanel->setVisible(!isProtect);
    m_actionBtn->setText(isProtect ? "Protect && Save As…" : "Unlock && Save As…");
}

void ProtectPdfWidget::updateEchoModes() {
    const auto protectMode = m_showProtectPwCheck->isChecked() ? QLineEdit::Normal : QLineEdit::Password;
    m_userPwEdit->setEchoMode(protectMode);
    m_confirmPwEdit->setEchoMode(protectMode);
    m_ownerPwEdit->setEchoMode(protectMode);

    const auto unlockMode = m_showUnlockPwCheck->isChecked() ? QLineEdit::Normal : QLineEdit::Password;
    m_unlockPwEdit->setEchoMode(unlockMode);
}

void ProtectPdfWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
}

void ProtectPdfWidget::loadSourcePdf(const QString& path) {
    if (path.isEmpty()) return;
    const auto encRes = PdfSecurityEngine::isEncrypted(path);
    if (encRes.isErr()) {
        emit notifyRequested(QString("Could not inspect PDF: %1").arg(encRes.error().message), 3);
        return;
    }

    m_sourcePath = path;
    m_sourceEncrypted = encRes.value();
    m_fileLabel->setText(QFileInfo(path).fileName());
    m_statusLabel->show();

    if (m_sourceEncrypted) {
        m_statusLabel->setText("Status: Password-protected PDF detected — switched to Unlock mode.");
        m_unlockRadio->setChecked(true);
        m_previewLabel->setPixmap({});
        m_previewLabel->setText("Locked PDF\n\nEnter its password to create an unlocked copy.");
        return;
    }

    m_statusLabel->setText("Status: Unencrypted PDF — ready to protect with AES-256.");
    m_protectRadio->setChecked(true);
    m_previewLabel->setText("Loading preview…");

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, 0, 0.75, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, img = std::move(img)]() {
                if (m_sourcePath != path) return;
                m_previewLabel->setText({});
                m_previewLabel->setPixmap(QPixmap::fromImage(img).scaled(
                    240, 340, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            }, Qt::QueuedConnection);
        }
    });
}

void ProtectPdfWidget::runAction() {
    if (m_sourcePath.isEmpty()) {
        emit notifyRequested("Please choose a PDF file first.", 2);
        return;
    }

    const bool isProtect = m_protectRadio->isChecked();
    if (isProtect) {
        const QString pw = m_userPwEdit->text();
        if (pw.isEmpty()) {
            emit notifyRequested("Please enter an open password.", 2);
            return;
        }
        if (pw != m_confirmPwEdit->text()) {
            emit notifyRequested("Passwords do not match.", 2);
            return;
        }
    } else {
        const QString unlockPw = m_unlockPwEdit->text();
        if (unlockPw.isEmpty()) {
            emit notifyRequested("Please enter the current PDF password.", 2);
            m_unlockPwEdit->setFocus();
            return;
        }

        // Verify password FIRST before opening the Save As dialog!
        m_actionBtn->setEnabled(false);
        m_progressBar->show();
        const QString src = m_sourcePath;
        (void)QtConcurrent::run([this, src, unlockPw]() {
            const auto checkRes = PdfSecurityEngine::verifyPassword(src, unlockPw);
            QMetaObject::invokeMethod(this, [this, src, unlockPw, checkRes]() {
                m_progressBar->hide();
                m_actionBtn->setEnabled(true);

                if (checkRes.isErr()) {
                    emit notifyRequested(checkRes.error().message, 3);
                    return;
                }
                if (!checkRes.value()) {
                    emit notifyRequested("Incorrect password. Please try again.", 3);
                    m_unlockPwEdit->setFocus();
                    m_unlockPwEdit->selectAll();
                    return;
                }

                // Password verified — now prompt for Save As destination
                const QString base = QFileInfo(src).completeBaseName();
                QString outPath = QFileDialog::getSaveFileName(
                    this,
                    "Save Unlocked PDF As",
                    m_settings->defaultOutputFolder() + "/" + base + "_unlocked.pdf",
                    "PDF Files (*.pdf)");
                if (outPath.isEmpty()) return;
                if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

                if (m_isFileOpenFn && m_isFileOpenFn(outPath)) {
                    emit notifyRequested(
                        QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                            .arg(QFileInfo(outPath).fileName()),
                        2);
                    return;
                }

                m_actionBtn->setEnabled(false);
                m_progressBar->show();
                (void)QtConcurrent::run([this, src, outPath, unlockPw]() {
                    const Result<void> res = PdfSecurityEngine::unlockPdf(src, outPath, unlockPw, false);
                    QMetaObject::invokeMethod(this, [this, res, outPath]() {
                        m_progressBar->hide();
                        m_actionBtn->setEnabled(true);
                        if (res.isErr()) {
                            emit notifyRequested(res.error().message, 3);
                            return;
                        }
                        emit notifyRequested(
                            QString("Unlocked PDF saved to %1").arg(QFileInfo(outPath).fileName()), 1);
                        emit openGeneratedPdfRequested(outPath);
                    }, Qt::QueuedConnection);
                });
            }, Qt::QueuedConnection);
        });
        return;
    }

    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    QString outPath = QFileDialog::getSaveFileName(
        this,
        "Save Protected PDF As",
        m_settings->defaultOutputFolder() + "/" + base + "_protected.pdf",
        "PDF Files (*.pdf)");
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

    if (m_isFileOpenFn && m_isFileOpenFn(outPath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                .arg(QFileInfo(outPath).fileName()),
            2);
        return;
    }

    EncryptionOptions encOpts;
    encOpts.userPassword = m_userPwEdit->text();
    encOpts.ownerPassword = m_ownerPwEdit->text();
    encOpts.allowPrint = m_allowPrintCheck->isChecked();
    encOpts.allowCopy = m_allowCopyCheck->isChecked();
    encOpts.allowModify = m_allowModifyCheck->isChecked();

    m_actionBtn->setEnabled(false);
    m_progressBar->show();
    const QString src = m_sourcePath;

    (void)QtConcurrent::run([this, src, outPath, encOpts]() {
        const Result<void> res = PdfSecurityEngine::encryptPdf(src, outPath, encOpts, false);

        QMetaObject::invokeMethod(this, [this, res, outPath]() {
            m_progressBar->hide();
            m_actionBtn->setEnabled(true);
            if (res.isErr()) {
                emit notifyRequested(res.error().message, 3);
                return;
            }
            emit notifyRequested(
                QString("Protected PDF saved to %1 (AES-256)").arg(QFileInfo(outPath).fileName()), 1);
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
