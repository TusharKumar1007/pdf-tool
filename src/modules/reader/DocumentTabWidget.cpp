#include "core/PageRangeParser.hpp"
#include "engines/ocr/OcrEngine.hpp"
#include "modules/reader/DocumentTabWidget.hpp"
#include "modules/reader/LinksDialog.hpp"
#include "modules/reader/PrintDialog.hpp"
#include "modules/reader/SignatureDialog.hpp"
#include "settings/ThemeService.hpp"
#include "ui/Icons.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QEasingCurve>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPrintDialog>
#include <QPrinter>
#include <QProgressDialog>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QShortcut>
#include <QSplitter>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>

namespace pdfstudio {

namespace {
QFrame* makeDivider(QWidget* parent) {
    auto* div = new QFrame(parent);
    div->setObjectName("VDivider");
    div->setFixedHeight(22);
    return div;
}

void showFloatingPill(QWidget* anchor, const QString& text, bool success) {
    if (!anchor) return;
    auto* pill = new QFrame(anchor);
    pill->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    pill->setAttribute(Qt::WA_DeleteOnClose, true);
    const QString borderCol = success ? "rgba(16, 185, 129, 0.55)" : "rgba(245, 158, 11, 0.55)";
    const QString dotBg = success ? "#10B981" : "#F59E0B";
    pill->setStyleSheet(QString(
        "QFrame { background: rgba(15, 23, 42, 0.94); border: 1px solid %1; border-radius: 18px; }"
        "QLabel { color: #F8FAFC; font-size: 12.5px; font-weight: 600; background: transparent; border: none; }")
        .arg(borderCol));
    auto* lay = new QHBoxLayout(pill);
    lay->setContentsMargins(14, 8, 16, 8);
    lay->setSpacing(8);
    auto* dot = new QLabel(success ? "✓" : "!", pill);
    dot->setFixedSize(20, 20);
    dot->setAlignment(Qt::AlignCenter);
    dot->setStyleSheet(QString(
        "background: %1; color: #FFFFFF; border-radius: 10px; font-size: 12px; font-weight: 700;").arg(dotBg));
    auto* lbl = new QLabel(text, pill);
    lay->addWidget(dot);
    lay->addWidget(lbl);
    pill->adjustSize();

    const int x = (anchor->width() - pill->width()) / 2;
    const int endY = anchor->height() - pill->height() - 28;
    const int startY = endY + 26;
    pill->move(x, startY);

    auto* eff = new QGraphicsOpacityEffect(pill);
    eff->setOpacity(0.0);
    pill->setGraphicsEffect(eff);
    pill->show();
    pill->raise();

    auto* slideIn = new QPropertyAnimation(pill, "pos", pill);
    slideIn->setDuration(190);
    slideIn->setStartValue(QPoint(x, startY));
    slideIn->setEndValue(QPoint(x, endY));
    slideIn->setEasingCurve(QEasingCurve::OutCubic);
    slideIn->start(QAbstractAnimation::DeleteWhenStopped);

    auto* fadeIn = new QPropertyAnimation(eff, "opacity", pill);
    fadeIn->setDuration(170);
    fadeIn->setStartValue(0.0);
    fadeIn->setEndValue(1.0);
    fadeIn->start(QAbstractAnimation::DeleteWhenStopped);

    QTimer::singleShot(1800, pill, [pill, eff, x, endY] {
        auto* fadeOut = new QPropertyAnimation(eff, "opacity", pill);
        fadeOut->setDuration(240);
        fadeOut->setStartValue(1.0);
        fadeOut->setEndValue(0.0);
        auto* slideOut = new QPropertyAnimation(pill, "pos", pill);
        slideOut->setDuration(240);
        slideOut->setStartValue(QPoint(x, endY));
        slideOut->setEndValue(QPoint(x, endY + 18));
        slideOut->setEasingCurve(QEasingCurve::InCubic);
        QObject::connect(fadeOut, &QPropertyAnimation::finished, pill, &QWidget::close);
        fadeOut->start(QAbstractAnimation::DeleteWhenStopped);
        slideOut->start(QAbstractAnimation::DeleteWhenStopped);
    });
}

class SnipOcrOverlay : public QWidget {
public:
    explicit SnipOcrOverlay(QWidget* targetViewport)
        : QWidget(targetViewport), m_target(targetViewport) {
        setCursor(Qt::CrossCursor);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setGeometry(targetViewport->rect());
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_DeleteOnClose, true);
        // Intercept Esc at the app event filter level before MainWindow's F11 shortcut
        // (avoids Qt "Ambiguous shortcut overload" between two QShortcut(Key_Escape) objects).
        qApp->installEventFilter(this);
    }

    ~SnipOcrOverlay() override {
        qApp->removeEventFilter(this);
    }

    std::function<void(const QRect& rect)> onSnipped;
    std::function<void()> onCancelled;

protected:
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(e);
            if (ke->key() == Qt::Key_Escape) {
                e->accept();
                if (e->type() == QEvent::KeyPress) {
                    if (onCancelled) onCancelled();
                    close();
                }
                return true;
            }
        }
        return false;
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::RightButton) {
            if (onCancelled) onCancelled();
            close();
            return;
        }
        if (e->button() != Qt::LeftButton) return;
        m_dragging = true;
        m_start = e->pos();
        m_end = e->pos();
        update();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!m_dragging) return;
        m_end = e->pos();
        update();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (!m_dragging || e->button() != Qt::LeftButton) return;
        m_dragging = false;
        const QRect sel = QRect(m_start, m_end).normalized().intersected(rect());
        hide();
        if (sel.width() >= 10 && sel.height() >= 8) {
            if (onSnipped) onSnipped(sel);
        } else if (onCancelled) {
            onCancelled();
        }
        close();
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (e->key() == Qt::Key_Escape) {
            if (onCancelled) onCancelled();
            close();
        }
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (m_dragging) {
            const QRect sel = QRect(m_start, m_end).normalized();
            // Clear translucent green tint with dashed border so underlying text stays 100% visible
            p.setPen(QPen(QColor("#10B981"), 2.0, Qt::DashLine));
            p.setBrush(QColor(16, 185, 129, 34));
            p.drawRect(sel);
        } else {
            const QString hint = "Drag over any text region to copy with OCR  ·  Esc to cancel";
            p.setFont(QFont("Segoe UI", 10, QFont::DemiBold));
            const QFontMetrics fm(p.font());
            const QRect pill((width() - fm.horizontalAdvance(hint) - 28) / 2, 16,
                             fm.horizontalAdvance(hint) + 28, 30);
            p.setPen(QPen(QColor(16, 185, 129, 140), 1.0));
            p.setBrush(QColor(15, 23, 42, 230));
            p.drawRoundedRect(pill, 15, 15);
            p.setPen(Qt::white);
            p.drawText(pill, Qt::AlignCenter, hint);
        }
    }

private:
    QWidget* m_target = nullptr;
    bool m_dragging = false;
    QPoint m_start;
    QPoint m_end;
};

