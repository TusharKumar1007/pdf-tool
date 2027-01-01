#include "modules/page_organizer/PageOrganizerWidget.hpp"
#include "core/PageRangeParser.hpp"
#include "engines/pdf/QpdfEngine.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QCoreApplication>
#include <QDialog>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMessageBox>
#include <QMetaObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTimer>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

namespace {
constexpr int kRoleOrigIndex = Qt::UserRole;
constexpr int kRoleRotation = Qt::UserRole + 1;
constexpr int kRoleSourcePath = Qt::UserRole + 2;
constexpr const char* kMimePages = "application/x-pdfstudio-organizer-pages";

constexpr int kThumbW = 136;
constexpr int kThumbH = 178;

QImage rotateThumb(const QImage& base, int degrees) {
    const int norm = ((degrees % 360) + 360) % 360;
    if (norm == 0 || base.isNull()) return base;
    QTransform tr;
    tr.rotate(norm);
    return base.transformed(tr, Qt::SmoothTransformation);
}

QIcon makeUniformThumbIcon(const QImage& base, int degrees) {
    QPixmap canvas(kThumbW, kThumbH);
    canvas.fill(Qt::transparent);
    const QImage rotated = rotateThumb(base, degrees);
    if (!rotated.isNull()) {
        const QImage scaled = rotated.scaled(kThumbW, kThumbH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QPainter p(&canvas);
        const int x = (kThumbW - scaled.width()) / 2;
        const int y = (kThumbH - scaled.height()) / 2;
        p.drawImage(x, y, scaled);
    }
    return QIcon(canvas);
}

QIcon makePlaceholderIcon() {
    QPixmap canvas(kThumbW, kThumbH);
    canvas.fill(Qt::transparent);
    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(232, 236, 243));
    p.drawRoundedRect(QRect(4, 4, kThumbW - 8, kThumbH - 8), 4, 4);
    return QIcon(canvas);
}

/**
 * Modern high-resolution page preview lightbox for Page Organizer.
 * Features a breathable circular close button, instant preview rotation,
 * mouse-wheel + button zoom, and click-outside-to-close on the dimmed backdrop.
 */
class PagePreviewDialog : public QDialog {
public:
    PagePreviewDialog(DocumentManager* docManager,
                      const QString& pdfPath,
                      int origPageIndex,
                      int displaySlot,
                      int initialRotation,
                      AppTheme theme,
                      QWidget* parent = nullptr)
        : QDialog(parent),
          m_origPageIndex(origPageIndex),
          m_rotation(((initialRotation % 360) + 360) % 360) {
        setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setModal(true);

        const ThemePalette p = ThemeService::paletteFor(theme);
        QWidget* hostWin = parent ? parent->window() : nullptr;
        if (hostWin) {
            setGeometry(hostWin->geometry());
        } else {
            resize(1200, 800);
        }

        const QSize hostSize = size();
        const int targetW = std::clamp(static_cast<int>(hostSize.width() * 0.80), 560, 1100);
        const int targetH = std::clamp(static_cast<int>(hostSize.height() * 0.86), 520, 920);

        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->setAlignment(Qt::AlignCenter);

        m_card = new QFrame(this);
        m_card->setObjectName("PreviewCard");
        m_card->setFixedSize(targetW, targetH);
        m_card->setStyleSheet(QString(
            "QFrame#PreviewCard { background-color: %1; border: 1px solid %2; border-radius: 14px; }")
            .arg(p.surfaceBg.name(), p.border.name()));
        outer->addWidget(m_card, 0, Qt::AlignCenter);

        auto* layout = new QVBoxLayout(m_card);
        layout->setContentsMargins(16, 12, 16, 16);
        layout->setSpacing(10);

        // Header bar
        auto* header = new QHBoxLayout();
        header->setSpacing(6);

        m_titleLabel = new QLabel(
            QString("Page %1  ·  Position %2").arg(origPageIndex + 1).arg(displaySlot + 1), m_card);
        m_titleLabel->setStyleSheet(
            QString("background: transparent; color: %1; font-size: 14.5px; font-weight: 600;")
                .arg(p.textPrimary.name()));

        auto makeRoundIconBtn = [&](IconId icon, const QString& tip) {
            auto* b = new QPushButton(m_card);
            b->setIcon(Icons::get(icon, p.textPrimary, 16));
            b->setIconSize(QSize(16, 16));
            b->setFixedSize(34, 34);
            b->setToolTip(tip);
            b->setCursor(Qt::PointingHandCursor);
            b->setStyleSheet(QString(
                "QPushButton { background: transparent; border: 1px solid transparent; border-radius: 17px; padding: 0; }"
                "QPushButton:hover { background: %1; border-color: %2; }")
                .arg(p.surfaceAltBg.name(), p.border.name()));
            return b;
        };

        auto* zoomOutBtn = makeRoundIconBtn(IconId::ZoomOut, "Zoom out (Mouse Wheel Down)");
        m_zoomLabel = new QPushButton("Fit", m_card);
        m_zoomLabel->setToolTip("Reset zoom to fit page");
        m_zoomLabel->setCursor(Qt::PointingHandCursor);
        m_zoomLabel->setFixedHeight(30);
        m_zoomLabel->setMinimumWidth(54);
        m_zoomLabel->setStyleSheet(QString(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 15px;"
            " padding: 0 10px; font-size: 12px; font-weight: 600; }"
            "QPushButton:hover { border-color: %4; color: %4; }")
            .arg(p.surfaceAltBg.name(), p.textPrimary.name(), p.border.name(), p.accent.name()));
        auto* zoomInBtn = makeRoundIconBtn(IconId::ZoomIn, "Zoom in (Mouse Wheel Up)");

        auto* rotLeftBtn = makeRoundIconBtn(IconId::RotateCcw, "Rotate preview left 90°");
        auto* rotRightBtn = makeRoundIconBtn(IconId::RotateCw, "Rotate preview right 90°");

        // Circular close button with generous breathable padding and hover effect
        auto* closeBtn = new QPushButton(m_card);
        closeBtn->setIcon(Icons::get(IconId::Close, p.textPrimary, 14));
        closeBtn->setIconSize(QSize(14, 14));
        closeBtn->setFixedSize(36, 36);
        closeBtn->setToolTip("Close preview (Esc or click outside)");
        closeBtn->setCursor(Qt::PointingHandCursor);
        closeBtn->setStyleSheet(QString(
            "QPushButton { background-color: %1; border: 1px solid %2; border-radius: 18px; padding: 0px;"
            " min-width: 36px; max-width: 36px; min-height: 36px; max-height: 36px; }"
            "QPushButton:hover { background-color: %3; border-color: %3; }")
            .arg(p.surfaceAltBg.name(), p.border.name(), p.danger.name()));

        header->addWidget(m_titleLabel);
        header->addStretch(1);
        header->addWidget(zoomOutBtn);
        header->addWidget(m_zoomLabel);
        header->addWidget(zoomInBtn);
        header->addSpacing(8);
        header->addWidget(rotLeftBtn);
        header->addWidget(rotRightBtn);
        header->addSpacing(8);
        header->addWidget(closeBtn);
        layout->addLayout(header);

        // Scrollable high-resolution image viewport
        m_scroll = new QScrollArea(m_card);
        m_scroll->setWidgetResizable(true);
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setAlignment(Qt::AlignCenter);
        m_scroll->setStyleSheet(QString(
            "QScrollArea { background-color: %1; border-radius: 10px; border: 1px solid %2; }")
            .arg(p.canvasBg.name(), p.border.name()));
        m_scroll->viewport()->installEventFilter(this);

        m_imageLabel = new QLabel("Rendering high-resolution preview…", m_scroll);
        m_imageLabel->setAlignment(Qt::AlignCenter);
        m_imageLabel->setStyleSheet(QString("background: transparent; color: %1; font-size: 13px;")
                                        .arg(p.textSecondary.name()));
        m_scroll->setWidget(m_imageLabel);
        layout->addWidget(m_scroll, 1);
        m_scroll->viewport()->setCursor(Qt::ArrowCursor);

        connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
        connect(zoomInBtn, &QPushButton::clicked, this, [this] { adjustZoom(1.2); });
        connect(zoomOutBtn, &QPushButton::clicked, this, [this] { adjustZoom(1.0 / 1.2); });
        connect(m_zoomLabel, &QPushButton::clicked, this, [this] {
            m_fitMode = true;
            m_zoomFactor = 1.0;
            updateDisplayedImage();
        });
        connect(rotLeftBtn, &QPushButton::clicked, this, [this] {
            m_rotation = (m_rotation + 270) % 360;
            updateDisplayedImage();
        });
        connect(rotRightBtn, &QPushButton::clicked, this, [this] {
            m_rotation = (m_rotation + 90) % 360;
            updateDisplayedImage();
        });

        // Render crisply at 2.5x (~180 DPI) on a background thread so zooming stays sharp
        QPointer<PagePreviewDialog> self(this);
        (void)QtConcurrent::run([self, docManager, pdfPath, origPageIndex]() {
            if (!docManager) return;
            auto* engine = docManager->renderEngine();
            auto openRes = engine->openDocument(pdfPath);
            if (openRes.isErr()) return;
            const uint64_t id = openRes.value().docId;
            auto imgRes = engine->renderPage(id, origPageIndex, 2.5, ReadingMode::Light);
            engine->closeDocument(id);
            if (imgRes.isOk()) {
                QImage img = std::move(imgRes).value();
                QMetaObject::invokeMethod(QCoreApplication::instance(), [self, img = std::move(img)]() mutable {
                    if (!self) return;
                    self->m_baseImage = std::move(img);
                    self->updateDisplayedImage();
                }, Qt::QueuedConnection);
            }
        });
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(0, 0, 0, 125));
    }

