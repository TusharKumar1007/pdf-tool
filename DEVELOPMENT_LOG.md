# Development Log

Chronological engineering log documenting audits, decisions, milestones, and test results.

---

## 2026-12-27 — Stage 0: Research, Audit & Architecture

### Completed
- Inspected repository `https://github.com/TusharKumar1007/pdf-tool.git` (branch `gui_start`, commit `bb5c6bde80defb32f7ac9fc19ecb5ac3b7f50836`).
- Audited `pdf.py` (260 lines, procedural PyQt5 + PyMuPDF + PyPDF2), `requirements.txt`, `icon.ico`, `pdf_svg.svg`, `README.md`, and `.gitignore`.
- Identified key defects in prototype:
  - Synchronous UI-thread PDF rendering and manipulation.
  - Upfront rendering of all pages with no virtualization or cache.
  - Hardcoded white card style breaking Dark Mode.
  - Deprecated `PyPDF2` dependency and AGPLv3-licensed `PyMuPDF`.
  - 32-bit Python 3.10 virtual environment (`pdfenv`).
  - Missing overwrite protection and minimal error handling.
- Audited local Windows 11 Pro x64 toolchain:
  - Available: `git`, Python 3.11.7 (system), Python 3.10.11 32-bit (`pdfenv`), `rustc 1.85.0` / `cargo`, `dotnet` runtime (no SDK).
  - Missing on PATH: `cmake`, `ninja`, MSVC `cl.exe`, `g++`, `vcpkg`, `qmake6` (`C:\Qt` not present).
- Verified licensing and OS support for candidate stacks:
  - Confirmed **Qt 6** requires **Windows 10 (1809+)**; Windows 8.1 is not officially supported.
  - Confirmed **Qt 6 LGPL v3** is commercial-safe with dynamic linking.
  - Confirmed **PDFium (BSD-3-Clause/Apache-2.0)** and **QPDF (Apache-2.0)** avoid AGPLv3/GPL copyleft restrictions of MuPDF/Poppler.
- Selected recommended primary stack: **C++20 + Qt 6 (Widgets) + CMake + PDFium + QPDF**.
- Created Stage 0 documentation suite:
  - `PROJECT_PLAN.md`
  - `ARCHITECTURE.md`
  - `COMPATIBILITY.md`
  - `TECHNOLOGY_COMPARISON.md`
  - `ROADMAP.md`
  - `DEVELOPMENT_LOG.md`

### Decisions Pending User Approval
1. Approve **C++20 + Qt 6 (Widgets) + CMake + PDFium + QPDF** as the Stage 1 stack.
2. Confirm Windows 10 (1809+) / Windows 11 x64 as the primary Stage 1 release target (leaving Windows 8.1 as an optional future legacy branch if needed).
3. Confirm moving original `pdf.py` to `legacy/` (or tagging `legacy-python-v0`) when Stage 1 begins.

---

## 2026-12-27 — Environment Setup & Stage 1 (Phases 1–3) Foundation

### Git Preservation
- Created annotated tag `legacy-python-v0` at original commit `bb5c6bde80defb32f7ac9fc19ecb5ac3b7f50836`.
- Preserved original Python prototype files under `legacy/`.
- Created and switched to development branch `cpp-stage1`.

### Environment Installed (Zero Global PATH Changes)
- **Shared (Approved):** Visual Studio 2022 Build Tools `17.14.47` (MSVC `14.44.35207`, Windows SDK `10.0.26100.0`).
- **Project-local (`tools/` & `deps/`):**
  - CMake `3.31.6` (SHA256 verified)
  - Ninja `1.12.1`
  - Qt `6.8.2` (`win64_msvc2022_64`: `qtbase`, `qtsvg`, `qtimageformats`, `qttools`)
  - PDFium `chromium/8230` (win-x64, non-V8, BSD-3-Clause/Apache-2.0)
  - QPDF `11.10.1` (msvc64, Apache-2.0, SHA256 verified)
  - spdlog `1.15.0` (MIT, header-only)
  - GoogleTest `1.15.2` (BSD-3-Clause, test-only)
- Recorded all exact SHA256 hashes, paths, and uninstall steps in `docs/INSTALLATION_MANIFEST.md`.
- Verified `scripts/cleanup-development-environment.ps1` in dry-run preview mode.