void showOcrResultDialog(QWidget* parent, QWidget* toastAnchor, const OcrPageResult& ocr) {
    static bool s_autoCopy = false;

    auto* dlg = new QDialog(parent);
    dlg->setAttribute(Qt::WA_DeleteOnClose, true);
    dlg->setWindowTitle("OCR Result");
    dlg->setMinimumSize(360, 420);
    dlg->resize(400, 460);
    dlg->setStyleSheet(
        "QDialog { background: #141724; color: #F1F5F9; }"
        "QLabel#OcrResTitle { color: #F8FAFC; font-size: 16px; font-weight: 700; }"
        "QLabel#OcrResMeta { color: #94A3B8; font-size: 11.5px; }"
        "QPlainTextEdit#OcrResText {"
        "  background: #1C2032; color: #F8FAFC; border: 1px solid rgba(255,255,255,0.10);"
        "  border-radius: 10px; padding: 10px 12px; font-size: 13.5px; selection-background-color: #10B981;"
        "}"
        "QFrame#OcrResSep { background: rgba(255,255,255,0.08); border: none; }"
        "QCheckBox#OcrResCheck { color: #CBD5E1; font-size: 12.5px; spacing: 8px; }"
        "QPushButton#OcrCopyAllBtn {"
        "  background: #10B981; color: #FFFFFF; border: none; border-radius: 10px;"
        "  min-height: 40px; font-size: 13.5px; font-weight: 700;"
        "}"
        "QPushButton#OcrCopyAllBtn:hover { background: #059669; }");

    auto* root = new QVBoxLayout(dlg);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(12);

    auto* hdr = new QHBoxLayout();
    hdr->setSpacing(8);
    auto* iconLbl = new QLabel(dlg);
    iconLbl->setPixmap(Icons::get(IconId::ScanText, QColor("#10B981"), 20).pixmap(20, 20));
    auto* titleLbl = new QLabel("Result", dlg);
    titleLbl->setObjectName("OcrResTitle");
    auto* metaLbl = new QLabel(QString("%1 word%2")
                                   .arg(ocr.words.size())
                                   .arg(ocr.words.size() == 1 ? "" : "s"),
                               dlg);
    metaLbl->setObjectName("OcrResMeta");
    hdr->addWidget(iconLbl);
    hdr->addWidget(titleLbl);
    hdr->addStretch(1);
    hdr->addWidget(metaLbl);
    root->addLayout(hdr);

    auto* textBox = new QPlainTextEdit(dlg);
    textBox->setObjectName("OcrResText");
    root->addWidget(textBox, 1);

    auto* sep = new QFrame(dlg);
    sep->setObjectName("OcrResSep");
    sep->setFixedHeight(1);
    root->addWidget(sep);

    auto* singleLineChk = new QCheckBox("Single line", dlg);
    singleLineChk->setObjectName("OcrResCheck");
    auto* sepParaChk = new QCheckBox("Separate paragraphs", dlg);
    sepParaChk->setObjectName("OcrResCheck");
    sepParaChk->setChecked(true);
    auto* autoCopyChk = new QCheckBox("Copy recognized text automatically", dlg);
    autoCopyChk->setObjectName("OcrResCheck");
    autoCopyChk->setChecked(s_autoCopy);
    root->addWidget(singleLineChk);
    root->addWidget(sepParaChk);
    root->addWidget(autoCopyChk);

    auto* copyBtn = new QPushButton("  Copy all", dlg);
    copyBtn->setObjectName("OcrCopyAllBtn");
    copyBtn->setIcon(Icons::get(IconId::Copy, Qt::white, 16));
    copyBtn->setIconSize(QSize(16, 16));
    copyBtn->setCursor(Qt::PointingHandCursor);
    root->addWidget(copyBtn);

    QStringList rawLines;
    for (const auto& l : ocr.lines) {
        const QString t = l.text.trimmed();
        if (!t.isEmpty()) rawLines.append(t);
    }
    if (rawLines.isEmpty() && !ocr.fullText.trimmed().isEmpty()) {
        rawLines = ocr.fullText.trimmed().split('\n');
    }

    auto formatText = [rawLines, singleLineChk, sepParaChk, textBox] {
        QString formatted;
        if (singleLineChk->isChecked()) {
            formatted = rawLines.join(' ');
        } else if (sepParaChk->isChecked()) {
            formatted = rawLines.join("\n\n");
        } else {
            formatted = rawLines.join('\n');
        }
        textBox->setPlainText(formatted);
    };
    QObject::connect(singleLineChk, &QCheckBox::toggled, dlg, [sepParaChk, formatText](bool on) {
        if (on) sepParaChk->setChecked(false);
        formatText();
    });
    QObject::connect(sepParaChk, &QCheckBox::toggled, dlg, [singleLineChk, formatText](bool on) {
        if (on) singleLineChk->setChecked(false);
        formatText();
    });
    QObject::connect(autoCopyChk, &QCheckBox::toggled, dlg, [](bool on) {
        s_autoCopy = on;
    });
    formatText();

    if (s_autoCopy && !textBox->toPlainText().trimmed().isEmpty()) {
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->setText(textBox->toPlainText());
        }
        showFloatingPill(toastAnchor, "Copied region text", true);
    }

    QObject::connect(copyBtn, &QPushButton::clicked, dlg, [textBox, copyBtn, toastAnchor] {
        if (QClipboard* cb = QApplication::clipboard()) {
            cb->setText(textBox->toPlainText());
        }
        copyBtn->setText("  ✓ Copied!");
        showFloatingPill(toastAnchor, "Copied region text", true);
        QTimer::singleShot(1400, copyBtn, [copyBtn] { copyBtn->setText("  Copy all"); });
    });

    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}
} // namespace