    void mousePressEvent(QMouseEvent* event) override {
        if (m_card && !m_card->geometry().contains(event->pos())) {
            accept();
            return;
        }
        QDialog::mousePressEvent(event);
    }

    bool eventFilter(QObject* watched, QEvent* event) override {
        if (m_scroll && watched == m_scroll->viewport()) {
            if (event->type() == QEvent::Wheel) {
                auto* we = static_cast<QWheelEvent*>(event);
                if (we->modifiers() & Qt::ControlModifier) {
                    const int dy = we->angleDelta().y();
                    if (dy != 0) {
                        adjustZoom(dy > 0 ? 1.15 : (1.0 / 1.15));
                        return true;
                    }
                }
                return false; // Plain wheel scrolls normally
            }
            if (event->type() == QEvent::MouseButtonPress) {
                auto* me = static_cast<QMouseEvent*>(event);
                if (me->button() == Qt::LeftButton && canPan()) {
                    m_panning = true;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                    m_lastPanPos = me->globalPosition().toPoint();
#else
                    m_lastPanPos = me->globalPos();
#endif
                    m_scroll->viewport()->setCursor(Qt::ClosedHandCursor);
                    return true;
                }
            } else if (event->type() == QEvent::MouseMove) {
                auto* me = static_cast<QMouseEvent*>(event);
                if (m_panning) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
                    const QPoint cur = me->globalPosition().toPoint();
#else
                    const QPoint cur = me->globalPos();
#endif
                    const QPoint delta = cur - m_lastPanPos;
                    m_lastPanPos = cur;
                    m_scroll->horizontalScrollBar()->setValue(
                        m_scroll->horizontalScrollBar()->value() - delta.x());
                    m_scroll->verticalScrollBar()->setValue(
                        m_scroll->verticalScrollBar()->value() - delta.y());
                    return true;
                }
            } else if (event->type() == QEvent::MouseButtonRelease) {
                auto* me = static_cast<QMouseEvent*>(event);
                if (me->button() == Qt::LeftButton && m_panning) {
                    m_panning = false;
                    m_scroll->viewport()->setCursor(canPan() ? Qt::OpenHandCursor : Qt::ArrowCursor);
                    return true;
                }
            }
        }
        return QDialog::eventFilter(watched, event);
    }

    void resizeEvent(QResizeEvent* event) override {
        QDialog::resizeEvent(event);
        updateDisplayedImage();
    }

    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Escape) {
            accept();
            return;
        }
        if (event->key() == Qt::Key_Plus || event->key() == Qt::Key_Equal) {
            adjustZoom(1.2);
            return;
        }
        if (event->key() == Qt::Key_Minus) {
            adjustZoom(1.0 / 1.2);
            return;
        }
        if (event->key() == Qt::Key_0) {
            m_fitMode = true;
            m_zoomFactor = 1.0;
            updateDisplayedImage();
            return;
        }
        QDialog::keyPressEvent(event);
    }

private:
    bool canPan() const {
        if (!m_scroll) return false;
        return m_scroll->horizontalScrollBar()->maximum() > 0 ||
               m_scroll->verticalScrollBar()->maximum() > 0;
    }

    void adjustZoom(double factor) {
        if (m_baseImage.isNull()) return;
        m_fitMode = false;
        m_zoomFactor = std::clamp(m_zoomFactor * factor, 0.5, 4.0);
        updateDisplayedImage();
    }

    void updateDisplayedImage() {
        if (m_baseImage.isNull() || !m_scroll || !m_imageLabel) return;
        const QImage rotated = rotateThumb(m_baseImage, m_rotation);
        const qreal dpr = devicePixelRatioF();
        const QSize availLogical = m_scroll->viewport()->size() - QSize(28, 28);
        if (availLogical.width() <= 0 || availLogical.height() <= 0) return;

        const QSize fitLogical = rotated.size().scaled(availLogical, Qt::KeepAspectRatio);
        const QSize finalLogical = m_fitMode ? fitLogical : (fitLogical * m_zoomFactor);
        const QSize targetPx = finalLogical * dpr;

        QPixmap pm = QPixmap::fromImage(
            rotated.scaled(targetPx, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        pm.setDevicePixelRatio(dpr);
        m_imageLabel->setText({});
        m_imageLabel->setPixmap(pm);

        if (m_zoomLabel) {
            m_zoomLabel->setText(m_fitMode ? QStringLiteral("Fit")
                                           : QString("%1%").arg(qRound(m_zoomFactor * 100.0)));
        }
        if (!m_panning) {
            QTimer::singleShot(0, this, [this] {
                if (m_scroll && !m_panning) {
                    m_scroll->viewport()->setCursor(canPan() ? Qt::OpenHandCursor : Qt::ArrowCursor);
                }
            });
        }
    }

    int m_origPageIndex = 0;
    int m_rotation = 0;
    bool m_fitMode = true;
    double m_zoomFactor = 1.0;
    bool m_panning = false;
    QPoint m_lastPanPos;
    QImage m_baseImage;
    QFrame* m_card = nullptr;
    QLabel* m_titleLabel = nullptr;
    QPushButton* m_zoomLabel = nullptr;
    QScrollArea* m_scroll = nullptr;
    QLabel* m_imageLabel = nullptr;
};
} // namespace

/**
 * Custom reflowing drag-and-drop grid for Page Organizer.
 * Uses an explicit custom QDrag + live insertion bar so single or multi-page drags
 * NEVER show Qt's disabled circle-slash cursor and ALWAYS reflow tightly left-to-right.
 */
