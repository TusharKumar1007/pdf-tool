#include "modules/metadata/MetadataWidget.hpp"
#include "engines/pdf/PdfMetadataAndStampEngine.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

namespace {
QString formatBytes(qint64 bytes) {
    if (bytes <= 0) return QStringLiteral("—");
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QString("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}
} // namespace

class MetadataPreviewWidget : public QWidget {
public:
    explicit MetadataPreviewWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(200, 260);
    }

    QImage image;
    QColor textColor = QColor("#94A3B8");
    int zoomPercent = 100;
    QSize baseViewportSize;

    QSize computeTargetSize() const {
        if (image.isNull() || baseViewportSize.width() <= 40 || baseViewportSize.height() <= 40) {
            return baseViewportSize.expandedTo(QSize(260, 320));
        }
        const QSize baseAvail = baseViewportSize - QSize(32, 32);
        const QSize baseFit = image.size().scaled(baseAvail, Qt::KeepAspectRatio);
        const QSize zoomed = baseFit * (zoomPercent / 100.0);
        return (zoomed + QSize(32, 32)).expandedTo(baseViewportSize);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        if (image.isNull()) {
            p.setPen(textColor);
            p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                       "Choose or drop a PDF to inspect and edit its metadata.");
            return;
        }

        const qreal dpr = devicePixelRatioF();
        const QSize baseAvail = (baseViewportSize.width() > 40 && baseViewportSize.height() > 40)
            ? (baseViewportSize - QSize(32, 32))
            : (size() - QSize(28, 28));
        const QSize availLogical = baseAvail * (zoomPercent / 100.0);
        if (availLogical.width() <= 0 || availLogical.height() <= 0) return;

        const QSize fitLogical = image.size().scaled(availLogical, Qt::KeepAspectRatio);
        const QRect imgRect((width() - fitLogical.width()) / 2,
                            (height() - fitLogical.height()) / 2,
                            fitLogical.width(),
                            fitLogical.height());

        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 60));
        p.drawRoundedRect(imgRect.adjusted(-2, 4, 4, 6), 4, 4);

        QPixmap pm = QPixmap::fromImage(
            image.scaled(fitLogical * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pm.setDevicePixelRatio(dpr);
        p.drawPixmap(imgRect, pm);
    }
};

