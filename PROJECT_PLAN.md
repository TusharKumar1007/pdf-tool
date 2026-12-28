# Project Plan — Modern Desktop PDF Productivity Application

**Stage:** 0 (Research, Audit, and Architecture)
**Status:** Complete — Awaiting User Approval for Stage 1
**Repository:** `https://github.com/TusharKumar1007/pdf-tool.git`
**Primary Branch:** `gui_start` (original commit `bb5c6bde80defb32f7ac9fc19ecb5ac3b7f50836` preserved untouched)

---

## 1. Executive Summary

This project transforms an existing 260-line Python/PyQt5 prototype (`pdf.py`) into a fast, modern, offline-first, commercial-grade desktop PDF productivity application.

After auditing the repository, evaluating four primary technology stacks, verifying licensing and OS compatibility constraints, and inspecting the local Windows 11 development machine, the recommended stack is:

| Layer | Selection | License |
| :--- | :--- | :--- |
| Language | **C++20** (MSVC x64 / portable standard C++) | N/A |
| GUI Framework | **Qt 6 (Widgets)** — dynamic linking | LGPL v3 |
| Build System | **CMake + Ninja** (with presets) | BSD-3-Clause / Apache-2.0 |
| PDF Rendering & Text/Search Engine | **PDFium** (`bblanchon/pdfium-binaries`, pinned) | BSD-3-Clause / Apache-2.0 |
| PDF Structural Manipulation | **QPDF** (merge, split, extract, rotate, reorder, encrypt/decrypt) | Apache-2.0 |
| Image Decoding & PDF Embedding | **Qt ImageIO (`QImageReader`) + `pdfium`/`libqpdf` stream embedding** (optional `libjpeg-turbo` / `libwebp` bundled via Qt plugins) | LGPL v3 / BSD / Zlib |
| Logging | **spdlog** (header-only or compiled) | MIT |
| Testing | **GoogleTest / Catch2 + Qt Test** | BSD-3-Clause / BSL-1.0 / LGPL v3 |
| Packaging & Installer | **windeployqt + Inno Setup** (plus portable `.zip`) | BSD / Inno Setup License |

All core dependencies are **commercially safe** (permissive or LGPL v3 dynamically linked). No AGPL libraries (such as MuPDF/PyMuPDF) are required.

---

## 2. Existing Project Audit

### 2.1 Repository Inventory

Git commit `bb5c6bde80defb32f7ac9fc19ecb5ac3b7f50836` (both `main` and `gui_start` point to this initial commit):

| File | Size | Purpose |
| :--- | ---: | :--- |
| `pdf.py` | 8,349 B (260 lines) | Entire application: UI, styling, event handlers, PDF merge, page removal |
| `requirements.txt` | 219 B (11 lines) | Pinned Python dependencies (`PyQt5 5.15.11`, `PyMuPDF 1.26.0`, `PyPDF2 3.0.1`, `pyinstaller 6.14.0`) |
| `icon.ico` | 67,646 B | Windows application icon (not yet wired into `pdf.py`) |
| `pdf_svg.svg` | 3,072 B (4 lines) | PDF vector icon asset (not yet wired into `pdf.py`) |
| `README.md` | 11 B | Title only (`# pdf-tool`) |
| `.gitignore` | 33 B | Ignores `venv/`, `pdfenv/`, `__pycache__/`, `*.pyc` |

Local environment note: `pdfenv/` is a **32-bit Python 3.10.11** virtual environment (`C:\Program Files (x86)\Python310-32`). System Python is 3.11.7.

### 2.2 Existing Features

1. **Multi-PDF Merge:** Select multiple PDFs via file dialog, display filename cards in a 3-column grid, remove individual PDFs, clear list, merge via `PyPDF2.PdfMerger`, save to chosen path.
2. **Page Removal:** Select a single PDF, render all pages as thumbnails in a 4-column grid at `0.5x` scale, toggle pages for deletion with red borders, save remaining pages to a new PDF via `fitz.insert_pdf`.
3. **Theme Toggle:** Switch between basic Light and Dark Qt stylesheets.

### 2.3 Reusable Assets & Concepts

- **`icon.ico`** and **`pdf_svg.svg`**: Can be reused directly as initial application icon and vector icon placeholder (verify SVG Repo attribution if distributing commercially).
- **Core user workflows**: Merge list with per-item removal and visual thumbnail-based page selection for removal are sound starting workflows to carry forward and significantly upgrade.
- **Git history**: Preserve original `pdf.py` under a `legacy/` directory (or dedicated Git branch/tag, e.g. `legacy-python-v0`) before scaffolding the C++ codebase.