class OrganizerGridWidget : public QListWidget {
public:
    explicit OrganizerGridWidget(QWidget* parent = nullptr) : QListWidget(parent) {
        setObjectName("ThumbnailList");
        setViewMode(QListView::IconMode);
        setFlow(QListView::LeftToRight);
        setWrapping(true);
        setResizeMode(QListView::Adjust);
        setIconSize(QSize(136, 178));
        setGridSize(QSize(172, 232));
        setSpacing(10);
        setMovement(QListView::Static);
        setDragEnabled(true);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
        setDropIndicatorShown(false);
        setSelectionMode(QAbstractItemView::ExtendedSelection);

        m_autoScrollTimer.setInterval(16);
        connect(&m_autoScrollTimer, &QTimer::timeout, this, [this] {
            if (m_autoScrollDelta == 0) {
                m_autoScrollTimer.stop();
                return;
            }
            auto* sb = verticalScrollBar();
            sb->setValue(sb->value() + m_autoScrollDelta);
            m_dropInsertIndex = computeInsertIndex(m_lastDragPos);
            viewport()->update();
        });
    }

    std::function<void()> onAboutToReorder;
    std::function<void()> onReordered;
    QColor indicatorColor = QColor("#2563EB");

protected:
    void updateAutoScroll(const QPoint& pos) {
        m_lastDragPos = pos;
        constexpr int kZone = 68;
        const int h = viewport()->height();
        if (pos.y() < kZone) {
            const double t = 1.0 - std::clamp(static_cast<double>(pos.y()) / kZone, 0.0, 1.0);
            m_autoScrollDelta = -std::max(4, static_cast<int>(t * 28.0));
            if (!m_autoScrollTimer.isActive()) m_autoScrollTimer.start();
        } else if (pos.y() > h - kZone) {
            const double t = 1.0 - std::clamp(static_cast<double>(h - pos.y()) / kZone, 0.0, 1.0);
            m_autoScrollDelta = std::max(4, static_cast<int>(t * 28.0));
            if (!m_autoScrollTimer.isActive()) m_autoScrollTimer.start();
        } else {
            m_autoScrollDelta = 0;
            m_autoScrollTimer.stop();
        }
    }

    void stopAutoScroll() {
        m_autoScrollDelta = 0;
        m_autoScrollTimer.stop();
    }

    void startDrag(Qt::DropActions /*supportedActions*/) override {
        QList<int> selRows;
        for (int i = 0; i < count(); ++i) {
            if (item(i)->isSelected()) selRows.append(i);
        }
        if (selRows.isEmpty()) return;

        QByteArray payload;
        QDataStream stream(&payload, QIODevice::WriteOnly);
        stream << selRows;

        auto* mime = new QMimeData();
        mime->setData(kMimePages, payload);

        auto* drag = new QDrag(this);
        drag->setMimeData(mime);

        // Clean compact drag preview pixmap
        QPixmap preview = item(selRows.first())->icon().pixmap(96, 128);
        if (selRows.size() > 1) {
            QPainter p(&preview);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setBrush(indicatorColor);
            p.setPen(Qt::white);
            p.drawEllipse(preview.width() - 28, 4, 24, 24);
            p.drawText(QRect(preview.width() - 28, 4, 24, 24),
                       Qt::AlignCenter, QString::number(selRows.size()));
        }
        drag->setPixmap(preview);
        drag->setHotSpot(QPoint(preview.width() / 2, preview.height() / 2));

        drag->exec(Qt::MoveAction);
        stopAutoScroll();
        m_dropInsertIndex = -1;
        viewport()->update();
    }

    int computeInsertIndex(const QPoint& pos) const {
        if (count() == 0) return 0;
        for (int i = 0; i < count(); ++i) {
            const QRect r = visualItemRect(item(i));
            if (r.contains(pos)) {
                return (pos.x() < r.center().x()) ? i : (i + 1);
            }
        }
        // If dropping in empty space at the right edge of a row or below grid
        int best = count();
        int minDist = INT_MAX;
        for (int i = 0; i < count(); ++i) {
            const QRect r = visualItemRect(item(i));
            if (pos.y() >= r.top() - 12 && pos.y() <= r.bottom() + 12) {
                if (pos.x() > r.right()) {
                    best = i + 1;
                    minDist = 0;
                } else if (minDist > 0) {
                    const int d = std::abs(pos.x() - r.center().x());
                    if (d < minDist) {
                        minDist = d;
                        best = (pos.x() < r.center().x()) ? i : (i + 1);
                    }
                }
            }
        }
        return std::clamp(best, 0, count());
    }

    void dragEnterEvent(QDragEnterEvent* event) override {
        if (event->mimeData()->hasFormat(kMimePages)) {
            event->setDropAction(Qt::MoveAction);
            event->accept();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const QPoint dragPt = event->position().toPoint();
#else
            const QPoint dragPt = event->pos();
#endif
            m_dropInsertIndex = computeInsertIndex(dragPt);
            updateAutoScroll(dragPt);
            viewport()->update();
        } else {
            event->ignore();
        }
    }

    void dragMoveEvent(QDragMoveEvent* event) override {
        if (event->mimeData()->hasFormat(kMimePages)) {
            event->setDropAction(Qt::MoveAction);
            event->accept();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
            const QPoint dragPt = event->position().toPoint();
#else
            const QPoint dragPt = event->pos();
#endif
            m_dropInsertIndex = computeInsertIndex(dragPt);
            updateAutoScroll(dragPt);
            viewport()->update();
        } else {
            event->ignore();
        }
    }

    void dragLeaveEvent(QDragLeaveEvent* /*event*/) override {
        stopAutoScroll();
        m_dropInsertIndex = -1;
        viewport()->update();
    }

    void dropEvent(QDropEvent* event) override {
        stopAutoScroll();
        if (!event->mimeData()->hasFormat(kMimePages)) {
            event->ignore();
            return;
        }

        QList<int> selRows;
        QByteArray payload = event->mimeData()->data(kMimePages);
        QDataStream stream(&payload, QIODevice::ReadOnly);
        stream >> selRows;
        std::sort(selRows.begin(), selRows.end());

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        int insertRow = computeInsertIndex(event->position().toPoint());
#else
        int insertRow = computeInsertIndex(event->pos());
#endif
        m_dropInsertIndex = -1;

        if (selRows.isEmpty()) {
            viewport()->update();
            event->ignore();
            return;
        }
        if (onAboutToReorder) onAboutToReorder();

        QList<QListWidgetItem*> moving;
        moving.reserve(selRows.size());
        for (int i = selRows.size() - 1; i >= 0; --i) {
            const int r = selRows[i];
            if (r < 0 || r >= count()) continue;
            if (r < insertRow) --insertRow;
            moving.prepend(takeItem(r));
        }
        insertRow = std::clamp(insertRow, 0, count());

        clearSelection();
        for (int i = 0; i < moving.size(); ++i) {
            insertItem(insertRow + i, moving[i]);
            moving[i]->setSelected(true);
        }
        if (!moving.isEmpty()) {
            setCurrentItem(moving.first(), QItemSelectionModel::Select);
        }

        doItemsLayout();
        viewport()->update();
        if (onReordered) onReordered();

        event->setDropAction(Qt::MoveAction);
        event->accept();
    }

    void paintEvent(QPaintEvent* event) override {
        QListWidget::paintEvent(event);
        if (m_dropInsertIndex >= 0 && count() > 0) {
            QPainter p(viewport());
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(indicatorColor, 3.5, Qt::SolidLine, Qt::RoundCap));
            if (m_dropInsertIndex < count()) {
                const QRect r = visualItemRect(item(m_dropInsertIndex));
                const int x = r.left() - 4;
                p.drawLine(x, r.top() + 6, x, r.bottom() - 6);
            } else {
                const QRect r = visualItemRect(item(count() - 1));
                const int x = r.right() + 4;
                p.drawLine(x, r.top() + 6, x, r.bottom() - 6);
            }
        }
    }

