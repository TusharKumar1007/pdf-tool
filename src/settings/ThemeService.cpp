#include "settings/ThemeService.hpp"
#include "platform/Platform.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QPainter>
#include <QPalette>
#include <QProxyStyle>
#include <QStyledItemDelegate>
#include <QWidget>

namespace pdfstudio {

namespace {

AppTheme s_activeTheme = AppTheme::Light;

QColor comboAccentSoft(AppTheme theme) {
    switch (theme) {
    case AppTheme::Dark:       return QColor("#1F2F4C");
    case AppTheme::EyeComfort: return QColor("#E4D4BE");
    case AppTheme::Light:      return QColor("#E8F0FE");
    }
    return QColor("#E8F0FE");
}

/**
 * Paints QComboBox popup items with the exact same rounded hover/selected pill
 * aesthetic as QMenu across Windows 10/11 (Light, Dark, and Eye Comfort themes).
 */
class FluentComboItemDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override {
        QSize s = QStyledItemDelegate::sizeHint(option, index);
        s.setHeight(std::max(s.height(), 36));
        return s;
    }

    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const ThemePalette p = ThemeService::paletteFor(s_activeTheme);
        const bool isActive = (option.state & QStyle::State_MouseOver) ||
                              (option.state & QStyle::State_Selected);
        const bool isEnabled = (option.state & QStyle::State_Enabled);

        const QRectF pillRect = option.rect.adjusted(2, 2, -2, -2);
        if (isActive && isEnabled) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(comboAccentSoft(s_activeTheme));
            painter->drawRoundedRect(pillRect, 6.0, 6.0);
        }

        // Optional item icon
        int textLeft = option.rect.left() + 12;
        const QVariant iconVar = index.data(Qt::DecorationRole);
        if (iconVar.isValid() && !iconVar.isNull()) {
            const QIcon icon = iconVar.value<QIcon>();
            const QRect iconRect(option.rect.left() + 10, option.rect.center().y() - 8, 16, 16);
            icon.paint(painter, iconRect, Qt::AlignCenter,
                       isEnabled ? QIcon::Normal : QIcon::Disabled);
            textLeft = iconRect.right() + 10;
        }

        QFont font = option.font;
        font.setPointSizeF(9.5);
        font.setWeight(isActive ? QFont::Medium : QFont::Normal);
        painter->setFont(font);
        painter->setPen(!isEnabled ? p.textSecondary : (isActive ? p.accent : p.textPrimary));

        const QRect textRect(textLeft, option.rect.top(),
                             option.rect.right() - textLeft - 12, option.rect.height());
        painter->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
                          index.data(Qt::DisplayRole).toString());

        painter->restore();
    }
};

class NoFocusRectStyle : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;

    void polish(QWidget* widget) override {
        QProxyStyle::polish(widget);
        if (auto* combo = qobject_cast<QComboBox*>(widget)) {
            combo->setCursor(Qt::PointingHandCursor);
            if (!combo->property("_pdfstudioFluentCombo").toBool()) {
                combo->setProperty("_pdfstudioFluentCombo", true);
                combo->setItemDelegate(new FluentComboItemDelegate(combo));
                if (QAbstractItemView* view = combo->view()) {
                    view->setMouseTracking(true);
                    view->setCursor(Qt::PointingHandCursor);
                    view->viewport()->setMouseTracking(true);
                    if (QWidget* container = view->parentWidget()) {
                        container->setWindowFlags(container->windowFlags() |
                                                  Qt::FramelessWindowHint |
                                                  Qt::NoDropShadowWindowHint);
                        container->setAttribute(Qt::WA_TranslucentBackground, true);
                        container->setAutoFillBackground(false);
                        container->setObjectName("ComboPopupHost");
                        container->setContentsMargins(0, 4, 0, 0);
                        container->setStyleSheet("QWidget#ComboPopupHost { background: transparent; border: none; }");
                    }
                }
            }
        }
    }

    int styleHint(StyleHint hint,
                  const QStyleOption* option = nullptr,
                  const QWidget* widget = nullptr,
                  QStyleHintReturn* returnData = nullptr) const override {
        if (hint == QStyle::SH_ComboBox_Popup) {
            return 0; // Always open cleanly below the dropdown (never shift over selected item)
        }
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }

    void drawPrimitive(PrimitiveElement element,
                       const QStyleOption* option,
                       QPainter* painter,
                       const QWidget* widget = nullptr) const override {
        if (element == QStyle::PE_FrameFocusRect) {
            return; // Eliminates dated Windows dotted focus rectangle globally
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
};
} // namespace

