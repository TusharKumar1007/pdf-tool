# PDF Studio

A fast, modern, offline-first desktop PDF productivity application built with **C++20**, **Qt 6 Widgets**, **PDFium**, and **QPDF**.

> **Version:** `v2.6.0` (Windows 10 1809+ / Windows 11 x64)  
> **Privacy:** 100% offline processing — no uploads, no telemetry, no accounts.

![PDF Studio Home Dashboard](docs/screenshots/home-dashboard.png)

---

## Screenshots

| PDF Reader, Annotations & Tools Panel | PDF Tools Hub |
| :---: | :---: |
| ![Reader with Annotations and Tools Panel](docs/screenshots/reader-annotations.png) | ![PDF Tools Hub](docs/screenshots/tools-hub.png) |

| Page Organizer | Dark Mode & Search |
| :---: | :---: |
| ![Page Organizer](docs/screenshots/page-organizer.jpg) | ![Dark Mode and Search](docs/screenshots/reader-dark-search.jpg) |

| Eye Comfort Mode & Print Dialog |
| :---: |
| ![Eye Comfort Mode and Print Dialog](docs/screenshots/print-dialog.jpg) |

---

## Features

### PDF Reader
- **Single-Instance IPC:** Opening additional PDFs from Explorer / Open With / CLI opens them as new tabs inside the existing window and restores it automatically if minimized
- Multi-tab PDF viewing with drag-and-drop opening, individual recent-document removal (`×` button + right-click menu with **Show in Explorer**), and **Clear** history
- **Open in PDF Tools:** Compact **`Tools`** dropdown in the Reader toolbar and tab right-click menu to send the active PDF directly to **Merge PDFs**, **Split PDF**, or **Page Organizer**
- **Layouts:** Continuous scrolling, Single Page, and Two Page views
- **Zoom & Fit:** Zoom In/Out (`Ctrl+Plus`/`Ctrl+Minus`, `Ctrl+Wheel`), persistent **Fit Width** (fits every page to its own width even on mixed portrait/landscape PDFs), and **Fit Page**
- **Non-destructive Reading Modes:** Light (Original), Dark, and Eye Comfort (warm paper tint) without altering source PDFs
- **Seamless Backdrop:** Matches active page edge color so dark PDFs render cleanly without glaring side bars
- **Lazy Async Rendering:** Background PDFium worker, priority queue (Visible > Prefetch > Thumbnail), generation-based cancellation, and configurable byte-budgeted LRU page cache
- **Lazy Thumbnail Sidebar:** Viewport-driven rendering; select and press `Enter` to jump
- **Text Search (`Ctrl+F`):** Async word/phrase search, Match Case, Whole Word, match count, `Enter` (next) / `Shift+Enter` (previous), centers exact match rect even at high zoom, smooth merged-line highlight overlays
- **Password-Protected PDFs:** Clean password prompt on open
- **Forms, Signatures, Images & Links (`Forms` tab):** Fill & save AcroForm fields (editable or flattened), draw/type/import signatures with adaptive background removal and a floating rotate-arrow handle, insert/move/resize/rotate images, and edit clickable web URLs & internal page-jump links
- **Bookmarks / Table of Contents (`Outline` tab):** Async PDFium outline tree with right-aligned page numbers, click-to-jump navigation, and resizable left panel (`Pages` | `Outline` | `Notes` | `Forms`)
- **Native Printing (`Ctrl+P`):** Custom theme-aware Fluent Print dialog defaulting to **Microsoft Print to PDF**, supporting **All Pages**, **Current Page**, **Custom Range**, **Orientation** (`Portrait`/`Landscape`), **Copies**, borderless full-page PDF export, and atomic temp-file cancellation (no 0-byte or half-printed leftovers)
- **Browser-Style Mouse Side Buttons:** Back/Forward thumb buttons navigate across views, PDF tabs, and tools
- **Smart Text Selection & Copy:** Automatic `I-beam` cursor, double-click word selection, `Ctrl+C`, and translucent rounded floating popup with **Copy**, **Highlight**, **Underline**, **Strikethrough** (with clickable custom color dots), and **Remove Markup**
- **Annotations & Compliant `/Annots` Saving:** Collapsible **`Annotate`** toolbar (Highlight, Underline, Strikethrough, Sticky Note, styled Text Box with size/Bold/Italic/Underline/align/color, Freehand Ink with color-matched pencil cursor, Rectangle, Ellipse, Line, Eraser), drag-to-move without switching mode, `Notes` panel with color-dot recoloring & delete, `Ctrl+Z` / `Ctrl+Y` undo/redo, **Save In-Place** / **Save As…** with ISO 32000-1 `/AP` appearance streams (preserves `/Link` hyperlinks)
- **Output Notification Popup:** Bottom-right card with **Open**, **Show in Folder**, and **"Don't show this message again"** (re-enable anytime in Settings)
- **Document Info:** Metadata, PDF version, page count, and file size
- **UI Themes & Modern Tool Screens:** Deep navy, Light, and Eye Comfort themes with native DWM dark titlebar, glass-style tool panels, per-tool accent gradients, rounded dropdown/context menus, and custom app icon (`assets/icons/app.ico`)