private:
    int m_dropInsertIndex = -1;
    int m_autoScrollDelta = 0;
    QPoint m_lastDragPos;
    QTimer m_autoScrollTimer;
};

PageOrganizerWidget::PageOrganizerWidget(DocumentManager* docManager, SettingsService* settings, QWidget* parent)
    : QWidget(parent), m_docManager(docManager), m_settings(settings) {
    setObjectName("OrganizerToolScreen");
    setAcceptDrops(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Header bar
    m_header = new ToolHeaderBar("Page Organizer", IconId::Layers, "Change file", this);

    auto makeHeaderIconBtn = [&](const QString& tip) {
        auto* b = new QPushButton(m_header);
        b->setObjectName("OrgHeaderIconBtn");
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

    m_moveToBtn = new QPushButton("Move to…", m_header);
    m_moveToBtn->setObjectName("ToolGhostBtn");
    m_moveToBtn->setToolTip("Jump selected page(s) directly to a page position (e.g. 1)");
    m_moveToBtn->setCursor(Qt::PointingHandCursor);

    m_extractBtn = new QPushButton("Extract selected", m_header);
    m_extractBtn->setObjectName("ToolGhostBtn");
    m_extractBtn->setCursor(Qt::PointingHandCursor);

    m_header->addRightWidget(m_undoBtn);
    m_header->addRightWidget(m_redoBtn);
    m_header->addRightWidget(m_moveToBtn);
    m_header->addRightWidget(m_extractBtn);
    root->addWidget(m_header);

    // Main two-column body: grid + floating action bar | right selection & save glass panel
    auto* body = new QHBoxLayout();
    body->setContentsMargins(24, 10, 24, 20);
    body->setSpacing(20);

    auto* leftCol = new QVBoxLayout();
    leftCol->setSpacing(10);

    auto* topGridRow = new QHBoxLayout();
    topGridRow->setSpacing(12);

    m_addPdfBtn = new QPushButton("+  Add PDF", this);
    m_addPdfBtn->setObjectName("ToolGhostBtn");
    m_addPdfBtn->setToolTip("Insert pages from another PDF into this workspace");
    m_addPdfBtn->setCursor(Qt::PointingHandCursor);
    connect(m_addPdfBtn, &QPushButton::clicked, this, &PageOrganizerWidget::promptAddPdfPages);
    topGridRow->addWidget(m_addPdfBtn);

    m_statusLabel = new QLabel(
        "Click \"Change file\" (or drop a PDF here). Drag pages to reorder, Ctrl+Click for multi-select, double-click to preview.",
        this);
    m_statusLabel->setObjectName("ToolFieldLabel");
    m_statusLabel->setWordWrap(true);
    topGridRow->addWidget(m_statusLabel, 1);
    leftCol->addLayout(topGridRow);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 0);
    m_progressBar->hide();
    leftCol->addWidget(m_progressBar);

    m_grid = new OrganizerGridWidget(this);
    m_grid->setObjectName("OrgThumbGrid");
    m_grid->onAboutToReorder = [this] { pushUndoSnapshot(); };
    m_grid->onReordered = [this] { relabelAllPages(); };
    connect(m_grid, &QListWidget::itemActivated, this, &PageOrganizerWidget::previewItem);
    connect(m_grid, &QListWidget::itemSelectionChanged, this, &PageOrganizerWidget::updateSelectionBar);
    leftCol->addWidget(m_grid, 1);

    // Floating rounded action bar centered under the thumbnail grid
    auto* barRow = new QHBoxLayout();
    barRow->addStretch(1);
    m_actionBar = new QFrame(this);
    m_actionBar->setObjectName("OrgActionBar");
    auto* abl = new QHBoxLayout(m_actionBar);
    abl->setContentsMargins(14, 7, 10, 7);
    abl->setSpacing(6);

    m_selectedCountLbl = new QLabel("0 selected", m_actionBar);
    m_selectedCountLbl->setObjectName("OrgSelCount");
    abl->addWidget(m_selectedCountLbl);
    abl->addSpacing(4);

    auto makeBarBtn = [&](const QString& txt, const QString& tip, const QString& objName = "OrgBarBtn") {
        auto* b = new QPushButton(txt, m_actionBar);
        b->setObjectName(objName);
        b->setToolTip(tip);
        b->setIconSize(QSize(14, 14));
        b->setCursor(Qt::PointingHandCursor);
        return b;
    };

    m_rotLeftBtn = makeBarBtn("Rotate left", "Rotate selected left 90°");
    m_rotRightBtn = makeBarBtn("Rotate right", "Rotate selected right 90°");
    m_moveLeftBtn = makeBarBtn("Move up", "Move selected page(s) earlier");
    m_moveRightBtn = makeBarBtn("Move down", "Move selected page(s) later");
    m_deleteBtn = makeBarBtn("Remove", "Delete selected pages", "OrgBarDangerBtn");

    abl->addWidget(m_rotLeftBtn);
    abl->addWidget(m_rotRightBtn);
    abl->addWidget(m_moveLeftBtn);
    abl->addWidget(m_moveRightBtn);
    abl->addWidget(m_deleteBtn);

    barRow->addWidget(m_actionBar);
    barRow->addStretch(1);
    leftCol->addLayout(barRow);

    body->addLayout(leftCol, 1);

    // Right glass selection & apply panel (fixed width prevents shake)
    m_rightPanel = new QFrame(this);
    m_rightPanel->setObjectName("ToolGlassPanel");
    m_rightPanel->setFixedWidth(276);
    m_rightPanel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    auto* rl = new QVBoxLayout(m_rightPanel);
    rl->setContentsMargins(18, 18, 18, 18);
    rl->setSpacing(12);

    auto* selLbl = new QLabel("Select pages", m_rightPanel);
    selLbl->setObjectName("ToolFieldLabel");
    rl->addWidget(selLbl);

    m_selectSeg = new ToolSegmentedControl({"All", "Odd", "Even"}, m_rightPanel);
    rl->addWidget(m_selectSeg);

    auto* rangeLbl = new QLabel("Custom range", m_rightPanel);
    rangeLbl->setObjectName("ToolFieldLabel");
    rl->addWidget(rangeLbl);

    m_rangeSelectEdit = new QLineEdit(m_rightPanel);
    m_rangeSelectEdit->setObjectName("ToolInput");
    m_rangeSelectEdit->setPlaceholderText("e.g. 2-5, 8");
    rl->addWidget(m_rangeSelectEdit);

    m_resultCard = new QFrame(m_rightPanel);
    m_resultCard->setObjectName("OrgResultCard");
    auto* rcard = new QVBoxLayout(m_resultCard);
    rcard->setContentsMargins(14, 12, 14, 12);
    rcard->setSpacing(2);
    auto* resCap = new QLabel("Result", m_resultCard);
    resCap->setObjectName("ToolFieldLabel");
    m_resultPagesLbl = new QLabel("0 pages", m_resultCard);
    m_resultPagesLbl->setObjectName("OrgResultVal");
    rcard->addWidget(resCap);
    rcard->addWidget(m_resultPagesLbl);
    rl->addWidget(m_resultCard);

    rl->addStretch(1);

    m_saveBtn = new QPushButton("Apply changes && save as…", m_rightPanel);
    m_saveBtn->setObjectName("ToolPrimaryBtn");
    m_saveBtn->setToolTip("Save organized pages as a new PDF file");
    m_saveBtn->setCursor(Qt::PointingHandCursor);
    rl->addWidget(m_saveBtn);

    auto* subRow = new QHBoxLayout();
    subRow->setSpacing(8);
    m_saveInPlaceBtn = new QPushButton("Save", m_rightPanel);
    m_saveInPlaceBtn->setObjectName("ToolGhostBtn");
    m_saveInPlaceBtn->setToolTip("Overwrite original PDF in place (Ctrl+S, asks confirmation)");
    m_saveInPlaceBtn->setCursor(Qt::PointingHandCursor);

    m_resetBtn = new QPushButton("Reset", m_rightPanel);
    m_resetBtn->setObjectName("ToolGhostBtn");
    m_resetBtn->setCursor(Qt::PointingHandCursor);

    subRow->addWidget(m_saveInPlaceBtn, 1);
    subRow->addWidget(m_resetBtn, 1);
    rl->addLayout(subRow);

    body->addWidget(m_rightPanel);
    root->addLayout(body, 1);

    // Connections
    connect(m_header, &ToolHeaderBar::backClicked, this, &PageOrganizerWidget::backRequested);
    connect(m_header, &ToolHeaderBar::actionClicked, this, &PageOrganizerWidget::openSourcePdf);
    connect(m_undoBtn, &QPushButton::clicked, this, &PageOrganizerWidget::undo);
    connect(m_redoBtn, &QPushButton::clicked, this, &PageOrganizerWidget::redo);
    connect(m_moveLeftBtn, &QPushButton::clicked, this, [this] { moveSelectedBy(-1); });
    connect(m_moveRightBtn, &QPushButton::clicked, this, [this] { moveSelectedBy(1); });
    connect(m_moveToBtn, &QPushButton::clicked, this, &PageOrganizerWidget::moveSelectedToPosition);
    connect(m_rotLeftBtn, &QPushButton::clicked, this, [this] { rotateSelected(-90); });
    connect(m_rotRightBtn, &QPushButton::clicked, this, [this] { rotateSelected(90); });
    connect(m_deleteBtn, &QPushButton::clicked, this, &PageOrganizerWidget::deleteSelected);
    connect(m_extractBtn, &QPushButton::clicked, this, &PageOrganizerWidget::extractSelected);
    connect(m_resetBtn, &QPushButton::clicked, this, [this] {
        if (m_grid->count() > 0) pushUndoSnapshot();
        rebuildGridFromOriginal();
    });
    connect(m_saveInPlaceBtn, &QPushButton::clicked, this, &PageOrganizerWidget::saveInPlace);
    connect(m_saveBtn, &QPushButton::clicked, this, &PageOrganizerWidget::saveOrganizedPdf);
    connect(m_selectSeg, &ToolSegmentedControl::currentIndexChanged, this, &PageOrganizerWidget::selectByPreset);
    connect(m_rangeSelectEdit, &QLineEdit::textEdited, this, &PageOrganizerWidget::selectByRangeText);

    updateSelectionBar();
    applyTheme(m_settings->theme());
}

void PageOrganizerWidget::setFileOpenChecker(std::function<bool(const QString&)> fn) {
    m_isFileOpenFn = std::move(fn);
}

void PageOrganizerWidget::setCloseOpenFileFn(std::function<bool(const QString&)> fn) {
    m_closeOpenFileFn = std::move(fn);
}

void PageOrganizerWidget::setPdfResolverFn(std::function<QString(const QString&)> fn) {
    m_resolvePdfFn = std::move(fn);
}

void PageOrganizerWidget::setSaveBackFn(std::function<QString(const QString&)> fn) {
    m_saveBackFn = std::move(fn);
}

void PageOrganizerWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    // Page Organizer = #A855F7 -> #7C3AED purple
    const ToolTokens t = ToolTokens::forTheme(m_theme, QColor("#A855F7"), QColor("#7C3AED"));
    const QString borderCss = t.isDark ? "rgba(255,255,255,0.12)" : t.border.name();
    setStyleSheet(buildToolScreenQss("OrganizerToolScreen", t) + QString(
        "QPushButton#OrgHeaderIconBtn {"
        "  background: %1; border: 1px solid %2; border-radius: 10px; padding: 0px;"
        "  min-width: 36px; max-width: 36px; min-height: 36px; max-height: 36px;"
        "}"
        "QPushButton#OrgHeaderIconBtn:hover { border-color: %3; background: %4; }"
        "QListWidget#OrgThumbGrid {"
        "  background: transparent; border: none; outline: none;"
        "}"
        "QListWidget#OrgThumbGrid::item {"
        "  border-radius: 12px; padding: 8px; border: 2px solid transparent; color: %5;"
        "}"
        "QListWidget#OrgThumbGrid::item:hover {"
        "  background: rgba(168, 85, 247, 0.10); border-color: rgba(168, 85, 247, 0.35);"
        "}"
        "QListWidget#OrgThumbGrid::item:selected {"
        "  background: rgba(168, 85, 247, 0.18); border: 2px solid %3; color: %6;"
        "}"
        "QFrame#OrgActionBar {"
        "  background: %1; border: 1px solid %2; border-radius: 16px;"
        "}"
        "QLabel#OrgSelCount { color: %6; font-size: 12.5px; font-weight: 700; background: transparent; padding: 0 4px; }"
        "QPushButton#OrgBarBtn {"
        "  background: %7; color: %6; border: 1px solid %2; border-radius: 9px;"
        "  padding: 6px 12px; font-size: 12px; font-weight: 500;"
        "}"
        "QPushButton#OrgBarBtn:hover { border-color: %3; background: %4; }"
        "QPushButton#OrgBarDangerBtn {"
        "  background: rgba(239, 68, 68, 0.14); color: #F87171; border: 1px solid rgba(239, 68, 68, 0.35);"
        "  border-radius: 9px; padding: 6px 12px; font-size: 12px; font-weight: 600;"
        "}"
        "QPushButton#OrgBarDangerBtn:hover { background: rgba(239, 68, 68, 0.25); }"
        "QFrame#OrgResultCard { background: %7; border: 1px solid %2; border-radius: 12px; }"
        "QLabel#OrgResultVal { color: %6; font-size: 20px; font-weight: 700; background: transparent; }"
    ).arg(t.panel.name(), borderCss, t.accent.name(), t.panelHover.name(),
          t.textSecondary.name(), t.textPrimary.name(), t.inputBg.name()));

    m_header->applyTokens(t);
    m_selectSeg->applyTokens(t);
    m_undoBtn->setIcon(Icons::get(IconId::Undo, t.textPrimary, 16));
    m_redoBtn->setIcon(Icons::get(IconId::Redo, t.textPrimary, 16));
    m_moveLeftBtn->setIcon(Icons::get(IconId::ArrowUp, t.textPrimary, 14));
    m_moveRightBtn->setIcon(Icons::get(IconId::ArrowDown, t.textPrimary, 14));
    m_rotLeftBtn->setIcon(Icons::get(IconId::RotateCcw, t.textPrimary, 14));
    m_rotRightBtn->setIcon(Icons::get(IconId::RotateCw, t.textPrimary, 14));
    m_deleteBtn->setIcon(Icons::get(IconId::Trash, QColor("#F87171"), 14));
    m_grid->indicatorColor = t.accent;
}