DocumentTabWidget::DocumentTabWidget(const DocumentInfo& info,
                                     DocumentManager* docManager,
                                     SearchService* searchService,
                                     SettingsService* settings,
                                     QWidget* parent)
    : QWidget(parent),
      m_info(info),
      m_docManager(docManager),
      m_searchService(searchService) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Modern grouped reader toolbar
    auto* toolbar = new QWidget(this);
    toolbar->setObjectName("Toolbar");
    toolbar->setFixedHeight(48);
    auto* tb = new QHBoxLayout(toolbar);
    tb->setContentsMargins(10, 6, 12, 6);
    tb->setSpacing(4);

    // Panel toggles
    m_sidebarToggleBtn = new QPushButton(toolbar);
    m_sidebarToggleBtn->setObjectName("IconButton");
    m_sidebarToggleBtn->setIconSize(QSize(17, 17));
    m_sidebarToggleBtn->setCheckable(true);
    m_sidebarToggleBtn->setChecked(true);
    m_sidebarToggleBtn->setToolTip("Show/hide sidebar (Ctrl+B)");
    m_sidebarToggleBtn->setCursor(Qt::PointingHandCursor);

    m_thumbToggleBtn = new QPushButton(toolbar);
    m_thumbToggleBtn->setObjectName("IconButton");
    m_thumbToggleBtn->setIconSize(QSize(16, 16));
    m_thumbToggleBtn->setCheckable(true);
    m_thumbToggleBtn->setChecked(true);
    m_thumbToggleBtn->setToolTip("Show/hide page thumbnails");
    m_thumbToggleBtn->setCursor(Qt::PointingHandCursor);

    // Page navigation group
    m_prevBtn = new QPushButton(toolbar);
    m_prevBtn->setObjectName("IconButton");
    m_prevBtn->setIconSize(QSize(16, 16));
    m_prevBtn->setToolTip("Previous page");
    m_prevBtn->setCursor(Qt::PointingHandCursor);

    m_pageSpin = new QSpinBox(toolbar);
    m_pageSpin->setObjectName("PageSpin");
    m_pageSpin->setRange(1, std::max(1, info.pageCount));
    m_pageSpin->setValue(1);
    m_pageSpin->setFixedWidth(52);
    m_pageSpin->setAlignment(Qt::AlignCenter);
    m_pageSpin->setButtonSymbols(QAbstractSpinBox::NoButtons);

    m_pageTotalLabel = new QLabel(QString(" / %1").arg(info.pageCount), toolbar);
    m_pageTotalLabel->setObjectName("SecondaryText");
    m_pageTotalLabel->setStyleSheet("font-size: 12.5px; padding-right: 4px;");

    m_nextBtn = new QPushButton(toolbar);
    m_nextBtn->setObjectName("IconButton");
    m_nextBtn->setIconSize(QSize(16, 16));
    m_nextBtn->setToolTip("Next page");
    m_nextBtn->setCursor(Qt::PointingHandCursor);

    // Zoom group
    m_zoomOutBtn = new QPushButton(toolbar);
    m_zoomOutBtn->setObjectName("IconButton");
    m_zoomOutBtn->setIconSize(QSize(16, 16));
    m_zoomOutBtn->setToolTip("Zoom out (Ctrl+−)");
    m_zoomOutBtn->setCursor(Qt::PointingHandCursor);

    m_zoomLabel = new QLabel("100%", toolbar);
    m_zoomLabel->setObjectName("ZoomLabel");
    m_zoomLabel->setFixedWidth(48);
    m_zoomLabel->setAlignment(Qt::AlignCenter);

    m_zoomInBtn = new QPushButton(toolbar);
    m_zoomInBtn->setObjectName("IconButton");
    m_zoomInBtn->setIconSize(QSize(16, 16));
    m_zoomInBtn->setToolTip("Zoom in (Ctrl++)");
    m_zoomInBtn->setCursor(Qt::PointingHandCursor);

    m_fitWidthBtn = new QPushButton(toolbar);
    m_fitWidthBtn->setObjectName("IconButton");
    m_fitWidthBtn->setIconSize(QSize(16, 16));
    m_fitWidthBtn->setCheckable(true);
    m_fitWidthBtn->setToolTip("Fit every page to width");
    m_fitWidthBtn->setCursor(Qt::PointingHandCursor);

    m_fitPageBtn = new QPushButton(toolbar);
    m_fitPageBtn->setObjectName("IconButton");
    m_fitPageBtn->setIconSize(QSize(16, 16));
    m_fitPageBtn->setCheckable(true);
    m_fitPageBtn->setToolTip("Fit whole page");
    m_fitPageBtn->setCursor(Qt::PointingHandCursor);

    // Layout & reading mode selectors
    m_layoutCombo = new QComboBox(toolbar);
    m_layoutCombo->addItems({"Continuous", "Single Page", "Two Page"});
    m_layoutCombo->setMinimumWidth(148);
    m_layoutCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_layoutCombo->setToolTip("Page layout");

    m_modeCombo = new QComboBox(toolbar);
    m_modeCombo->addItems({"Light", "Dark", "Eye Comfort"});
    m_modeCombo->setMinimumWidth(152);
    m_modeCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_modeCombo->setCurrentIndex(static_cast<int>(settings->defaultReadingMode()));
    m_modeCombo->setToolTip("Non-destructive reading mode");

    // Utility actions (right-aligned)
    m_findBtn = new QPushButton("  Find", toolbar);
    m_findBtn->setObjectName("ToolbarChip");
    m_findBtn->setIconSize(QSize(15, 15));
    m_findBtn->setToolTip("Search text (Ctrl+F)");
    m_findBtn->setCursor(Qt::PointingHandCursor);

    auto* ocrSnipBtn = new QPushButton("  OCR Snip", toolbar);
    ocrSnipBtn->setObjectName("ToolbarChip");
    ocrSnipBtn->setIcon(Icons::get(IconId::ScanText, QColor("#94A3B8"), 15));
    ocrSnipBtn->setIconSize(QSize(15, 15));
    ocrSnipBtn->setCheckable(true);
    ocrSnipBtn->setToolTip("Drag a box over any scanned region to copy its text with offline OCR");
    ocrSnipBtn->setCursor(Qt::PointingHandCursor);
    ocrSnipBtn->setVisible(OcrEngine::isAvailable());
    connect(ocrSnipBtn, &QPushButton::clicked, this, [this, ocrSnipBtn](bool checked) {
        if (!checked) return;
        auto* overlay = new SnipOcrOverlay(m_viewport);
        overlay->onCancelled = [ocrSnipBtn] { ocrSnipBtn->setChecked(false); };
        overlay->onSnipped = [this, ocrSnipBtn](const QRect& selRect) {
            ocrSnipBtn->setChecked(false);
            QImage crop = m_viewport->grab(selRect).toImage();
            if (crop.isNull()) return;
            // Upscale small snips so offline OCR reads small printed fonts cleanly
            if (crop.height() < 120) {
                crop = crop.scaled(crop.width() * 2, crop.height() * 2,
                                   Qt::KeepAspectRatio, Qt::SmoothTransformation);
            }
            auto* watcher = new QFutureWatcher<Result<OcrPageResult>>(this);
            connect(watcher, &QFutureWatcher<Result<OcrPageResult>>::finished, this, [this, watcher] {
                const auto res = watcher->result();
                watcher->deleteLater();
                if (res.isErr() || res.value().fullText.trimmed().isEmpty()) {
                    showFloatingPill(m_viewport, "No text detected in region", false);
                    return;
                }
                showOcrResultDialog(this, m_viewport, res.value());
            });
            watcher->setFuture(QtConcurrent::run([crop]() {
                return OcrEngine::recognizeImage(crop);
            }));
        };
        overlay->show();
        overlay->raise();
        overlay->setFocus();
    });

    m_annotateBtn = new QPushButton("  Annotate", toolbar);
    m_annotateBtn->setObjectName("ToolbarChip");
    m_annotateBtn->setCheckable(true);
    m_annotateBtn->setIconSize(QSize(15, 15));
    m_annotateBtn->setToolTip("Show/hide annotation tools");
    m_annotateBtn->setCursor(Qt::PointingHandCursor);

    m_printBtn = new QPushButton(toolbar);
    m_printBtn->setObjectName("IconButton");
    m_printBtn->setIconSize(QSize(16, 16));
    m_printBtn->setToolTip("Print PDF (Ctrl+P)");
    m_printBtn->setCursor(Qt::PointingHandCursor);

    m_toolsBtn = new QPushButton("  Tools", toolbar);
    m_toolsBtn->setObjectName("ToolbarChip");
    m_toolsBtn->setCheckable(true);
    m_toolsBtn->setChecked(false);
    m_toolsBtn->setIconSize(QSize(15, 15));
    m_toolsBtn->setToolTip("Show/hide Tools panel");
    m_toolsBtn->setCursor(Qt::PointingHandCursor);

    m_infoBtn = new QPushButton(toolbar);
    m_infoBtn->setObjectName("IconButton");
    m_infoBtn->setIconSize(QSize(17, 17));
    m_infoBtn->setToolTip("Document properties");
    m_infoBtn->setCursor(Qt::PointingHandCursor);

    tb->addWidget(m_sidebarToggleBtn);
    tb->addWidget(m_thumbToggleBtn);
    tb->addWidget(makeDivider(toolbar));
    tb->addWidget(m_prevBtn);
    tb->addSpacing(2);
    tb->addWidget(m_pageSpin);
    tb->addWidget(m_pageTotalLabel);
    tb->addWidget(m_nextBtn);
    tb->addWidget(makeDivider(toolbar));
    tb->addWidget(m_zoomOutBtn);
    tb->addWidget(m_zoomLabel);
    tb->addWidget(m_zoomInBtn);
    tb->addSpacing(2);
    tb->addWidget(m_fitWidthBtn);
    tb->addWidget(m_fitPageBtn);
    tb->addWidget(makeDivider(toolbar));
    tb->addWidget(m_layoutCombo);
    tb->addSpacing(4);
    tb->addWidget(m_modeCombo);
    tb->addStretch(1);
    tb->addWidget(ocrSnipBtn);
    tb->addWidget(m_findBtn);
    tb->addWidget(m_annotateBtn);
    tb->addWidget(m_printBtn);
    tb->addWidget(m_toolsBtn);
    tb->addWidget(m_infoBtn);

    auto* toolbarScroll = new QScrollArea(this);
    toolbarScroll->setWidgetResizable(true);
    toolbarScroll->setFrameShape(QFrame::NoFrame);
    toolbarScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    toolbarScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    toolbarScroll->setFixedHeight(48);
    toolbarScroll->setWidget(toolbar);
    root->addWidget(toolbarScroll);

    m_searchBar = new SearchBar(this);
    root->addWidget(m_searchBar);

    m_annotToolbar = new AnnotationToolbar(this);
    m_annotToolbar->hide();
    root->addWidget(m_annotToolbar);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setObjectName("ReaderSplitter");
    splitter->setHandleWidth(4);
    splitter->setChildrenCollapsible(true);

    // Left panel host: resizable segmented switcher between Thumbnails and Outline (TOC)
    m_leftPanelHost = new QWidget(splitter);
    m_leftPanelHost->setObjectName("LeftPanelHost");
    m_leftPanelHost->setMinimumWidth(195);
    m_leftPanelHost->setMaximumWidth(480);
    auto* lpLayout = new QVBoxLayout(m_leftPanelHost);
    lpLayout->setContentsMargins(0, 0, 0, 0);
    lpLayout->setSpacing(0);

    auto* tabStrip = new QWidget(m_leftPanelHost);
    tabStrip->setObjectName("LeftPanelSwitchBar");
    auto* tsLayout = new QHBoxLayout(tabStrip);
    tsLayout->setContentsMargins(6, 6, 6, 6);
    tsLayout->setSpacing(4);

    auto makeSideTab = [tabStrip](const QString& label, bool checked) {
        auto* btn = new QToolButton(tabStrip);
        btn->setObjectName("LeftPanelTab");
        btn->setText(label);
        btn->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        btn->setIconSize(QSize(15, 15));
        btn->setCheckable(true);
        btn->setChecked(checked);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setFixedHeight(44);
        btn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return btn;
    };

    m_leftThumbsBtn = makeSideTab("Pages", true);
    m_leftOutlineBtn = makeSideTab("Outline", false);
    m_leftNotesBtn = makeSideTab("Notes", false);
    m_leftFormsBtn = makeSideTab("Forms", false);

    tsLayout->addWidget(m_leftThumbsBtn, 1);
    tsLayout->addWidget(m_leftOutlineBtn, 1);
    tsLayout->addWidget(m_leftNotesBtn, 1);
    tsLayout->addWidget(m_leftFormsBtn, 1);
    lpLayout->addWidget(tabStrip);

    m_leftPanelStack = new QStackedWidget(m_leftPanelHost);
    m_thumbs = new ThumbnailPanel(docManager, m_leftPanelStack);
    m_thumbs->setMinimumWidth(200);
    m_outline = new OutlinePanel(m_leftPanelStack);
    m_notesPanel = new AnnotationsPanel(m_leftPanelStack);
    m_formsPanel = new FormsPanel(m_leftPanelStack);
    m_leftPanelStack->addWidget(m_thumbs);
    m_leftPanelStack->addWidget(m_outline);
    m_leftPanelStack->addWidget(m_notesPanel);
    m_leftPanelStack->addWidget(m_formsPanel);
    lpLayout->addWidget(m_leftPanelStack, 1);

    m_viewport = new PdfViewport(docManager, splitter);
    m_toolsPanel = new ReaderToolsPanel(splitter);
    m_toolsPanel->hide(); // Collapsible right-side panel (toggled by Tools button)
    splitter->addWidget(m_leftPanelHost);
    splitter->addWidget(m_viewport);
    splitter->addWidget(m_toolsPanel);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 0);
    splitter->setSizes({260, 880, 236});
    root->addWidget(splitter, 1);

    // Initialize viewport, thumbnails, and async outline
    m_viewport->setReadingMode(settings->defaultReadingMode());
    m_viewport->setZoom(settings->defaultZoom());
    m_zoomLabel->setText(QString("%1%").arg(qRound(settings->defaultZoom() * 100.0)));
    m_viewport->setDocument(info);
    m_thumbs->setDocument(info);
    m_docManager->getTableOfContentsAsync(info.docId);

    // Load any existing ISO 32000-1 annotations from disk
    if (auto existing = PdfAnnotationEngine::readAnnotations(info.filePath); existing.isOk()) {
        m_annotations = existing.value();
        for (const auto& a : m_annotations) {
            m_savedAnnotIds.insert(a.id);
        }
    }
    refreshAnnotationsUi();

    // Load any existing AcroForm fillable fields from disk
    if (auto formRes = PdfFormEngine::readFormFields(info.filePath); formRes.isOk()) {
        m_formsPanel->setFields(formRes.value());
    }

    // Load any existing /Link annotations so web URLs and page jumps are clickable in the reader
    if (auto linkRes = PdfFormEngine::readLinks(info.filePath); linkRes.isOk()) {
        m_viewport->setLinks(linkRes.value());
    }

    applyTheme(settings->theme());

    // Connections
    connect(m_sidebarToggleBtn, &QPushButton::clicked, this, &DocumentTabWidget::sidebarToggleRequested);
    connect(m_thumbToggleBtn, &QPushButton::toggled, m_leftPanelHost, &QWidget::setVisible);
    connect(m_leftThumbsBtn, &QToolButton::clicked, this, [this] {
        m_leftThumbsBtn->setChecked(true);
        m_leftOutlineBtn->setChecked(false);
        m_leftNotesBtn->setChecked(false);
        m_leftFormsBtn->setChecked(false);
        m_leftPanelStack->setCurrentIndex(0);
    });
    connect(m_leftOutlineBtn, &QToolButton::clicked, this, [this] {
        m_leftThumbsBtn->setChecked(false);
        m_leftOutlineBtn->setChecked(true);
        m_leftNotesBtn->setChecked(false);
        m_leftFormsBtn->setChecked(false);
        m_leftPanelStack->setCurrentIndex(1);
    });
    connect(m_leftNotesBtn, &QToolButton::clicked, this, [this] {
        m_leftThumbsBtn->setChecked(false);
        m_leftOutlineBtn->setChecked(false);
        m_leftNotesBtn->setChecked(true);
        m_leftFormsBtn->setChecked(false);
        m_leftPanelStack->setCurrentIndex(2);
    });
    connect(m_leftFormsBtn, &QToolButton::clicked, this, [this] {
        m_leftThumbsBtn->setChecked(false);
        m_leftOutlineBtn->setChecked(false);
        m_leftNotesBtn->setChecked(false);
        m_leftFormsBtn->setChecked(true);
        m_leftPanelStack->setCurrentIndex(3);
    });
    connect(m_formsPanel, &FormsPanel::fieldJumpRequested, m_viewport, &PdfViewport::goToPage);
    connect(m_formsPanel, &FormsPanel::saveFilledRequested, this, &DocumentTabWidget::saveFilledForm);
    connect(m_formsPanel, &FormsPanel::signPdfRequested, this, &DocumentTabWidget::signCurrentPage);
    connect(m_formsPanel, &FormsPanel::insertImageRequested, this, &DocumentTabWidget::insertImageOnCurrentPage);
    connect(m_formsPanel, &FormsPanel::editLinksRequested, this, &DocumentTabWidget::editDocumentLinks);
    connect(m_outline, &OutlinePanel::pageSelected, m_viewport, &PdfViewport::goToPage);
    connect(m_notesPanel, &AnnotationsPanel::annotationSelected, m_viewport, &PdfViewport::goToPage);
    connect(m_notesPanel, &AnnotationsPanel::deleteAnnotationRequested, this, [this](const QString& id) {
        m_annotUndo.append(m_annotations);
        if (m_annotUndo.size() > 30) m_annotUndo.removeFirst();
        m_annotRedo.clear();
        m_annotations.erase(std::remove_if(m_annotations.begin(), m_annotations.end(),
                                           [&id](const PdfAnnotation& a) { return a.id == id; }),
                            m_annotations.end());
        m_annotDirty = true;
        refreshAnnotationsUi();
    });

    // Annotation toolbar wiring
    connect(m_annotateBtn, &QPushButton::toggled, this, [this](bool show) {
        m_annotToolbar->setVisible(show);
        if (!show) {
            m_annotToolbar->setActiveTool(AnnotationTool::None);
            m_viewport->setAnnotationTool(AnnotationTool::None);
        }
    });
    connect(m_annotToolbar, &AnnotationToolbar::toolChanged, m_viewport, &PdfViewport::setAnnotationTool);
    connect(m_annotToolbar, &AnnotationToolbar::colorChanged, m_viewport, &PdfViewport::setAnnotationColor);
    connect(m_annotToolbar, &AnnotationToolbar::strokeWidthChanged, m_viewport, &PdfViewport::setAnnotationStrokeWidth);
    connect(m_annotToolbar, &AnnotationToolbar::undoRequested, this, &DocumentTabWidget::undoAnnotation);
    connect(m_annotToolbar, &AnnotationToolbar::redoRequested, this, &DocumentTabWidget::redoAnnotation);
    connect(m_annotToolbar, &AnnotationToolbar::saveRequested, this, [this] { saveAnnotations(true); });
    connect(m_annotToolbar, &AnnotationToolbar::saveAsRequested, this, [this] { saveAnnotations(false); });
    connect(m_viewport, &PdfViewport::annotationCreated, this, [this](PdfAnnotation ann) {
        m_annotUndo.append(m_annotations);
        if (m_annotUndo.size() > 30) m_annotUndo.removeFirst();
        m_annotRedo.clear();
        m_annotations.append(std::move(ann));
        m_annotDirty = true;
        refreshAnnotationsUi();
    });
    auto handleAnnotUpdate = [this](PdfAnnotation updated) {
        for (int i = 0; i < m_annotations.size(); ++i) {
            if (m_annotations[i].id == updated.id) {
                m_annotUndo.append(m_annotations);
                if (m_annotUndo.size() > 30) m_annotUndo.removeFirst();
                m_annotRedo.clear();
                m_annotations[i] = std::move(updated);
                m_annotDirty = true;
                refreshAnnotationsUi();
                return;
            }
        }
    };
    connect(m_viewport, &PdfViewport::annotationUpdated, this, handleAnnotUpdate);
    connect(m_notesPanel, &AnnotationsPanel::annotationUpdated, this, handleAnnotUpdate);
    connect(m_viewport, &PdfViewport::deleteAnnotationRequested, this, [this](const QString& id) {
        m_annotUndo.append(m_annotations);
        if (m_annotUndo.size() > 30) m_annotUndo.removeFirst();
        m_annotRedo.clear();
        m_annotations.erase(std::remove_if(m_annotations.begin(), m_annotations.end(),
                                           [&id](const PdfAnnotation& a) { return a.id == id; }),
                            m_annotations.end());
        m_annotDirty = true;
        refreshAnnotationsUi();
    });
    connect(m_prevBtn, &QPushButton::clicked, this, &DocumentTabWidget::prevPage);
    connect(m_nextBtn, &QPushButton::clicked, this, &DocumentTabWidget::nextPage);
    connect(m_pageSpin, &QSpinBox::valueChanged, this, [this](int val) {
        m_viewport->goToPage(val - 1);
    });
    connect(m_viewport, &PdfViewport::currentPageChanged, this, [this](int page) {
        m_pageSpin->blockSignals(true);
        m_pageSpin->setValue(page + 1);
        m_pageSpin->blockSignals(false);
        m_thumbs->setCurrentPage(page);
    });
    connect(m_thumbs, &ThumbnailPanel::pageSelected, m_viewport, &PdfViewport::goToPage);

    connect(m_zoomOutBtn, &QPushButton::clicked, this, &DocumentTabWidget::zoomOut);
    connect(m_zoomInBtn, &QPushButton::clicked, this, &DocumentTabWidget::zoomIn);
    connect(m_fitWidthBtn, &QPushButton::clicked, m_viewport, &PdfViewport::fitWidth);
    connect(m_fitPageBtn, &QPushButton::clicked, m_viewport, &PdfViewport::fitPage);
    connect(m_viewport, &PdfViewport::fitModeChanged, this, [this](FitMode mode) {
        m_fitWidthBtn->setChecked(mode == FitMode::FitWidth);
        m_fitPageBtn->setChecked(mode == FitMode::FitPage);
    });
    connect(m_viewport, &PdfViewport::zoomChanged, this, [this](double z) {
        m_zoomLabel->setText(QString("%1%").arg(qRound(z * 100.0)));
    });

    connect(m_layoutCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        m_viewport->setViewLayout(static_cast<ViewLayout>(idx));
    });
    connect(m_modeCombo, &QComboBox::currentIndexChanged, this, [this](int idx) {
        m_viewport->setReadingMode(static_cast<ReadingMode>(idx));
    });

    connect(m_findBtn, &QPushButton::clicked, this, &DocumentTabWidget::activateSearch);
    connect(m_printBtn, &QPushButton::clicked, this, &DocumentTabWidget::printDocument);
    connect(m_toolsBtn, &QPushButton::toggled, m_toolsPanel, &QWidget::setVisible);
    connect(m_toolsPanel, &ReaderToolsPanel::closeRequested, this, [this] {
        m_toolsBtn->setChecked(false);
    });
    connect(m_toolsPanel, &ReaderToolsPanel::toolRequested, this, [this](int toolId) {
        emit openInToolRequested(toolId, m_info.filePath);
    });
    connect(m_infoBtn, &QPushButton::clicked, this, &DocumentTabWidget::showDocumentInfoDialog);

    connect(m_searchBar, &SearchBar::searchRequested, this, [this](const QString& q, SearchOptions opts) {
        if (q.trimmed().isEmpty()) {
            m_matches.clear();
            m_activeMatch = -1;
            m_viewport->setSearchMatches({}, -1);
            return;
        }
        m_searchBar->setSearching(true);
        m_searchService->searchAsync(m_info.docId, q, opts);
    });
    connect(m_searchBar, &SearchBar::nextRequested, this, [this] {
        if (m_matches.isEmpty()) return;
        m_activeMatch = (m_activeMatch + 1) % m_matches.size();
        m_searchBar->setResultSummary(m_activeMatch, static_cast<int>(m_matches.size()));
        m_viewport->setSearchMatches(m_matches, m_activeMatch);
    });
    connect(m_searchBar, &SearchBar::prevRequested, this, [this] {
        if (m_matches.isEmpty()) return;
        m_activeMatch = (m_activeMatch - 1 + static_cast<int>(m_matches.size())) % static_cast<int>(m_matches.size());
        m_searchBar->setResultSummary(m_activeMatch, static_cast<int>(m_matches.size()));
        m_viewport->setSearchMatches(m_matches, m_activeMatch);
    });
    connect(m_searchBar, &SearchBar::closed, this, [this] {
        m_matches.clear();
        m_activeMatch = -1;
        m_viewport->setSearchMatches({}, -1);
    });
}

