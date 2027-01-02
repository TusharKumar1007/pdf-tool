#include "ui/MainWindow.hpp"
#include "core/FileSafety.hpp"
#include "engines/pdf/PdfSecurityEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"
#include "ui/PasswordDialog.hpp"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeySequence>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QShortcut>
#include <QSpinBox>
#include <QStatusBar>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace pdfstudio {

MainWindow::~MainWindow() {
    cleanupTempUnlockedFiles();
}

void MainWindow::cleanupTempUnlockedFiles() {
    for (auto it = m_tempUnlockedMap.constBegin(); it != m_tempUnlockedMap.constEnd(); ++it) {
        if (QFile::exists(it.value())) {
            QFile::remove(it.value());
        }
        const QDir parentDir = QFileInfo(it.value()).absoluteDir();
        if (parentDir.dirName().startsWith("ps_")) {
            parentDir.rmdir(".");
        }
    }
    m_tempUnlockedMap.clear();
    m_tempToOriginal.clear();
    m_sessionPasswords.clear();
    m_pendingPasswords.clear();
}

QString MainWindow::saveBackProtectedTemp(const QString& tempPath) {
    if (tempPath.isEmpty()) return {};
    const QFileInfo tfi(tempPath);
    const QString tCanon = tfi.canonicalFilePath();
    const QString tKey = (tCanon.isEmpty() ? tfi.absoluteFilePath() : tCanon).toLower();
    if (!m_tempToOriginal.contains(tKey)) {
        return tempPath; // Normal (non-protected) file — already saved in place
    }

    const QString origPath = m_tempToOriginal.value(tKey);
    const QFileInfo ofi(origPath);
    const QString oCanon = ofi.canonicalFilePath();
    const QString oKey = (oCanon.isEmpty() ? ofi.absoluteFilePath() : oCanon).toLower();
    const QString pw = m_sessionPasswords.value(oKey);
    if (pw.isEmpty()) {
        return tempPath;
    }

    EncryptionOptions opts;
    opts.userPassword = pw;
    opts.ownerPassword = pw;
    opts.allowPrint = true;
    opts.allowCopy = true;
    opts.allowModify = true;

    m_readerWidget->closeFileIfOpen(origPath);

    const auto encRes = PdfSecurityEngine::encryptPdf(tempPath, origPath, opts, true);
    if (encRes.isErr()) {
        m_toast->showMessage(
            QString("Could not save back to original protected PDF: %1").arg(encRes.error().message),
            ToastBanner::Level::Error, 6500);
        return {};
    }
    return origPath;
}