### Essential PDF Tools
- **Image to PDF:** JPG, JPEG, PNG, BMP, TIFF, WEBP — live cached preview, instant zero-lag rotation, drag-and-drop reordering, A4/A3/Letter/Legal/Original, Auto/Portrait/Landscape, Fit/Fill/Stretch, custom margins (mm), JPEG quality slider, background color, one-image-per-page or 2×2 grid, progress & cancellation, fast lossless JPEG `/DCTDecode` pass-through
- **Merge PDFs:** Lossless QPDF merge, async page counts & file sizes, first-page preview, drag-and-drop and Up/Down reordering
- **Split PDF:** Extract pages (`Save As…` prompt), split by custom range groups (`1-3, 5, 8-10`), or split every N pages with configurable filename prefix & overwrite confirmation
- **Page Organizer:** Custom reflowing thumbnail grid with uniform-canvas thumbnails (zero ghost boxes on mixed orientations), **`+ Add PDF`** multi-PDF import (combine, reorder, rotate, delete, and extract pages across multiple PDFs in one grid), smooth drag-and-drop auto-scroll, multi-select (`Ctrl+Click` / `Shift+Click`), Move Left/Right, **Move to…** position jump, high-res preview lightbox (`Double-click` / `Enter`, `Ctrl+Wheel` zoom, click-drag pan, click-outside-to-close, rotation), instant rotate, delete, extract selected, Reset, **Save As…**, and **Save In-Place** (`Ctrl+S` with confirmation and automatic reopen in Reader)
- **PDF to Images:** Export PDF pages to **PNG / JPG** at `96 / 150 / 300 DPI` with page ranges, JPG quality slider, progress & cancel, **Open Output Folder**, plus lossless **Extract Embedded Images** (raw JPEG pass-through + RGB/Gray/CMYK→PNG)
- **Compress PDF:** Three profiles (`High Quality` lossless, `Balanced`, `Smallest Size`) with strict-smaller image optimization and exact **Before → After** size savings summary
- **Rotate & Crop:** Lossless page rotation (`90° / 180° / 270°`) and margin cropping (`mm`) with a **live crop overlay preview** and page range selection
- **Metadata Editor:** View and edit `Title`, `Author`, `Subject`, `Keywords`, `Creator`, and `Producer` with **Clear Fields**, **Save As…**, and **Save In-Place** (`Ctrl+S`)
- **Watermark & Page Numbers:** Customizable text watermarks (font size, angle, opacity, color) and formatted page numbers (`1`, `Page 1`, `Page 1 of N`, 6 positions, margin, start number) with **live HiDPI preview**
- **Protect & Unlock:** **AES-256 (R6)** password encryption with print/copy/edit permissions, password-first verification before Save As, auto-detection of locked PDFs, **RAM-only session password cache**, and seamless editing of password-protected PDFs across all tools (saving back re-encrypted to the original file!)
- **Edit PDF Text (Stage 7):** True native vector text editing powered by PDFium page-object APIs — click any text line to replace, move, restyle, or delete it directly in the content stream (no whiteout hacks). Includes move-only preservation (keeps original embedded font, kerning, and color intact when dragging), automatic font & size detection, hex color chip with live dot, synced **B / I** toggles, smart magenta alignment snap guides, inline **`Link URL / page:N`** editing, **Undo / Redo**, **Save In-Place** (`Ctrl+S` with confirmation), and **Save As…**
- **OCR & Scanned Docs:** 100% offline OCR powered by built-in **Windows OCR (`Windows.Media.Ocr`)** — zero extra installer size. Turn scanned PDFs into selectable/searchable PDFs (`3 Tr` invisible text layer), extract text from PDFs or images (`PNG`, `JPG`, `BMP`, `TIFF`, `WEBP`), switch between **Preview**, **Text** (full-width reading view with `PAGE N` dividers, inline `Find in text…`, `Enter` / `Shift+Enter` match navigation, and **Keep original line breaks**), and **Side by side** views, with automatic tab reload on overwrite
- **Document Conversion (Stage 4):** Offline batch conversion between **PDF ↔ TXT**, **PDF ↔ DOCX** (with multi-line table merging & image-only page embedding), **PDF ↔ Excel (`.xlsx` / `.csv`)**, **PPTX → PDF**, and **HTML → PDF** with overwrite confirmation, `OutputPopup` (`Show in Folder` + `Open`), custom format icons, and clear formatting-limitation notices
- **Tools Hub Instant Search:** Filter all PDF tools instantly as you type
- **Lightweight Undo / Redo (`Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z`):** Instant snapshot-based undo/redo across **PDF Reader Annotations**, **Page Organizer**, **Image to PDF**, and **Merge PDFs**