void DocumentTabWidget::applyTheme(AppTheme theme) {
    m_theme = theme;
    const ThemePalette p = ThemeService::paletteFor(theme);
    m_sidebarToggleBtn->setIcon(Icons::getDual(IconId::PanelLeft, p.textSecondary, p.accent, 17));
    m_thumbToggleBtn->setIcon(Icons::getDual(IconId::LayoutGrid, p.textSecondary, p.accent, 16));
    m_prevBtn->setIcon(Icons::get(IconId::ChevronLeft, p.textPrimary, 16));
    m_nextBtn->setIcon(Icons::get(IconId::ChevronRight, p.textPrimary, 16));
    m_zoomOutBtn->setIcon(Icons::get(IconId::ZoomOut, p.textPrimary, 16));
    m_zoomInBtn->setIcon(Icons::get(IconId::ZoomIn, p.textPrimary, 16));
    m_fitWidthBtn->setIcon(Icons::get(IconId::FitWidth, p.textPrimary, 16));
    m_fitPageBtn->setIcon(Icons::get(IconId::FitPage, p.textPrimary, 16));
    m_findBtn->setIcon(Icons::get(IconId::Search, p.textPrimary, 15));
    m_annotateBtn->setIcon(Icons::getDual(IconId::Pen, p.textPrimary, p.accent, 15));
    m_printBtn->setIcon(Icons::get(IconId::Printer, p.textPrimary, 16));
    m_toolsBtn->setIcon(Icons::get(IconId::Wrench, p.textPrimary, 15));
    m_infoBtn->setIcon(Icons::get(IconId::Info, p.textSecondary, 17));
    m_leftThumbsBtn->setIcon(Icons::getDual(IconId::LayoutGrid, p.textSecondary, p.accent, 14));
    m_leftOutlineBtn->setIcon(Icons::getDual(IconId::Bookmark, p.textSecondary, p.accent, 14));
    m_leftNotesBtn->setIcon(Icons::getDual(IconId::StickyNote, p.textSecondary, p.accent, 14));
    m_leftFormsBtn->setIcon(Icons::getDual(IconId::FilePlus, p.textSecondary, p.accent, 14));

    QString accentSoft = "#E8F0FE";
    if (theme == AppTheme::Dark) {
        accentSoft = "#1F2F4C";
    } else if (theme == AppTheme::EyeComfort) {
        accentSoft = "#E4D4BE";
    }
    m_leftPanelHost->setStyleSheet(QString(
        "QWidget#LeftPanelHost { background: %1; }"
        "QWidget#LeftPanelSwitchBar { background: %1; border-bottom: 1px solid %2; }"
        "QToolButton#LeftPanelTab {"
        "  background: transparent;"
        "  color: %3;"
        "  border: none;"
        "  border-radius: 8px;"
        "  font-size: 10.5px;"
        "  font-weight: 500;"
        "  padding: 5px 2px 4px 2px;"
        "}"
        "QToolButton#LeftPanelTab:hover { background: %4; color: %5; }"
        "QToolButton#LeftPanelTab:checked { background: %4; color: %5; font-weight: 600; }"
    ).arg(p.surfaceBg.name(),
          p.border.name(),
          p.textSecondary.name(),
          accentSoft,
          p.accent.name()));

    if (auto* splitter = findChild<QSplitter*>("ReaderSplitter")) {
        splitter->setStyleSheet(QString(
            "QSplitter#ReaderSplitter::handle:horizontal { background: %1; }"
            "QSplitter#ReaderSplitter::handle:horizontal:hover { background: %2; }"
        ).arg(p.border.name(), p.accent.name()));
    }

    m_outline->applyTheme(theme);
    m_notesPanel->applyTheme(theme);
    m_formsPanel->applyTheme(theme);
    m_toolsPanel->applyTheme(theme);
    m_annotToolbar->applyTheme(theme);
    m_viewport->setTheme(theme);
    m_searchBar->applyTheme(theme);
}