QString MainWindow::resolvePdfForTool(const QString& filePath) {
    if (filePath.isEmpty()) return {};
    const auto encRes = PdfSecurityEngine::isEncrypted(filePath);
    if (encRes.isErr() || !encRes.value()) {
        return filePath;
    }

    const QFileInfo fi(filePath);
    const QString canon = fi.canonicalFilePath();
    const QString key = (canon.isEmpty() ? fi.absoluteFilePath() : canon).toLower();

    // Reuse an already-unlocked session temp file if still present
    if (m_tempUnlockedMap.contains(key)) {
        const QString existingTemp = m_tempUnlockedMap.value(key);
        if (QFileInfo::exists(existingTemp)) {
            return existingTemp;
        }
        m_tempUnlockedMap.remove(key);
    }

    QString password = m_sessionPasswords.value(key);
    bool verified = false;
    if (!password.isEmpty()) {
        const auto vr = PdfSecurityEngine::verifyPassword(filePath, password);
        verified = vr.isOk() && vr.value();
    }

    QString errHint;
    while (!verified) {
        bool ok = false;
        password = promptForPdfPassword(
            this,
            fi.fileName(),
            m_settings->theme(),
            errHint,
            &ok,
            QString("This PDF is password-protected. Enter the password to use it in PDF Tools:\n%1")
                .arg(fi.fileName()));
        if (!ok) {
            return {};
        }
        if (password.isEmpty()) {
            errHint = QStringLiteral("Password cannot be empty.");
            continue;
        }
        const auto vr = PdfSecurityEngine::verifyPassword(filePath, password);
        if (vr.isOk() && vr.value()) {
            verified = true;
            m_sessionPasswords.insert(key, password);
        } else {
            errHint = QStringLiteral("Incorrect password. Please try again.");
        }
    }

    const QString sessionSubdir = QDir(QDir::tempPath()).filePath(
        QString("ps_%1").arg(QUuid::createUuid().toString(QUuid::Id128).left(12)));
    QDir().mkpath(sessionSubdir);
    // Keep the exact original filename so tool headers & Save As defaults stay clean
    const QString tempPath = QDir(sessionSubdir).filePath(fi.fileName());
    const auto unlockRes = PdfSecurityEngine::unlockPdf(filePath, tempPath, password, false);
    if (unlockRes.isErr()) {
        QDir(sessionSubdir).rmdir(".");
        m_toast->showMessage(
            QString("Could not unlock PDF for editing: %1").arg(unlockRes.error().message),
            ToastBanner::Level::Error, 6000);
        return {};
    }

    const QFileInfo tfi(tempPath);
    const QString tCanon = tfi.canonicalFilePath();
    const QString tKey = (tCanon.isEmpty() ? tfi.absoluteFilePath() : tCanon).toLower();
    m_tempUnlockedMap.insert(key, tempPath);
    m_tempToOriginal.insert(tKey, fi.absoluteFilePath());
    m_toast->showMessage(
        QString("Unlocked \"%1\" temporarily for editing — original file remains password-protected.")
            .arg(fi.fileName()),
        ToastBanner::Level::Info, 5500);
    return tempPath;
}