void PageOrganizerWidget::selectByPreset(int mode) {
    if (!m_grid || m_grid->count() == 0) return;
    m_grid->clearSelection();
    for (int i = 0; i < m_grid->count(); ++i) {
        const int oneBased = i + 1;
        const bool pick = (mode == 0)
            || (mode == 1 && (oneBased % 2 == 1))
            || (mode == 2 && (oneBased % 2 == 0));
        if (pick) {
            m_grid->item(i)->setSelected(true);
        }
    }
    updateSelectionBar();
}

void PageOrganizerWidget::selectByRangeText(const QString& text) {
    if (!m_grid || m_grid->count() == 0) return;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) return;
    auto parsed = PageRangeParser::parsePageList(trimmed, m_grid->count());
    if (parsed.isErr()) return;
    m_grid->clearSelection();
    for (int idx : parsed.value()) {
        if (idx >= 0 && idx < m_grid->count()) {
            m_grid->item(idx)->setSelected(true);
        }
    }
    updateSelectionBar();
}

void PageOrganizerWidget::updateSelectionBar() {
    if (!m_grid || !m_selectedCountLbl) return;
    const int sel = m_grid->selectedItems().size();
    m_selectedCountLbl->setText(QString("%1 selected").arg(sel));
}

void PageOrganizerWidget::dragEnterEvent(QDragEnterEvent* event) {
    if (!event->mimeData()->hasUrls()) return;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            event->acceptProposedAction();
            return;
        }
    }
}

