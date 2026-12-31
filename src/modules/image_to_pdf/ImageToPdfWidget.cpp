#include "modules/image_to_pdf/ImageToPdfWidget.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QColorDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QImageReader>
#include <QMetaObject>
#include <QMimeData>
#include <QPainter>
#include <QPixmap>
#include <QResizeEvent>
#include <QScrollArea>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

namespace pdfstudio {

namespace {

/**
 * Custom anti-aliased slider with a perfectly round thumb at every DPI.
 * Avoids Qt QSS sub-control clipping that makes QSlider handles look square.
 */
class RoundSlider : public QSlider {
public:
    explicit RoundSlider(Qt::Orientation orientation, QWidget* parent = nullptr)
        : QSlider(orientation, parent) {
        setMinimumHeight(24);
        setCursor(Qt::PointingHandCursor);
    }

    QColor trackColor = QColor("#2E323C");
    QColor fillColor = QColor("#4C8DFF");
    QColor thumbBorder = QColor("#1D1F24");

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        constexpr qreal kTrackH = 5.0;
        constexpr qreal kRadius = 7.5;
        const qreal cy = height() * 0.5;
        const qreal left = kRadius + 2.0;
        const qreal right = width() - kRadius - 2.0;
        const qreal span = std::max<qreal>(1.0, right - left);

        const qreal t = (maximum() > minimum())
            ? static_cast<qreal>(value() - minimum()) / static_cast<qreal>(maximum() - minimum())
            : 0.0;
        const qreal thumbX = left + t * span;

        // Track background
        p.setPen(Qt::NoPen);
        p.setBrush(trackColor);
        p.drawRoundedRect(QRectF(left, cy - kTrackH * 0.5, span, kTrackH), kTrackH * 0.5, kTrackH * 0.5);

        // Filled active portion
        p.setBrush(fillColor);
        p.drawRoundedRect(QRectF(left, cy - kTrackH * 0.5, std::max<qreal>(0.0, thumbX - left), kTrackH),
                          kTrackH * 0.5, kTrackH * 0.5);

        // Crisp round thumb
        p.setPen(QPen(thumbBorder, 2.0));
        p.setBrush(fillColor);
        p.drawEllipse(QPointF(thumbX, cy), kRadius, kRadius);
    }
};

constexpr int kRolePath = Qt::UserRole;
constexpr int kRoleRotation = Qt::UserRole + 1;
constexpr int kRoleWidth = Qt::UserRole + 2;
constexpr int kRoleHeight = Qt::UserRole + 3;
constexpr int kRoleFormat = Qt::UserRole + 4;
constexpr int kRoleFileSize = Qt::UserRole + 5;

QString formatSize(qint64 bytes) {
    if (bytes < 1024) return QString("%1 B").arg(bytes);
    if (bytes < 1024 * 1024) return QString("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QString("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 2));
}

QImage rotateImageFast(const QImage& base, int degrees) {
    const int norm = ((degrees % 360) + 360) % 360;
    if (norm == 0 || base.isNull()) {
        return base;
    }
    QTransform tr;
    tr.rotate(norm);
    return base.transformed(tr, Qt::SmoothTransformation);
}

QString elidedFileName(const QString& name, int maxChars = 24) {
    if (name.size() <= maxChars) return name;
    const int keepHead = maxChars - 10;
    return name.left(keepHead) + "…" + name.right(8);
}
} // namespace