void DocumentTabWidget::refreshAnnotationsUi() {
    m_notesPanel->setAnnotations(m_annotations);
    m_annotToolbar->setUndoRedoEnabled(!m_annotUndo.isEmpty(), !m_annotRedo.isEmpty());
    m_annotToolbar->setDirty(m_annotDirty);

    // Only draw unsaved annotations as vector overlays so already-saved annotations
    // rendered by PDFium's /AP streams never double-darken!
    QVector<PdfAnnotation> pending;
    for (const auto& a : m_annotations) {
        if (!m_savedAnnotIds.contains(a.id)) {
            pending.append(a);
        }
    }
    m_viewport->setPendingAnnotations(pending);
}

void DocumentTabWidget::undoAnnotation() {
    if (m_annotUndo.isEmpty()) return;
    m_annotRedo.append(m_annotations);
    m_annotations = m_annotUndo.takeLast();
    m_annotDirty = true;
    refreshAnnotationsUi();
}

void DocumentTabWidget::redoAnnotation() {
    if (m_annotRedo.isEmpty()) return;
    m_annotUndo.append(m_annotations);
    m_annotations = m_annotRedo.takeLast();
    m_annotDirty = true;
    refreshAnnotationsUi();
}

void DocumentTabWidget::copySelectedText() {
    m_viewport->copySelectedText();
}