MainWindow::MainWindow(SettingsService* settings, QWidget* parent)
    : QMainWindow(parent), m_settings(settings) {
    setWindowTitle("PDF Studio");
    setWindowIcon(QIcon(":/icons/app.ico"));
    resize(1280, 820);
    setMinimumSize(700, 480);
    setAcceptDrops(true);

    const size_t cacheBytes = static_cast<size_t>(m_settings->maxCacheMB()) * 1024ULL * 1024ULL;
    m_docManager = new DocumentManager(cacheBytes, this);
    m_searchService = new SearchService(m_docManager->renderEngine(), this);

    auto* central = new QWidget(this);
    auto* rootLayout = new QHBoxLayout(central);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_sidebar = new SidebarWidget(central);
    rootLayout->addWidget(m_sidebar);

    auto* rightContainer = new QWidget(central);
    auto* rightLayout = new QVBoxLayout(rightContainer);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);

    // Compact reveal bar shown when sidebar is hidden on non-Reader pages (Home / Settings)
    m_floatingSidebarBtn = new QPushButton("  Show Sidebar", rightContainer);
    m_floatingSidebarBtn->setObjectName("RevealBar");
    m_floatingSidebarBtn->setIconSize(QSize(16, 16));
    m_floatingSidebarBtn->setToolTip("Show navigation sidebar (Ctrl+B)");
    m_floatingSidebarBtn->setCursor(Qt::PointingHandCursor);
    m_floatingSidebarBtn->setFixedHeight(38);
    m_floatingSidebarBtn->hide();
    rightLayout->addWidget(m_floatingSidebarBtn);

    m_toast = new ToastBanner(rightContainer);
    rightLayout->addWidget(m_toast);

    m_outputPopup = new OutputPopup(m_settings, this);
    connect(m_outputPopup, &OutputPopup::openFileRequested, this, [this](const QString& path) {
        if (QFileInfo(path).suffix().compare("pdf", Qt::CaseInsensitive) == 0) {
            openPdfFile(path);
        } else {
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
        }
    });

    m_stack = new QStackedWidget(rightContainer);
    m_stack->setMinimumSize(0, 0);
    m_homeWidget = new HomeWidget(m_settings, m_stack);
    m_readerWidget = new ReaderWidget(m_docManager, m_searchService, m_settings, m_stack);
    m_toolsWidget = new ToolsHubWidget(m_docManager, m_settings, m_stack);
    m_settingsWidget = new SettingsWidget(m_settings, m_stack);

    for (QWidget* page : {static_cast<QWidget*>(m_homeWidget),
                          static_cast<QWidget*>(m_readerWidget),
                          static_cast<QWidget*>(m_toolsWidget),
                          static_cast<QWidget*>(m_settingsWidget)}) {
        page->setMinimumSize(0, 0);
        page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
        m_stack->addWidget(page);
    }
    rightLayout->addWidget(m_stack, 1);

    rootLayout->addWidget(rightContainer, 1);
    setCentralWidget(central);

    statusBar()->showMessage("Ready · Offline-first");

    // Navigation
    connect(m_sidebar, &SidebarWidget::pageSelected, this, &MainWindow::navigateTo);
    connect(m_sidebar, &SidebarWidget::openPdfRequested, this, &MainWindow::promptOpenPdf);
    connect(m_sidebar, &SidebarWidget::collapseRequested, this, [this] { setSidebarVisible(false); });
    connect(m_floatingSidebarBtn, &QPushButton::clicked, this, [this] { setSidebarVisible(true); });
    connect(m_readerWidget, &ReaderWidget::sidebarToggleRequested, this, &MainWindow::toggleSidebar);
    connect(m_readerWidget, &ReaderWidget::openInToolRequested, this, [this](int toolId, const QString& path) {
        m_toolsWidget->openToolWithPdf(static_cast<PdfToolId>(toolId), path);
        navigateTo(NavPage::Tools);
    });
    connect(m_readerWidget, &ReaderWidget::tabCountChanged, this, [this](int) {
        setSidebarVisible(m_sidebar->isVisible());
    });
    connect(m_readerWidget, &ReaderWidget::currentDocumentChanged, this, [this](const QString&) {
        if (static_cast<NavPage>(m_stack->currentIndex()) == NavPage::Reader) {
            recordNavHistory();
        }
    });
    connect(m_toolsWidget, &ToolsHubWidget::currentToolChanged, this, [this](int) {
        if (static_cast<NavPage>(m_stack->currentIndex()) == NavPage::Tools) {
            recordNavHistory();
        }
    });
    connect(m_readerWidget, &ReaderWidget::notifyRequested, this, [this](const QString& msg, int lvl) {
        m_toast->showMessage(msg, static_cast<ToastBanner::Level>(lvl), lvl == 3 ? 6500 : 4000);
    });
    connect(m_readerWidget, &ReaderWidget::fileExported, this, [this](const QString& path, const QString& subtitle) {
        m_outputPopup->showForFile(path, subtitle);
    });
    connect(m_homeWidget, &HomeWidget::openPdfRequested, this, &MainWindow::promptOpenPdf);
    connect(m_homeWidget, &HomeWidget::openRecentRequested, this, &MainWindow::openPdfFile);
    connect(m_homeWidget, &HomeWidget::openToolRequested, this, [this](int toolId) {
        m_toolsWidget->openTool(static_cast<PdfToolId>(toolId));
        navigateTo(NavPage::Tools);
    });
    m_toolsWidget->setFileOpenChecker([this](const QString& path) {
        return m_readerWidget->isFileOpen(path);
    });
    m_toolsWidget->setCloseOpenFileFn([this](const QString& path) {
        return m_readerWidget->closeFileIfOpen(path);
    });
    m_readerWidget->setReleaseExternalHandlesFn([this](const QString& path) {
        m_toolsWidget->releaseFileIfOpen(path);
    });
    m_toolsWidget->setPdfResolverFn([this](const QString& path) {
        return resolvePdfForTool(path);
    });
    m_toolsWidget->setSaveBackFn([this](const QString& tempPath) {
        return saveBackProtectedTemp(tempPath);
    });
    connect(m_toolsWidget, &ToolsHubWidget::openGeneratedPdfRequested, this, [this](const QString& path) {
        openPdfFile(path);
        m_outputPopup->showForFile(path, "PDF Created");
    });
    connect(m_toolsWidget, &ToolsHubWidget::outputFileCreated, this, [this](const QString& path, const QString& subtitle) {
        m_outputPopup->showForFile(path, subtitle);
    });
    connect(m_toolsWidget, &ToolsHubWidget::notifyRequested, this, [this](const QString& msg, int lvl) {
        m_toast->showMessage(msg, static_cast<ToastBanner::Level>(lvl), lvl == 3 ? 6500 : 4000);
    });

    // Theme & cache settings
    auto applyAllThemes = [this](AppTheme theme) {
        setUpdatesEnabled(false);
        if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
            ThemeService::apply(*app, this, theme);
        }
        const ThemePalette p = ThemeService::paletteFor(theme);
        m_sidebar->applyTheme(theme);
        m_homeWidget->applyTheme(theme);
        m_readerWidget->applyTheme(theme);
        m_toolsWidget->applyTheme(theme);
        m_toast->applyTheme(theme);
        m_outputPopup->applyTheme(theme);
        m_floatingSidebarBtn->setIcon(Icons::get(IconId::PanelLeft, p.textPrimary, 16));
        setUpdatesEnabled(true);
    };
    applyAllThemes(m_settings->theme());
    connect(m_settings, &SettingsService::themeChanged, this, applyAllThemes);
    connect(m_settingsWidget, &SettingsWidget::cacheLimitChanged, this, [this](int maxMB) {
        m_docManager->setCacheMaxBytes(static_cast<size_t>(maxMB) * 1024ULL * 1024ULL);
        m_toast->showMessage(QString("Render cache limit set to %1 MB.").arg(maxMB),
                             ToastBanner::Level::Info, 2500);
    });

    // Document lifecycle
    auto normalizedKey = [](const QString& path) {
        const QFileInfo fi(path);
        const QString c = fi.canonicalFilePath();
        return (c.isEmpty() ? fi.absoluteFilePath() : c).toLower();
    };
    connect(m_docManager, &DocumentManager::documentOpened, this, [this, normalizedKey](DocumentInfo info) {
        const QString openKey = normalizedKey(info.filePath);
        m_openingPaths.remove(openKey);
        m_openingPaths.remove(openKey + "|pwretry");
        if (m_pendingPasswords.contains(openKey)) {
            m_sessionPasswords.insert(openKey, m_pendingPasswords.take(openKey));
        }
        if (m_readerWidget->focusIfAlreadyOpen(info.filePath)) {
            m_docManager->closeDocument(info.docId);
            navigateTo(NavPage::Reader);
            return;
        }
        m_readerWidget->addDocumentTab(info);
        m_settings->addRecentDocument(info.filePath);
        m_settings->setLastOpenedDocument(info.filePath);
        m_settings->sync();
        navigateTo(NavPage::Reader);
        statusBar()->showMessage("Ready · Offline-first");
    });
    connect(m_docManager, &DocumentManager::documentOpenFailed,
            this, [this, normalizedKey](QString filePath, QString code, QString message) {
                const QString key = normalizedKey(filePath);
                const bool wasRetry = m_openingPaths.contains(key + "|pwretry");
                m_openingPaths.remove(key);
                m_openingPaths.remove(key + "|pwretry");
                m_pendingPasswords.remove(key);

                if (code == "PASSWORD_REQUIRED" || code == "INVALID_PASSWORD") {
                    const QString errHint = (wasRetry || code == "INVALID_PASSWORD")
                        ? QStringLiteral("Incorrect password. Please try again.")
                        : QString();
                    bool ok = false;
                    const QString pw = promptForPdfPassword(
                        this,
                        QFileInfo(filePath).fileName(),
                        m_settings->theme(),
                        errHint,
                        &ok);
                    if (ok && !pw.isEmpty()) {
                        m_openingPaths.insert(key);
                        m_openingPaths.insert(key + "|pwretry");
                        m_pendingPasswords.insert(key, pw);
                        m_docManager->openDocumentAsync(filePath, pw);
                        return;
                    }
                    if (ok && pw.isEmpty()) {
                        m_toast->showMessage("Password is required to open this PDF.",
                                             ToastBanner::Level::Warning, 4500);
                    }
                    statusBar()->showMessage("Opening cancelled");
                    return;
                }
                m_toast->showMessage(QString("Could not open PDF: %1").arg(message),
                                     ToastBanner::Level::Error, 6000);
                statusBar()->showMessage("Failed to open PDF");
            });

    setupShortcuts();
    recordNavHistory();
    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
        app->installEventFilter(this);
    }

    // Optional startup reopen
    if (m_settings->rememberLastDocument()) {
        const QString last = m_settings->lastOpenedDocument();
        if (!last.isEmpty() && QFileInfo::exists(last)) {
            openPdfFile(last);
        }
    }
}