ImageToPdfWidget::ImageToPdfWidget(SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_settings(settings) {
    setObjectName("ImageToPdfScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Top shared header bar
    m_header = new ToolHeaderBar("Image to PDF", IconId::Image, "", this);

    auto makeHeaderIconBtn = [&](const QString& tip) {
        auto* b = new QPushButton(m_header);
        b->setObjectName("ImgHeaderIconBtn");
        b->setFixedSize(36, 36);
        b->setIconSize(QSize(16, 16));
        b->setToolTip(tip);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    m_undoBtn = makeHeaderIconBtn("Undo (Ctrl+Z)");
    m_undoBtn->setEnabled(false);
    m_redoBtn = makeHeaderIconBtn("Redo (Ctrl+Y)");
    m_redoBtn->setEnabled(false);
    m_rotLeftBtn = makeHeaderIconBtn("Rotate left 90°");
    m_rotRightBtn = makeHeaderIconBtn("Rotate right 90°");
    m_removeBtn = makeHeaderIconBtn("Remove selected image");

    m_clearBtn = new QPushButton("Clear", m_header);
    m_clearBtn->setObjectName("ToolGhostBtn");
    m_clearBtn->setCursor(Qt::PointingHandCursor);

    m_addBtn = new QPushButton("  Add images", m_header);
    m_addBtn->setObjectName("ToolPrimaryBtn");
    m_addBtn->setMinimumHeight(36);
    m_addBtn->setMaximumHeight(36);
    m_addBtn->setIconSize(QSize(15, 15));
    m_addBtn->setCursor(Qt::PointingHandCursor);

    m_header->addRightWidget(m_undoBtn);
    m_header->addRightWidget(m_redoBtn);
    m_header->addRightWidget(m_rotLeftBtn);
    m_header->addRightWidget(m_rotRightBtn);
    m_header->addRightWidget(m_removeBtn);
    m_header->addRightWidget(m_clearBtn);
    m_header->addRightWidget(m_addBtn);
    root->addWidget(m_header);

    // Body: Left thumbnail queue | Center live preview | Right glass settings panel
    auto* body = new QHBoxLayout();
    body->setContentsMargins(20, 12, 20, 20);
    body->setSpacing(18);

    m_queuePanel = new QFrame(this);
    m_queuePanel->setObjectName("ToolGlassPanel");
    m_queuePanel->setFixedWidth(240);
    m_queuePanel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    auto* leftCol = new QVBoxLayout(m_queuePanel);
    leftCol->setContentsMargins(12, 14, 12, 12);
    leftCol->setSpacing(8);

    auto* queueHint = new QLabel("Drag to reorder pages", m_queuePanel);
    queueHint->setObjectName("ToolFieldLabel");
    leftCol->addWidget(queueHint);

    m_list = new QListWidget(m_queuePanel);
    m_list->setObjectName("ImgQueueList");
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setIconSize(QSize(56, 56));
    m_list->setSpacing(4);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setTextElideMode(Qt::ElideMiddle);
    m_list->setDragEnabled(true);
    m_list->setAcceptDrops(true);
    m_list->setDropIndicatorShown(true);
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    leftCol->addWidget(m_list, 1);
    body->addWidget(m_queuePanel);

    // Center: live preview column
    auto* prevCol = new QVBoxLayout();
    prevCol->setSpacing(10);

    m_previewLabel = new QLabel("Add JPG, PNG, BMP, TIFF, or WEBP images to preview them here.", this);
    m_previewLabel->setObjectName("ToolFieldLabel");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setMinimumSize(140, 140);
    m_previewLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);

    m_metaLabel = new QLabel("", this);
    m_metaLabel->setObjectName("ToolFieldLabel");
    m_metaLabel->setAlignment(Qt::AlignCenter);
    m_metaLabel->setWordWrap(true);

    prevCol->addWidget(m_previewLabel, 1);
    prevCol->addWidget(m_metaLabel);
    body->addLayout(prevCol, 1);

    // Right: scrollable PDF settings glass panel (fixed width prevents shake)
    m_settingsPanel = new QFrame(this);
    m_settingsPanel->setObjectName("ToolGlassPanel");
    m_settingsPanel->setFixedWidth(308);
    m_settingsPanel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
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
    auto* cfgRoot = new QVBoxLayout(inner);
    cfgRoot->setContentsMargins(18, 18, 18, 12);
    cfgRoot->setSpacing(10);

    auto addFieldLabel = [](QVBoxLayout* lay, const QString& txt, QWidget* parent) {
        auto* l = new QLabel(txt, parent);
        l->setObjectName("ToolFieldLabel");
        lay->addWidget(l);
        return l;
    };

    addFieldLabel(cfgRoot, "Page size", inner);
    m_pageSizeCombo = new QComboBox(inner);
    m_pageSizeCombo->setObjectName("ToolInput");
    m_pageSizeCombo->addItems({"A4 (210×297 mm)", "A3 (297×420 mm)", "Letter (8.5×11 in)", "Legal (8.5×14 in)", "Original size"});
    cfgRoot->addWidget(m_pageSizeCombo);

    addFieldLabel(cfgRoot, "Orientation", inner);
    m_orientCombo = new QComboBox(inner);
    m_orientCombo->setObjectName("ToolInput");
    m_orientCombo->addItems({"Auto", "Portrait", "Landscape"});
    cfgRoot->addWidget(m_orientCombo);

    addFieldLabel(cfgRoot, "Scaling", inner);
    m_fitCombo = new QComboBox(inner);
    m_fitCombo->setObjectName("ToolInput");
    m_fitCombo->addItems({"Fit to page", "Fill page", "Stretch"});
    cfgRoot->addWidget(m_fitCombo);

    addFieldLabel(cfgRoot, "Margin", inner);
    m_marginSpin = new QDoubleSpinBox(inner);
    m_marginSpin->setObjectName("ToolInput");
    m_marginSpin->setRange(0.0, 60.0);
    m_marginSpin->setSingleStep(2.0);
    m_marginSpin->setDecimals(1);
    m_marginSpin->setValue(10.0);
    m_marginSpin->setSuffix(" mm");
    cfgRoot->addWidget(m_marginSpin);

    m_qualitySlider = new ToolValueSlider("JPEG quality", 30, 100, 88, "%", inner);
    cfgRoot->addWidget(m_qualitySlider);

    addFieldLabel(cfgRoot, "Background", inner);
    m_bgColorBtn = new QPushButton("White (#FFFFFF)", inner);
    m_bgColorBtn->setObjectName("ToolGhostBtn");
    m_bgColorBtn->setCursor(Qt::PointingHandCursor);
    cfgRoot->addWidget(m_bgColorBtn);

    m_onePerPageCheck = new QCheckBox("One image per PDF page", inner);
    m_onePerPageCheck->setChecked(true);
    cfgRoot->addWidget(m_onePerPageCheck);

    cfgRoot->addStretch(1);
    scroll->setWidget(inner);
    spOuter->addWidget(scroll, 1);

    // Pinned footer
    auto* footer = new QWidget(m_settingsPanel);
    footer->setObjectName("ToolScrollInner");
    auto* fl = new QVBoxLayout(footer);
    fl->setContentsMargins(18, 10, 18, 18);
    fl->setSpacing(8);

    m_progressBar = new QProgressBar(footer);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->hide();
    fl->addWidget(m_progressBar);

    m_convertBtn = new QPushButton("Convert to PDF", footer);
    m_convertBtn->setObjectName("ToolPrimaryBtn");
    m_convertBtn->setCursor(Qt::PointingHandCursor);
    fl->addWidget(m_convertBtn);

    m_cancelBtn = new QPushButton("Cancel", footer);
    m_cancelBtn->setObjectName("ToolGhostBtn");
    m_cancelBtn->hide();
    fl->addWidget(m_cancelBtn);

    spOuter->addWidget(footer);
    body->addWidget(m_settingsPanel);
    root->addLayout(body, 1);

    connect(m_header, &ToolHeaderBar::backClicked, this, &ImageToPdfWidget::backRequested);
    connect(m_addBtn, &QPushButton::clicked, this, &ImageToPdfWidget::promptAddImages);
    connect(m_undoBtn, &QPushButton::clicked, this, &ImageToPdfWidget::undo);
    connect(m_redoBtn, &QPushButton::clicked, this, &ImageToPdfWidget::redo);
    connect(m_rotLeftBtn, &QPushButton::clicked, this, [this] { rotateSelected(-90); });
    connect(m_rotRightBtn, &QPushButton::clicked, this, [this] { rotateSelected(90); });
    connect(m_removeBtn, &QPushButton::clicked, this, &ImageToPdfWidget::removeSelected);
    connect(m_clearBtn, &QPushButton::clicked, this, [this] {
        if (m_list->count() == 0) return;
        const auto before = captureState();
        m_list->clear();
        m_header->setFileChip({});
        commitStateChange(before);
        updatePreview();
    });
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this, [this] {
        m_undoStack.push(m_lastState);
        m_lastState = captureState();
        updateUndoRedoButtons();
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this] { updatePreview(); });
    connect(m_pageSizeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        const bool isOrig = (static_cast<PageSizePreset>(idx) == PageSizePreset::Original);
        m_orientCombo->setEnabled(!isOrig);
        m_marginSpin->setEnabled(!isOrig);
    });
    connect(m_bgColorBtn, &QPushButton::clicked, this, [this] {
        const QColor chosen = QColorDialog::getColor(m_bgColor, this, "Page Background Color");
        if (chosen.isValid()) {
            m_bgColor = chosen;
            updateBgSwatch();
        }
    });
    connect(m_convertBtn, &QPushButton::clicked, this, &ImageToPdfWidget::startConversion);
    connect(m_cancelBtn, &QPushButton::clicked, this, [this] {
        if (m_cancelFlag) {
            m_cancelFlag->store(true);
        }
    });

    updateBgSwatch();
    applyTheme(m_settings->theme());
}

