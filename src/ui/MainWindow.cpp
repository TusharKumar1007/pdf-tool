#include "ui/MainWindow.hpp"
#include "core/FileSafety.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QLineEdit>
#include <QMimeData>
#include <QShortcut>
#include <QSpinBox>
#include <QStatusBar>
#include <QUrl>
#include <QVBoxLayout>

namespace pdfstudio {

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
    connect(m_toolsWidget, &ToolsHubWidget::openGeneratedPdfRequested, this, &MainWindow::openPdfFile);
    connect(m_toolsWidget, &ToolsHubWidget::notifyRequested, this, [this](const QString& msg, int lvl) {
        m_toast->showMessage(msg, static_cast<ToastBanner::Level>(lvl), lvl == 3 ? 6500 : 4000);
    });

    // Theme & cache settings
    auto applyAllThemes = [this](AppTheme theme) {
        if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) {
            ThemeService::apply(*app, this, theme);
        }
        const ThemePalette p = ThemeService::paletteFor(theme);
        m_sidebar->applyTheme(theme);
        m_homeWidget->applyTheme(theme);
        m_readerWidget->applyTheme(theme);
        m_toolsWidget->applyTheme(theme);
        m_floatingSidebarBtn->setIcon(Icons::get(IconId::PanelLeft, p.textPrimary, 16));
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
        m_openingPaths.remove(normalizedKey(info.filePath));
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
        statusBar()->showMessage(QString("Opened %1 (%2 pages)")
                                     .arg(QFileInfo(info.filePath).fileName())
                                     .arg(info.pageCount));
    });
    connect(m_docManager, &DocumentManager::documentOpenFailed,
            this, [this, normalizedKey](QString filePath, QString code, QString message) {
                const QString key = normalizedKey(filePath);
                m_openingPaths.remove(key);
                if (code == "PASSWORD_REQUIRED") {
                    bool ok = false;
                    const QString pw = QInputDialog::getText(
                        this,
                        "Password Protected PDF",
                        QString("Enter password for:\n%1").arg(QFileInfo(filePath).fileName()),
                        QLineEdit::Password,
                        {},
                        &ok);
                    if (ok && !pw.isEmpty()) {
                        m_openingPaths.insert(key);
                        m_docManager->openDocumentAsync(filePath, pw);
                        return;
                    }
                }
                m_toast->showMessage(QString("Could not open PDF: %1").arg(message),
                                     ToastBanner::Level::Error, 6000);
                statusBar()->showMessage("Failed to open PDF");
            });

    setupShortcuts();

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
        if (static_cast<NavPage>(m_stack->currentIndex()) == NavPage::Tools) {
            m_toolsWidget->handleSaveShortcut();
        }
    });
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated, this, [this] {
        if (auto* tab = m_readerWidget->currentTab()) {
            navigateTo(NavPage::Reader);
            tab->activateSearch();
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

    auto canUseToolUndoRedo = [this]() {
        if (static_cast<NavPage>(m_stack->currentIndex()) != NavPage::Tools) return false;
        QWidget* fw = QApplication::focusWidget();
        if (qobject_cast<QLineEdit*>(fw) || qobject_cast<QAbstractSpinBox*>(fw)) return false;
        return true;
    };
    connect(new QShortcut(QKeySequence::Undo, this), &QShortcut::activated, this, [this, canUseToolUndoRedo] {
        if (canUseToolUndoRedo()) m_toolsWidget->handleUndoShortcut();
    });
    connect(new QShortcut(QKeySequence::Redo, this), &QShortcut::activated, this, [this, canUseToolUndoRedo] {
        if (canUseToolUndoRedo()) m_toolsWidget->handleRedoShortcut();
    });
    connect(new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z), this), &QShortcut::activated, this, [this, canUseToolUndoRedo] {
        if (canUseToolUndoRedo()) m_toolsWidget->handleRedoShortcut();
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
    statusBar()->showMessage(QString("Opening %1…").arg(QFileInfo(filePath).fileName()));
    m_docManager->openDocumentAsync(filePath);
}

void MainWindow::navigateTo(NavPage page) {
    m_stack->setCurrentIndex(static_cast<int>(page));
    m_sidebar->setActivePage(page);
    const bool sidebarShown = m_sidebar->isVisible();
    const bool showFallbackReveal = !sidebarShown && (page != NavPage::Reader || m_readerWidget->tabCount() == 0);
    m_floatingSidebarBtn->setVisible(showFallbackReveal && !isFullScreen());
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
