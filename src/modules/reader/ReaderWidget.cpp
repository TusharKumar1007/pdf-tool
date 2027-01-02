#include "modules/reader/ReaderWidget.hpp"
#include "core/FileSafety.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QFileInfo>
#include <QMenu>
#include <QTabBar>
#include <QVBoxLayout>

namespace pdfstudio {

ReaderWidget::ReaderWidget(DocumentManager* docManager,
                           SearchService* searchService,
                           SettingsService* settings,
                           QWidget* parent)
    : QWidget(parent),
      m_docManager(docManager),
      m_searchService(searchService),
      m_settings(settings) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_tabs = new QTabWidget(this);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->tabBar()->setExpanding(false);
    m_tabs->tabBar()->setMaximumWidth(2400);
    m_tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);

    connect(m_tabs->tabBar(), &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const int idx = m_tabs->tabBar()->tabAt(pos);
        if (idx < 0) return;
        auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(idx));
        if (!tab) return;

        const QString filePath = tab->info().filePath;
        const ThemePalette p = ThemeService::paletteFor(m_theme);
        QMenu menu(this);
        menu.setWindowFlags(menu.windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        menu.setAttribute(Qt::WA_TranslucentBackground);
        QAction* mergeAct = menu.addAction(Icons::get(IconId::Merge, p.accent, 16), "Open in Merge PDFs");
        QAction* splitAct = menu.addAction(Icons::get(IconId::Split, p.accent, 16), "Open in Split PDF");
        QAction* orgAct = menu.addAction(Icons::get(IconId::Layers, p.accent, 16), "Open in Page Organizer");
        QAction* imgAct = menu.addAction(Icons::get(IconId::Image, p.accent, 16), "Open in PDF to Images");
        QAction* compAct = menu.addAction(Icons::get(IconId::FitPage, p.accent, 16), "Open in Compress PDF");
        QAction* rotAct = menu.addAction(Icons::get(IconId::RotateCw, p.accent, 16), "Open in Rotate && Crop");
        QAction* metaAct = menu.addAction(Icons::get(IconId::Info, p.accent, 16), "Open in Metadata Editor");
        QAction* stampAct = menu.addAction(Icons::get(IconId::Palette, p.accent, 16), "Open in Watermark && Numbers");
        QAction* protAct = menu.addAction(Icons::get(IconId::FilePdf, p.accent, 16), "Open in Protect && Unlock");
        menu.addSeparator();
        QAction* closeAct = menu.addAction("Close Tab");

        QAction* chosen = menu.exec(m_tabs->tabBar()->mapToGlobal(pos));
        if (chosen == mergeAct) {
            emit openInToolRequested(2, filePath);
        } else if (chosen == splitAct) {
            emit openInToolRequested(3, filePath);
        } else if (chosen == orgAct) {
            emit openInToolRequested(4, filePath);
        } else if (chosen == imgAct) {
            emit openInToolRequested(5, filePath);
        } else if (chosen == compAct) {
            emit openInToolRequested(6, filePath);
        } else if (chosen == rotAct) {
            emit openInToolRequested(7, filePath);
        } else if (chosen == metaAct) {
            emit openInToolRequested(8, filePath);
        } else if (chosen == stampAct) {
            emit openInToolRequested(9, filePath);
        } else if (chosen == protAct) {
            emit openInToolRequested(10, filePath);
        } else if (chosen == closeAct) {
            const uint64_t id = tab->docId();
            m_tabs->removeTab(idx);
            tab->deleteLater();
            m_docManager->closeDocument(id);
            const bool hasTabs = m_tabs->count() > 0;
            m_tabs->setVisible(hasTabs);
            m_emptyState->setVisible(!hasTabs);
            emit tabCountChanged(m_tabs->count());
        }
    });

    m_emptyState = new QLabel("No PDF open. Click \"+ Open PDF\" or drop a PDF onto this window.", this);
    m_emptyState->setObjectName("SecondaryText");
    m_emptyState->setAlignment(Qt::AlignCenter);

    layout->addWidget(m_tabs, 1);
    layout->addWidget(m_emptyState, 1);
    m_tabs->hide();

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(index))) {
            emit currentDocumentChanged(tab->info().filePath);
        } else {
            emit currentDocumentChanged({});
        }
    });

    connect(m_tabs, &QTabWidget::tabCloseRequested, this, [this](int index) {
        if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(index))) {
            const uint64_t id = tab->docId();
            m_tabs->removeTab(index);
            tab->deleteLater();
            m_docManager->closeDocument(id);
        }
        const bool hasTabs = m_tabs->count() > 0;
        m_tabs->setVisible(hasTabs);
        m_emptyState->setVisible(!hasTabs);
        emit tabCountChanged(m_tabs->count());
    });

    connect(m_docManager, &DocumentManager::pageRendered,
            this, [this](uint64_t docId, int pageIndex, int scaleKey, ReadingMode mode, bool isThumbnail, uint64_t) {
                for (int i = 0; i < m_tabs->count(); ++i) {
                    if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(i))) {
                        if (tab->docId() == docId) {
                            tab->handlePageRendered(docId, pageIndex, scaleKey, mode, isThumbnail);
                        }
                    }
                }
            });

    connect(m_docManager, &DocumentManager::tableOfContentsLoaded,
            this, [this](uint64_t docId, const QVector<TocItem>& items) {
                for (int i = 0; i < m_tabs->count(); ++i) {
                    if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(i))) {
                        if (tab->docId() == docId) {
                            tab->handleTableOfContentsLoaded(docId, items);
                        }
                    }
                }
            });

    connect(m_searchService, &SearchService::searchCompleted,
            this, [this](uint64_t docId, QString query, QVector<SearchMatch> matches) {
                for (int i = 0; i < m_tabs->count(); ++i) {
                    if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(i))) {
                        if (tab->docId() == docId) {
                            tab->handleSearchCompleted(docId, query, matches);
                        }
                    }
                }
            });
}