ThemePalette ThemeService::paletteFor(AppTheme theme) {
    switch (theme) {
    case AppTheme::Dark:
        return ThemePalette{
            .windowBg      = QColor("#15161A"),
            .surfaceBg     = QColor("#1D1F24"),
            .surfaceAltBg  = QColor("#282B33"),
            .sidebarBg     = QColor("#111216"),
            .border        = QColor("#2E323C"),
            .textPrimary   = QColor("#F0F2F7"),
            .textSecondary = QColor("#9AA3B5"),
            .accent        = QColor("#4C8DFF"),
            .accentHover   = QColor("#6BA0FF"),
            .accentText    = QColor("#FFFFFF"),
            .canvasBg      = QColor("#0F1013"),
            .danger        = QColor("#E05D5D"),
            .isDark        = true
        };
    case AppTheme::EyeComfort:
        return ThemePalette{
            .windowBg      = QColor("#F2EBDE"),
            .surfaceBg     = QColor("#FAF4E8"),
            .surfaceAltBg  = QColor("#E7DCC8"),
            .sidebarBg     = QColor("#EAE0CD"),
            .border        = QColor("#D6C7AC"),
            .textPrimary   = QColor("#2B241A"),
            .textSecondary = QColor("#6D5E49"),
            .accent        = QColor("#8F5E34"),
            .accentHover   = QColor("#A56E3E"),
            .accentText    = QColor("#FFFBF4"),
            .canvasBg      = QColor("#DDD0B8"),
            .danger        = QColor("#B94A48"),
            .isDark        = false
        };
    case AppTheme::Light:
    default:
        return ThemePalette{
            .windowBg      = QColor("#F4F6FA"),
            .surfaceBg     = QColor("#FFFFFF"),
            .surfaceAltBg  = QColor("#ECEFF5"),
            .sidebarBg     = QColor("#F0F2F7"),
            .border        = QColor("#DCE1EC"),
            .textPrimary   = QColor("#181D27"),
            .textSecondary = QColor("#5F6B7E"),
            .accent        = QColor("#2563EB"),
            .accentHover   = QColor("#1D4ED8"),
            .accentText    = QColor("#FFFFFF"),
            .canvasBg      = QColor("#E2E6EF"),
            .danger        = QColor("#DC2626"),
            .isDark        = false
        };
    }
}