### Stage 1 Code Implemented
- **Phase 1 (Shell & Foundation):** CMake + Ninja presets (`CMP0141` + `/Z7` embedded debug info), `AppPaths`, `Logger` (`spdlog` rotating file), `FileSafety` (atomic temp write + source overwrite protection), `SettingsService` (`QSettings` INI), `ThemeService` (Light / Dark / Eye Comfort + Win32 DWM dark titlebar), `MainWindow`, `SidebarWidget`, `HomeWidget` (recent docs, drag-and-drop), `SettingsWidget`, `ToastBanner`.
- **Phase 2 (PDFium Reader Core):** Thread-serialized `PdfiumEngine` (separate from lossless `QpdfEngine`), `PageCache` (thread-safe byte-budgeted LRU), `RenderQueue` (priority: Visible > Prefetch > Thumbnail + generation-based cancellation), `DocumentManager` background worker thread, `PdfViewport` (continuous/single/two-page, zoom, fit width/page, Ctrl+wheel), lazy `ThumbnailPanel`.
- **Phase 3 (Reading Modes, Search, Tabs):** Non-destructive Reading Modes (Light / Dark / Eye Comfort), async text extraction & search (`SearchService`, `SearchBar` with `Ctrl+F`, case-sensitive, whole-word, match count, prev/next, yellow/orange highlights), multi-document tabs (`ReaderWidget` / `DocumentTabWidget`), document info dialog, `F11` full-screen, password-protected PDF prompt.

### Build & Test Verification (`Release` x64)
- **Executable built & deployed:** `build/release/PdfStudio.exe` (Qt 6 + `qjpeg`/`qwebp`/`qtiff`/`qsvg`/`qico` + `pdfium.dll` + `qpdf29.dll` deployed via `windeployqt`).
- **Compiler result:** Zero errors, zero warnings (`/W4`).
- **GoogleTest (`ctest --output-on-failure`):** **7 / 7 passed (100%, 1.47s)**
  - `FileSafetyTest.RejectsMissingInputFile` — PASS
  - `FileSafetyTest.ProtectsOriginalSourceFromOverwrite` — PASS
  - `PdfEnginesTest.PdfiumOpensAndRendersGeneratedPdf` — PASS
  - `PdfEnginesTest.PdfiumRejectsCorruptFileGracefully` — PASS
  - `PdfEnginesTest.QpdfMergesAndExtractsPagesLosslessly` — PASS
  - `PageCacheTest.EnforcesByteBudgetAndLruOrder` — PASS
  - `RenderQueueTest.PrioritizesVisibleOverThumbnailAndDropsStale` — PASS

### UI Polish & Bug Fixes
- Added collapsible navigation sidebar (`◀` in sidebar header, `☰` toggle in Reader toolbar synced across tabs, fallback `Show Sidebar` reveal bar on Home/Settings or when last tab closes, `Ctrl+B` shortcut). Rebuilt `Release` x64 (0 errors, 0 warnings); **7/7 GoogleTest passed (0.78s)**.
- Replaced Unicode symbol buttons with a custom high-DPI, theme-tinted inline SVG icon system (`src/ui/Icons.hpp/.cpp`). Modernized `ThemeService`, `SidebarWidget`, `DocumentTabWidget` (48px grouped toolbar with vertical dividers and ghost icon buttons), `SearchBar`, `ThumbnailPanel`, `HomeWidget`, `SettingsWidget`, and `ToastBanner`. Live icon re-tinting wired across Light / Dark / Eye Comfort themes. Rebuilt `Release` x64 (0 errors, 0 warnings); **7/7 GoogleTest passed (0.70s)**.
- Fixed duplicate-tab bug on recent document double-click (`HomeWidget` fired both `itemDoubleClicked` and `itemActivated`; removed duplicate signal + added `m_openingPaths` in-flight guard and post-open dedupe in `MainWindow`). Rebuilt `Release` x64 (0 errors, 0 warnings); **7/7 GoogleTest passed (0.76s)**.