void MainWindow::setupShortcuts() {
    connect(new QShortcut(QKeySequence::Open, this), &QShortcut::activated, this, [this] {
        if (static_cast<NavPage>(m_stack->currentIndex()) == NavPage::Tools &&
            m_toolsWidget->handleOpenShortcut()) {
            return;
        }
        promptOpenPdf();
    });
    connect(new QShortcut(QKeySequence::Save, this), &QShortcut::activated, this, [this] {
        const auto page = static_cast<NavPage>(m_stack->currentIndex());
        if (page == NavPage::Tools) {
            m_toolsWidget->handleSaveShortcut();
        } else if (page == NavPage::Reader) {
            if (auto* tab = m_readerWidget->currentTab()) {
                tab->saveAnnotations(true);
            }
        }
    });
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated, this, [this] {
        if (auto* tab = m_readerWidget->currentTab()) {
            navigateTo(NavPage::Reader);
            tab->activateSearch();
        }
    });
    connect(new QShortcut(QKeySequence::Print, this), &QShortcut::activated, this, [this] {
        if (auto* tab = m_readerWidget->currentTab()) {
            navigateTo(NavPage::Reader);
            tab->printDocument();
        }
    });
    connect(new QShortcut(QKeySequence::ZoomIn, this), &QShortcut::activated, this, [this] {
        if (auto* tab = m_readerWidget->currentTab()) tab->zoomIn();
    });
    connect(new QShortcut(QKeySequence::ZoomOut, this), &QShortcut::activated, this, [this] {
        if (auto* tab = m_readerWidget->currentTab()) tab->zoomOut();
    });
    connect(new QShortcut(QKeySequence(Qt::Key_F11), this), &QShortcut::activated,
            this, &MainWindow::toggleFullScreen);
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), this), &QShortcut::activated, this, [this] {
        if (isFullScreen()) {
            toggleFullScreen();
        }
    });
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_B), this), &QShortcut::activated,
            this, &MainWindow::toggleSidebar);
    connect(new QShortcut(QKeySequence::Close, this), &QShortcut::activated, this, [this] {
        if (m_readerWidget->tabCount() > 0) {
            m_readerWidget->closeCurrentTab();
            statusBar()->showMessage("Closed PDF tab");
        }
    });

    auto canNavigateWithArrows = [this]() {
        if (static_cast<NavPage>(m_stack->currentIndex()) != NavPage::Reader) return false;
        if (!m_readerWidget->currentTab()) return false;
        QWidget* fw = QApplication::focusWidget();
        if (qobject_cast<QLineEdit*>(fw) || qobject_cast<QAbstractSpinBox*>(fw)) return false;
        return true;
    };
    connect(new QShortcut(QKeySequence(Qt::Key_Left), this), &QShortcut::activated, this, [this, canNavigateWithArrows] {
        if (canNavigateWithArrows()) m_readerWidget->currentTab()->prevPage();
    });
    connect(new QShortcut(QKeySequence(Qt::Key_Right), this), &QShortcut::activated, this, [this, canNavigateWithArrows] {
        if (canNavigateWithArrows()) m_readerWidget->currentTab()->nextPage();
    });

    auto canUseUndoRedo = [this]() {
        QWidget* fw = QApplication::focusWidget();
        if (qobject_cast<QLineEdit*>(fw) || qobject_cast<QAbstractSpinBox*>(fw)) return false;
        const auto page = static_cast<NavPage>(m_stack->currentIndex());
        return page == NavPage::Tools || (page == NavPage::Reader && m_readerWidget->currentTab());
    };
    connect(new QShortcut(QKeySequence::Undo, this), &QShortcut::activated, this, [this, canUseUndoRedo] {
        if (!canUseUndoRedo()) return;
        const auto page = static_cast<NavPage>(m_stack->currentIndex());
        if (page == NavPage::Tools) {
            m_toolsWidget->handleUndoShortcut();
        } else if (auto* tab = m_readerWidget->currentTab()) {
            tab->undoAnnotation();
        }
    });
    connect(new QShortcut(QKeySequence::Redo, this), &QShortcut::activated, this, [this, canUseUndoRedo] {
        if (!canUseUndoRedo()) return;
        const auto page = static_cast<NavPage>(m_stack->currentIndex());
        if (page == NavPage::Tools) {
            m_toolsWidget->handleRedoShortcut();
        } else if (auto* tab = m_readerWidget->currentTab()) {
            tab->redoAnnotation();
        }
    });
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z), this), &QShortcut::activated, this, [this, canUseUndoRedo] {
        if (!canUseUndoRedo()) return;
        const auto page = static_cast<NavPage>(m_stack->currentIndex());
        if (page == NavPage::Tools) {
            m_toolsWidget->handleRedoShortcut();
        } else if (auto* tab = m_readerWidget->currentTab()) {
            tab->redoAnnotation();
        }
    });
    auto* copyShortcut = new QShortcut(QKeySequence::Copy, this);
    copyShortcut->setContext(Qt::ApplicationShortcut);
    connect(copyShortcut, &QShortcut::activated, this, [this] {
        QWidget* fw = QApplication::focusWidget();
        if (qobject_cast<QLineEdit*>(fw) || qobject_cast<QAbstractSpinBox*>(fw) ||
            qobject_cast<QTextEdit*>(fw) || qobject_cast<QPlainTextEdit*>(fw)) {
            return;
        }
        if (static_cast<NavPage>(m_stack->currentIndex()) == NavPage::Reader) {
            if (auto* tab = m_readerWidget->currentTab()) {
                tab->copySelectedText();
            }
        }
    });
}

