#include "modules/metadata/MetadataWidget.hpp"
#include "engines/pdf/PdfMetadataAndStampEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QPixmap>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

namespace {
QString formatBytes(qint64 bytes) {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QString("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}
} // namespace

MetadataWidget::MetadataWidget(DocumentManager* docManager,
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

    auto* title = new QLabel("Metadata Editor", header);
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
    auto* cl = new QVBoxLayout(scrollContent);
    cl->setContentsMargins(24, 22, 24, 22);
    cl->setSpacing(14);

    m_fileLabel = new QLabel("No PDF selected — click \"Choose PDF\" or drop a PDF here.", scrollContent);
    m_fileLabel->setObjectName("SectionTitle");
    m_fileLabel->setWordWrap(true);
    cl->addWidget(m_fileLabel);

    m_statsLabel = new QLabel(scrollContent);
    m_statsLabel->setObjectName("SecondaryText");
    m_statsLabel->setStyleSheet("font-size: 12.5px;");
    m_statsLabel->hide();
    cl->addWidget(m_statsLabel);

    auto* form = new QFormLayout();
    form->setContentsMargins(0, 6, 0, 4);
    form->setSpacing(12);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_titleEdit = new QLineEdit(scrollContent);
    m_authorEdit = new QLineEdit(scrollContent);
    m_subjectEdit = new QLineEdit(scrollContent);
    m_keywordsEdit = new QLineEdit(scrollContent);
    m_creatorEdit = new QLineEdit(scrollContent);
    m_producerEdit = new QLineEdit(scrollContent);

    m_titleEdit->setPlaceholderText("Document title");
    m_authorEdit->setPlaceholderText("Author name");
    m_subjectEdit->setPlaceholderText("Subject / description");
    m_keywordsEdit->setPlaceholderText("Comma-separated keywords");
    m_creatorEdit->setPlaceholderText("Creator application");
    m_producerEdit->setPlaceholderText("PDF producer");

    form->addRow("Title:", m_titleEdit);
    form->addRow("Author:", m_authorEdit);
    form->addRow("Subject:", m_subjectEdit);
    form->addRow("Keywords:", m_keywordsEdit);
    form->addRow("Creator:", m_creatorEdit);
    form->addRow("Producer:", m_producerEdit);
    cl->addLayout(form);

    cl->addStretch(1);

    m_progressBar = new QProgressBar(scrollContent);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    cl->addWidget(m_progressBar);

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(10);

    m_clearBtn = new QPushButton("Clear Fields", scrollContent);
    m_clearBtn->setObjectName("ToolbarChip");
    m_clearBtn->setMinimumHeight(38);
    m_clearBtn->setCursor(Qt::PointingHandCursor);

    m_saveInPlaceBtn = new QPushButton("Save", scrollContent);
    m_saveInPlaceBtn->setObjectName("SecondaryButton");
    m_saveInPlaceBtn->setMinimumHeight(38);
    m_saveInPlaceBtn->setToolTip("Save metadata directly to the original file (asks confirmation)");
    m_saveInPlaceBtn->setCursor(Qt::PointingHandCursor);

    m_saveAsBtn = new QPushButton("Save As…", scrollContent);
    m_saveAsBtn->setObjectName("PrimaryButton");
    m_saveAsBtn->setMinimumHeight(38);
    m_saveAsBtn->setCursor(Qt::PointingHandCursor);

    btnRow->addWidget(m_clearBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(m_saveInPlaceBtn);
    btnRow->addWidget(m_saveAsBtn);
    cl->addLayout(btnRow);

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
    auto* pt = new QLabel("First Page Preview", prevCard);
    pt->setObjectName("SectionTitle");
    m_previewLabel = new QLabel("Select a PDF to preview.", prevCard);
    m_previewLabel->setObjectName("SecondaryText");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    pl->addWidget(pt);
    pl->addWidget(m_previewLabel, 1);
    body->addWidget(prevCard);

    root->addLayout(body, 1);

    connect(m_backBtn, &QPushButton::clicked, this, &MetadataWidget::backRequested);
    connect(m_chooseBtn, &QPushButton::clicked, this, &MetadataWidget::chooseSourcePdf);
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
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_chooseBtn->setIcon(Icons::get(IconId::FolderOpen, p.accentText, 15));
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

void MetadataWidget::chooseSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Select PDF", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadSourcePdf(path);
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
    m_fileLabel->setText(QFileInfo(path).fileName());
    m_statsLabel->setText(QString("%1 page%2  ·  PDF %3  ·  %4")
                              .arg(m.pageCount)
                              .arg(m.pageCount == 1 ? "" : "s")
                              .arg(m.pdfVersion.isEmpty() ? "—" : m.pdfVersion)
                              .arg(formatBytes(m.fileSizeBytes)));
    m_statsLabel->show();

    m_titleEdit->setText(m.title);
    m_authorEdit->setText(m.author);
    m_subjectEdit->setText(m.subject);
    m_keywordsEdit->setText(m.keywords);
    m_creatorEdit->setText(m.creator);
    m_producerEdit->setText(m.producer);
    m_previewLabel->setText("Loading preview…");

    (void)QtConcurrent::run([this, path]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        auto imgRes = engine->renderPage(id, 0, 0.45, ReadingMode::Light);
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