void DocumentTabWidget::saveAnnotations(bool inPlace) {
    QString outPath = m_info.filePath;
    if (inPlace) {
        const auto reply = QMessageBox::question(
            this,
            "Save Annotations In-Place",
            QString("Save %1 annotation(s) directly into:\n%2\n\nThis updates the original file.")
                .arg(m_annotations.size())
                .arg(m_info.filePath),
            QMessageBox::Save | QMessageBox::Cancel,
            QMessageBox::Save);
        if (reply != QMessageBox::Save) {
            return;
        }
    } else {
        const QFileInfo fi(m_info.filePath);
        const QString defaultOut = QDir(fi.absolutePath()).filePath(fi.completeBaseName() + "_annotated.pdf");
        outPath = QFileDialog::getSaveFileName(this, "Save Annotated PDF", defaultOut, "PDF Files (*.pdf)");
        if (outPath.isEmpty()) {
            return;
        }
    }

    const bool isSameFile = inPlace ||
        (QFileInfo(outPath).canonicalFilePath().compare(
             QFileInfo(m_info.filePath).canonicalFilePath(), Qt::CaseInsensitive) == 0);

    // On Windows, PDFium holds an open file handle on the active tab (and possibly in tool previews).
    // Release both before replacing the file in-place so atomicReplace succeeds cleanly.
    if (isSameFile) {
        if (m_releaseExternalHandles) {
            m_releaseExternalHandles(outPath);
        }
        if (m_info.docId != 0) {
            m_docManager->closeDocument(m_info.docId);
            m_info.docId = 0;
        }
    }

    const auto res = PdfAnnotationEngine::saveAnnotations(m_info.filePath, outPath, m_annotations, true);
    if (res.isErr()) {
        // Reopen the handle so the user stays on this tab with their unsaved annotations intact!
        if (isSameFile && m_info.docId == 0) {
            auto reopen = m_docManager->renderEngine()->openDocument(m_info.filePath);
            if (reopen.isOk()) {
                m_info.docId = reopen.value().docId;
            }
        }
        emit notifyRequested(QString("Could not save annotations: %1").arg(res.error().message), 3);
        return;
    }

    if (isSameFile) {
        m_annotDirty = false;
        emit notifyRequested("Annotations saved directly into PDF.", 1);
        emit fileExported(m_info.filePath, "Annotations Saved");
        emit reloadTabRequested(m_info.filePath);
    } else {
        emit notifyRequested(QString("Saved annotated copy: %1").arg(QFileInfo(outPath).fileName()), 1);
        emit fileExported(outPath, "Annotated PDF Saved");
    }
}

void DocumentTabWidget::activateSearch() {
    m_searchBar->activate();
}

void DocumentTabWidget::zoomIn() {
    m_viewport->setZoom(m_viewport->zoom() * 1.15);
}

void DocumentTabWidget::zoomOut() {
    m_viewport->setZoom(m_viewport->zoom() / 1.15);
}

void DocumentTabWidget::nextPage() {
    m_viewport->goToPage(m_viewport->currentPage() + 1);
}

void DocumentTabWidget::prevPage() {
    m_viewport->goToPage(m_viewport->currentPage() - 1);
}

void DocumentTabWidget::showDocumentInfoDialog() {
    const auto& m = m_info.metadata;
    const QFileInfo fi(m_info.filePath);
    const QString text = QString(
        "File: %1\n"
        "Path: %2\n"
        "Size: %3 KB\n"
        "Pages: %4\n"
        "PDF Version: %5\n"
        "Title: %6\n"
        "Author: %7\n"
        "Subject: %8\n"
        "Creator: %9\n"
        "Producer: %10")
        .arg(fi.fileName())
        .arg(fi.absoluteFilePath())
        .arg(QString::number(fi.size() / 1024.0, 'f', 1))
        .arg(m.pageCount)
        .arg(m.pdfVersion > 0 ? QString::number(m.pdfVersion / 10.0, 'f', 1) : "Unknown")
        .arg(m.title.isEmpty() ? "—" : m.title)
        .arg(m.author.isEmpty() ? "—" : m.author)
        .arg(m.subject.isEmpty() ? "—" : m.subject)
        .arg(m.creator.isEmpty() ? "—" : m.creator)
        .arg(m.producer.isEmpty() ? "—" : m.producer);
    QMessageBox::information(this, "Document Information", text);
}

