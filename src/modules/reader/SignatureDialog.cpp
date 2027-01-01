#include "modules/reader/SignatureDialog.hpp"
#include "ui/Icons.hpp"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace pdfstudio {

class SignatureDrawPad : public QWidget {
public:
    explicit SignatureDrawPad(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(460, 200);
        setCursor(Qt::CrossCursor);
        m_canvas = QImage(840, 320, QImage::Format_ARGB32);
        m_canvas.fill(Qt::transparent);
    }

    QColor inkColor = QColor("#1E3A8A");

    void clear() {
        m_canvas.fill(Qt::transparent);
        m_hasInk = false;
        update();
    }

    bool hasInk() const { return m_hasInk; }
    QImage image() const { return m_canvas; }

    void recolorInk(const QColor& c) {
        inkColor = c;
        if (!m_hasInk) return;
        for (int y = 0; y < m_canvas.height(); ++y) {
            QRgb* row = reinterpret_cast<QRgb*>(m_canvas.scanLine(y));
            for (int x = 0; x < m_canvas.width(); ++x) {
                const int a = qAlpha(row[x]);
                if (a > 0) {
                    row[x] = qRgba(c.red(), c.green(), c.blue(), a);
                }
            }
        }
        update();
    }

protected:
    QPointF toCanvas(const QPointF& pos) const {
        if (width() <= 0 || height() <= 0) return pos;
        return QPointF(pos.x() * m_canvas.width() / width(),
                       pos.y() * m_canvas.height() / height());
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            m_drawing = true;
            m_lastPt = toCanvas(event->pos());
            QPainter p(&m_canvas);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(Qt::NoPen);
            p.setBrush(inkColor);
            p.drawEllipse(m_lastPt, 3.0, 3.0);
            m_hasInk = true;
            update();
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (!m_drawing) return;
        const QPointF cur = toCanvas(event->pos());
        QPainter p(&m_canvas);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(inkColor, 5.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(m_lastPt, cur);
        m_lastPt = cur;
        m_hasInk = true;
        update();
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (event->button() == Qt::LeftButton) {
            m_drawing = false;
        }
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(QColor("#FFFFFF"));
        p.setPen(QPen(QColor("#CBD5E1"), 1.0));
        p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 12, 12);

        const int lineY = height() * 3 / 4;
        p.setPen(QPen(QColor(148, 163, 184, 120), 1.0, Qt::DashLine));
        p.drawLine(24, lineY, width() - 24, lineY);

        if (!m_hasInk) {
            p.setPen(QColor("#94A3B8"));
            p.drawText(rect(), Qt::AlignCenter, "Draw your signature here");
        } else {
            p.drawImage(rect(), m_canvas);
        }
    }

private:
    QImage m_canvas;
    bool m_drawing = false;
    bool m_hasInk = false;
    QPointF m_lastPt;
};