ImageToPdfWidget::~ImageToPdfWidget() {
    if (m_cancelFlag) {
        m_cancelFlag->store(true);
    }
}

void ImageToPdfWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void ImageToPdfWidget::promptAddImages() {
    const QStringList files = QFileDialog::getOpenFileNames(
        this,
        "Select Images",
        {},
        "Images (*.jpg *.jpeg *.png *.bmp *.tif *.tiff *.webp);;All Files (*.*)");
    addImageFiles(files);
}

void ImageToPdfWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // Image to PDF = #EC4899 pink -> #9333EA purple
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#EC4899"), QColor("#9333EA"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.12)" : t.border.name();
    setStyleSheet(buildToolScreenQss("ImageToPdfScreen", t) + QString(
        "QPushButton#ImgHeaderIconBtn {"
        "  background: %1; border: 1px solid %2; border-radius: 10px; padding: 0px;"
        "  min-width: 36px; max-width: 36px; min-height: 36px; max-height: 36px;"
        "}"
        "QPushButton#ImgHeaderIconBtn:hover { border-color: %3; background: %4; }"
        "QListWidget#ImgQueueList { background: transparent; border: none; outline: none; }"
        "QListWidget#ImgQueueList::item { border-radius: 10px; padding: 6px; border: 1.5px solid transparent; color: %5; }"
        "QListWidget#ImgQueueList::item:hover { background: rgba(236, 72, 153, 0.10); border-color: rgba(236, 72, 153, 0.35); }"
        "QListWidget#ImgQueueList::item:selected { background: rgba(236, 72, 153, 0.18); border-color: %3; color: %6; }"
    ).arg(t.panel.name(), borderCss, t.accent.name(), t.panelHover.name(),
          t.textSecondary.name(), t.textPrimary.name()));

    m_header->applyTokens(t);
    m_qualitySlider->applyTokens(t);
    m_addBtn->setIcon(Icons::get(IconId::Plus, Qt::white, 15));
    m_undoBtn->setIcon(Icons::get(IconId::Undo, t.textPrimary, 16));
    m_redoBtn->setIcon(Icons::get(IconId::Redo, t.textPrimary, 16));
    m_rotLeftBtn->setIcon(Icons::get(IconId::RotateCcw, t.textPrimary, 16));
    m_rotRightBtn->setIcon(Icons::get(IconId::RotateCw, t.textPrimary, 16));
    m_removeBtn->setIcon(Icons::get(IconId::Trash, QColor("#F87171"), 16));
}

