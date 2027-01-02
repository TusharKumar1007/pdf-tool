#pragma once

#include <QColor>
#include <QIcon>

namespace pdfstudio {

enum class IconId {
    BrandPdf,
    Home,
    BookOpen,
    Settings,
    FolderOpen,
    PanelLeft,
    LayoutGrid,
    ChevronLeft,
    ChevronRight,
    ChevronUp,
    ChevronDown,
    ZoomIn,
    ZoomOut,
    FitWidth,
    FitPage,
    Search,
    Info,
    Close,
    Trash,
    FilePdf,
    Wrench,
    Image,
    Merge,
    Split,
    Layers,
    RotateCw,
    RotateCcw,
    Plus,
    ArrowUp,
    ArrowDown,
    Palette,
    Undo,
    Redo,
    Printer,
    Bookmark,
    Pointer,
    Highlighter,
    Underline,
    Strikethrough,
    StickyNote,
    TypeText,
    Pen,
    Square,
    Circle,
    LineShape,
    Save,
    Eraser,
    FileTxt,
    FileDocx,
    FileXlsx,
    FilePptx,
    FileHtml,
    ConvertSwap,
    Sparkles,
    Shield,
    FilePlus,
    ListView,
    ScanText,
    Copy
};

/**
 * Generates razor-sharp, high-DPI, theme-tinted vector icons from clean inline SVG geometry.
 * Zero external icon licensing dependencies.
 */
class Icons {
public:
    static QIcon get(IconId id, const QColor& color, int size = 18);
    static QIcon getDual(IconId id, const QColor& normalColor, const QColor& activeColor, int size = 18);
};

} // namespace pdfstudio