### Stage 1 PDF Tools Implemented
- **`PageRangeParser` (`src/core/PageRangeParser.hpp/.cpp`):** Validates single pages, ranges (`1-3, 5, 8-10`), and every-N chunking.
- **`ImageToPdfWriter` (`src/engines/image/ImageToPdfWriter.hpp/.cpp`):** Qt ImageIO (JPG/JPEG/PNG/BMP/TIFF/WEBP, EXIF auto-transform) + fast lossless `/DCTDecode` JPEG pass-through + QPDF + atomic temp writes + cancellation + progress callback.
- **`ToolsHubWidget` (`src/modules/tools/ToolsHubWidget.hpp/.cpp`):** Added **PDF Tools** sidebar navigation item and **Quick Tools** buttons on Home.
  - **Image to PDF (`ImageToPdfWidget`):** Thumbnail queue with drag-and-drop reorder, live preview + dimensions/format/size metadata, rotate CW/CCW, A4/A3/Letter/Legal/Original, Auto/Portrait/Landscape, Fit/Fill/Stretch, custom margins (mm), quality slider, background color picker, one-image-per-page or 2×2 grid mode, progress & cancel.
  - **Merge PDFs (`MergePdfWidget`):** Multi-PDF queue, async page count & first-page preview, drag-and-drop + Up/Down reorder, lossless QPDF merge.
  - **Split PDF (`SplitPdfWidget`):** Extract pages, split by range group, or split every N pages into chosen output folder.
  - **Page Organizer (`PageOrganizerWidget`):** Visual thumbnail grid (async PDFium renders), multi-select, drag-and-drop reorder, rotate CW/CCW, delete, extract selected, reset, Save As New PDF (never overwrites source).
- **Tests (`ctest --output-on-failure`):** **13 / 13 passed (100%, 1.73s)** — added `PageRangeParserTest` (3) and `ImageToPdfTest` (3).
- **Measured Benchmarks (`build/release/PdfStudioBench.exe`):**
  - Image-to-PDF (10× 1200×1600 JPG): **236.1 ms**
  - QPDF Merge (20 pages): **29.5 ms**
  - QPDF Split/Rotate (4 pages): **28.6 ms**
  - PDFium Open (20-page PDF): **3.24 ms**
  - PDFium First Page Render (100%): **29.26 ms**
  - PDFium 10 Thumbnails (0.22×): **21.37 ms**
  - Peak Working Set: **32.36 MB**