MetadataWidget::MetadataWidget(DocumentManager* docManager,
                               SettingsService* settings,
                               QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("MetadataToolScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_header = new ToolHeaderBar("Metadata Editor", IconId::FilePdf, "Change file", this);
    root->addWidget(m_header);

    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 12, 24, 24);
    body->setSpacing(24);

    // Center live preview column
    auto* prevCol = new QVBoxLayout();
    prevCol->setSpacing(12);
    m_previewScroll = new QScrollArea(this);
    m_previewScroll->setFrameShape(QFrame::NoFrame);
    m_previewScroll->setAlignment(Qt::AlignCenter);
    m_previewScroll->setWidgetResizable(false);
    m_previewScroll->setStyleSheet("QScrollArea { background: transparent; border: none; }"
                                   "QScrollArea > QWidget > QWidget { background: transparent; }");
    m_previewScroll->setFocusPolicy(Qt::StrongFocus);
    m_preview = new MetadataPreviewWidget(m_previewScroll);
    m_previewScroll->setWidget(m_preview);
    m_previewScroll->installEventFilter(this);
    m_previewScroll->viewport()->installEventFilter(this);
    prevCol->addWidget(m_previewScroll, 1);

    auto* barRow = new QHBoxLayout();
    barRow->addStretch(1);
    m_previewBar = new ToolPreviewBar(this);
    m_previewBar->setPageState(1, 1);
    m_previewBar->setZoomPercent(100);
    barRow->addWidget(m_previewBar);
    barRow->addStretch(1);
    prevCol->addLayout(barRow);
    body->addLayout(prevCol, 1);

    // Right glass settings panel
    m_settingsPanel = new QFrame(this);
    m_settingsPanel->setObjectName("ToolGlassPanel");
    m_settingsPanel->setMinimumWidth(340);
    m_settingsPanel->setMaximumWidth(390);
    auto* spOuter = new QVBoxLayout(m_settingsPanel);
    spOuter->setContentsMargins(0, 0, 0, 0);
    spOuter->setSpacing(0);

    auto* scroll = new QScrollArea(m_settingsPanel);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet("QScrollArea { background: transparent; border: none; }");

    auto* inner = new QWidget(scroll);
    inner->setObjectName("ToolScrollInner");
    auto* il = new QVBoxLayout(inner);
    il->setContentsMargins(20, 20, 20, 14);
    il->setSpacing(12);

    // Stat cards row (Pages, PDF version, Size)
    auto* statsRow = new QHBoxLayout();
    statsRow->setSpacing(8);
    auto makeStatCard = [&](const QString& caption, QLabel** outVal) {
        auto* card = new QFrame(inner);
        card->setObjectName("MetaStatCard");
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(8, 10, 8, 10);
        cl->setSpacing(2);
        auto* v = new QLabel("—", card);
        v->setObjectName("MetaStatVal");
        v->setAlignment(Qt::AlignCenter);
        auto* c = new QLabel(caption, card);
        c->setObjectName("MetaStatCap");
        c->setAlignment(Qt::AlignCenter);
        cl->addWidget(v);
        cl->addWidget(c);
        *outVal = v;
        m_statCards.append(card);
        return card;
    };
    statsRow->addWidget(makeStatCard("Pages", &m_statPagesVal), 1);
    statsRow->addWidget(makeStatCard("PDF version", &m_statVersionVal), 1);
    statsRow->addWidget(makeStatCard("Size", &m_statSizeVal), 1);
    il->addLayout(statsRow);
    il->addSpacing(4);

    auto addField = [&](const QString& label, const QString& placeholder) {
        auto* l = new QLabel(label, inner);
        l->setObjectName("ToolFieldLabel");
        auto* e = new QLineEdit(inner);
        e->setObjectName("ToolInput");
        e->setPlaceholderText(placeholder);
        il->addWidget(l);
        il->addWidget(e);
        return e;
    };

    m_titleEdit = addField("Title", "Document title");
    m_authorEdit = addField("Author", "Author name");
    m_subjectEdit = addField("Subject", "Subject or description");
    m_keywordsEdit = addField("Keywords", "Comma-separated keywords");
    m_creatorEdit = addField("Creator", "Creator application");
    m_producerEdit = addField("Producer", "PDF producer");

    il->addStretch(1);
    scroll->setWidget(inner);
    spOuter->addWidget(scroll, 1);

    // Pinned footer buttons
    auto* footer = new QWidget(m_settingsPanel);
    footer->setObjectName("ToolScrollInner");
    auto* fl = new QVBoxLayout(footer);
    fl->setContentsMargins(20, 10, 20, 20);
    fl->setSpacing(10);

    m_progressBar = new QProgressBar(footer);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    fl->addWidget(m_progressBar);

    m_saveAsBtn = new QPushButton("Save as new file", footer);
    m_saveAsBtn->setObjectName("ToolPrimaryBtn");
    m_saveAsBtn->setCursor(Qt::PointingHandCursor);
    fl->addWidget(m_saveAsBtn);

    auto* subRow = new QHBoxLayout();
    subRow->setSpacing(10);
    m_clearBtn = new QPushButton("Clear fields", footer);
    m_clearBtn->setObjectName("ToolGhostBtn");
    m_clearBtn->setCursor(Qt::PointingHandCursor);

    m_saveInPlaceBtn = new QPushButton("Save", footer);
    m_saveInPlaceBtn->setObjectName("ToolGhostBtn");
    m_saveInPlaceBtn->setToolTip("Save metadata directly to the original file (Ctrl+S)");
    m_saveInPlaceBtn->setCursor(Qt::PointingHandCursor);

    subRow->addWidget(m_clearBtn, 1);
    subRow->addWidget(m_saveInPlaceBtn, 1);
    fl->addLayout(subRow);
    spOuter->addWidget(footer);

    body->addWidget(m_settingsPanel);
    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &MetadataWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, &MetadataWidget::chooseSourcePdf);
    connect(m_clearBtn, &QPushButton::clicked, this, [this] {
        m_titleEdit->clear();
        m_authorEdit->clear();
        m_subjectEdit->clear();
        m_keywordsEdit->clear();
        m_creatorEdit->clear();
        m_producerEdit->clear();
    });
    connect(m_saveInPlaceBtn, &QPushButton::clicked, this, &MetadataWidget::saveInPlace);
    connect(m_saveAsBtn, &QPushButton::clicked, this, &MetadataWidget::saveAsNew);

    connect(m_previewBar, &ToolPreviewBar::prevPageRequested, this, [this] {
        if (m_previewPage > 0) renderPreviewPage(m_previewPage - 1);
    });
    connect(m_previewBar, &ToolPreviewBar::nextPageRequested, this, [this] {
        if (m_previewPage + 1 < m_pageCount) renderPreviewPage(m_previewPage + 1);
    });
    connect(m_previewBar, &ToolPreviewBar::zoomOutRequested, this, [this] {
        setPreviewZoom(m_previewZoom - 15);
    });
    connect(m_previewBar, &ToolPreviewBar::zoomInRequested, this, [this] {
        setPreviewZoom(m_previewZoom + 15);
    });

    applyTheme(m_settings->theme());
}

void MetadataWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void MetadataWidget::setCloseOpenFileFn(std::function<bool(const QString&)> fn) {
    m_closeOpenFileFn = std::move(fn);
}

void MetadataWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void MetadataWidget::setSaveBackFn(std::function<QString(const QString&)> fn) {
    m_saveBackFn = std::move(fn);
}

void MetadataWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // Metadata Editor = #0EA5A4 teal -> #2563EB blue
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#0EA5A4"), QColor("#2563EB"));
    setStyleSheet(buildToolScreenQss("MetadataToolScreen", t));
    m_header->applyTokens(t);
    m_previewBar->applyTokens(t);

    const QString borderCss = t.isDark ? "rgba(255,255,255,0.10)" : t.border.name();
    const QString statQss = QString(
        "QFrame#MetaStatCard { background: %1; border: 1px solid %2; border-radius: 12px; }"
        "QLabel#MetaStatVal { color: %3; font-size: 13.5px; font-weight: 700; background: transparent; }"
        "QLabel#MetaStatCap { color: %4; font-size: 11px; background: transparent; }"
    ).arg(t.inputBg.name(), borderCss, t.textPrimary.name(), t.textSecondary.name());
    for (QFrame* card : m_statCards) {
        if (card) card->setStyleSheet(statQss);
    }

    if (m_preview) {
        m_preview->textColor = t.textSecondary;
        m_preview->update();
    }
}

void MetadataWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void MetadataWidget::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            loadSourcePdf(u.toLocalFile());
            return;
        }
    }
}

void MetadataWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updatePreviewSize();
}

void MetadataWidget::updatePreviewSize() {
    if (!m_previewScroll || !m_preview) return;
    const QSize vp = m_previewScroll->viewport()->size();
    if (vp.width() > 20 && vp.height() > 20) {
        m_preview->baseViewportSize = vp;
        m_preview->resize(m_preview->computeTargetSize());
    }
}

void MetadataWidget::setPreviewZoom(int percent) {
    const int clamped = std::clamp(percent, 50, 200);
    if (clamped == m_previewZoom) return;
    m_previewZoom = clamped;
    if (m_previewBar) m_previewBar->setZoomPercent(m_previewZoom);
    if (m_preview) {
        m_preview->zoomPercent = m_previewZoom;
        updatePreviewSize();
        m_preview->update();
    }
}

bool MetadataWidget::eventFilter(QObject* watched, QEvent* event) {
    if (m_previewScroll) {
        if (watched == m_previewScroll->viewport() && event->type() == QEvent::Wheel) {
            auto* we = static_cast<QWheelEvent*>(event);
            if (we->modifiers() & Qt::ControlModifier) {
                const int delta = we->angleDelta().y();
                if (delta != 0) {
                    setPreviewZoom(m_previewZoom + (delta > 0 ? 15 : -15));
                }
                return true;
            }
        }
        if ((watched == m_previewScroll || watched == m_previewScroll->viewport())
            && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)
            && m_pageCount > 1) {
            auto* ke = static_cast<QKeyEvent*>(event);
            if (ke->key() == Qt::Key_Left || ke->key() == Qt::Key_PageUp) {
                if (event->type() == QEvent::ShortcutOverride) {
                    event->accept();
                } else if (m_previewPage > 0) {
                    renderPreviewPage(m_previewPage - 1);
                }
                return true;
            }
            if (ke->key() == Qt::Key_Right || ke->key() == Qt::Key_PageDown) {
                if (event->type() == QEvent::ShortcutOverride) {
                    event->accept();
                } else if (m_previewPage + 1 < m_pageCount) {
                    renderPreviewPage(m_previewPage + 1);
                }
                return true;
            }
        }
        if (watched == m_previewScroll->viewport() && event->type() == QEvent::MouseButtonPress) {
            m_previewScroll->setFocus(Qt::MouseFocusReason);
        }
    }
    return QWidget::eventFilter(watched, event);
}

void MetadataWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
}

void MetadataWidget::renderPreviewPage(int pageIndex) {
    if (m_sourcePath.isEmpty() || pageIndex < 0 || pageIndex >= m_pageCount) return;
    m_previewPage = pageIndex;
    m_previewBar->setPageState(pageIndex + 1, m_pageCount);

    const QString path = m_sourcePath;
    (void)QtConcurrent::run([this, path, pageIndex]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, pageIndex, 1.0, ReadingMode::Light);
        engine->closeDocument(id);
        if (imgRes.isOk()) {
            QImage img = std::move(imgRes).value();
            QMetaObject::invokeMethod(this, [this, path, pageIndex, img = std::move(img)]() {
                if (m_sourcePath != path || m_previewPage != pageIndex) return;
                m_preview->image = img;
                updatePreviewSize();
                m_preview->update();
            }, Qt::QueuedConnection);
        }
    });
}