### 2.4 Critical Limitations & Defects Found

| Category | Issue | Impact |
| :--- | :--- | :--- |
| **Architecture** | Single 260-line procedural script with module-level globals (`merge_pdf_list`, `selected_pages`, `pdf_for_removal_path`) | Impossible to scale, test, or maintain |
| **Responsiveness** | All PDF parsing, thumbnail rendering, merging, and saving run synchronously on the Qt UI thread | Freezes UI completely on medium/large PDFs |
| **Memory & Rendering** | `show_pdf_thumbnails()` renders **every** page upfront with no lazy loading, virtualization, or caching | High RAM spikes and freezes on 100+ page documents |
| **Buffer Lifetime** | `QImage(pix.samples, ...)` wraps MuPDF memory without copying before `pix` is overwritten next iteration | Fragile lifetime semantics (relies on `QPixmap::fromImage` copying immediately) |
| **32-bit Python** | Local `pdfenv` is 32-bit Python 3.10 | Hard ~2–3 GB virtual address limit on large files |
| **Licensing** | `PyMuPDF 1.26.0` uses **AGPLv3** | Cannot ship closed-source/commercial builds without paying Artifex |
| **Deprecated Dep** | `PyPDF2 3.0.1` is deprecated and superseded by `pypdf` | Missing fixes and modern PDF handling |
| **UI/UX Bug** | Inline card stylesheet hardcodes `background-color: white`, overriding Dark Mode | Broken theme consistency |
| **Safety** | No overwrite guard if user selects the input PDF as output; minimal error handling in `fitz.open` / `save` | Risk of data loss or unhandled crashes |
| **Missing Core** | No PDF reader, zoom, search, tabs, Image-to-PDF, split, rotate, reorder, drag-and-drop, recent files, or settings | Does not yet meet core PDF utility expectations |

---

## 3. Local Development Environment Audit

Scanned on `Windows 11 Pro x64` (2026-12-27):

| Tool | Status | Notes |
| :--- | :--- | :--- |
| `git` | Installed | `C:\Program Files\Git\cmd\git.exe` |
| `python` | Installed | `Python 3.11.7` (system), `Python 3.10.11` 32-bit (`pdfenv`) |
| `rustc` / `cargo` | Installed | `rustc 1.85.0` |
| `dotnet` | Partial | `dotnet.exe` present, no SDK listed |
| `cmake` / `ninja` | Not found on PATH | Required for Stage 1 C++ build |
| `cl` / `g++` / `gcc` | Not found on PATH | Visual Studio folder exists in `Program Files (x86)` — verify/install MSVC C++ Build Tools workload |
| `Qt 6` (`qmake6`) | Not found | `C:\Qt` absent — install Qt 6 LTS MSVC x64 binaries |
| `vcpkg` | Not found | Optional; can fetch pinned deps via CMake `FetchContent` / release archives |

---

## 4. Stage 1 Implementation Plan

Stage 1 delivers a fast, polished **PDF Reader + Essential PDF Tools** release with zero fake buttons.

### Milestones

1. **M1.0 — Environment & Skeleton (Foundation)**
   - Archive original Python prototype safely on branch `legacy-python-v0` (and keep `pdf.py` untouched until Stage 1 replacement is verified).
   - Install/verify MSVC Build Tools, CMake, Ninja, Qt 6 LTS (MSVC x64), PDFium prebuilt binaries, and QPDF.
   - Set up `CMakeLists.txt`, `CMakePresets.json`, modular `src/` layout, logging (`spdlog`), settings store (`QSettings`), and theme engine (Light, Dark, Eye Comfort).
2. **M1.1 — Main Shell & Home Screen**
   - Main window with collapsible sidebar (Home, Reader, PDF Tools, Settings), top toolbar, status bar, drag-and-drop PDF opening, recent documents persistence, and multi-document tab bar.
3. **M1.2 — Asynchronous PDF Reader Engine**
   - PDFium document wrapper with thread-safe access serialization per document handle.
   - Background render worker pool + priority job queue (visible pages first, then prefetch, then thumbnails).
   - LRU page bitmap cache (byte-budgeted) and thumbnail cache.
   - Continuous scroll, single-page, two-page view; zoom presets (Fit Width, Fit Page, Actual Size, +/-); keyboard shortcuts; full-screen; document info dialog.
   - Non-destructive Reading Modes (Light, Dark inverted/tinted, Eye Comfort warm paper tint) applied only at display time.