SignatureDialog::SignatureDialog(AppTheme theme, QWidget* parent)
    : QDialog(parent), m_theme(theme) {
    setWindowTitle("Create Signature");
    setAcceptDrops(true);
    setMinimumSize(560, 520);
    resize(600, 560);

    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#3B82F6"), QColor("#2563EB"));
    setObjectName("SignatureDlg");
    setStyleSheet(buildToolScreenQss("SignatureDlg", t) + QString(
        "QDialog#SignatureDlg { background: %1; }"
        "QStackedWidget, QWidget#SigTabPage { background: transparent; border: none; }"
        "QLabel#SigTitle { color: %2; font-size: 17px; font-weight: 700; background: transparent; }"
        "QFrame#SigDropZone { background: %3; border: 1.5px dashed rgba(59, 130, 246, 0.55); border-radius: 14px; }"
    ).arg(t.panel.name(), t.textPrimary.name(), t.inputBg.name()));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(22, 20, 22, 20);
    root->setSpacing(12);

    auto* title = new QLabel("Add Signature", this);
    title->setObjectName("SigTitle");
    root->addWidget(title);

    m_modeSeg = new ToolSegmentedControl({"Draw", "Type", "Image"}, this);
    m_modeSeg->applyTokens(t);
    root->addWidget(m_modeSeg);

    m_stack = new QStackedWidget(this);

    // --- Tab 0: Draw ---
    auto* drawPage = new QWidget(m_stack);
    drawPage->setObjectName("SigTabPage");
    auto* dl = new QVBoxLayout(drawPage);
    dl->setContentsMargins(0, 4, 0, 0);
    dl->setSpacing(8);
    m_drawPad = new SignatureDrawPad(drawPage);
    dl->addWidget(m_drawPad, 1);
    auto* clearRow = new QHBoxLayout();
    clearRow->addStretch(1);
    auto* clearBtn = new QPushButton("Clear", drawPage);
    clearBtn->setObjectName("ToolGhostBtn");
    clearBtn->setCursor(Qt::PointingHandCursor);
    connect(clearBtn, &QPushButton::clicked, m_drawPad, &SignatureDrawPad::clear);
    clearRow->addWidget(clearBtn);
    dl->addLayout(clearRow);
    m_stack->addWidget(drawPage);

    // --- Tab 1: Type ---
    auto* typePage = new QWidget(m_stack);
    typePage->setObjectName("SigTabPage");
    auto* tl = new QVBoxLayout(typePage);
    tl->setContentsMargins(0, 4, 0, 0);
    tl->setSpacing(10);
    m_typeEdit = new QLineEdit(typePage);
    m_typeEdit->setObjectName("ToolInput");
    m_typeEdit->setPlaceholderText("Type your full name…");
    m_typePreview = new QLabel("Your signature preview", typePage);
    m_typePreview->setMinimumHeight(140);
    m_typePreview->setAlignment(Qt::AlignCenter);
    m_typePreview->setStyleSheet(
        "background: #FFFFFF; color: #1E3A8A; border: 1px solid #CBD5E1; border-radius: 12px;");
    tl->addWidget(m_typeEdit);
    tl->addWidget(m_typePreview, 1);
    m_stack->addWidget(typePage);

    // --- Tab 2: Image (clear centered upload CTA + adaptive background removal!) ---
    auto* imgPage = new QWidget(m_stack);
    imgPage->setObjectName("SigTabPage");
    auto* il = new QVBoxLayout(imgPage);
    il->setContentsMargins(0, 4, 0, 0);
    il->setSpacing(10);

    // Empty drop zone with prominent centered button
    auto* emptyDrop = new QFrame(imgPage);
    emptyDrop->setObjectName("SigDropZone");
    emptyDrop->setMinimumHeight(165);
    auto* edl = new QVBoxLayout(emptyDrop);
    edl->setAlignment(Qt::AlignCenter);
    edl->setSpacing(10);
    auto* dropPrompt = new QLabel("Drop a photo or scan of your signature here", emptyDrop);
    dropPrompt->setObjectName("ToolFieldLabel");
    dropPrompt->setAlignment(Qt::AlignCenter);
    auto* centerChooseBtn = new QPushButton("  Choose signature image", emptyDrop);
    centerChooseBtn->setObjectName("ToolPrimaryBtn");
    centerChooseBtn->setIcon(Icons::get(IconId::FolderOpen, Qt::white, 15));
    centerChooseBtn->setMinimumWidth(210);
    centerChooseBtn->setCursor(Qt::PointingHandCursor);
    edl->addStretch(1);
    edl->addWidget(dropPrompt, 0, Qt::AlignCenter);
    edl->addWidget(centerChooseBtn, 0, Qt::AlignCenter);
    edl->addStretch(1);
    m_imgDropEmpty = emptyDrop;
    il->addWidget(m_imgDropEmpty, 1);

    // Preview shown after image is loaded
    m_imgPreview = new QLabel(imgPage);
    m_imgPreview->setMinimumHeight(130);
    m_imgPreview->setAlignment(Qt::AlignCenter);
    m_imgPreview->setStyleSheet(
        "background: #FFFFFF; border: 1px solid #CBD5E1; border-radius: 12px;");
    m_imgPreview->hide();
    il->addWidget(m_imgPreview, 1);

    // Controls shown after image is loaded
    m_imgControls = new QWidget(imgPage);
    m_imgControls->setStyleSheet("background: transparent;");
    auto* icl = new QVBoxLayout(m_imgControls);
    icl->setContentsMargins(0, 0, 0, 0);
    icl->setSpacing(6);
    auto* imgTopRow = new QHBoxLayout();
    auto* replaceBtn = new QPushButton("Replace image…", m_imgControls);
    replaceBtn->setObjectName("ToolGhostBtn");
    replaceBtn->setCursor(Qt::PointingHandCursor);
    m_removeBgCheck = new QCheckBox("Remove paper background", m_imgControls);
    m_removeBgCheck->setChecked(true);
    m_removeBgCheck->setStyleSheet(QString("color: %1; font-size: 12px;").arg(t.textSecondary.name()));
    imgTopRow->addWidget(replaceBtn);
    imgTopRow->addSpacing(8);
    imgTopRow->addWidget(m_removeBgCheck);
    imgTopRow->addStretch(1);
    m_bgSensitivity = new ToolValueSlider("Background removal strength", 15, 95, 65, "%", m_imgControls);
    m_bgSensitivity->applyTokens(t);
    icl->addLayout(imgTopRow);
    icl->addWidget(m_bgSensitivity);
    m_imgControls->hide();
    il->addWidget(m_imgControls);

    m_stack->addWidget(imgPage);
    root->addWidget(m_stack, 1);

    // Ink color swatches (for Draw & Type)
    auto* colorRow = new QHBoxLayout();
    auto* inkLbl = new QLabel("Ink color", this);
    inkLbl->setObjectName("ToolFieldLabel");
    m_colors = new ToolColorSwatches(
        {QColor("#111827"), QColor("#1E3A8A"), QColor("#2563EB"), QColor("#B91C1C")},
        m_inkColor, this);
    m_colors->applyTokens(t);
    colorRow->addWidget(inkLbl);
    colorRow->addSpacing(8);
    colorRow->addWidget(m_colors, 1);
    root->addLayout(colorRow);

    // Apply scope (Current page / All pages / Custom range)
    auto* scopeRow = new QHBoxLayout();
    auto* scopeLbl = new QLabel("Apply to", this);
    scopeLbl->setObjectName("ToolFieldLabel");
    m_scopeSeg = new ToolSegmentedControl({"Current page", "All pages", "Custom"}, this);
    m_scopeSeg->applyTokens(t);
    m_scopeSeg->setFixedHeight(40);
    scopeRow->addWidget(scopeLbl);
    scopeRow->addSpacing(8);
    scopeRow->addWidget(m_scopeSeg, 1);
    root->addLayout(scopeRow);

    m_rangeEdit = new QLineEdit(this);
    m_rangeEdit->setObjectName("ToolInput");
    m_rangeEdit->setPlaceholderText("Pages (e.g. 1, 3-5, 10)");
    m_rangeEdit->hide();
    root->addWidget(m_rangeEdit);

    // Bottom buttons
    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    auto* cancelBtn = new QPushButton("Cancel", this);
    cancelBtn->setObjectName("ToolGhostBtn");
    cancelBtn->setCursor(Qt::PointingHandCursor);
    m_applyBtn = new QPushButton("Apply signature", this);
    m_applyBtn->setObjectName("ToolPrimaryBtn");
    m_applyBtn->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(m_applyBtn);
    root->addLayout(btnRow);

    connect(m_modeSeg, &ToolSegmentedControl::currentIndexChanged, m_stack, &QStackedWidget::setCurrentIndex);
    connect(m_scopeSeg, &ToolSegmentedControl::currentIndexChanged, this, [this](int idx) {
        m_rangeEdit->setVisible(idx == 2);
    });
    connect(m_colors, &ToolColorSwatches::colorChanged, this, [this](const QColor& c) {
        m_inkColor = c;
        m_drawPad->recolorInk(c);
        updateTypedPreview();
    });
    connect(m_typeEdit, &QLineEdit::textChanged, this, &SignatureDialog::updateTypedPreview);
    connect(centerChooseBtn, &QPushButton::clicked, this, &SignatureDialog::chooseImageFile);
    connect(replaceBtn, &QPushButton::clicked, this, &SignatureDialog::chooseImageFile);
    connect(m_removeBgCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_bgSensitivity->setEnabled(on);
        updateImagePreview();
    });
    connect(m_bgSensitivity, &ToolValueSlider::valueChanged, this, [this](int) {
        updateImagePreview();
    });
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_applyBtn, &QPushButton::clicked, this, &SignatureDialog::acceptSignature);

    updateTypedPreview();
}