void MetadataWidget::loadSourcePdf(const QString& rawPath) {
    if (rawPath.isEmpty()) return;
    const QString path = m_resolvePdfFn ? m_resolvePdfFn(rawPath) : rawPath;
    if (path.isEmpty()) return;
    const auto res = PdfMetadataAndStampEngine::readMetadata(path);
    if (res.isErr()) {
        emit notifyRequested(QString("Could not read PDF metadata: %1").arg(res.error().message), 3);
        return;
    }

    const auto& m = res.value();
    m_sourcePath = path;
    m_pageCount = m.pageCount;
    m_header->setFileChip(QString("%1 · %2 page%3")
                              .arg(QFileInfo(path).fileName())
                              .arg(m.pageCount)
                              .arg(m.pageCount == 1 ? "" : "s"));

    m_statPagesVal->setText(QString::number(m.pageCount));
    m_statVersionVal->setText(m.pdfVersion.isEmpty() ? "—" : m.pdfVersion);
    m_statSizeVal->setText(formatBytes(m.fileSizeBytes));

    m_titleEdit->setText(m.title);
    m_authorEdit->setText(m.author);
    m_subjectEdit->setText(m.subject);
    m_keywordsEdit->setText(m.keywords);
    m_creatorEdit->setText(m.creator);
    m_producerEdit->setText(m.producer);

    if (m_previewScroll) m_previewScroll->setFocus(Qt::OtherFocusReason);
    renderPreviewPage(0);
}

void MetadataWidget::saveInPlace() {
    if (m_sourcePath.isEmpty()) {
        emit notifyRequested("Open a PDF first.", 2);
        return;
    }
    const QString fileName = QFileInfo(m_sourcePath).fileName();
    const bool isOpen = m_isFileOpenFn && m_isFileOpenFn(m_sourcePath);
    const QString prompt = isOpen
        ? QString("Save updated metadata directly to:\n\n%1\n\nIt is currently open in PDF Reader — saving will close that tab, replace the file, and reopen it.").arg(fileName)
        : QString("Save updated metadata directly to:\n\n%1\n\nThis will overwrite the original PDF metadata on disk.").arg(fileName);
    const auto ans = QMessageBox::warning(
        this, "Confirm Save In Place", prompt, QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel);
    if (ans != QMessageBox::Save) return;
    if (isOpen && m_closeOpenFileFn) {
        m_closeOpenFileFn(m_sourcePath);
    }
    runWrite(m_sourcePath, true);
}

void MetadataWidget::saveAsNew() {
    if (m_sourcePath.isEmpty()) {
        emit notifyRequested("Open a PDF first.", 2);
        return;
    }
    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    QString outPath = QFileDialog::getSaveFileName(
        this, "Save PDF With Metadata As", m_settings->defaultOutputFolder() + "/" + base + "_metadata.pdf", "PDF Files (*.pdf)");
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

    if (m_isFileOpenFn && m_isFileOpenFn(outPath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                .arg(QFileInfo(outPath).fileName()),
            2);
        return;
    }
    runWrite(outPath, false);
}

void MetadataWidget::runWrite(const QString& outPath, bool allowInPlace) {
    PdfDocumentInfoData meta;
    meta.title = m_titleEdit->text();
    meta.author = m_authorEdit->text();
    meta.subject = m_subjectEdit->text();
    meta.keywords = m_keywordsEdit->text();
    meta.creator = m_creatorEdit->text();
    meta.producer = m_producerEdit->text();

    m_progressBar->show();
    m_saveInPlaceBtn->setEnabled(false);
    m_saveAsBtn->setEnabled(false);
    const QString src = m_sourcePath;

    (void)QtConcurrent::run([this, src, outPath, meta, allowInPlace]() {
        const auto res = PdfMetadataAndStampEngine::writeMetadata(src, outPath, meta, allowInPlace);
        QMetaObject::invokeMethod(this, [this, res, outPath, allowInPlace]() {
            m_progressBar->hide();
            m_saveInPlaceBtn->setEnabled(true);
            m_saveAsBtn->setEnabled(true);
            if (res.isErr()) {
                emit notifyRequested(QString("Could not save metadata: %1").arg(res.error().message), 3);
                return;
            }
            if (allowInPlace) {
                const QString finalPath = m_saveBackFn ? m_saveBackFn(outPath) : outPath;
                if (finalPath.isEmpty()) {
                    return;
                }
                emit notifyRequested(
                    QString("Saved metadata to %1").arg(QFileInfo(finalPath).fileName()), 1);
                loadSourcePdf(outPath);
                emit openGeneratedPdfRequested(finalPath);
                return;
            }
            emit notifyRequested(
                QString("Saved metadata to %1").arg(QFileInfo(outPath).fileName()), 1);
            emit openGeneratedPdfRequested(outPath);
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