### Stage 1 Polish & Bug Fixes (From User Screenshots)
- Fixed shaded background boxes behind labels/checkboxes/radios (`QLabel, QCheckBox, QRadioButton, QGroupBox { background-color: transparent; }`).
- Embedded crisp theme-aware SVG icons (`chevron_down`, `chevron_up`, `check_white`) for `QComboBox`, `QSpinBox`, `QDoubleSpinBox`, and `QCheckBox`/`QRadioButton`. Added accent-tinted `SecondaryButton` style with proper margins for **Browse…** buttons.
- Fixed orphaned `.tmp` file leaks in `FileSafety::atomicReplace()` (always removes temp file on failure).
- Added **`Ctrl+W`** shortcut to close the active PDF tab and release file locks immediately.
- Added open-in-Reader checks across all 4 PDF tools (`ImageToPdf`, `Merge`, `Split`, `PageOrganizer`) with clear error messages telling the user to close the tab (`Ctrl+W`) or choose a new filename.
- Fixed **Image to PDF** rotation lag/glitches by caching bounded preview (≤1400 px) and thumbnail (≤120 px) bitmaps in memory for instant rotation; fixed filename clipping with no horizontal scrollbar.
- Upgraded **Split PDF**: Extract mode opens a **Save As** dialog; multi-file modes added a **Filename prefix** field and confirm before overwriting existing files.
- Fixed **Page Organizer** drag-and-drop: added custom reflowing `OrganizerGridWidget` (snaps single or multi-selected dragged pages cleanly into the grid instead of floating away), sequential **`1 · Page X`** position labels, **◀ / ▶** move buttons, instant cached rotation, and drag-a-PDF-to-open.
- Replaced square-ish CSS radio button borders with crisp anti-aliased embedded SVG radio indicators (`radio_off_*` / `radio_on_*` for Light, Dark, Eye Comfort).
- Upgraded `OrganizerGridWidget` with explicit custom `QDrag` (`application/x-pdfstudio-organizer-pages`), multi-page count badge, and live vertical insertion bar — fixes Qt `IconMode` `⊘` disabled drop cursor permanently.
- Updated `PdfViewport::paintEvent()` to sample the active rendered page's corner color so dark PDFs sit seamlessly on pure dark/black backgrounds with zero bright side bars.
- Added smooth edge auto-scroll (`QTimer`, 68px edge zone, proportional speed) while dragging pages in `OrganizerGridWidget`, plus a **Move to…** toolbar button for instant jumps on large PDFs.
- Fixed `PdfViewport::setSearchMatches()` to scroll both vertically and horizontally to center the exact active match rect (even at 200%+ zoom) with a crisp orange outline around the active match; widened the layout dropdown so `Continuous` no longer truncates.
- Fixed left `ThumbnailPanel` horizontal clipping (`210px` width, `164×200` items, `ScrollBarAlwaysOff`) and wired `itemActivated` so pressing **Enter** jumps to the selected thumbnail page.
- Added **`Left` / `Right` arrow** shortcuts for previous/next page in Reader (ignored while typing inside inputs).
- Made **`Ctrl+O`** context-aware inside **PDF Tools** (Image to PDF → Add Images, Merge → Add PDFs, Split → Choose PDF, Page Organizer → Open PDF; elsewhere opens in Reader).
- Installed global `NoFocusRectStyle` (`QProxyStyle` suppressing `PE_FrameFocusRect`) in `ThemeService.cpp` + `outline: none` + `Qt::NoFocus` on sidebar nav buttons to eliminate dotted focus boxes app-wide.
- Upgraded `PdfViewport` with persistent `FitMode` (`Manual` / `FitWidth` / `FitPage`) and per-page zoom computation so every page (including mixed portrait/landscape PDFs) fits its own exact width/height automatically in Continuous, Single Page, and Two Page views.
- Added **Save In-Place** (`Save` button + **`Ctrl+S`** shortcut) to **Page Organizer** with explicit confirmation dialog (default Cancel), atomic temp write (`allowInPlace=true` only after confirmation), and automatic Reader tab close/reload when open.
- Fixed **`Shift+Enter`** in `SearchBar` (checks `Qt::ShiftModifier` on `returnPressed` to step to previous match instead of next).
- Added lightweight header-only **`UndoStack<State>`** (`src/core/UndoStack.hpp`, 50-step cap, zero bitmap duplication, `<1 ms`) + crisp **Undo / Redo** SVG icons and **`Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z`** shortcuts in **Page Organizer**, **Image to PDF**, and **Merge PDFs**.
- Rebuilt `Release` x64 (0 errors, 0 warnings); **14 / 14 GoogleTest passed (1.88s)** (added `UndoStackTest`).

### Release `v2.0.0` Packaging & GitHub Hygiene
- Bumped application version to **`2.0.0`** across `CMakeLists.txt`, `src/main.cpp`, `SidebarWidget`, and `SettingsWidget`.
- Updated `README.md` (features, shortcuts, build/packaging instructions, licensing, OS architecture note).
- Hardened `.gitignore` (excludes `build/`, `out/`, `deps/`, `tools/`, `.cache/`, `pdfenv/`, `docs/INSTALLATION_MANIFEST.md`, logs, temp files, binaries, archives).
- Privacy audit confirmed zero personal local paths/usernames will be pushed to GitHub.
- Added `THIRD_PARTY_LICENSES.txt` (Qt 6 LGPL v3, PDFium BSD-3/Apache-2.0, QPDF Apache-2.0, spdlog MIT).
- Added `build.bat`, `scripts/package.ps1`, `installer/installer.iss` (`pdf_studio_setup.exe` for Windows 10 1809+ / 11 x64), and `installer/installer_x86_legacy_template.iss` (template for future separate 32-bit build).