QString ThemeService::buildStylesheet(AppTheme theme) {
    const ThemePalette p = paletteFor(theme);
    const QString accentSoft = p.isDark
        ? "rgba(76, 141, 255, 0.16)"
        : (theme == AppTheme::EyeComfort ? "rgba(143, 94, 52, 0.14)" : "rgba(37, 99, 235, 0.10)");
    const QString accentBorder = p.isDark
        ? "rgba(76, 141, 255, 0.45)"
        : (theme == AppTheme::EyeComfort ? "rgba(143, 94, 52, 0.45)" : "rgba(37, 99, 235, 0.35)");
    const QString hoverSoft = p.isDark
        ? "rgba(255, 255, 255, 0.07)"
        : "rgba(24, 29, 39, 0.055)";
    const QString downIcon = p.isDark ? ":/icons/chevron_down_dark.svg" : ":/icons/chevron_down_light.svg";
    const QString upIcon   = p.isDark ? ":/icons/chevron_up_dark.svg"   : ":/icons/chevron_up_light.svg";
    const QString radioOff = p.isDark
        ? ":/icons/radio_off_dark.svg"
        : (theme == AppTheme::EyeComfort ? ":/icons/radio_off_warm.svg" : ":/icons/radio_off_light.svg");
    const QString radioOn = p.isDark
        ? ":/icons/radio_on_dark.svg"
        : (theme == AppTheme::EyeComfort ? ":/icons/radio_on_warm.svg" : ":/icons/radio_on_light.svg");

    return QString(R"(
        QWidget {
            background-color: %1;
            color: %2;
            font-family: "Segoe UI Variable", "Segoe UI", sans-serif;
            font-size: 13px;
        }
        /* Keep labels and selection controls transparent inside Cards & Toolbars */
        QLabel, QCheckBox, QRadioButton, QGroupBox {
            background-color: transparent;
        }
        QMainWindow {
            background-color: %1;
        }
        QWidget#Sidebar {
            background-color: %3;
            border-right: 1px solid %4;
        }
        QPushButton#NavButton {
            background-color: transparent;
            color: %10;
            border: none;
            border-radius: 8px;
            padding: 9px 12px;
            text-align: left;
            font-size: 13px;
            font-weight: 500;
        }
        QPushButton#NavButton:hover {
            background-color: %13;
            color: %2;
        }
        QPushButton#NavButton:checked {
            background-color: %12;
            color: %6;
            font-weight: 600;
        }
        QFrame#Card {
            background-color: %8;
            border: 1px solid %4;
            border-radius: 12px;
        }
        QWidget#Toolbar {
            background-color: %8;
            border-bottom: 1px solid %4;
        }
        QFrame#VDivider {
            background-color: %4;
            border: none;
            max-width: 1px;
            min-width: 1px;
            margin: 6px 4px;
        }
        QPushButton {
            background-color: %8;
            color: %2;
            border: 1px solid %4;
            border-radius: 7px;
            padding: 6px 13px;
            font-weight: 500;
            outline: none;
        }
        QPushButton:hover {
            background-color: %5;
            border-color: %10;
        }
        QPushButton:pressed {
            background-color: %13;
        }
        QPushButton:disabled {
            opacity: 0.5;
            color: %10;
        }
        QPushButton#SecondaryButton {
            background-color: %12;
            color: %6;
            border: 1px solid %14;
            border-radius: 7px;
            padding: 6px 14px;
            font-weight: 600;
        }
        QPushButton#SecondaryButton:hover {
            background-color: %6;
            color: %7;
            border-color: %6;
        }
        QPushButton#IconButton {
            background-color: transparent;
            border: 1px solid transparent;
            border-radius: 7px;
            padding: 0px;
            min-width: 32px;
            max-width: 32px;
            min-height: 32px;
            max-height: 32px;
        }
        QPushButton#IconButton:hover {
            background-color: %13;
        }
        QPushButton#IconButton:pressed {
            background-color: %5;
        }
        QPushButton#IconButton:checked {
            background-color: %12;
            border-color: transparent;
            color: %6;
        }
        QPushButton#ToolbarChip {
            background-color: transparent;
            border: 1px solid transparent;
            border-radius: 7px;
            padding: 5px 10px;
            min-height: 22px;
            color: %2;
            font-size: 12.5px;
            font-weight: 500;
        }
        QPushButton#ToolbarChip:hover {
            background-color: %13;
        }
        QPushButton#ToolbarChip:checked {
            background-color: %12;
            color: %6;
            font-weight: 600;
        }
        QPushButton#PrimaryButton {
            background-color: %6;
            color: %7;
            border: none;
            border-radius: 8px;
            font-weight: 600;
            padding: 8px 16px;
        }
        QPushButton#PrimaryButton:hover {
            background-color: %9;
        }
        QPushButton#PrimaryButton:disabled {
            background-color: %4;
            color: %10;
        }
        QPushButton#RevealBar {
            background-color: %8;
            color: %2;
            border: none;
            border-bottom: 1px solid %4;
            border-radius: 0px;
            padding: 0px 14px;
            text-align: left;
            font-size: 12.5px;
            font-weight: 500;
        }
        QPushButton#RevealBar:hover {
            background-color: %5;
        }

        /* Crisp Checkboxes & Radio Buttons */
        QCheckBox, QRadioButton {
            spacing: 8px;
            color: %2;
            padding: 2px 0px;
        }
        QCheckBox::indicator {
            width: 17px;
            height: 17px;
            border-radius: 5px;
            border: 1.5px solid %10;
            background-color: %8;
        }
        QCheckBox::indicator:hover {
            border-color: %6;
        }
        QCheckBox::indicator:checked {
            background-color: %6;
            border-color: %6;
            image: url(:/icons/check_white.svg);
        }
        QRadioButton::indicator {
            width: 18px;
            height: 18px;
            border: none;
            background: transparent;
            image: url(%17);
        }
        QRadioButton::indicator:checked {
            border: none;
            background: transparent;
            image: url(%18);
        }

        /* Clean Inputs, ComboBoxes & SpinBoxes */
        QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox {
            background-color: %8;
            color: %2;
            border: 1px solid %4;
            border-radius: 7px;
            padding: 5px 10px;
            min-height: 24px;
            font-size: 12.5px;
        }
        QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover, QComboBox:hover {
            border-color: %10;
        }
        QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus {
            border: 1.5px solid %6;
        }
        QLineEdit:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled, QComboBox:disabled {
            background-color: %1;
            color: %10;
            border-color: %4;
        }
        QSpinBox, QDoubleSpinBox {
            padding-right: 26px;
        }
        QSpinBox::up-button, QDoubleSpinBox::up-button {
            subcontrol-origin: border;
            subcontrol-position: top right;
            width: 22px;
            border: none;
            border-left: 1px solid %4;
            border-top-right-radius: 7px;
            background: transparent;
        }
        QSpinBox::down-button, QDoubleSpinBox::down-button {
            subcontrol-origin: border;
            subcontrol-position: bottom right;
            width: 22px;
            border: none;
            border-left: 1px solid %4;
            border-bottom-right-radius: 7px;
            background: transparent;
        }
        QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover,
        QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover {
            background-color: %13;
        }
        QSpinBox::up-arrow, QDoubleSpinBox::up-arrow {
            image: url(%16);
            width: 11px;
            height: 11px;
        }
        QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {
            image: url(%15);
            width: 11px;
            height: 11px;
        }
        QSpinBox#PageSpin {
            padding: 3px 6px;
            text-align: center;
            background-color: %1;
            border: 1px solid %4;
            border-radius: 6px;
        }
        QSpinBox#PageSpin::up-button, QSpinBox#PageSpin::down-button {
            width: 0px;
            border: none;
        }
        QComboBox {
            padding-right: 28px;
        }
        QComboBox:hover {
            background-color: %13;
            border-color: %6;
        }
        QComboBox:focus, QComboBox:on {
            border-color: %6;
        }
        QComboBox::drop-down {
            subcontrol-origin: padding;
            subcontrol-position: top right;
            width: 26px;
            border: none;
            background: transparent;
        }
        QComboBox::down-arrow {
            image: url(%15);
            width: 13px;
            height: 13px;
        }
        QComboBox QAbstractItemView {
            background-color: %8;
            border: 1px solid %4;
            border-radius: 10px;
            padding: 5px;
            selection-background-color: %12;
            selection-color: %6;
            outline: none;
        }
        QComboBox QAbstractItemView::item {
            padding: 7px 12px;
            margin: 1px 0px;
            min-height: 20px;
            border-radius: 6px;
            color: %2;
        }
        QComboBox QAbstractItemView::item:hover {
            background-color: %12;
            color: %6;
        }
        QComboBox QAbstractItemView::item:selected {
            background-color: %12;
            color: %6;
        }

        /* Context & Dropdown Menus */
        QMenu {
            background-color: %8;
            border: 1px solid %4;
            border-radius: 10px;
            padding: 6px;
        }
        QMenu::item {
            background-color: transparent;
            color: %2;
            padding: 8px 16px 8px 12px;
            margin: 1px 0px;
            border-radius: 6px;
            font-size: 12.5px;
            font-weight: 500;
        }
        QMenu::item:selected {
            background-color: %12;
            color: %6;
        }
        QMenu::item:disabled {
            color: %10;
        }
        QMenu::icon {
            padding-left: 4px;
        }
        QMenu::separator {
            height: 1px;
            background-color: %4;
            margin: 5px 8px;
        }

        /* Tabs */
        QTabWidget::pane {
            border: none;
            background-color: %1;
        }
        QTabBar {
            background-color: %3;
            qproperty-drawBase: 0;
        }
        QTabBar::tab {
            background-color: transparent;
            color: %10;
            border: none;
            border-bottom: 2px solid transparent;
            padding: 9px 14px;
            margin-right: 2px;
            max-width: 230px;
            font-size: 12.5px;
            font-weight: 500;
        }
        QTabBar::tab:selected {
            background-color: %8;
            color: %2;
            border-bottom: 2px solid %6;
            font-weight: 600;
        }
        QTabBar::tab:hover:!selected {
            background-color: %13;
            color: %2;
        }
        QSplitter::handle {
            background-color: %4;
            width: 1px;
        }
        QScrollArea#PdfScrollArea {
            background-color: %11;
            border: none;
        }
        QListWidget#ThumbnailList {
            background-color: %3;
            border: none;
            padding: 10px;
            outline: none;
        }
        QListWidget#ThumbnailList::item {
            padding: 8px 6px;
            border-radius: 10px;
            border: 2px solid transparent;
            color: %2;
            font-size: 12px;
            font-weight: 500;
            margin: 2px;
        }
        QListWidget#ThumbnailList::item:hover {
            background-color: %13;
        }
        QListWidget#ThumbnailList::item:selected {
            background-color: %12;
            border: 2px solid %6;
            color: %6;
            font-weight: 600;
        }
        QListWidget#RecentList {
            background-color: %8;
            border: 1px solid %4;
            border-radius: 12px;
            padding: 6px;
            outline: none;
        }
        QListWidget#RecentList::item {
            padding: 0px 4px;
            border-radius: 8px;
            margin: 2px 0px;
        }
        QListWidget#RecentList::item:hover {
            background-color: %13;
        }
        QListWidget#RecentList::item:selected {
            background-color: %12;
            color: %6;
        }
        QSlider::groove:horizontal {
            height: 5px;
            border-radius: 3px;
            background: %4;
        }
        QSlider::sub-page:horizontal {
            height: 5px;
            border-radius: 3px;
            background: %6;
        }
        QSlider::handle:horizontal {
            background: %6;
            border: 2px solid %8;
            width: 16px;
            height: 16px;
            margin: -6px 0;
            border-radius: 9px;
        }
        QProgressBar {
            background-color: %4;
            border: none;
            border-radius: 4px;
            height: 6px;
            text-align: center;
            color: transparent;
        }
        QProgressBar::chunk {
            background-color: %6;
            border-radius: 4px;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 9px;
            margin: 2px 1px 2px 1px;
        }
        QScrollBar::handle:vertical {
            background: %4;
            border-radius: 4px;
            min-height: 30px;
        }
        QScrollBar::handle:vertical:hover {
            background: %10;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0px;
        }
        QScrollBar:horizontal {
            background: transparent;
            height: 9px;
            margin: 1px 2px 1px 2px;
        }
        QScrollBar::handle:horizontal {
            background: %4;
            border-radius: 4px;
            min-width: 30px;
        }
        QScrollBar::handle:horizontal:hover {
            background: %10;
        }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
            width: 0px;
        }
        QStatusBar {
            background-color: %8;
            border-top: 1px solid %4;
            color: %10;
            font-size: 12px;
            padding: 2px 8px;
        }
        QStatusBar::item {
            border: none;
        }
        QToolTip {
            background-color: %8;
            color: %2;
            border: 1px solid %4;
            border-radius: 6px;
            padding: 4px 8px;
            font-size: 12px;
        }
        QLabel#SecondaryText {
            color: %10;
            background: transparent;
        }
        QLabel#TitleText {
            font-size: 24px;
            font-weight: 700;
            letter-spacing: -0.3px;
            background: transparent;
        }
        QLabel#SectionTitle {
            font-size: 14.5px;
            font-weight: 600;
            background: transparent;
        }
        QLabel#ZoomLabel {
            color: %2;
            background: transparent;
            font-size: 12.5px;
            font-weight: 600;
            padding: 0px 2px;
        }
        QLabel#BrandTitle {
            font-size: 16px;
            font-weight: 700;
            background: transparent;
        }
    )").arg(
        p.windowBg.name(),      // %1
        p.textPrimary.name(),   // %2
        p.sidebarBg.name(),     // %3
        p.border.name(),        // %4
        p.surfaceAltBg.name(),  // %5
        p.accent.name(),        // %6
        p.accentText.name(),    // %7
        p.surfaceBg.name(),     // %8
        p.accentHover.name(),   // %9
        p.textSecondary.name(), // %10
        p.canvasBg.name(),      // %11
        accentSoft,             // %12
        hoverSoft,              // %13
        accentBorder,           // %14
        downIcon,               // %15
        upIcon,                 // %16
        radioOff,               // %17
        radioOn                 // %18
    );
}

void ThemeService::apply(QApplication& app, QWidget* mainWindow, AppTheme theme) {
    s_activeTheme = theme;
    static bool s_styleInstalled = false;
    if (!s_styleInstalled) {
        app.setStyle(new NoFocusRectStyle("Fusion"));
        s_styleInstalled = true;
    }
    const ThemePalette p = paletteFor(theme);
    QPalette qtPal;
    qtPal.setColor(QPalette::Window, p.windowBg);
    qtPal.setColor(QPalette::WindowText, p.textPrimary);
    qtPal.setColor(QPalette::Base, p.surfaceBg);
    qtPal.setColor(QPalette::AlternateBase, p.surfaceAltBg);
    qtPal.setColor(QPalette::Text, p.textPrimary);
    qtPal.setColor(QPalette::Button, p.surfaceAltBg);
    qtPal.setColor(QPalette::ButtonText, p.textPrimary);
    qtPal.setColor(QPalette::Highlight, p.accent);
    qtPal.setColor(QPalette::HighlightedText, p.accentText);
    app.setPalette(qtPal);
    app.setStyleSheet(buildStylesheet(theme));
    if (mainWindow) {
        Platform::applyWindowTheme(mainWindow, p.isDark);
    }
}

} // namespace pdfstudio