void DocumentTabWidget::printDocument() {
    if (m_info.pageCount <= 0) {
        emit notifyRequested("This PDF has no pages to print.", 2);
        return;
    }

    const QFileInfo fi(m_info.filePath);
    const int curPageOneBased = std::clamp(m_viewport->currentPage(), 0, m_info.pageCount - 1) + 1;

    PrintDialog dlg(fi.fileName(), m_info.pageCount, curPageOneBased, m_theme, this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }

    const PrintJobSettings job = dlg.resultSettings();
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(fi.completeBaseName());

    QVector<int> pagesToPrint = job.pageIndices;
    QString finalPdfOutput;
    QString spoolTempPath;
    bool isPdfVirtualPrinter = false;

    if (job.useSystemDialog) {
        QPrintDialog sysDlg(&printer, this);
        sysDlg.setWindowTitle(QString("Print — %1").arg(fi.fileName()));
        sysDlg.setOptions(QAbstractPrintDialog::PrintToFile |
                          QAbstractPrintDialog::PrintPageRange |
                          QAbstractPrintDialog::PrintCurrentPage |
                          QAbstractPrintDialog::PrintCollateCopies);
        sysDlg.setMinMax(1, m_info.pageCount);
        if (sysDlg.exec() != QDialog::Accepted) {
            return;
        }
        pagesToPrint.clear();
        if (printer.printRange() == QPrinter::CurrentPage) {
            pagesToPrint.append(curPageOneBased - 1);
        } else if (printer.printRange() == QPrinter::PageRange) {
            const int from = std::max(1, printer.fromPage());
            const int to = std::min(m_info.pageCount, printer.toPage() > 0 ? printer.toPage() : m_info.pageCount);
            for (int p = from; p <= to; ++p) pagesToPrint.append(p - 1);
        } else {
            for (int p = 0; p < m_info.pageCount; ++p) pagesToPrint.append(p);
        }
        finalPdfOutput = printer.outputFileName();
        isPdfVirtualPrinter = printer.printerName().contains("Print to PDF", Qt::CaseInsensitive) ||
                              !finalPdfOutput.isEmpty();
    } else {
        if (!job.printerName.isEmpty()) {
            printer.setPrinterName(job.printerName);
        }
        printer.setPageOrientation(job.orientation);
        isPdfVirtualPrinter = job.printerName.contains("Print to PDF", Qt::CaseInsensitive);

        if (isPdfVirtualPrinter) {
            const QString defaultOut = QDir(fi.absolutePath()).filePath(fi.completeBaseName() + "_printed.pdf");
            const QString chosen = QFileDialog::getSaveFileName(
                this, "Save Printed PDF", defaultOut, "PDF Files (*.pdf)");
            if (chosen.isEmpty()) {
                return;
            }
            finalPdfOutput = chosen;

            // Print to a temp file first so cancelling never leaves a half-printed
            // or 0-byte file at the user's chosen destination.
            spoolTempPath = QDir(QDir::tempPath()).filePath(
                QString("ps_print_%1.pdf").arg(QUuid::createUuid().toString(QUuid::Id128).left(12)));
            printer.setOutputFileName(spoolTempPath);
            printer.setFullPage(true);
            printer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);

            // Virtual PDF drivers ignore dmCopies, so repeat the collated sequence explicitly.
            const int copies = std::max(1, job.copies);
            if (copies > 1) {
                QVector<int> expanded;
                expanded.reserve(pagesToPrint.size() * copies);
                for (int c = 0; c < copies; ++c) {
                    expanded.append(pagesToPrint);
                }
                pagesToPrint = std::move(expanded);
            }
        } else {
            printer.setCopyCount(std::max(1, job.copies));
        }
    }

    if (pagesToPrint.isEmpty()) {
        emit notifyRequested("No valid pages selected to print.", 2);
        return;
    }

    // Match the first page's exact dimensions when exporting via virtual PDF printer
    // so there is no unwanted white border around the printed PDF page.
    // Set pageSize BEFORE setPageOrientation so Qt does not reset the orientation!
    if (isPdfVirtualPrinter && !m_info.pageSizesPts.isEmpty()) {
        const int refIdx = std::clamp(pagesToPrint.first(), 0, static_cast<int>(m_info.pageSizesPts.size()) - 1);
        const QSizeF rawPts = m_info.pageSizesPts[refIdx];
        if (rawPts.width() > 10.0 && rawPts.height() > 10.0) {
            const qreal shortSide = std::min(rawPts.width(), rawPts.height());
            const qreal longSide = std::max(rawPts.width(), rawPts.height());
            const QSizeF basePts(shortSide, longSide); // Qt expects portrait base size for setPageOrientation
            printer.setPageSize(QPageSize(basePts, QPageSize::Point, QString(), QPageSize::ExactMatch));
            printer.setPageOrientation(job.orientation);
            printer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Point);
        }
    }

    QRect paintRect = isPdfVirtualPrinter
        ? printer.pageLayout().fullRectPixels(printer.resolution())
        : printer.pageLayout().paintRectPixels(printer.resolution());
    if (paintRect.isEmpty()) {
        emit notifyRequested("Selected printer returned an empty printable area.", 3);
        return;
    }

    // Double-check orientation on virtual PDF printers where the driver can ignore ExactMatch rotation
    if (isPdfVirtualPrinter) {
        const bool wantLandscape = (job.orientation == QPageLayout::Landscape);
        const bool isLandscape = (paintRect.width() > paintRect.height());
        if (wantLandscape != isLandscape) {
            printer.setPageSize(QPageSize(QPageSize::A4));
            printer.setPageOrientation(job.orientation);
            printer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Point);
            paintRect = printer.pageLayout().fullRectPixels(printer.resolution());
        }
    }

    // Balanced crisp print scale (~144–216 DPI) — roughly 2x faster & half the RAM of 300 DPI.
    const double printScale = std::clamp(static_cast<double>(printer.resolution()) / 72.0, 2.0, 3.0);

    QProgressDialog progress("Preparing pages to print…", "Cancel", 0,
                             static_cast<int>(pagesToPrint.size()), this);
    progress.setWindowTitle("Printing PDF");
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(150);
    progress.setValue(0);

    QPainter painter;
    if (!painter.begin(&printer)) {
        if (!spoolTempPath.isEmpty()) {
            QFile::remove(spoolTempPath);
        }
        emit notifyRequested("Could not start print job on the selected printer.", 3);
        return;
    }
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    auto cleanupSpoolTemp = [&spoolTempPath] {
        if (!spoolTempPath.isEmpty()) {
            QFile::remove(spoolTempPath);
        }
    };

    bool cancelled = false;
    for (int i = 0; i < pagesToPrint.size(); ++i) {
        if (progress.wasCanceled()) {
            cancelled = true;
            break;
        }
        const int pageIdx = pagesToPrint[i];
        progress.setLabelText(QString("Printing page %1 (%2 of %3)…")
                                  .arg(pageIdx + 1)
                                  .arg(i + 1)
                                  .arg(pagesToPrint.size()));
        progress.setValue(i);
        QCoreApplication::processEvents();

        if (progress.wasCanceled()) {
            cancelled = true;
            break;
        }

        // Always render in ReadingMode::Light so dark/eye-comfort UI modes never affect printed output.
        auto rendered = m_docManager->renderEngine()->renderPage(
            m_info.docId, pageIdx, printScale, ReadingMode::Light);
        if (rendered.isErr()) {
            printer.abort();
            progress.close();
            cleanupSpoolTemp();
            emit notifyRequested(QString("Failed to render page %1 for printing: %2")
                                     .arg(pageIdx + 1)
                                     .arg(rendered.error().message),
                                 3);
            return;
        }

        if (i > 0 && !printer.newPage()) {
            printer.abort();
            progress.close();
            cleanupSpoolTemp();
            emit notifyRequested("Printer stopped accepting pages.", 3);
            return;
        }

        const QImage& img = rendered.value();
        QSizeF targetSize = QSizeF(img.size());
        targetSize.scale(paintRect.size(), Qt::KeepAspectRatio);
        const QRectF targetRect(
            paintRect.x() + (paintRect.width() - targetSize.width()) * 0.5,
            paintRect.y() + (paintRect.height() - targetSize.height()) * 0.5,
            targetSize.width(),
            targetSize.height());
        painter.drawImage(targetRect, img);
    }

    progress.close();

    if (cancelled) {
        // Abort immediately; temp spool file is discarded so finalPdfOutput is untouched.
        printer.abort();
        cleanupSpoolTemp();
        emit notifyRequested("Print job cancelled.", 2);
        QCoreApplication::processEvents();
        return;
    }

    painter.end();

    // Move finished temp PDF atomically to the user's chosen destination.
    if (!spoolTempPath.isEmpty() && !finalPdfOutput.isEmpty()) {
        if (QFile::exists(finalPdfOutput)) {
            QFile::remove(finalPdfOutput);
        }
        if (!QFile::rename(spoolTempPath, finalPdfOutput)) {
            if (!QFile::copy(spoolTempPath, finalPdfOutput)) {
                cleanupSpoolTemp();
                emit notifyRequested("Could not write printed PDF to the selected path.", 3);
                return;
            }
            cleanupSpoolTemp();
        }
    }

    emit notifyRequested(QString("Sent %1 page(s) to printer.").arg(pagesToPrint.size()), 1);
    if (isPdfVirtualPrinter && !finalPdfOutput.isEmpty()) {
        emit fileExported(finalPdfOutput, "Printed PDF Saved");
    }
}

void DocumentTabWidget::handleTableOfContentsLoaded(uint64_t docId, const QVector<TocItem>& items) {
    if (docId != m_info.docId) {
        return;
    }
    m_outline->setTableOfContents(items);
}

void DocumentTabWidget::handlePageRendered(uint64_t docId, int pageIndex, int scaleKey, ReadingMode mode, bool isThumbnail) {
    m_viewport->onPageRendered(docId, pageIndex, scaleKey, mode, isThumbnail);
    m_thumbs->onPageRendered(docId, pageIndex, scaleKey, mode, isThumbnail);
}

void DocumentTabWidget::setSidebarVisibleState(bool visible) {
    if (!m_sidebarToggleBtn) {
        return;
    }
    m_sidebarToggleBtn->blockSignals(true);
    m_sidebarToggleBtn->setChecked(visible);
    m_sidebarToggleBtn->setToolTip(visible ? "Hide sidebar (Ctrl+B)" : "Show sidebar (Ctrl+B)");
    m_sidebarToggleBtn->blockSignals(false);
}

void DocumentTabWidget::handleSearchCompleted(uint64_t docId, const QString& /*query*/, const QVector<SearchMatch>& matches) {
    if (docId != m_info.docId) {
        return;
    }
    m_matches = matches;
    m_activeMatch = matches.isEmpty() ? -1 : 0;
    m_searchBar->setResultSummary(m_activeMatch, static_cast<int>(matches.size()));
    m_viewport->setSearchMatches(m_matches, m_activeMatch);
}