### Post-Release Polish (v2.0.0 Fixes)
- Fixed jagged per-character search highlight boxes by adding `mergeSameLineRects()` in `PdfiumEngine::searchText()` and switching `PdfViewport` to smooth borderless rounded highlights (`CompositionMode_Multiply` on light pages so text remains crisp and readable; translucent amber on dark pages).
- Fixed window resizing locks and layout breaks: lowered `MainWindow` minimum size to `700×480`, set `QSizePolicy::Ignored` + `minimumSize(0, 0)` on `QStackedWidget` pages, wrapped dense toolbars (`DocumentTabWidget`, `PageOrganizerWidget`, `ImageToPdfWidget`) in frameless horizontal `QScrollArea`s, relaxed rigid panel widths (`ImageToPdf`, `Merge`, `Split`), made `QSplitter` collapsible, shrunk `SearchBar` min width, and added a 120 ms debounced resize re-render timer in `PdfViewport`.
- Rebuilt `Release` x64 (0 errors, 0 warnings); **14 / 14 GoogleTest passed (1.03s)**. Regenerated `out/PdfStudio-win64-portable.zip`.
- Integrated `pdf-studio-brand-kit`: built multi-resolution `assets/icons/app.ico` (7 sizes: `16`–`256` px, 30.9 KB), embedded PE icon + Windows VersionInfo (`v2.0.0.0`) directly into `PdfStudio.exe` via `assets/app.rc`, wired full-color `brand_mark.png` in `SidebarWidget`, and updated feature icons (`Reader`, `Image to PDF`, `Merge`, `Split`, `Organize`) in `Icons.cpp` with matching brand-kit SVG geometry. Rebuilt `Release` x64 (0 errors, 0 warnings); **14 / 14 GoogleTest passed (1.79s)**; repackaged `out/PdfStudio-win64-portable.zip`.
- Added single-instance IPC (`src/core/SingleInstance.hpp/.cpp` using `Qt6::Network` `QLocalServer`/`QLocalSocket`, user-scoped named pipe with `UserAccessOption`, JSON payload forwarding, and race/stale-pipe handling) so opening additional PDFs via Explorer / Open With / CLI opens them as new tabs inside the existing PDF Studio window and brings it to front instead of spawning duplicate windows. Rebuilt `Release` x64 (0 errors, 0 warnings); **15 / 15 GoogleTest passed (1.60s)**; repackaged `out/PdfStudio-win64-portable.zip`.
- Final Stage 1 polish:
  - Added individual recent-document removal (`SettingsService::removeRecentDocument`, per-row `×` button + right-click context menu with Open / Show in Explorer / Remove from Recent), fixed `RecentList::item` vertical padding conflict so rows render cleanly at `44 px` height.
  - Added compact **`Tools`** dropdown in the Reader toolbar + tab bar right-click menu to send the active PDF directly into **Merge PDFs**, **Split PDF**, or **Page Organizer**.
  - Added modern rounded Fluent-style `QMenu` styling globally in `ThemeService.cpp` with `WA_TranslucentBackground` on custom menus.
  - Fixed flashing white ghost boxes under landscape pages in Page Organizer by centering every thumbnail/placeholder inside a uniform `136×178` transparent canvas (`makeUniformThumbIcon` / `makePlaceholderIcon`) and repainting immediately after async loads.
  - Updated `PageOrganizerWidget::saveInPlace()` to automatically reopen the updated PDF in PDF Reader.
  - Updated `README.md` and `ROADMAP.md` marking **Stage 1 complete**.

### Next Step
- **Stage 2 — Everyday PDF Productivity** in progress:
  - **Phase 1 (Complete):** Added `PdfImageExporter` (PDFium page→PNG/JPG at 96/150/300 DPI with page ranges + cancel; QPDF lossless embedded image extraction) and `PdfToImagesWidget`.
  - **Phase 2 (Complete):** Added `PdfOptimizeEngine` (3-profile compression with strict-smaller image replacement, lossless rotate, and CropBox crop), `CompressPdfWidget` (before/after savings summary), and `RotateCropWidget` (live crop overlay preview).
  - **Phase 3 (Complete):** Added `PdfMetadataAndStampEngine`, `MetadataWidget` (Save In-Place + Save As), and `StampPdfWidget` (text watermarks & page numbering with live HiDPI 1.0× preview updating on font size/margin/angle/opacity/color).
  - **Phase 4 (Complete):** Added `PdfSecurityEngine` (AES-256 R6 encrypt, `verifyPassword`, unlock) and `ProtectPdfWidget` (auto-detects locked PDFs, verifies password before Save As).
  - **UX & Security Polish:** Shared modern `PasswordDialog` (inline error feedback, Show password toggle), modern rounded `ToastBanner`, RAM-only session password cache + clean `%TEMP%/ps_<id>/<filename>` unlock copies with automatic re-encrypted save-back to the original file and exit cleanup, scoped transparent `QComboBox` popup host (`#ComboPopupHost`, `SH_ComboBox_Popup = 0`, `4 px` top gap), responsive scrollable `ToolsHubWidget`, live search + Clear confirmation in `HomeWidget`, high-resolution `PagePreviewDialog` lightbox, and click-and-drag panning in `PdfViewport`.
  - **Release `v2.1.0`:** Bumped version across `CMakeLists.txt`, `src/main.cpp`, `assets/app.rc`, `installer/installer.iss`, `SidebarWidget`, `SettingsWidget`, and docs; **23 / 23 GoogleTest passed**; refreshed `out/PdfStudio-win64-portable.zip`.
  - **Next:** **Stage 3 — Reading & Annotation** (awaiting approval).