int SignatureDialog::applyScope() const {
    return m_scopeSeg ? m_scopeSeg->currentIndex() : 0;
}

QString SignatureDialog::customPageRange() const {
    return m_rangeEdit ? m_rangeEdit->text().trimmed() : QString();
}

void SignatureDialog::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        const QString f = u.toLocalFile().toLower();
        if (f.endsWith(".png") || f.endsWith(".jpg") || f.endsWith(".jpeg") ||
            f.endsWith(".bmp") || f.endsWith(".webp")) {
            event->acceptProposedAction();
            return;
        }
    }
}

void SignatureDialog::dropEvent(QDropEvent* event) {
    for (const QUrl& u : event->mimeData()->urls()) {
        const QString f = u.toLocalFile();
        if (!f.isEmpty()) {
            m_modeSeg->setCurrentIndex(2, true);
            loadImageFromPath(f);
            return;
        }
    }
}

void SignatureDialog::updateTypedPreview() {
    const QString txt = m_typeEdit->text().trimmed();
    QFont f("Segoe Script", 26);
    if (!f.exactMatch()) {
        f = QFont("Georgia", 28);
        f.setItalic(true);
    }
    m_typePreview->setFont(f);
    m_typePreview->setStyleSheet(
        QString("background: #FFFFFF; color: %1; border: 1px solid #CBD5E1; border-radius: 12px;")
            .arg(txt.isEmpty() ? "#94A3B8" : m_inkColor.name()));
    m_typePreview->setText(txt.isEmpty() ? "Your signature" : txt);
}

