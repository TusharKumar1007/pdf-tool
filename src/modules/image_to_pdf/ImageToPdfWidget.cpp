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
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Top tool header bar
    auto* header = new QWidget(this);
    header->setObjectName("Toolbar");
    header->setFixedHeight(52);
    auto* hl = new QHBoxLayout(header);
    hl->setContentsMargins(12, 6, 16, 6);
    hl->setSpacing(8);

    m_backBtn = new QPushButton("  Tools", header);
    m_backBtn->setObjectName("ToolbarChip");
    m_backBtn->setIconSize(QSize(16, 16));
    m_backBtn->setCursor(Qt::PointingHandCursor);

    auto* title = new QLabel("Image to PDF", header);
    title->setObjectName("SectionTitle");

    m_countLabel = new QLabel("0 images", header);
    m_countLabel->setObjectName("SecondaryText");

    m_addBtn = new QPushButton("  Add Images", header);
    m_addBtn->setObjectName("PrimaryButton");
    m_addBtn->setIconSize(QSize(15, 15));
    m_addBtn->setCursor(Qt::PointingHandCursor);

    m_rotLeftBtn = new QPushButton(header);
    m_rotLeftBtn->setObjectName("IconButton");
    m_rotLeftBtn->setIconSize(QSize(16, 16));
    m_rotLeftBtn->setToolTip("Rotate left 90°");
    m_rotLeftBtn->setCursor(Qt::PointingHandCursor);

    m_undoBtn = new QPushButton(header);
    m_undoBtn->setObjectName("IconButton");
    m_undoBtn->setIconSize(QSize(16, 16));
    m_undoBtn->setToolTip("Undo (Ctrl+Z)");
    m_undoBtn->setEnabled(false);
    m_undoBtn->setCursor(Qt::PointingHandCursor);

    m_redoBtn = new QPushButton(header);
    m_redoBtn->setObjectName("IconButton");
    m_redoBtn->setIconSize(QSize(16, 16));
    m_redoBtn->setToolTip("Redo (Ctrl+Y)");
    m_redoBtn->setEnabled(false);
    m_redoBtn->setCursor(Qt::PointingHandCursor);

    m_rotRightBtn = new QPushButton(header);
    m_rotRightBtn->setObjectName("IconButton");
    m_rotRightBtn->setIconSize(QSize(16, 16));
    m_rotRightBtn->setToolTip("Rotate right 90°");
    m_rotRightBtn->setCursor(Qt::PointingHandCursor);

    m_removeBtn = new QPushButton(header);
    m_removeBtn->setObjectName("IconButton");
    m_removeBtn->setIconSize(QSize(16, 16));
    m_removeBtn->setToolTip("Remove selected image");
    m_removeBtn->setCursor(Qt::PointingHandCursor);

    m_clearBtn = new QPushButton("  Clear", header);
    m_clearBtn->setObjectName("ToolbarChip");
    m_clearBtn->setIconSize(QSize(14, 14));
    m_clearBtn->setCursor(Qt::PointingHandCursor);

    hl->addWidget(m_backBtn);
    hl->addWidget(title);
    hl->addSpacing(8);
    hl->addWidget(m_countLabel);
    hl->addStretch(1);
    hl->addWidget(m_undoBtn);
    hl->addWidget(m_redoBtn);
    hl->addWidget(m_rotLeftBtn);
    hl->addWidget(m_rotRightBtn);
    hl->addWidget(m_removeBtn);
    hl->addWidget(m_clearBtn);
    hl->addSpacing(6);
    hl->addWidget(m_addBtn);
    auto* headerScroll = new QScrollArea(this);
    headerScroll->setWidgetResizable(true);
    headerScroll->setFrameShape(QFrame::NoFrame);
    headerScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    headerScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    headerScroll->setFixedHeight(52);
    headerScroll->setWidget(header);
    root->addWidget(headerScroll);

    // Body: Left thumbnail queue | Center large preview | Right config panel
    auto* body = new QHBoxLayout();
    body->setContentsMargins(16, 16, 16, 16);
    body->setSpacing(14);

    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(8);
    auto* queueHint = new QLabel("Drag to reorder pages (or drop images)", this);
    queueHint->setObjectName("SecondaryText");
    queueHint->setStyleSheet("font-size: 12px;");

    m_list = new QListWidget(this);
    m_list->setObjectName("RecentList");
    m_list->setMinimumWidth(190);
    m_list->setMaximumWidth(266);
    m_list->setIconSize(QSize(56, 56));
    m_list->setSpacing(4);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setTextElideMode(Qt::ElideMiddle);
    m_list->setDragEnabled(true);
    m_list->setAcceptDrops(true);
    m_list->setDropIndicatorShown(true);
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    leftCol->addWidget(queueHint);
    leftCol->addWidget(m_list, 1);
    body->addLayout(leftCol);

    // Center: large preview card
    auto* previewCard = new QFrame(this);
    previewCard->setObjectName("Card");
    auto* prevLayout = new QVBoxLayout(previewCard);
    prevLayout->setContentsMargins(18, 18, 18, 14);
    prevLayout->setSpacing(10);

    m_previewLabel = new QLabel("Add JPG, PNG, BMP, TIFF, or WEBP images to preview them here.", previewCard);
    m_previewLabel->setObjectName("SecondaryText");
    m_previewLabel->setAlignment(Qt::AlignCenter);
    m_previewLabel->setMinimumSize(140, 140);
    m_previewLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);

    m_metaLabel = new QLabel("", previewCard);
    m_metaLabel->setObjectName("SecondaryText");
    m_metaLabel->setAlignment(Qt::AlignCenter);
    m_metaLabel->setWordWrap(true);
    m_metaLabel->setStyleSheet("font-size: 12px;");

    prevLayout->addWidget(m_previewLabel, 1);
    prevLayout->addWidget(m_metaLabel);
    body->addWidget(previewCard, 1);

    // Right: PDF configuration panel
    auto* cfgCard = new QFrame(this);
    cfgCard->setObjectName("Card");
    cfgCard->setMinimumWidth(256);
    cfgCard->setMaximumWidth(316);
    auto* cfgRoot = new QVBoxLayout(cfgCard);
    cfgRoot->setContentsMargins(20, 20, 20, 20);
    cfgRoot->setSpacing(14);

    auto* cfgTitle = new QLabel("PDF Settings", cfgCard);
    cfgTitle->setObjectName("SectionTitle");
    cfgRoot->addWidget(cfgTitle);

    auto* form = new QFormLayout();
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(11);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_pageSizeCombo = new QComboBox(cfgCard);
    m_pageSizeCombo->addItems({"A4 (210×297 mm)", "A3 (297×420 mm)", "Letter (8.5×11 in)", "Legal (8.5×14 in)", "Original size"});
    m_pageSizeCombo->setMinimumWidth(168);
    form->addRow("Page size:", m_pageSizeCombo);

    m_orientCombo = new QComboBox(cfgCard);
    m_orientCombo->addItems({"Auto", "Portrait", "Landscape"});
    form->addRow("Orientation:", m_orientCombo);

    m_fitCombo = new QComboBox(cfgCard);
    m_fitCombo->addItems({"Fit to page", "Fill page", "Stretch"});
    form->addRow("Scaling:", m_fitCombo);

    m_marginSpin = new QDoubleSpinBox(cfgCard);
    m_marginSpin->setRange(0.0, 60.0);
    m_marginSpin->setSingleStep(2.0);
    m_marginSpin->setDecimals(1);
    m_marginSpin->setValue(10.0);
    m_marginSpin->setSuffix(" mm");
    form->addRow("Margin:", m_marginSpin);

    auto* qRow = new QHBoxLayout();
    qRow->setSpacing(8);
    m_qualitySlider = new RoundSlider(Qt::Horizontal, cfgCard);
    m_qualitySlider->setRange(30, 100);
    m_qualitySlider->setValue(88);
    m_qualityLabel = new QLabel("88%", cfgCard);
    m_qualityLabel->setFixedWidth(38);
    m_qualityLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    qRow->addWidget(m_qualitySlider, 1);
    qRow->addWidget(m_qualityLabel);
    form->addRow("Quality:", qRow);

    m_bgColorBtn = new QPushButton("White (#FFFFFF)", cfgCard);
    m_bgColorBtn->setObjectName("SecondaryButton");
    m_bgColorBtn->setCursor(Qt::PointingHandCursor);
    form->addRow("Background:", m_bgColorBtn);
    cfgRoot->addLayout(form);

    m_onePerPageCheck = new QCheckBox("One image per PDF page", cfgCard);
    m_onePerPageCheck->setChecked(true);
    cfgRoot->addWidget(m_onePerPageCheck);

    cfgRoot->addStretch(1);

    m_progressBar = new QProgressBar(cfgCard);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->hide();
    cfgRoot->addWidget(m_progressBar);

    m_convertBtn = new QPushButton("Convert to PDF", cfgCard);
    m_convertBtn->setObjectName("PrimaryButton");
    m_convertBtn->setMinimumHeight(42);
    m_convertBtn->setCursor(Qt::PointingHandCursor);
    cfgRoot->addWidget(m_convertBtn);

    m_cancelBtn = new QPushButton("Cancel", cfgCard);
    m_cancelBtn->hide();
    cfgRoot->addWidget(m_cancelBtn);

    body->addWidget(cfgCard);
    root->addLayout(body, 1);

    connect(m_backBtn, &QPushButton::clicked, this, &ImageToPdfWidget::backRequested);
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
        m_countLabel->setText("0 images");
        commitStateChange(before);
        updatePreview();
    });
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this, [this] {
        m_undoStack.push(m_lastState);
        m_lastState = captureState();
        updateUndoRedoButtons();
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this] { updatePreview(); });
    connect(m_qualitySlider, &QSlider::valueChanged, this, [this](int val) {
        m_qualityLabel->setText(QString("%1%").arg(val));
    });
    connect(m_pageSizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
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
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_backBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_addBtn->setIcon(Icons::get(IconId::Plus, p.accentText, 15));
    m_undoBtn->setIcon(Icons::get(IconId::Undo, p.textPrimary, 16));
    m_redoBtn->setIcon(Icons::get(IconId::Redo, p.textPrimary, 16));
    m_rotLeftBtn->setIcon(Icons::get(IconId::RotateCcw, p.textPrimary, 16));
    m_rotRightBtn->setIcon(Icons::get(IconId::RotateCw, p.textPrimary, 16));
    m_removeBtn->setIcon(Icons::get(IconId::Trash, p.danger, 16));
    m_clearBtn->setIcon(Icons::get(IconId::Close, p.textSecondary, 14));
    if (auto* rs = dynamic_cast<RoundSlider*>(m_qualitySlider)) {
        rs->trackColor = p.border;
        rs->fillColor = p.accent;
        rs->thumbBorder = p.surfaceBg;
        rs->update();
    }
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
    m_countLabel->setText(QString("%1 image%2").arg(m_list->count()).arg(m_list->count() == 1 ? "" : "s"));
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
    m_countLabel->setText(QString("%1 image%2").arg(m_list->count()).arg(m_list->count() == 1 ? "" : "s"));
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
    m_countLabel->setText(QString("%1 image%2").arg(m_list->count()).arg(m_list->count() == 1 ? "" : "s"));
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