void MainWindow::promptOpenPdf() {
    const QStringList files = QFileDialog::getOpenFileNames(
        this, "Open PDF Documents", {}, "PDF Files (*.pdf);;All Files (*.*)");
    for (const QString& f : files) {
        openPdfFile(f);
    }
}

void MainWindow::openPdfFile(const QString& filePath) {
    if (m_readerWidget->focusIfAlreadyOpen(filePath)) {
        navigateTo(NavPage::Reader);
        return;
    }
    const QFileInfo fi(filePath);
    const QString canon = fi.canonicalFilePath();
    const QString key = (canon.isEmpty() ? fi.absoluteFilePath() : canon).toLower();
    if (!key.isEmpty() && m_openingPaths.contains(key)) {
        return;
    }
    if (!key.isEmpty()) {
        m_openingPaths.insert(key);
    }
    navigateTo(NavPage::Reader);
    statusBar()->showMessage(QString("Opening %1…").arg(QFileInfo(filePath).fileName()));
    m_docManager->openDocumentAsync(filePath);
}

void MainWindow::navigateTo(NavPage page) {
    m_stack->setCurrentIndex(static_cast<int>(page));
    m_sidebar->setActivePage(page);
    const bool sidebarShown = m_sidebar->isVisible();
    const bool showFallbackReveal = !sidebarShown && (page != NavPage::Reader || m_readerWidget->tabCount() == 0);
    m_floatingSidebarBtn->setVisible(showFallbackReveal && !isFullScreen());
    recordNavHistory();
}