void PageOrganizerWidget::dropEvent(QDropEvent* event) {
    QStringList pdfs;
    for (const QUrl& u : event->mimeData()->urls()) {
        if (u.isLocalFile() && u.toLocalFile().endsWith(".pdf", Qt::CaseInsensitive)) {
            pdfs.append(u.toLocalFile());
        }
    }
    if (pdfs.isEmpty()) return;
    if (m_sourcePath.isEmpty()) {
        loadPdfPath(pdfs.takeFirst());
    }
    for (const QString& p : pdfs) {
        appendPdfPages(p);
    }
}

void PageOrganizerWidget::openSourcePdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Open PDF to Organize", {}, "PDF Files (*.pdf)");
    if (!path.isEmpty()) loadPdfPath(path);
}

void PageOrganizerWidget::promptAddPdfPages() {
    const QStringList paths = QFileDialog::getOpenFileNames(
        this, "Add Pages from PDF", {}, "PDF Files (*.pdf)");
    for (const QString& p : paths) {
        if (m_sourcePath.isEmpty()) {
            loadPdfPath(p);
        } else {
            appendPdfPages(p);
        }
    }
}

QString PageOrganizerWidget::thumbCacheKey(const QString& path, int origIndex) {
    return path + QLatin1Char('#') + QString::number(origIndex);
}

void PageOrganizerWidget::cancelThumbnailWorkers(bool waitForExit) {
    ++m_thumbGen;
    if (waitForExit) {
        for (auto& fut : m_thumbFutures) {
            if (fut.isRunning()) {
                fut.waitForFinished();
            }
        }
        m_thumbFutures.clear();
    }
}

void PageOrganizerWidget::loadPdfPath(const QString& rawPath) {
    const QString path = m_resolvePdfFn ? m_resolvePdfFn(rawPath) : rawPath;
    if (path.isEmpty()) return;
    QpdfEngine qpdf;
    const auto pcRes = qpdf.getPageCount(path);
    if (pcRes.isErr()) {
        emit notifyRequested(QString("Could not open PDF: %1").arg(pcRes.error().message), 3);
        return;
    }
    cancelThumbnailWorkers(false);
    m_sourcePath = path;
    m_origPageCount = pcRes.value();
    m_thumbCache.clear();
    m_undoStack.clear();
    updateUndoRedoButtons();
    rebuildGridFromOriginal();
}

void PageOrganizerWidget::appendPdfPages(const QString& rawPath) {
    if (rawPath.isEmpty()) return;
    if (m_sourcePath.isEmpty()) {
        loadPdfPath(rawPath);
        return;
    }
    const QString path = m_resolvePdfFn ? m_resolvePdfFn(rawPath) : rawPath;
    if (path.isEmpty()) return;
    QpdfEngine qpdf;
    const auto pcRes = qpdf.getPageCount(path);
    if (pcRes.isErr()) {
        emit notifyRequested(QString("Could not add PDF: %1").arg(pcRes.error().message), 3);
        return;
    }
    const int addedCount = pcRes.value();
    if (addedCount <= 0) return;

    pushUndoSnapshot();
    const QIcon phIcon = makePlaceholderIcon();
    const QString fileName = QFileInfo(path).fileName();
    int firstNewRow = m_grid->count();
    for (int i = 0; i < addedCount; ++i) {
        auto* item = new QListWidgetItem(phIcon, QString("Page %1").arg(i + 1));
        item->setData(kRoleOrigIndex, i);
        item->setData(kRoleRotation, 0);
        item->setData(kRoleSourcePath, path);
        item->setToolTip(QString("%1 · Page %2").arg(fileName).arg(i + 1));
        item->setTextAlignment(Qt::AlignHCenter);
        const QString key = thumbCacheKey(path, i);
        if (m_thumbCache.contains(key)) {
            item->setIcon(makeUniformThumbIcon(m_thumbCache[key], 0));
        }
        m_grid->addItem(item);
    }
    m_grid->doItemsLayout();
    if (firstNewRow < m_grid->count()) {
        m_grid->scrollToItem(m_grid->item(firstNewRow));
    }
    relabelAllPages();
    startThumbnailRender(path, addedCount);
    emit notifyRequested(
        QString("Added %1 page%2 from %3").arg(addedCount).arg(addedCount == 1 ? "" : "s", fileName), 1);
}

PageOrganizerWidget::OrganizerSnapshot PageOrganizerWidget::captureState() const {
    OrganizerSnapshot snap;
    snap.reserve(m_grid->count());
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* it = m_grid->item(i);
        const QString src = it->data(kRoleSourcePath).toString();
        snap.append(PageState{
            src.isEmpty() ? m_sourcePath : src,
            it->data(kRoleOrigIndex).toInt(),
            it->data(kRoleRotation).toInt()
        });
    }
    return snap;
}

void PageOrganizerWidget::pushUndoSnapshot() {
    m_undoStack.push(captureState());
    updateUndoRedoButtons();
}

void PageOrganizerWidget::updateUndoRedoButtons() {
    if (m_undoBtn) m_undoBtn->setEnabled(m_undoStack.canUndo());
    if (m_redoBtn) m_redoBtn->setEnabled(m_undoStack.canRedo());
}

void PageOrganizerWidget::restoreState(const OrganizerSnapshot& state) {
    m_grid->clear();
    const QIcon phIcon = makePlaceholderIcon();
    for (const PageState& ps : state) {
        const QString src = ps.sourcePath.isEmpty() ? m_sourcePath : ps.sourcePath;
        auto* item = new QListWidgetItem(phIcon, QString("Page %1").arg(ps.origIndex + 1));
        item->setData(kRoleOrigIndex, ps.origIndex);
        item->setData(kRoleRotation, ps.rotation);
        item->setData(kRoleSourcePath, src);
        item->setToolTip(QString("%1 · Page %2").arg(QFileInfo(src).fileName()).arg(ps.origIndex + 1));
        item->setTextAlignment(Qt::AlignHCenter);
        const QString key = thumbCacheKey(src, ps.origIndex);
        if (m_thumbCache.contains(key)) {
            item->setIcon(makeUniformThumbIcon(m_thumbCache[key], ps.rotation));
        }
        m_grid->addItem(item);
    }
    m_grid->doItemsLayout();
    relabelAllPages();
    updateUndoRedoButtons();
}

void PageOrganizerWidget::undo() {
    if (auto prev = m_undoStack.undo(captureState()); prev.has_value()) {
        restoreState(*prev);
    }
}

void PageOrganizerWidget::redo() {
    if (auto next = m_undoStack.redo(captureState()); next.has_value()) {
        restoreState(*next);
    }
}

