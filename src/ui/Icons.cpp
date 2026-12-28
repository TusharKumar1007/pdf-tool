#include "ui/Icons.hpp"

#include <QByteArray>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

namespace pdfstudio {

namespace {

const char* svgBodyFor(IconId id) {
    switch (id) {
    case IconId::BrandPdf:
        return R"(
            <rect x="4" y="2.5" width="16" height="19" rx="3" stroke="currentColor" stroke-width="1.8" fill="none"/>
            <path d="M8 8.5h8M8 12.5h8M8 16.5h5" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"/>
        )";
    case IconId::Home:
        return R"(
            <path d="M3.5 10.8 12 3.5l8.5 7.3v8.2a1.5 1.5 0 0 1-1.5 1.5h-4.5v-6h-5v6H5a1.5 1.5 0 0 1-1.5-1.5v-8.2Z"
                  stroke="currentColor" stroke-width="1.75" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::BookOpen:
        return R"(
            <path d="M12 6.5C10.5 5 8 4.5 4 4.5v13c4 0 6.5.5 8 2 1.5-1.5 4-2 8-2v-13c-4 0-6.5.5-8 2Z"
                  stroke="currentColor" stroke-width="1.75" stroke-linejoin="round" fill="none"/>
            <path d="M12 6.5v13" stroke="currentColor" stroke-width="1.75" stroke-linecap="round"/>
        )";
    case IconId::Settings:
        return R"(
            <circle cx="12" cy="12" r="3" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33
                     1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33
                     l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09
                     A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06
                     a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51
                     1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9
                     c.26.6.77 1.02 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1Z"
                  stroke="currentColor" stroke-width="1.6" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::FolderOpen:
        return R"(
            <path d="M3.5 7A2 2 0 0 1 5.5 5H9l2 2h7.5a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2V7Z"
                  stroke="currentColor" stroke-width="1.75" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::PanelLeft:
        return R"(
            <rect x="3" y="4" width="18" height="16" rx="2.5" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <path d="M9 4v16" stroke="currentColor" stroke-width="1.75"/>
        )";
    case IconId::LayoutGrid:
        return R"(
            <rect x="3.5" y="3.5" width="7" height="7" rx="1.5" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <rect x="13.5" y="3.5" width="7" height="7" rx="1.5" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <rect x="3.5" y="13.5" width="7" height="7" rx="1.5" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <rect x="13.5" y="13.5" width="7" height="7" rx="1.5" stroke="currentColor" stroke-width="1.75" fill="none"/>
        )";
    case IconId::ChevronLeft:
        return R"(<path d="m14.5 6-6 6 6 6" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round" fill="none"/>)";
    case IconId::ChevronRight:
        return R"(<path d="m9.5 6 6 6-6 6" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round" fill="none"/>)";
    case IconId::ChevronUp:
        return R"(<path d="m6 14.5 6-6 6 6" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round" fill="none"/>)";
    case IconId::ChevronDown:
        return R"(<path d="m6 9.5 6 6 6-6" stroke="currentColor" stroke-width="1.9" stroke-linecap="round" stroke-linejoin="round" fill="none"/>)";
    case IconId::ZoomIn:
        return R"(
            <circle cx="10.8" cy="10.8" r="6.8" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <path d="m16 16 4.2 4.2M10.8 7.8v6M7.8 10.8h6" stroke="currentColor" stroke-width="1.75" stroke-linecap="round"/>
        )";
    case IconId::ZoomOut:
        return R"(
            <circle cx="10.8" cy="10.8" r="6.8" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <path d="m16 16 4.2 4.2M7.8 10.8h6" stroke="currentColor" stroke-width="1.75" stroke-linecap="round"/>
        )";
    case IconId::FitWidth:
        return R"(
            <path d="M4 5v14M20 5v14M8.5 9.5 6 12l2.5 2.5M15.5 9.5 18 12l-2.5 2.5M6.5 12h11"
                  stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::FitPage:
        return R"(
            <path d="M4 8V5.5A1.5 1.5 0 0 1 5.5 4H8M16 4h2.5A1.5 1.5 0 0 1 20 5.5V8M20 16v2.5a1.5 1.5 0 0 1-1.5 1.5H16M8 20H5.5A1.5 1.5 0 0 1 4 18.5V16"
                  stroke="currentColor" stroke-width="1.75" stroke-linecap="round" fill="none"/>
            <rect x="8.5" y="7.5" width="7" height="9" rx="1" stroke="currentColor" stroke-width="1.5" fill="none"/>
        )";
    case IconId::Search:
        return R"(
            <circle cx="11" cy="11" r="6.5" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <path d="m16 16 4.5 4.5" stroke="currentColor" stroke-width="1.75" stroke-linecap="round"/>
        )";
    case IconId::Info:
        return R"(
            <circle cx="12" cy="12" r="8.5" stroke="currentColor" stroke-width="1.75" fill="none"/>
            <path d="M12 11v5.2" stroke="currentColor" stroke-width="1.8" stroke-linecap="round"/>
            <circle cx="12" cy="7.8" r="1" fill="currentColor"/>
        )";
    case IconId::Close:
        return R"(<path d="M6.5 6.5 17.5 17.5M17.5 6.5 6.5 17.5" stroke="currentColor" stroke-width="1.9" stroke-linecap="round"/>)";
    case IconId::Trash:
        return R"(
            <path d="M4.5 7h15M9.5 7V4.8a.8.8 0 0 1 .8-.8h3.4a.8.8 0 0 1 .8.8V7M7 7l.9 12a1.5 1.5 0 0 0 1.5 1.4h5.2a1.5 1.5 0 0 0 1.5-1.4L17 7"
                  stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::FilePdf:
        return R"(
            <path d="M6 3.5h8.2L19 8.3V19a1.5 1.5 0 0 1-1.5 1.5h-11A1.5 1.5 0 0 1 5 19V5a1.5 1.5 0 0 1 1.5-1.5Z"
                  stroke="currentColor" stroke-width="1.7" stroke-linejoin="round" fill="none"/>
            <path d="M14 3.5v5h5M8.5 13h7M8.5 16.5h4.5" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"/>
        )";
    case IconId::Wrench:
        return R"(
            <path d="M14.7 6.3a1 1 0 0 0 0 1.4l1.6 1.6a1 1 0 0 0 1.4 0l3.1-3.1a5.5 5.5 0 0 1-7.4 7.4L7.2 19.8a2 2 0 1 1-2.8-2.8l6.2-6.2a5.5 5.5 0 0 1 7.4-7.4l-3.3 2.9Z"
                  stroke="currentColor" stroke-width="1.65" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::Image:
        return R"(
            <rect x="3.5" y="4.5" width="17" height="15" rx="2.5" stroke="currentColor" stroke-width="1.7" fill="none"/>
            <circle cx="9" cy="9.5" r="1.6" fill="currentColor"/>
            <path d="m4.5 17 4.8-4.5 3.4 3.2 3-2.7 3.8 4" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::Merge:
        return R"(
            <circle cx="6" cy="6" r="2.2" stroke="currentColor" stroke-width="1.7" fill="none"/>
            <circle cx="6" cy="18" r="2.2" stroke="currentColor" stroke-width="1.7" fill="none"/>
            <circle cx="18" cy="12" r="2.2" stroke="currentColor" stroke-width="1.7" fill="none"/>
            <path d="M8.2 6h2.3a3 3 0 0 1 3 3v6a3 3 0 0 1-3 3H8.2M13.5 12h2.3"
                  stroke="currentColor" stroke-width="1.7" stroke-linecap="round" fill="none"/>
        )";
    case IconId::Split:
        return R"(
            <circle cx="6" cy="12" r="2.2" stroke="currentColor" stroke-width="1.7" fill="none"/>
            <circle cx="18" cy="6" r="2.2" stroke="currentColor" stroke-width="1.7" fill="none"/>
            <circle cx="18" cy="18" r="2.2" stroke="currentColor" stroke-width="1.7" fill="none"/>
            <path d="M8.2 12h2.3a3 3 0 0 0 3-3V6h2.3M10.5 12a3 3 0 0 1 3 3v3h2.3"
                  stroke="currentColor" stroke-width="1.7" stroke-linecap="round" fill="none"/>
        )";
    case IconId::Layers:
        return R"(
            <path d="m12 3.5 8.5 4.8L12 13 3.5 8.3 12 3.5Z" stroke="currentColor" stroke-width="1.7" stroke-linejoin="round" fill="none"/>
            <path d="m3.5 12.8 8.5 4.7 8.5-4.7M3.5 16.8l8.5 4.7 8.5-4.7" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::RotateCw:
        return R"(
            <path d="M20 11a8 8 0 1 1-2.3-5.6L20 7.7M20 3.5v4.2h-4.2"
                  stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::RotateCcw:
        return R"(
            <path d="M4 11a8 8 0 1 0 2.3-5.6L4 7.7M4 3.5v4.2h4.2"
                  stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" fill="none"/>
        )";
    case IconId::Plus:
        return R"(<path d="M12 5v14M5 12h14" stroke="currentColor" stroke-width="1.9" stroke-linecap="round"/>)";
    case IconId::ArrowUp:
        return R"(<path d="M12 19V5M6.5 10.5 12 5l5.5 5.5" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" fill="none"/>)";
    case IconId::ArrowDown:
        return R"(<path d="M12 5v14M6.5 13.5 12 19l5.5-5.5" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" fill="none"/>)";
    case IconId::Palette:
        return R"(
            <circle cx="12" cy="12" r="8.5" stroke="currentColor" stroke-width="1.7" fill="none"/>
            <circle cx="9" cy="9.5" r="1.1" fill="currentColor"/>
            <circle cx="13.5" cy="8.2" r="1.1" fill="currentColor"/>
            <circle cx="15.8" cy="12" r="1.1" fill="currentColor"/>
            <circle cx="10.2" cy="15" r="1.4" fill="currentColor"/>
        )";
    case IconId::Undo:
        return R"(
            <path d="M9 14 4 9l5-5" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" fill="none"/>
            <path d="M4 9h10.5a5.5 5.5 0 0 1 0 11H11" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" fill="none"/>
        )";
    case IconId::Redo:
        return R"(
            <path d="m15 14 5-5-5-5" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" fill="none"/>
            <path d="M20 9H9.5a5.5 5.5 0 0 0 0 11H13" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" fill="none"/>
        )";
    }
    return "";
}