void SignatureDialog::chooseImageFile() {
    const QString path = QFileDialog::getOpenFileName(
        this, "Choose Signature Image", {}, "Images (*.png *.jpg *.jpeg *.bmp *.webp)");
    if (!path.isEmpty()) {
        loadImageFromPath(path);
    }
}

void SignatureDialog::loadImageFromPath(const QString& path) {
    QImage img(path);
    if (img.isNull()) return;
    m_loadedImage = img;
    m_imgDropEmpty->hide();
    m_imgPreview->show();
    m_imgControls->show();
    updateImagePreview();
}

QImage SignatureDialog::removePaperBackground(const QImage& src, int sensitivityPercent) {
    QImage out = src.convertToFormat(QImage::Format_ARGB32);
    const int w = out.width();
    const int h = out.height();
    if (w <= 0 || h <= 0) return out;

    // Sample the border/corners to estimate the actual scanned/photographed paper color
    // (handles gray/off-white/warm phone photos cleanly instead of assuming #FFFFFF!)
    long long sumR = 0, sumG = 0, sumB = 0, samples = 0;
    const int band = std::max(2, std::min(w, h) / 24);
    for (int y = 0; y < h; ++y) {
        const bool inYBand = (y < band || y >= h - band);
        const QRgb* row = reinterpret_cast<const QRgb*>(out.constScanLine(y));
        for (int x = 0; x < w; x += std::max(1, w / 64)) {
            if (!inYBand && x >= band && x < w - band) continue;
            if (qAlpha(row[x]) < 128) continue;
            sumR += qRed(row[x]);
            sumG += qGreen(row[x]);
            sumB += qBlue(row[x]);
            ++samples;
        }
    }
    const int bgR = samples > 0 ? static_cast<int>(sumR / samples) : 255;
    const int bgG = samples > 0 ? static_cast<int>(sumG / samples) : 255;
    const int bgB = samples > 0 ? static_cast<int>(sumB / samples) : 255;
    const int bgLum = (bgR * 299 + bgG * 587 + bgB * 114) / 1000;

    // Threshold scales smoothly with sensitivity (15..95%)
    const double t = std::clamp(sensitivityPercent, 15, 95) / 100.0;
    const double distCut = 18.0 + t * 52.0;        // color distance from paper
    const double lumCut = bgLum - (10.0 + t * 38.0); // luminance floor relative to paper

    for (int y = 0; y < h; ++y) {
        QRgb* row = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int a = qAlpha(row[x]);
            if (a == 0) continue;
            const int r = qRed(row[x]);
            const int g = qGreen(row[x]);
            const int b = qBlue(row[x]);
            const int lum = (r * 299 + g * 587 + b * 114) / 1000;
            const double dr = r - bgR;
            const double dg = g - bgG;
            const double db = b - bgB;
            const double dist = std::sqrt(dr * dr + dg * dg + db * db);

            if (dist < distCut && lum >= lumCut) {
                row[x] = qRgba(r, g, b, 0);
            }
        }
    }
    return out;
}