void PageOrganizerWidget::relabelAllPages() {
    int distinctSources = 0;
    QSet<QString> seen;
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* item = m_grid->item(i);
        const int orig = item->data(kRoleOrigIndex).toInt();
        const int rot = item->data(kRoleRotation).toInt();
        QString src = item->data(kRoleSourcePath).toString();
        if (src.isEmpty()) src = m_sourcePath;
        seen.insert(src);
        const bool isExternal = (!m_sourcePath.isEmpty() && src != m_sourcePath);
        QString lbl = QString("%1 · Page %2%3").arg(i + 1).arg(orig + 1).arg(isExternal ? " +" : "");
        if (rot != 0) lbl += QString(" (%1°)").arg(rot);
        item->setText(lbl);
        if (!src.isEmpty()) {
            item->setToolTip(QString("%1 · Page %2").arg(QFileInfo(src).fileName()).arg(orig + 1));
        }
    }
    distinctSources = seen.size();
    const int count = m_grid->count();
    if (m_resultPagesLbl) {
        m_resultPagesLbl->setText(QString("%1 page%2").arg(count).arg(count == 1 ? "" : "s"));
    }
    if (!m_sourcePath.isEmpty()) {
        if (m_header) {
            const QString chip = (distinctSources > 1)
                ? QString("%1 + %2 PDF · %3 page%4")
                      .arg(QFileInfo(m_sourcePath).fileName())
                      .arg(distinctSources - 1)
                      .arg(count)
                      .arg(count == 1 ? "" : "s")
                : QString("%1 · %2 page%3")
                      .arg(QFileInfo(m_sourcePath).fileName())
                      .arg(count)
                      .arg(count == 1 ? "" : "s");
            m_header->setFileChip(chip);
        }
        m_statusLabel->setText("Drag pages to reorder · Ctrl+Click for multi-select · Double-click to preview");
    }
    updateSelectionBar();
}

void PageOrganizerWidget::rebuildGridFromOriginal() {
    m_grid->clear();
    if (m_sourcePath.isEmpty() || m_origPageCount <= 0) return;

    const QIcon phIcon = makePlaceholderIcon();
    const QString fileName = QFileInfo(m_sourcePath).fileName();

    for (int i = 0; i < m_origPageCount; ++i) {
        auto* item = new QListWidgetItem(phIcon, QString("%1 · Page %2").arg(i + 1).arg(i + 1));
        item->setData(kRoleOrigIndex, i);
        item->setData(kRoleRotation, 0);
        item->setData(kRoleSourcePath, m_sourcePath);
        item->setToolTip(QString("%1 · Page %2").arg(fileName).arg(i + 1));
        item->setTextAlignment(Qt::AlignHCenter);
        const QString key = thumbCacheKey(m_sourcePath, i);
        if (m_thumbCache.contains(key)) {
            item->setIcon(makeUniformThumbIcon(m_thumbCache[key], 0));
        }
        m_grid->addItem(item);
    }
    relabelAllPages();
    startThumbnailRender(m_sourcePath, m_origPageCount);
}

void PageOrganizerWidget::startThumbnailRender(const QString& path, int count) {
    if (path.isEmpty() || count <= 0) return;
    const uint64_t gen = m_thumbGen.load(std::memory_order_relaxed);
    QFuture<void> fut = QtConcurrent::run([this, path, count, gen]() {
        auto* engine = m_docManager->renderEngine();
        auto openRes = engine->openDocument(path);
        if (openRes.isErr()) return;
        const uint64_t id = openRes.value().docId;
        for (int i = 0; i < count; ++i) {
            if (m_thumbGen.load(std::memory_order_relaxed) != gen) {
                break;
            }
            const QString key = thumbCacheKey(path, i);
            auto imgRes = engine->renderPage(id, i, 0.24, ReadingMode::Light);
            if (imgRes.isOk()) {
                QImage img = std::move(imgRes).value();
                QMetaObject::invokeMethod(this, [this, path, key, gen, i, img = std::move(img)]() {
                    if (m_thumbGen.load(std::memory_order_relaxed) != gen) return;
                    m_thumbCache.insert(key, img);
                    for (int row = 0; row < m_grid->count(); ++row) {
                        auto* item = m_grid->item(row);
                        const QString itemSrc = item->data(kRoleSourcePath).toString();
                        if ((itemSrc.isEmpty() ? m_sourcePath : itemSrc) == path &&
                            item->data(kRoleOrigIndex).toInt() == i) {
                            const int rot = item->data(kRoleRotation).toInt();
                            item->setIcon(makeUniformThumbIcon(img, rot));
                        }
                    }
                    m_grid->viewport()->update();
                }, Qt::QueuedConnection);
            }
        }
        engine->closeDocument(id);
    });
    m_thumbFutures.append(fut);
}

void PageOrganizerWidget::moveSelectedBy(int delta) {
    QList<int> sel;
    for (int i = 0; i < m_grid->count(); ++i) {
        if (m_grid->item(i)->isSelected()) sel.append(i);
    }
    if (sel.isEmpty()) return;
    pushUndoSnapshot();

    if (delta < 0) {
        for (int r : sel) {
            if (r > 0 && !m_grid->item(r - 1)->isSelected()) {
                auto* it = m_grid->takeItem(r);
                m_grid->insertItem(r - 1, it);
                it->setSelected(true);
            }
        }
    } else {
        for (int i = sel.size() - 1; i >= 0; --i) {
            const int r = sel[i];
            if (r < m_grid->count() - 1 && !m_grid->item(r + 1)->isSelected()) {
                auto* it = m_grid->takeItem(r);
                m_grid->insertItem(r + 1, it);
                it->setSelected(true);
            }
        }
    }
    m_grid->doItemsLayout();
    relabelAllPages();
}

void PageOrganizerWidget::moveSelectedToPosition() {
    QList<int> sel;
    for (int i = 0; i < m_grid->count(); ++i) {
        if (m_grid->item(i)->isSelected()) sel.append(i);
    }
    if (sel.isEmpty()) {
        emit notifyRequested("Select one or more pages first.", 2);
        return;
    }
    bool ok = false;
    const int targetPos1 = QInputDialog::getInt(
        this,
        "Move Selected Pages",
        QString("Move %1 selected page(s) to position (1–%2):").arg(sel.size()).arg(m_grid->count()),
        1, 1, m_grid->count(), 1, &ok);
    if (!ok) return;
    pushUndoSnapshot();

    int insertRow = targetPos1 - 1;
    QList<QListWidgetItem*> moving;
    moving.reserve(sel.size());
    for (int i = sel.size() - 1; i >= 0; --i) {
        const int r = sel[i];
        moving.prepend(m_grid->takeItem(r));
    }
    insertRow = std::clamp(insertRow, 0, m_grid->count());
    m_grid->clearSelection();
    for (int i = 0; i < moving.size(); ++i) {
        m_grid->insertItem(insertRow + i, moving[i]);
        moving[i]->setSelected(true);
    }
    m_grid->doItemsLayout();
    if (!moving.isEmpty()) m_grid->scrollToItem(moving.first());
    relabelAllPages();
}

void PageOrganizerWidget::previewItem(QListWidgetItem* item) {
    if (!item || m_sourcePath.isEmpty()) return;
    const QString src = item->data(kRoleSourcePath).toString();
    const QString effectiveSrc = src.isEmpty() ? m_sourcePath : src;
    const int origIdx = item->data(kRoleOrigIndex).toInt();
    const int rot = item->data(kRoleRotation).toInt();
    const int slot = m_grid->row(item);
    PagePreviewDialog dlg(m_docManager, effectiveSrc, origIdx, slot, rot, m_settings->theme(), this);
    dlg.exec();
}