QPixmap renderSvg(IconId id, const QColor& color, int size) {
    QString svg = QString(
                      R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" width="24" height="24">%1</svg>)")
                      .arg(QString::fromUtf8(svgBodyFor(id)));
    svg.replace("currentColor", color.name(QColor::HexRgb));

    QSvgRenderer renderer(svg.toUtf8());
    // Render at 2x for crisp high-DPI scaling on Windows 100%-200% displays
    constexpr qreal dpr = 2.0;
    QPixmap pm(qRound(size * dpr), qRound(size * dpr));
    pm.fill(Qt::transparent);
    pm.setDevicePixelRatio(dpr);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    renderer.render(&p, QRectF(0, 0, size, size));
    return pm;
}

} // namespace

QIcon Icons::get(IconId id, const QColor& color, int size) {
    return QIcon(renderSvg(id, color, size));
}

QIcon Icons::getDual(IconId id, const QColor& normalColor, const QColor& activeColor, int size) {
    QIcon icon;
    icon.addPixmap(renderSvg(id, normalColor, size), QIcon::Normal, QIcon::Off);
    icon.addPixmap(renderSvg(id, activeColor, size), QIcon::Normal, QIcon::On);
    icon.addPixmap(renderSvg(id, activeColor, size), QIcon::Active, QIcon::On);
    return icon;
}

} // namespace pdfstudio