QImage SignatureDialog::trimTransparent(const QImage& src, int padding) {
    QImage img = src.convertToFormat(QImage::Format_ARGB32);
    int minX = img.width(), minY = img.height(), maxX = -1, maxY = -1;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (qAlpha(row[x]) > 10) {
                minX = std::min(minX, x);
                minY = std::min(minY, y);
                maxX = std::max(maxX, x);
                maxY = std::max(maxY, y);
            }
        }
    }
    if (maxX < minX || maxY < minY) return {};
    const QRect r = QRect(minX, minY, maxX - minX + 1, maxY - minY + 1)
                        .adjusted(-padding, -padding, padding, padding)
                        .intersected(img.rect());
    return img.copy(r);
}

void SignatureDialog::updateImagePreview() {
    if (m_loadedImage.isNull()) return;
    QImage preview = m_removeBgCheck->isChecked()
        ? removePaperBackground(m_loadedImage, m_bgSensitivity->value())
        : m_loadedImage;
    m_imgPreview->setPixmap(QPixmap::fromImage(preview).scaled(
        460, 140, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void SignatureDialog::acceptSignature() {
    const int mode = m_modeSeg->currentIndex();
    if (mode == 0) {
        if (!m_drawPad->hasInk()) {
            reject();
            return;
        }
        m_resultImage = trimTransparent(m_drawPad->image(), 12);
    } else if (mode == 1) {
        const QString txt = m_typeEdit->text().trimmed();
        if (txt.isEmpty()) {
            reject();
            return;
        }
        QFont f("Segoe Script", 52);
        if (!f.exactMatch()) {
            f = QFont("Georgia", 56);
            f.setItalic(true);
        }
        QFontMetrics fm(f);
        const QRect bounds = fm.boundingRect(txt).adjusted(-24, -20, 24, 20);
        QImage img(std::max(100, bounds.width()), std::max(60, bounds.height()), QImage::Format_ARGB32);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        p.setFont(f);
        p.setPen(m_inkColor);
        p.drawText(img.rect(), Qt::AlignCenter, txt);
        m_resultImage = trimTransparent(img, 10);
    } else {
        if (m_loadedImage.isNull()) {
            reject();
            return;
        }
        QImage img = m_removeBgCheck->isChecked()
            ? removePaperBackground(m_loadedImage, m_bgSensitivity->value())
            : m_loadedImage;
        if (img.width() > 900 || img.height() > 450) {
            img = img.scaled(900, 450, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        m_resultImage = trimTransparent(img, 8);
    }

    if (m_resultImage.isNull()) {
        reject();
        return;
    }
    accept();
}

// --- SignaturePlacementDialog ---

class SigPlacementCanvas : public QWidget {
public:
    SigPlacementCanvas(const QImage& pageImg,
                       QImage* sigImgPtr,
                       QRectF* normRectPtr,
                       QWidget* parent = nullptr)
        : QWidget(parent),
          m_page(pageImg),
          m_baseSig(sigImgPtr ? *sigImgPtr : QImage()),
          m_sigPtr(sigImgPtr),
          m_normRect(normRectPtr) {
        setMinimumSize(460, 460);
        setMouseTracking(true);
        syncAspect();
    }

    void rotateBy(int deltaDegrees) {
        setAngle(m_angleDeg + deltaDegrees);
    }

    void setAngle(double degrees) {
        if (!m_sigPtr || m_baseSig.isNull()) return;
        double normDeg = std::fmod(degrees, 360.0);
        if (normDeg < 0.0) normDeg += 360.0;
        m_angleDeg = normDeg;
        QTransform tr;
        tr.rotate(m_angleDeg);
        *m_sigPtr = m_baseSig.transformed(tr, Qt::SmoothTransformation);
        syncAspect();
        // Keep center stationary while adjusting aspect ratio to the rotated image
        const QPointF center = m_normRect->center();
        const double pageAspect = (m_page.height() > 0)
            ? (static_cast<double>(m_page.width()) / static_cast<double>(m_page.height()))
            : 0.77;
        double newW = std::clamp(m_normRect->width(), 0.08, 0.85);
        double newH = std::clamp((newW * pageAspect) / std::max(0.2, m_aspect), 0.04, 0.85);
        double nx = std::clamp(center.x() - newW * 0.5, 0.0, 1.0 - newW);
        double ny = std::clamp(center.y() - newH * 0.5, 0.0, 1.0 - newH);
        *m_normRect = QRectF(nx, ny, newW, newH);
        update();
    }

    void syncAspect() {
        m_aspect = (m_sigPtr && m_sigPtr->height() > 0)
            ? (static_cast<double>(m_sigPtr->width()) / static_cast<double>(m_sigPtr->height()))
            : 3.0;
    }

protected:
    QRect pageDrawRect() const {
        if (m_page.isNull()) return {};
        const QSize avail = size() - QSize(28, 28);
        if (avail.width() <= 0 || avail.height() <= 0) return {};
        const QSize fit = m_page.size().scaled(avail, Qt::KeepAspectRatio);
        return QRect((width() - fit.width()) / 2, (height() - fit.height()) / 2, fit.width(), fit.height());
    }

    QRectF sigDrawRect(const QRect& pageR) const {
        const double x = pageR.left() + m_normRect->left() * pageR.width();
        const double y = pageR.top() + m_normRect->top() * pageR.height();
        const double w = m_normRect->width() * pageR.width();
        const double h = m_normRect->height() * pageR.height();
        return QRectF(x, y, w, h);
    }

    QRectF resizeHandleRect(const QRectF& sr) const {
        return QRectF(sr.right() - 8, sr.bottom() - 8, 16, 16);
    }

    QRectF rotateHandleRect(const QRectF& sr) const {
        constexpr double d = 22.0;
        const double cx = sr.center().x();
        double cy = sr.top() - 24.0;
        if (cy < 14.0) {
            cy = sr.bottom() + 24.0; // Flip below if near top edge of canvas
        }
        return QRectF(cx - d * 0.5, cy - d * 0.5, d, d);
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        const QRect pageR = pageDrawRect();
        if (pageR.isEmpty()) return;
        const QRectF sr = sigDrawRect(pageR);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF pos = event->position();
#else
        const QPointF pos = event->localPos();
#endif
        if (rotateHandleRect(sr).adjusted(-5, -5, 5, 5).contains(pos)) {
            m_mode = Mode::Rotate;
            m_startPos = pos;
            m_startAngle = m_angleDeg;
            m_dragStartVectorAngle = QLineF(sr.center(), pos).angle();
            m_didRotateDrag = false;
            setCursor(Qt::ClosedHandCursor);
            event->accept();
        } else if (resizeHandleRect(sr).adjusted(-6, -6, 6, 6).contains(pos)) {
            m_mode = Mode::Resize;
            m_startPos = pos;
            m_startNorm = *m_normRect;
            event->accept();
        } else if (sr.contains(pos)) {
            m_mode = Mode::Move;
            m_startPos = pos;
            m_startNorm = *m_normRect;
            setCursor(Qt::ClosedHandCursor);
            event->accept();
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        const QRect pageR = pageDrawRect();
        if (pageR.width() <= 1 || pageR.height() <= 1) return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QPointF pos = event->position();
#else
        const QPointF pos = event->localPos();
#endif
        const QRectF sr = sigDrawRect(pageR);
        if (m_mode == Mode::None) {
            if (rotateHandleRect(sr).adjusted(-5, -5, 5, 5).contains(pos)) {
                setCursor(Qt::OpenHandCursor);
            } else if (resizeHandleRect(sr).adjusted(-6, -6, 6, 6).contains(pos)) {
                setCursor(Qt::SizeFDiagCursor);
            } else if (sr.contains(pos)) {
                setCursor(Qt::OpenHandCursor);
            } else {
                unsetCursor();
            }
            return;
        }

        if (m_mode == Mode::Rotate) {
            if ((pos - m_startPos).manhattanLength() >= 4.0) {
                m_didRotateDrag = true;
            }
            const double curVecAngle = QLineF(sr.center(), pos).angle();
            // QLineF::angle() increases CCW, QTransform::rotate() increases CW
            double targetDeg = m_startAngle + (m_dragStartVectorAngle - curVecAngle);
            double normDeg = std::fmod(targetDeg, 360.0);
            if (normDeg < 0.0) normDeg += 360.0;
            // Subtle snap to cardinal angles (0, 90, 180, 270) within 4 degrees
            for (double snap : {0.0, 90.0, 180.0, 270.0, 360.0}) {
                if (std::abs(normDeg - snap) <= 4.0) {
                    normDeg = (snap == 360.0) ? 0.0 : snap;
                    break;
                }
            }
            setAngle(normDeg);
            return;
        }

        const double dx = (pos.x() - m_startPos.x()) / pageR.width();
        const double dy = (pos.y() - m_startPos.y()) / pageR.height();
        if (m_mode == Mode::Move) {
            const double nx = std::clamp(m_startNorm.left() + dx, 0.0, 1.0 - m_normRect->width());
            const double ny = std::clamp(m_startNorm.top() + dy, 0.0, 1.0 - m_normRect->height());
            m_normRect->moveTo(nx, ny);
        } else if (m_mode == Mode::Resize) {
            const double pageAspect = static_cast<double>(pageR.width()) / std::max(1, pageR.height());
            const double newW = std::clamp(m_startNorm.width() + dx, 0.08, 1.0 - m_startNorm.left());
            const double newH = std::min(1.0 - m_startNorm.top(), (newW * pageAspect) / std::max(0.2, m_aspect));
            m_normRect->setWidth(newW);
            m_normRect->setHeight(std::max(0.03, newH));
        }
        update();
    }

    void mouseReleaseEvent(QMouseEvent*) override {
        if (m_mode == Mode::Rotate && !m_didRotateDrag) {
            // Simple click on the rotate arrow handle snaps +90° clockwise
            rotateBy(90);
        }
        m_mode = Mode::None;
        m_didRotateDrag = false;
        unsetCursor();
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);

        const QRect pageR = pageDrawRect();
        if (pageR.isEmpty()) return;

        // Subtle shadow behind white page
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 70));
        p.drawRoundedRect(pageR.adjusted(-2, 4, 4, 6), 4, 4);

        const qreal dpr = devicePixelRatioF();
        QPixmap pagePm = QPixmap::fromImage(
            m_page.scaled(pageR.size() * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pagePm.setDevicePixelRatio(dpr);
        p.drawPixmap(pageR, pagePm);

        // Signature overlay
        const QRectF sr = sigDrawRect(pageR);
        if (m_sigPtr && !m_sigPtr->isNull()) {
            QPixmap sigPm = QPixmap::fromImage(
                m_sigPtr->scaled(sr.size().toSize() * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            sigPm.setDevicePixelRatio(dpr);
            p.drawPixmap(sr.toRect(), sigPm);
        }

        // Blue dashed bounding box + corner resize handle
        p.setPen(QPen(QColor("#3B82F6"), 1.8, Qt::DashLine));
        p.setBrush(QColor(59, 130, 246, 22));
        p.drawRect(sr);

        const QRectF handle = resizeHandleRect(sr);
        p.setPen(QPen(Qt::white, 1.5));
        p.setBrush(QColor("#3B82F6"));
        p.drawEllipse(handle);

        // Floating circular rotate-arrow handle connected by a short vertical stem
        const QRectF rotH = rotateHandleRect(sr);
        const bool above = (rotH.center().y() < sr.top());
        const QPointF stemStart(sr.center().x(), above ? sr.top() : sr.bottom());
        const QPointF stemEnd(rotH.center().x(), above ? rotH.bottom() : rotH.top());
        p.setPen(QPen(QColor("#3B82F6"), 1.6));
        p.drawLine(stemStart, stemEnd);

        p.setPen(QPen(Qt::white, 1.6));
        p.setBrush(QColor("#2563EB"));
        p.drawEllipse(rotH);
        const QPixmap rotPm = Icons::get(IconId::RotateCw, Qt::white, 13).pixmap(13, 13);
        p.drawPixmap(rotH.center() - QPointF(6.5, 6.5), rotPm);
    }

private:
    enum class Mode { None, Move, Resize, Rotate };
    QImage m_page;
    QImage m_baseSig;
    QImage* m_sigPtr = nullptr;
    QRectF* m_normRect = nullptr;
    double m_aspect = 3.0;
    double m_angleDeg = 0.0;
    double m_startAngle = 0.0;
    double m_dragStartVectorAngle = 0.0;
    bool m_didRotateDrag = false;
    Mode m_mode = Mode::None;
    QPointF m_startPos;
    QRectF m_startNorm;
};

SignaturePlacementDialog::SignaturePlacementDialog(const QImage& pageImage,
                                                   const QImage& sigImage,
                                                   int displayPageNumber,
                                                   int totalTargetPages,
                                                   AppTheme theme,
                                                   QWidget* parent)
    : QDialog(parent), m_sigImage(sigImage) {
    setWindowTitle("Place Signature");
    setMinimumSize(580, 620);
    resize(660, 720);

    // Compute initial aspect-preserving bottom-right normalized rect
    const double pageAspect = (pageImage.height() > 0)
        ? (static_cast<double>(pageImage.width()) / static_cast<double>(pageImage.height()))
        : 0.77;
    const double sigAspect = (sigImage.height() > 0)
        ? (static_cast<double>(sigImage.width()) / static_cast<double>(sigImage.height()))
        : 3.0;
    const double initW = 0.28;
    const double initH = std::clamp((initW * pageAspect) / std::max(0.2, sigAspect), 0.04, 0.25);
    m_normRect = QRectF(1.0 - initW - 0.06, 1.0 - initH - 0.06, initW, initH);

    const ToolTokens t = ToolTokens::forTheme(theme, QColor("#3B82F6"), QColor("#2563EB"));
    setObjectName("SigPlaceDlg");
    setStyleSheet(buildToolScreenQss("SigPlaceDlg", t) + QString(
        "QDialog#SigPlaceDlg { background: %1; }"
        "QLabel#SigPlaceTitle { color: %2; font-size: 16px; font-weight: 700; background: transparent; }"
    ).arg(t.panel.name(), t.textPrimary.name()));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 16, 20, 18);
    root->setSpacing(10);

    auto* title = new QLabel(
        totalTargetPages > 1
            ? QString("Position Signature (preview: Page %1 · applies to %2 pages)")
                  .arg(displayPageNumber).arg(totalTargetPages)
            : QString("Position Signature (Page %1)").arg(displayPageNumber),
        this);
    title->setObjectName("SigPlaceTitle");
    root->addWidget(title);

    auto* topBar = new QHBoxLayout();
    auto* hint = new QLabel("Drag box to move · Corner dot to resize · Top arrow to rotate.", this);
    hint->setObjectName("ToolFieldLabel");
    auto* rotLeftBtn = new QPushButton(" Rotate left", this);
    rotLeftBtn->setObjectName("ToolGhostBtn");
    rotLeftBtn->setIcon(Icons::get(IconId::RotateCcw, t.textPrimary, 14));
    rotLeftBtn->setCursor(Qt::PointingHandCursor);
    auto* rotRightBtn = new QPushButton(" Rotate right", this);
    rotRightBtn->setObjectName("ToolGhostBtn");
    rotRightBtn->setIcon(Icons::get(IconId::RotateCw, t.textPrimary, 14));
    rotRightBtn->setCursor(Qt::PointingHandCursor);
    topBar->addWidget(hint, 1);
    topBar->addWidget(rotLeftBtn);
    topBar->addWidget(rotRightBtn);
    root->addLayout(topBar);

    auto* canvas = new SigPlacementCanvas(pageImage, &m_sigImage, &m_normRect, this);
    root->addWidget(canvas, 1);

    connect(rotLeftBtn, &QPushButton::clicked, canvas, [canvas] { canvas->rotateBy(-90); });
    connect(rotRightBtn, &QPushButton::clicked, canvas, [canvas] { canvas->rotateBy(90); });

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    auto* cancelBtn = new QPushButton("Cancel", this);
    cancelBtn->setObjectName("ToolGhostBtn");
    cancelBtn->setCursor(Qt::PointingHandCursor);
    auto* placeBtn = new QPushButton("Place && Save…", this);
    placeBtn->setObjectName("ToolPrimaryBtn");
    placeBtn->setCursor(Qt::PointingHandCursor);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(placeBtn);
    root->addLayout(btnRow);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(placeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

} // namespace pdfstudio