void DocumentTabWidget::saveFilledForm(bool flatten) {
    const auto fields = m_formsPanel ? m_formsPanel->fields() : QVector<FormFieldInfo>{};
    if (fields.isEmpty()) {
        emit notifyRequested("No fillable form fields to save.", 2);
        return;
    }

    const QFileInfo fi(m_info.filePath);
    const QString suffix = flatten ? "_filled_flat.pdf" : "_filled.pdf";
    const QString suggested = fi.absolutePath() + "/" + fi.completeBaseName() + suffix;
    QString outPath = QFileDialog::getSaveFileName(
        this,
        flatten ? "Save Flattened Form Copy As" : "Save Filled Form As",
        suggested,
        "PDF Files (*.pdf)");
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

    const auto res = PdfFormEngine::writeFormFields(m_info.filePath, outPath, fields, flatten, false);
    if (res.isErr()) {
        emit notifyRequested(QString("Could not save form: %1").arg(res.error().message), 3);
        return;
    }
    emit notifyRequested(
        QString("Saved %1 PDF to %2").arg(flatten ? "flattened" : "filled", QFileInfo(outPath).fileName()), 1);
    emit fileExported(outPath, flatten ? "Flattened Form Saved" : "Filled Form Saved");
}

void DocumentTabWidget::signCurrentPage() {
    SignatureDialog dlg(m_theme, this);
    if (dlg.exec() != QDialog::Accepted) return;
    const QImage sigImg = dlg.signatureImage();
    if (sigImg.isNull()) return;

    const int scope = dlg.applyScope();
    QVector<int> targetPages;
    if (scope == 1) {
        for (int i = 0; i < m_info.pageCount; ++i) targetPages.append(i);
    } else if (scope == 2) {
        auto parsed = PageRangeParser::parsePageList(dlg.customPageRange(), m_info.pageCount);
        if (parsed.isErr()) {
            emit notifyRequested(parsed.error().message, 2);
            return;
        }
        targetPages = std::move(parsed).value();
    } else {
        targetPages.append(std::max(0, m_pageSpin->value() - 1));
    }

    if (targetPages.isEmpty()) return;

    // Render one lightweight preview image of the first target page for interactive drag & resize
    const int previewPageIdx = targetPages.first();
    auto previewRes = m_docManager->renderEngine()->renderPage(m_info.docId, previewPageIdx, 1.0, ReadingMode::Light);
    if (previewRes.isErr() || previewRes.value().isNull()) {
        emit notifyRequested("Could not render page preview for signature placement.", 3);
        return;
    }

    SignaturePlacementDialog placeDlg(
        previewRes.value(), sigImg, previewPageIdx + 1, targetPages.size(), m_theme, this);
    if (placeDlg.exec() != QDialog::Accepted) return;
    const QRectF norm = placeDlg.normalizedRect();
    const QImage finalSigImg = placeDlg.placedImage();

    QVector<SignaturePlacement> placements;
    placements.reserve(targetPages.size());
    for (int pageIdx : targetPages) {
        const QSizeF pagePt = (pageIdx < m_info.pageSizesPts.size())
            ? m_info.pageSizesPts[pageIdx]
            : QSizeF(612.0, 792.0);
        // Convert normalized top-left coords to PDF bottom-left user-space coords
        const double wPt = norm.width() * pagePt.width();
        const double hPt = norm.height() * pagePt.height();
        const double xPt = norm.left() * pagePt.width();
        const double yPt = (1.0 - norm.top() - norm.height()) * pagePt.height();
        placements.append(SignaturePlacement{pageIdx, QRectF(xPt, yPt, wPt, hPt), finalSigImg});
    }

    const QFileInfo fi(m_info.filePath);
    const QString suggested = fi.absolutePath() + "/" + fi.completeBaseName() + "_signed.pdf";
    QString outPath = QFileDialog::getSaveFileName(
        this, "Save Signed PDF As", suggested, "PDF Files (*.pdf)");
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

    const auto res = PdfFormEngine::embedSignatures(m_info.filePath, outPath, placements, false);
    if (res.isErr()) {
        emit notifyRequested(QString("Could not sign PDF: %1").arg(res.error().message), 3);
        return;
    }
    emit notifyRequested(
        QString("Signed %1 page(s) → %2").arg(placements.size()).arg(QFileInfo(outPath).fileName()), 1);
    emit fileExported(outPath, "PDF Signed");
}

void DocumentTabWidget::insertImageOnCurrentPage() {
    const QString imgPath = QFileDialog::getOpenFileName(
        this, "Insert Image onto Page", {}, "Images (*.png *.jpg *.jpeg *.bmp *.webp *.tif *.tiff)");
    if (imgPath.isEmpty()) return;
    QImage img(imgPath);
    if (img.isNull()) {
        emit notifyRequested("Could not load the selected image.", 3);
        return;
    }
    if (img.width() > 1600 || img.height() > 1600) {
        img = img.scaled(1600, 1600, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    const int pageIdx = std::max(0, m_pageSpin->value() - 1);
    auto previewRes = m_docManager->renderEngine()->renderPage(m_info.docId, pageIdx, 1.0, ReadingMode::Light);
    if (previewRes.isErr() || previewRes.value().isNull()) {
        emit notifyRequested("Could not render page preview for image placement.", 3);
        return;
    }

    SignaturePlacementDialog placeDlg(previewRes.value(), img, pageIdx + 1, 1, m_theme, this);
    placeDlg.setWindowTitle("Place Image");
    if (placeDlg.exec() != QDialog::Accepted) return;
    const QRectF norm = placeDlg.normalizedRect();

    const QSizeF pagePt = (pageIdx < m_info.pageSizesPts.size())
        ? m_info.pageSizesPts[pageIdx]
        : QSizeF(612.0, 792.0);
    const double wPt = norm.width() * pagePt.width();
    const double hPt = norm.height() * pagePt.height();
    const double xPt = norm.left() * pagePt.width();
    const double yPt = (1.0 - norm.top() - norm.height()) * pagePt.height();

    const QFileInfo fi(m_info.filePath);
    const QString suggested = fi.absolutePath() + "/" + fi.completeBaseName() + "_image.pdf";
    QString outPath = QFileDialog::getSaveFileName(
        this, "Save PDF With Image As", suggested, "PDF Files (*.pdf)");
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

    SignaturePlacement sp{pageIdx, QRectF(xPt, yPt, wPt, hPt), placeDlg.placedImage()};
    const auto res = PdfFormEngine::embedSignatures(m_info.filePath, outPath, {sp}, false);
    if (res.isErr()) {
        emit notifyRequested(QString("Could not insert image: %1").arg(res.error().message), 3);
        return;
    }
    emit notifyRequested(QString("Inserted image → %1").arg(QFileInfo(outPath).fileName()), 1);
    emit fileExported(outPath, "Image Inserted");
}

void DocumentTabWidget::editDocumentLinks() {
    auto readRes = PdfFormEngine::readLinks(m_info.filePath);
    if (readRes.isErr()) {
        emit notifyRequested(QString("Could not read PDF links: %1").arg(readRes.error().message), 3);
        return;
    }

    const int curPage = std::max(1, m_pageSpin->value());
    LinksDialog dlg(readRes.value(), curPage, std::max(1, m_info.pageCount), m_theme, this);
    if (dlg.exec() != QDialog::Accepted) return;

    const QFileInfo fi(m_info.filePath);
    const QString suggested = fi.absolutePath() + "/" + fi.completeBaseName() + "_links.pdf";
    QString outPath = QFileDialog::getSaveFileName(
        this, "Save PDF With Updated Links As", suggested, "PDF Files (*.pdf)");
    if (outPath.isEmpty()) return;
    if (!outPath.endsWith(".pdf", Qt::CaseInsensitive)) outPath += ".pdf";

    const auto writeRes = PdfFormEngine::writeLinks(m_info.filePath, outPath, dlg.links(), false);
    if (writeRes.isErr()) {
        emit notifyRequested(QString("Could not save links: %1").arg(writeRes.error().message), 3);
        return;
    }
    emit notifyRequested(QString("Saved links → %1").arg(QFileInfo(outPath).fileName()), 1);
    emit fileExported(outPath, "Links Updated");
}

} // namespace pdfstudio