---

## Keyboard Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `Ctrl+O` | Open PDF (in Reader/Home) or add files to active tool (in PDF Tools) |
| `Ctrl+W` | Close active PDF tab |
| `Ctrl+B` | Toggle navigation sidebar |
| `Ctrl+F` | Find text in document (`Enter`: next, `Shift+Enter`: previous, `Esc`: close) |
| `Ctrl+S` | Save in place (in Page Organizer, asks confirmation) |
| `Ctrl+P` | Print PDF (custom Fluent dialog with All Pages / Current Page / Range / Orientation / Copies) |
| `Ctrl+C` | Copy selected text (in Reader) |
| `Ctrl+Z` / `Ctrl+Y` | Undo / Redo (in PDF Reader Annotations & PDF Tools) |
| `Mouse Back` / `Forward` | Navigate across recent views, PDF tabs, and PDF Tools |
| `Left` / `Right` | Previous / Next page (in Reader) |
| `Enter` | Jump to selected thumbnail page |
| `Ctrl+Left-Click & Drag` | Pan/drag zoomed page from anywhere in Reader (even over text) |
| `Ctrl++` / `Ctrl+−` / `Ctrl+Wheel` | Zoom In / Out |
| `F11` | Full-screen reading mode |

---

## Tech Stack & Licensing

| Component | Version | License |
| :--- | :--- | :--- |
| C++20 (MSVC v143) | VS 2022 Build Tools | — |
| Qt 6 Widgets / Gui / Core / Svg / PrintSupport / Network | `6.8.2` (dynamically linked) | LGPL v3 |
| PDFium (rendering & text search) | `chromium/8230` (win-x64, non-V8) | BSD-3-Clause / Apache-2.0 |
| QPDF (lossless merge/split/rotate/write) | `11.10.1` (msvc64) | Apache-2.0 |
| spdlog (rotating file logger) | `1.15.0` (header-only) | MIT |
| GoogleTest (unit/integration tests only) | `1.15.2` | BSD-3-Clause |

See [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt) for full redistribution and LGPL v3 compliance notices.

---

## Building From Source (Windows x64)

### Prerequisites
- Visual Studio 2022 Build Tools (C++ workload + Windows 11 SDK)
- Project-local tools/dependencies fetched into `tools/` and `deps/` (zero global `PATH` changes):
  ```powershell
  pwsh -File scripts/fetch_deps.ps1
  ```
  Plus Qt `6.8.2` (`win64_msvc2022_64` with `qtimageformats`) under `deps/qt/6.8.2/msvc2022_64/`.

### Quick Build & Test
Double-click **`build.bat`** or run:
```bat
build.bat release test
```
Or directly with PowerShell:
```powershell
pwsh -File scripts/build.ps1 -Config release -RunTests
```

### Packaging (Portable + Installer)
```powershell
pwsh -File scripts/package.ps1
```
- Portable zip output: `out/PdfStudio-win64-portable.zip`
- Inno Setup installer script: `installer/installer.iss` → compiles to **`out/pdf_studio_setup.exe`** (automatically invoked if `ISCC.exe` is installed, or open `installer/installer.iss` in Inno Setup Compiler and press **Compile**).

> **OS Architecture Note:** The primary `main` branch builds **64-bit Windows 10 (1809+) / 11** binaries using **Qt 6.8.2 x64**, **PDFium win-x64**, and **QPDF msvc64**. An isolated **32-bit (x86)** build is maintained separately on branch **`studio_32_bit`** using **Qt 5.15.2 (`win32_msvc2019`)**, **PDFium win-x86**, and **QPDF msvc32**, producing **`out/pdf_studio_x86_setup.exe`** and **`out/PdfStudio-win32-portable.zip`**.

---

## Legacy Python Prototype

The original Python/PyQt5 prototype is preserved intact on Git tag **`legacy-python-v0`** and under `legacy/`.