4. **M1.3 — Text Search Engine**
   - Asynchronous `Ctrl+F` search over PDFium text pages (word/phrase, case-sensitive, whole-word, match count, next/prev navigation, highlight overlays).
   - Interface designed with `ITextProvider` abstraction so Stage 5 OCR text layers plug in cleanly.
5. **M1.4 — Image to PDF Tool**
   - Multi-image import (JPG, JPEG, PNG, BMP, TIFF, WEBP), thumbnail strip + large preview, drag-and-drop reordering, individual rotation, remove/add more, dimension/metadata readout.
   - Page config: A4, A3, Letter, Legal, Original; Portrait/Landscape; Fit/Fill/Aspect ratio; custom margins; JPEG quality; background color; one-image-per-page toggle.
   - Background conversion with progress bar, cancellation, safe temp file write + atomic move, and overwrite protection.
6. **M1.5 — PDF Merge, Split & Page Organizer**
   - Powered by **QPDF** for lossless structural operations (preserving vector quality, fonts, links, bookmarks where applicable).
   - **Merge:** Multi-PDF list, page counts, preview, reorder, remove, graceful damaged-file errors.
   - **Split:** Extract selected pages, split by range (e.g. `1-3, 5, 8-10`), split every N pages, output folder chooser.
   - **Page Organizer:** Visual thumbnail grid (virtualized/lazy), multi-select, drag-and-drop reorder, rotate 90°/180°/270°, delete, extract, save as new PDF (never overwrites source by default).
7. **M1.6 — Settings, Tests, Benchmarks & Packaging**
   - Persistent settings (theme, default reading mode, default zoom, recent history, restore last doc, default output folder, cache limit).
   - Automated unit & integration tests (empty, single-page, large, scanned, password-protected, damaged PDFs; varied image formats/orientations; invalid paths).
   - Performance benchmark script/harness measuring cold start, open time, first-page render, navigation, scroll FPS, thumbnail speed, Image-to-PDF, merge/split, and peak RAM.
   - Reproducible `windeployqt` + Inno Setup installer + portable `.zip`.

---

## 5. Testing & Quality Strategy

- **Unit tests (GoogleTest):** Page range parser, LRU cache eviction & byte budget, settings serialization, path/overwrite safety guards, image layout geometry calculations.
- **Engine integration tests:** PDFium wrapper (open, render, text search, corrupt/encrypted handling), QPDF operations (merge, split, rotate, reorder, extract), Image-to-PDF pipeline (EXIF orientation, DPI, page sizes, alpha channel flattening).
- **UI smoke tests (Qt Test):** Window creation, tab opening/closing, theme switching, keyboard shortcut dispatch.
- **Manual QA checklist on Windows 11 x64:** Real-world PDFs (academic papers, scans, 500+ page books, forms, malformed files), DPI scaling (100%/125%/150%/200%), drag-and-drop, offline mode.

---

## 6. Key Risks & Mitigations

| Risk | Likelihood | Impact | Mitigation |
| :--- | :--- | :--- | :--- |
| PDFium thread safety (PDFium is not multi-thread safe globally) | High | High | Wrap all PDFium calls behind a dedicated `PdfiumLibrary` mutex/worker queue; render using a single PDFium worker thread initially (still completely off UI thread) or isolate per-process workers later if benchmarked necessary |
| Qt 6 drops official Windows 8.1 support | High | Low–Med | Document honestly in `COMPATIBILITY.md`; primary target is Windows 10 (1809+)/11 x64; isolate Win32 calls in `src/platform/` |
| Missing C++/Qt toolchain on dev PC | Certain | Low | Provide scripted setup instructions in Stage 1 Step 0 before writing build code |
| High RAM on large zoomed pages | Medium | High | Byte-budgeted LRU cache (default 256 MB) + viewport-clipped tile rendering for very high zoom levels |
| Corrupted/malformed PDFs crashing parser | Medium | High | Strict error return checks, exception guards around QPDF, safe error notifications, fuzz/malformed test fixtures |
| LGPL v3 compliance for Qt 6 | Low | High | Always dynamically link Qt DLLs, ship Qt license notices, document how users can swap Qt DLLs |