bool ReaderWidget::isFileOpen(const QString& filePath) const {
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(i))) {
            if (FileSafety::pathsReferToSameFile(tab->info().filePath, filePath)) {
                return true;
            }
        }
    }
    return false;
}

bool ReaderWidget::closeFileIfOpen(const QString& filePath) {
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(i))) {
            if (FileSafety::pathsReferToSameFile(tab->info().filePath, filePath)) {
                const uint64_t id = tab->docId();
                m_tabs->removeTab(i);
                tab->deleteLater();
                m_docManager->closeDocument(id);
                const bool hasTabs = m_tabs->count() > 0;
                m_tabs->setVisible(hasTabs);
                m_emptyState->setVisible(!hasTabs);
                emit tabCountChanged(m_tabs->count());
                return true;
            }
        }
    }
    return false;
}

void ReaderWidget::closeCurrentTab() {
    const int idx = m_tabs->currentIndex();
    if (idx < 0) {
        return;
    }
    if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(idx))) {
        const uint64_t id = tab->docId();
        m_tabs->removeTab(idx);
        tab->deleteLater();
        m_docManager->closeDocument(id);
    }
    const bool hasTabs = m_tabs->count() > 0;
    m_tabs->setVisible(hasTabs);
    m_emptyState->setVisible(!hasTabs);
    emit tabCountChanged(m_tabs->count());
}

bool ReaderWidget::focusIfAlreadyOpen(const QString& filePath) {
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(i))) {
            if (FileSafety::pathsReferToSameFile(tab->info().filePath, filePath)) {
                m_tabs->setCurrentIndex(i);
                return true;
            }
        }
    }
    return false;
}

void ReaderWidget::addDocumentTab(const DocumentInfo& info) {
    auto* tab = new DocumentTabWidget(info, m_docManager, m_searchService, m_settings, this);
    tab->setSidebarVisibleState(m_sidebarVisible);
    tab->setReleaseExternalHandlesFn(m_releaseExternalHandles);
    connect(tab, &DocumentTabWidget::sidebarToggleRequested,
            this, &ReaderWidget::sidebarToggleRequested);
    connect(tab, &DocumentTabWidget::openInToolRequested,
            this, &ReaderWidget::openInToolRequested);
    connect(tab, &DocumentTabWidget::notifyRequested,
            this, &ReaderWidget::notifyRequested);
    connect(tab, &DocumentTabWidget::fileExported,
            this, &ReaderWidget::fileExported);
    connect(tab, &DocumentTabWidget::reloadTabRequested, this, [this](const QString& path) {
        closeFileIfOpen(path);
        m_docManager->openDocumentAsync(path);
    }, Qt::QueuedConnection);
    const QString fullName = QFileInfo(info.filePath).fileName();
    const QString label = QFontMetrics(m_tabs->tabBar()->font()).elidedText(fullName, Qt::ElideRight, 185);
    const int idx = m_tabs->addTab(tab, label);
    m_tabs->setTabToolTip(idx, info.filePath);
    m_tabs->setCurrentIndex(idx);
    m_emptyState->hide();
    m_tabs->show();
    emit tabCountChanged(m_tabs->count());
}

void ReaderWidget::setSidebarVisibleState(bool visible) {
    m_sidebarVisible = visible;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(i))) {
            tab->setSidebarVisibleState(visible);
        }
    }
}

void ReaderWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (auto* tab = qobject_cast<DocumentTabWidget*>(m_tabs->widget(i))) {
            tab->applyTheme(theme);
        }
    }
}

DocumentTabWidget* ReaderWidget::currentTab() const {
    return qobject_cast<DocumentTabWidget*>(m_tabs->currentWidget());
}

int ReaderWidget::tabCount() const {
    return m_tabs->count();
}

} // namespace pdfstudio