---

## Stage 3 — Reading & Annotation (`v2.2.0`)
- **Phase 1 — Bookmarks / TOC & Native Printing:**
  - Added `TocItem` + `PdfiumEngine::getTableOfContents()` (with recursion depth cap `16` and cycle guard) and async `DocumentManager::getTableOfContentsAsync()`.
  - Built resizable `Pages` | `Outline` | `Notes` left panel (`195–480 px`) with rounded hover/selection pills.
  - Built custom theme-aware `PrintDialog` defaulting to `Microsoft Print to PDF`, exposing `All Pages`, `Current Page`, `Custom Range`, `Orientation` (fixed `setPageSize` / `setPageOrientation` order), and `Copies` (repeated for virtual PDF drivers). Added temp-file spooling + `printer.abort()` so cancelling never leaves 0-byte or half-printed PDFs behind.
  - Added browser-style mouse side-button (`Back` / `Forward`) history across views, PDF tabs, and tools (< 4 KB RAM).
- **Phase 2 — ISO 32000-1 Annotation Engine:**
  - Added `PdfAnnotationEngine` (`readAnnotations` / `saveAnnotations`) supporting all 9 annotation subtypes (`/Highlight`, `/Underline`, `/StrikeOut`, `/Text`, `/FreeText`, `/Ink`, `/Square`, `/Circle`, `/Line`) with `/AP /N` Form XObject appearance streams (preserving `/Link` and `/Widget` entries) and atomic replacement.
- **Phase 3 — Interactive Annotations UI & Polish:**
  - Added collapsible `AnnotationToolbar`, `AnnotationsPanel` (`Notes` tab with clickable color-dot recoloring & inline delete), real PDFium `I-beam` text selection, double-click word select, right-click & drag-release translucent rounded floating popup (`Copy`, `Highlight`, `Underline`, `Strikethrough` with clickable color dots, `Remove Markup`), `Multiply` blending, underline baseline breathing gap, custom pencil & eraser cursors, Chrome-style `FreeText` styling (`size`, `B`, `I`, `U`, `L/C/R`, color, `Delete`), mode-free drag-to-move, `Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z` / `Ctrl+C` shortcuts, and bottom-right `OutputPopup` (`Show in Folder`, `Open`, `"Don't show this message again"` synced with Settings).
- **Verification:**
  - **28 / 28** GoogleTest unit tests passing (`Release` x64, 0 errors, 0 warnings).
  - Bumped version to `2.2.0` and rebuilt `out\PdfStudio-win64-portable.zip`.

---

## Stage 4 — Document Conversion (`v2.3.0`)
- **Conversion Engine (`src/engines/convert/`):**
  - Added `PdfDocumentConvertEngine`, `PdfTextAndLayoutExtractor`, and lightweight `ZipArchive` (zero extra heavy dependencies).
  - Supports **PDF ↔ TXT**, **PDF ↔ DOCX** (multi-line table row merging & image-only page embedding), **PDF ↔ Excel (`.xlsx` / `.csv`)**, **PPTX → PDF**, and **HTML → PDF**.
- **UI & Usability:**
  - Added `ConvertDocumentWidget` (`src/modules/convert_pdf/`) with batch conversion, overwrite confirmation, `OutputPopup` (`Show in Folder` + `Open`), custom format icons (`assets/icons/convert/`), and clear formatting-limitation notices.
  - Added instant search bar to `ToolsHubWidget` and improved Unicode/emoji filename handling across Reader and Converter.
- **Verification:**
  - **32 / 32** GoogleTest unit tests passing (`Release` x64, 0 errors, 0 warnings).
  - Updated `SettingsWidget.cpp` and `SidebarWidget.cpp` to `2.3.0`, rebuilt Release and `out\PdfStudio-win64-portable.zip`.