void MainWindow::recordNavHistory() {
    if (m_restoringHistory) {
        return;
    }
    NavEntry entry;
    entry.page = static_cast<NavPage>(m_stack->currentIndex());
    if (entry.page == NavPage::Tools) {
        entry.toolId = m_toolsWidget->currentToolId();
    } else if (entry.page == NavPage::Reader) {
        if (auto* tab = m_readerWidget->currentTab()) {
            entry.docPath = tab->info().filePath;
        }
    }
    if (m_navIndex >= 0 && m_navIndex < m_navHistory.size() && m_navHistory[m_navIndex] == entry) {
        return;
    }
    // Truncate forward stack when branching to a new destination (like a browser)
    if (m_navIndex + 1 < m_navHistory.size()) {
        m_navHistory.resize(m_navIndex + 1);
    }
    m_navHistory.append(std::move(entry));
    constexpr int kMaxHistory = 50;
    if (m_navHistory.size() > kMaxHistory) {
        m_navHistory.removeFirst();
    }
    m_navIndex = static_cast<int>(m_navHistory.size()) - 1;
}

void MainWindow::applyNavEntry(const NavEntry& entry) {
    m_restoringHistory = true;
    if (entry.page == NavPage::Tools) {
        m_toolsWidget->openTool(static_cast<PdfToolId>(entry.toolId));
    } else if (entry.page == NavPage::Reader && !entry.docPath.isEmpty()) {
        m_readerWidget->focusIfAlreadyOpen(entry.docPath);
    }
    m_stack->setCurrentIndex(static_cast<int>(entry.page));
    m_sidebar->setActivePage(entry.page);
    const bool sidebarShown = m_sidebar->isVisible();
    const bool showFallbackReveal = !sidebarShown && (entry.page != NavPage::Reader || m_readerWidget->tabCount() == 0);
    m_floatingSidebarBtn->setVisible(showFallbackReveal && !isFullScreen());
    m_restoringHistory = false;
}