void PageOrganizerWidget::rotateSelected(int deltaDegrees) {
    const auto selected = m_grid->selectedItems();
    if (selected.isEmpty()) return;
    pushUndoSnapshot();
    for (auto* item : selected) {
        const QString src = item->data(kRoleSourcePath).toString();
        const int orig = item->data(kRoleOrigIndex).toInt();
        const int newRot = (item->data(kRoleRotation).toInt() + deltaDegrees + 360) % 360;
        item->setData(kRoleRotation, newRot);
        const QString key = thumbCacheKey(src.isEmpty() ? m_sourcePath : src, orig);
        if (m_thumbCache.contains(key)) {
            item->setIcon(makeUniformThumbIcon(m_thumbCache[key], newRot));
        }
    }
    relabelAllPages();
}

void PageOrganizerWidget::deleteSelected() {
    const auto selected = m_grid->selectedItems();
    if (selected.isEmpty()) return;
    if (selected.size() >= m_grid->count()) {
        emit notifyRequested("Cannot delete every page from the document.", 2);
        return;
    }
    pushUndoSnapshot();
    for (auto* item : selected) delete item;
    m_grid->doItemsLayout();
    relabelAllPages();
}

void PageOrganizerWidget::extractSelected() {
    const auto selected = m_grid->selectedItems();
    if (selected.isEmpty() || m_sourcePath.isEmpty()) {
        emit notifyRequested("Select one or more pages to extract.", 2);
        return;
    }
    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    QString savePath = QFileDialog::getSaveFileName(
        this, "Extract Selected Pages As", m_settings->defaultOutputFolder() + "/" + base + "_selected.pdf", "PDF Files (*.pdf)");
    if (savePath.isEmpty()) return;
    if (!savePath.endsWith(".pdf", Qt::CaseInsensitive)) savePath += ".pdf";

    if (m_isFileOpenFn && m_isFileOpenFn(savePath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                .arg(QFileInfo(savePath).fileName()),
            2);
        return;
    }

    QVector<MultiPdfPageSpec> specs;
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* item = m_grid->item(i);
        if (item->isSelected()) {
            const QString itemSrc = item->data(kRoleSourcePath).toString();
            specs.append(MultiPdfPageSpec{
                itemSrc.isEmpty() ? m_sourcePath : itemSrc,
                item->data(kRoleOrigIndex).toInt(),
                item->data(kRoleRotation).toInt()
            });
        }
    }

    m_progressBar->show();
    (void)QtConcurrent::run([this, specs, savePath]() {
        QpdfEngine qpdf;
        const auto res = qpdf.assemblePages(specs, savePath, false);
        const int n = static_cast<int>(specs.size());
        QMetaObject::invokeMethod(this, [this, res, savePath, n]() {
            m_progressBar->hide();
            if (res.isOk()) {
                emit notifyRequested(QString("Extracted %1 page(s) to %2").arg(n).arg(QFileInfo(savePath).fileName()), 1);
                emit openGeneratedPdfRequested(savePath);
            } else {
                emit notifyRequested(QString("Extract failed: %1").arg(res.error().message), 3);
            }
        }, Qt::QueuedConnection);
    });
}

void PageOrganizerWidget::saveInPlace() {
    if (m_sourcePath.isEmpty() || m_grid->count() == 0) {
        emit notifyRequested("Open a PDF in Page Organizer first.", 2);
        return;
    }

    const QString fileName = QFileInfo(m_sourcePath).fileName();
    const bool isOpen = m_isFileOpenFn && m_isFileOpenFn(m_sourcePath);
    const QString prompt = isOpen
        ? QString("Save changes directly to the original file?\n\n%1\n\nIt is currently open in PDF Reader — choosing Yes will close that tab, safely replace the file, and reload the updated PDF.").arg(fileName)
        : QString("Save changes directly to the original file?\n\n%1\n\nThis will replace the original PDF on disk with your current page order, rotations, and deletions.").arg(fileName);

    const auto ans = QMessageBox::warning(
        this,
        "Confirm Save In Place",
        prompt,
        QMessageBox::Save | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (ans != QMessageBox::Save) {
        return;
    }

    if (isOpen && m_closeOpenFileFn) {
        m_closeOpenFileFn(m_sourcePath);
    }

    // Stop any running background thumbnail loops and wait for them to close their file handles
    // so Windows allows replacing the file immediately on the first Save click.
    cancelThumbnailWorkers(true);

    QVector<MultiPdfPageSpec> specs;
    specs.reserve(m_grid->count());
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* item = m_grid->item(i);
        const QString itemSrc = item->data(kRoleSourcePath).toString();
        specs.append(MultiPdfPageSpec{
            itemSrc.isEmpty() ? m_sourcePath : itemSrc,
            item->data(kRoleOrigIndex).toInt(),
            item->data(kRoleRotation).toInt()
        });
    }

    m_progressBar->show();
    m_saveInPlaceBtn->setEnabled(false);
    m_saveBtn->setEnabled(false);
    const QString src = m_sourcePath;
    (void)QtConcurrent::run([this, src, specs]() {
        QpdfEngine qpdf;
        const auto res = qpdf.assemblePages(specs, src, true);
        QMetaObject::invokeMethod(this, [this, res, src]() {
            m_progressBar->hide();
            m_saveInPlaceBtn->setEnabled(true);
            m_saveBtn->setEnabled(true);
            if (res.isOk()) {
                const QString finalPath = m_saveBackFn ? m_saveBackFn(src) : src;
                if (finalPath.isEmpty()) {
                    return;
                }
                emit notifyRequested(QString("Saved changes in place to %1").arg(QFileInfo(finalPath).fileName()), 1);
                loadPdfPath(src);
                emit openGeneratedPdfRequested(finalPath);
            } else {
                emit notifyRequested(QString("Save in place failed: %1").arg(res.error().message), 3);
            }
        }, Qt::QueuedConnection);
    });
}

void PageOrganizerWidget::saveOrganizedPdf() {
    if (m_sourcePath.isEmpty() || m_grid->count() == 0) {
        emit notifyRequested("Open a PDF first.", 2);
        return;
    }
    const QString base = QFileInfo(m_sourcePath).completeBaseName();
    QString savePath = QFileDialog::getSaveFileName(
        this, "Save Organized PDF As", m_settings->defaultOutputFolder() + "/" + base + "_organized.pdf", "PDF Files (*.pdf)");
    if (savePath.isEmpty()) return;
    if (!savePath.endsWith(".pdf", Qt::CaseInsensitive)) savePath += ".pdf";

    if (m_isFileOpenFn && m_isFileOpenFn(savePath)) {
        emit notifyRequested(
            QString("\"%1\" is currently open in PDF Reader. Close its tab (Ctrl+W) or choose a different name.")
                .arg(QFileInfo(savePath).fileName()),
            2);
        return;
    }

    QVector<MultiPdfPageSpec> specs;
    specs.reserve(m_grid->count());
    for (int i = 0; i < m_grid->count(); ++i) {
        auto* item = m_grid->item(i);
        const QString itemSrc = item->data(kRoleSourcePath).toString();
        specs.append(MultiPdfPageSpec{
            itemSrc.isEmpty() ? m_sourcePath : itemSrc,
            item->data(kRoleOrigIndex).toInt(),
            item->data(kRoleRotation).toInt()
        });
    }

    m_progressBar->show();
    m_saveBtn->setEnabled(false);
    (void)QtConcurrent::run([this, specs, savePath]() {
        QpdfEngine qpdf;
        const auto res = qpdf.assemblePages(specs, savePath, false);
        QMetaObject::invokeMethod(this, [this, res, savePath]() {
            m_progressBar->hide();
            m_saveBtn->setEnabled(true);
            if (res.isOk()) {
                emit notifyRequested(QString("Saved organized PDF to %1").arg(QFileInfo(savePath).fileName()), 1);
                emit openGeneratedPdfRequested(savePath);
            } else {
                emit notifyRequested(QString("Save failed: %1").arg(res.error().message), 3);
            }
        }, Qt::QueuedConnection);
    });
}

} // namespace pdfstudio