bool ImageToPdfWidget::isSupportedImageFile(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    return ext == "jpg" || ext == "jpeg" || ext == "png" ||
           ext == "bmp" || ext == "tif" || ext == "tiff" || ext == "webp";
}

void ImageToPdfWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile() && isSupportedImageFile(url.toLocalFile())) {
            event->acceptProposedAction();
            return;
        }
    }
}

void ImageToPdfWidget::dropEvent(QDropEvent* event) {
    QStringList files;
    for (const QUrl& url : event->mimeData()->urls()) {
        if (url.isLocalFile() && isSupportedImageFile(url.toLocalFile())) {
            files.append(url.toLocalFile());
        }
    }
    if (!files.isEmpty()) addImageFiles(files);
}

void ImageToPdfWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updatePreview();
}

void ImageToPdfWidget::cacheImage(const QString& path) {
    if (m_imageCache.contains(path)) {
        return;
    }
    // Read once scaled to <= 1400 px so rotation & previewing stay instantaneous even for 4K/15MB PNGs
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QSize origSize = reader.size();
    if (origSize.isValid() && (origSize.width() > 1400 || origSize.height() > 1400)) {
        reader.setScaledSize(origSize.scaled(1400, 1400, Qt::KeepAspectRatio));
    }
    QImage previewImg = reader.read();
    if (!previewImg.isNull()) {
        CachedImage entry;
        entry.previewBase = previewImg;
        entry.thumbBase = previewImg.scaled(120, 120, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        m_imageCache.insert(path, std::move(entry));
    }
}

ImageToPdfWidget::ImageListSnapshot ImageToPdfWidget::captureState() const {
    ImageListSnapshot snap;
    snap.reserve(m_list->count());
    for (int i = 0; i < m_list->count(); ++i) {
        auto* it = m_list->item(i);
        snap.append(ImageEntryState{
            it->data(kRolePath).toString(),
            it->data(kRoleRotation).toInt(),
            it->data(kRoleWidth).toInt(),
            it->data(kRoleHeight).toInt(),
            it->data(kRoleFormat).toString(),
            it->data(kRoleFileSize).toLongLong()
        });
    }
    return snap;
}

void ImageToPdfWidget::commitStateChange(const ImageListSnapshot& before) {
    m_undoStack.push(before);
    m_lastState = captureState();
    updateUndoRedoButtons();
}

void ImageToPdfWidget::updateUndoRedoButtons() {
    if (m_undoBtn) m_undoBtn->setEnabled(m_undoStack.canUndo());
    if (m_redoBtn) m_redoBtn->setEnabled(m_undoStack.canRedo());
}

void ImageToPdfWidget::restoreState(const ImageListSnapshot& state) {
    m_list->clear();
    for (const auto& e : state) {
        cacheImage(e.path);
        const QFileInfo fi(e.path);
        const QString label = QString("%1\n%2×%3 · %4")
                                  .arg(elidedFileName(fi.fileName()))
                                  .arg(e.width)
                                  .arg(e.height)
                                  .arg(formatSize(e.fileSize));
        QIcon icon;
        if (m_imageCache.contains(e.path)) {
            icon = QIcon(QPixmap::fromImage(rotateImageFast(m_imageCache[e.path].thumbBase, e.rotation)));
        }
        auto* item = new QListWidgetItem(icon, label);
        item->setData(kRolePath, e.path);
        item->setData(kRoleRotation, e.rotation);
        item->setData(kRoleWidth, e.width);
        item->setData(kRoleHeight, e.height);
        item->setData(kRoleFormat, e.format);
        item->setData(kRoleFileSize, e.fileSize);
        item->setToolTip(e.path);
        m_list->addItem(item);
    }
    m_lastState = captureState();
    m_header->setFileChip(m_list->count() > 0
        ? QString("%1 image%2").arg(m_list->count()).arg(m_list->count() == 1 ? "" : "s")
        : QString());
    if (m_list->count() > 0) m_list->setCurrentRow(0);
    updateUndoRedoButtons();
    updatePreview();
}

void ImageToPdfWidget::undo() {
    if (auto prev = m_undoStack.undo(captureState()); prev.has_value()) {
        restoreState(*prev);
    }
}

void ImageToPdfWidget::redo() {
    if (auto next = m_undoStack.redo(captureState()); next.has_value()) {
        restoreState(*next);
    }
}

void ImageToPdfWidget::addImageFiles(const QStringList& paths) {
    if (paths.isEmpty()) return;
    const auto before = captureState();
    int added = 0;
    int skipped = 0;
    for (const QString& p : paths) {
        const ImageMetadata meta = ImageToPdfWriter::inspectImage(p);
        if (!meta.valid) {
            ++skipped;
            continue;
        }
        cacheImage(p);
        const QFileInfo fi(p);
        const QString label = QString("%1\n%2×%3 · %4")
                                  .arg(elidedFileName(fi.fileName()))
                                  .arg(meta.pixelSize.width())
                                  .arg(meta.pixelSize.height())
                                  .arg(formatSize(meta.fileSizeBytes));
        QIcon icon;
        if (m_imageCache.contains(p)) {
            icon = QIcon(QPixmap::fromImage(m_imageCache[p].thumbBase));
        }
        auto* item = new QListWidgetItem(icon, label);
        item->setData(kRolePath, p);
        item->setData(kRoleRotation, 0);
        item->setData(kRoleWidth, meta.pixelSize.width());
        item->setData(kRoleHeight, meta.pixelSize.height());
        item->setData(kRoleFormat, meta.format);
        item->setData(kRoleFileSize, meta.fileSizeBytes);
        item->setToolTip(p);
        m_list->addItem(item);
        ++added;
    }
    if (added > 0) {
        commitStateChange(before);
    }
    if (skipped > 0) {
        emit notifyRequested(QString("Skipped %1 unsupported or unreadable image(s).").arg(skipped), 2);
    }
    m_header->setFileChip(m_list->count() > 0
        ? QString("%1 image%2").arg(m_list->count()).arg(m_list->count() == 1 ? "" : "s")
        : QString());
    if (m_list->count() > 0 && m_list->currentRow() < 0) {
        m_list->setCurrentRow(0);
    }
    updatePreview();
}

void ImageToPdfWidget::rotateSelected(int deltaDegrees) {
    auto* item = m_list->currentItem();
    if (!item) return;
    const auto before = captureState();
    const QString path = item->data(kRolePath).toString();
    const int rot = (item->data(kRoleRotation).toInt() + deltaDegrees + 360) % 360;
    item->setData(kRoleRotation, rot);

    // Zero-lag in-memory rotation using cached base thumbnail
    if (m_imageCache.contains(path)) {
        item->setIcon(QIcon(QPixmap::fromImage(rotateImageFast(m_imageCache[path].thumbBase, rot))));
    }
    commitStateChange(before);
    updatePreview();
}

void ImageToPdfWidget::removeSelected() {
    const int row = m_list->currentRow();
    if (row < 0) return;
    const auto before = captureState();
    delete m_list->takeItem(row);
    commitStateChange(before);
    m_header->setFileChip(m_list->count() > 0
        ? QString("%1 image%2").arg(m_list->count()).arg(m_list->count() == 1 ? "" : "s")
        : QString());
    updatePreview();
}

void ImageToPdfWidget::updatePreview() {
    auto* item = m_list->currentItem();
    if (!item) {
        m_previewLabel->setPixmap(QPixmap());
        m_previewLabel->setText("Add JPG, PNG, BMP, TIFF, or WEBP images to preview them here.");
        m_metaLabel->clear();
        return;
    }

    const QString path = item->data(kRolePath).toString();
    const int rot = item->data(kRoleRotation).toInt();
    if (!m_imageCache.contains(path)) {
        cacheImage(path);
    }
    if (!m_imageCache.contains(path)) {
        m_previewLabel->setPixmap(QPixmap());
        m_previewLabel->setText("Could not load preview.");
        return;
    }

    const QImage rotated = rotateImageFast(m_imageCache[path].previewBase, rot);
    const QSize target = (m_previewLabel->size() - QSize(12, 12)).expandedTo(QSize(180, 180));
    m_previewLabel->setText({});
    m_previewLabel->setPixmap(QPixmap::fromImage(rotated).scaled(
        target, Qt::KeepAspectRatio, Qt::SmoothTransformation));

    int origW = item->data(kRoleWidth).toInt();
    int origH = item->data(kRoleHeight).toInt();
    if (rot == 90 || rot == 270) std::swap(origW, origH);

    m_metaLabel->setText(QString("%1  ·  %2×%3 px  ·  %4  ·  %5  ·  Rotation: %6°")
                             .arg(QFileInfo(path).fileName())
                             .arg(origW)
                             .arg(origH)
                             .arg(item->data(kRoleFormat).toString())
                             .arg(formatSize(item->data(kRoleFileSize).toLongLong()))
                             .arg(rot));
}

void ImageToPdfWidget::updateBgSwatch() {
    m_bgColorBtn->setText(QString("%1 (%2)").arg(
        m_bgColor == Qt::white ? "White" : "Custom", m_bgColor.name().toUpper()));
}

void ImageToPdfWidget::setBusy(bool busy) {
    m_convertBtn->setEnabled(!busy);
    m_addBtn->setEnabled(!busy);
    m_cancelBtn->setVisible(busy);
    m_progressBar->setVisible(busy);
    if (!busy) m_progressBar->setValue(0);
}

void ImageToPdfWidget::startConversion() {
    if (m_list->count() == 0) {
        emit notifyRequested("Add at least one image before converting.", 2);
        return;
    }

    const QString defaultFile = m_settings->defaultOutputFolder() + "/images_converted.pdf";
    QString savePath = QFileDialog::getSaveFileName(
        this, "Save PDF As", defaultFile, "PDF Files (*.pdf)");
    if (savePath.isEmpty()) return;
    if (!savePath.endsWith(".pdf", Qt::CaseInsensitive)) savePath += ".pdf";

    // Friendly early check when file is locked in our own PDF Reader tab
    if (m_isFileOpenFn && m_isFileOpenFn(savePath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or save with a different name.")
                .arg(QFileInfo(savePath).fileName()),
            2);
        return;
    }

    QVector<ImageItemInput> inputs;
    inputs.reserve(m_list->count());
    for (int i = 0; i < m_list->count(); ++i) {
        auto* item = m_list->item(i);
        inputs.append(ImageItemInput{
            item->data(kRolePath).toString(),
            item->data(kRoleRotation).toInt()
        });
    }

    ImageToPdfOptions opts;
    opts.pageSize = static_cast<PageSizePreset>(m_pageSizeCombo->currentIndex());
    opts.orientation = static_cast<PageOrientation>(m_orientCombo->currentIndex());
    opts.fitMode = static_cast<ImageFitMode>(m_fitCombo->currentIndex());
    opts.marginMm = m_marginSpin->value();
    opts.jpegQuality = m_qualitySlider->value();
    opts.backgroundColor = m_bgColor;
    opts.oneImagePerPage = m_onePerPageCheck->isChecked();

    m_cancelFlag = std::make_shared<std::atomic<bool>>(false);
    auto cancel = m_cancelFlag;
    setBusy(true);

    (void)QtConcurrent::run([this, inputs = std::move(inputs), savePath, opts, cancel]() {
        auto res = ImageToPdfWriter::convert(
            inputs,
            savePath,
            opts,
            [this](int cur, int total, const QString& /*name*/) {
                const int pct = total > 0 ? (cur * 100) / total : 0;
                QMetaObject::invokeMethod(this, [this, pct]() {
                    m_progressBar->setValue(pct);
                }, Qt::QueuedConnection);
            },
            cancel.get());

        QMetaObject::invokeMethod(this, [this, res, savePath]() {
            setBusy(false);
            if (res.isOk()) {
                emit notifyRequested(QString("Saved PDF to %1").arg(QFileInfo(savePath).fileName()), 1);
                emit openGeneratedPdfRequested(savePath);
            } else if (res.error().code == "CANCELLED") {
                emit notifyRequested("Image-to-PDF conversion cancelled.", 0);
            } else {
                emit notifyRequested(QString("Conversion failed: %1").arg(res.error().message), 3);
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