void MainWindow::navigateHistoryBack() {
    if (m_navIndex > 0) {
        --m_navIndex;
        applyNavEntry(m_navHistory[m_navIndex]);
    }
}

void MainWindow::navigateHistoryForward() {
    if (m_navIndex + 1 < m_navHistory.size()) {
        ++m_navIndex;
        applyNavEntry(m_navHistory[m_navIndex]);
    }
}

void MainWindow::setSidebarVisible(bool visible) {
    m_sidebar->setVisible(visible);
    m_readerWidget->setSidebarVisibleState(visible);
    const auto curPage = static_cast<NavPage>(m_stack->currentIndex());
    const bool showFallbackReveal = !visible && (curPage != NavPage::Reader || m_readerWidget->tabCount() == 0);
    m_floatingSidebarBtn->setVisible(showFallbackReveal && !isFullScreen());
}

void MainWindow::toggleSidebar() {
    setSidebarVisible(!m_sidebar->isVisible());
}

void MainWindow::toggleFullScreen() {
    if (isFullScreen()) {
        statusBar()->show();
        showNormal();
        setSidebarVisible(m_sidebarVisibleBeforeFullScreen);
    } else {
        m_sidebarVisibleBeforeFullScreen = m_sidebar->isVisible();
        m_sidebar->hide();
        m_floatingSidebarBtn->hide();
        m_readerWidget->setSidebarVisibleState(false);
        statusBar()->hide();
        showFullScreen();
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::MouseButtonPress) {
        auto* me = static_cast<QMouseEvent*>(event);
        const Qt::MouseButton btn = me->button();
        if (btn == Qt::BackButton || btn == Qt::ForwardButton) {
            auto* w = qobject_cast<QWidget*>(watched);
            if (w && w->window() == this) {
                if (btn == Qt::BackButton) {
                    navigateHistoryBack();
                } else {
                    navigateHistoryForward();
                }
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    if (m_outputPopup && m_outputPopup->isVisible()) {
        m_outputPopup->repositionInParent();
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) {
        return;
    }
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile() && url.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void MainWindow::dropEvent(QDropEvent* event) {
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile() && url.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            openPdfFile(url.toLocalFile());
        }
    }
}

} // namespace pdfstudio
