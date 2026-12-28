# Architecture Specification

**Status:** Stage 0 Proposal — Awaiting Approval
**Primary Stack:** C++20 + Qt 6 (Widgets) + CMake + PDFium + QPDF

---

## 1. Architectural Principles

1. **Non-blocking UI above all:** Every file parse, page render, thumbnail decode, text search, image conversion, and PDF mutation runs off the main GUI thread.
2. **Permissive & commercially clean core:** PDFium (BSD-3-Clause/Apache-2.0) + QPDF (Apache-2.0) + Qt 6 (LGPL v3 dynamic). Zero AGPL dependencies.
3. **Clear engine separation:** Rendering (`PdfEngine` / PDFium) and structural PDF manipulation (`PdfProcessor` / QPDF) are behind thin, testable interfaces.
4. **Offline-first & file-safe:** Zero network calls in core workflows. Write outputs to temporary files in the target directory and atomically replace/rename only on success. Never overwrite the source PDF by default.
5. **Memory-bounded design:** Lazy page rendering with a configurable byte-budgeted LRU cache and thumbnail virtualization.
6. **Pragmatic modularity:** Clean separation without over-engineered enterprise patterns.

---

## 2. High-Level Layered Diagram

```mermaid
flowchart TD
    UI["UI Layer (Qt 6 Widgets)<br/>MainWindow, Sidebar, Toolbar, TabBar, Dialogs"]
    Modules["Feature Modules<br/>Home | Reader | Search | ImageToPdf | Merge | Split | PageOrganizer | Settings"]
    Services["Application Services<br/>DocumentManager | TaskManager | CacheManager | ThemeService | SettingsService"]
    Engines["Native Engines<br/>PdfRenderEngine (PDFium) | PdfProcessEngine (QPDF) | ImageEngine (Qt ImageIO)"]
    Core["Core & Platform<br/>Types, Error/Result, Logging (spdlog), FileSafety, Win32 Platform Layer"]

    UI --> Modules
    Modules --> Services
    Services --> Engines
    Modules --> Core
    Services --> Core
    Engines --> Core
```

---

## 3. Proposed Directory Structure

```text
pdf-tool/
├── legacy/                       # Preserved original Python prototype (pdf.py, requirements.txt)
├── assets/
│   ├── icons/                    # App icon (icon.ico), SVG toolbar icons
│   └── themes/                   # Light, Dark, Eye Comfort QSS + palette tokens
├── cmake/
│   ├── FindPDFium.cmake          # Locates pinned prebuilt PDFium
│   └── FindQPDF.cmake            # Locates pinned QPDF library/headers
├── docs/                         # Stage docs, release notes, user guide
├── scripts/
│   ├── fetch_deps.ps1            # Downloads & verifies pinned PDFium/QPDF hashes
│   ├── build.ps1                 # Reproducible configure + build script
│   └── package.ps1               # windeployqt + Inno Setup + portable zip
├── src/
│   ├── main.cpp                  # Entry point, high-DPI, logging, single-instance check
│   ├── core/
│   │   ├── Result.hpp            # Lightweight error/result value type
│   │   ├── Logger.hpp/.cpp       # spdlog wrapper (rotating file log in AppData)
│   │   ├── FileSafety.hpp/.cpp   # Atomic temp write, overwrite guard, path validation
│   │   └── AppPaths.hpp/.cpp     # Config, cache, logs directory resolution
│   ├── platform/
│   │   ├── Platform.hpp          # OS abstraction interface
│   │   └── windows/              # DWM dark titlebar, file associations, shell reveal
│   ├── settings/
│   │   ├── SettingsService.hpp/.cpp  # QSettings wrapper with typed schema & migration
│   │   └── ThemeService.hpp/.cpp     # Light / Dark / Eye Comfort theme + reading tint
│   ├── engines/
│   │   ├── pdf/
│   │   │   ├── IPdfRenderEngine.hpp  # Interface for document open, page metrics, render, text
│   │   │   ├── PdfiumEngine.hpp/.cpp # Thread-serialized PDFium implementation
│   │   │   ├── IPdfProcessEngine.hpp # Interface for merge, split, extract, rotate, reorder
│   │   │   └── QpdfEngine.hpp/.cpp   # Lossless QPDF implementation
│   │   ├── rendering/
│   │   │   ├── RenderQueue.hpp/.cpp  # Priority queue (Visible > Prefetch > Thumbnail)
│   │   │   └── PageCache.hpp/.cpp    # Byte-budgeted LRU cache for QImage bitmaps
│   │   └── image/
│   │       ├── ImageLoader.hpp/.cpp  # Format validation, EXIF orientation, metadata
│   │       └── ImageToPdfWriter.hpp/.cpp # Direct PDF/image-stream writer (page size/margins/fit)
│   ├── services/
│   │   ├── TaskManager.hpp/.cpp      # Background worker pool, progress & cancellation tokens
│   │   ├── DocumentManager.hpp/.cpp  # Open tabs/documents registry, ref counting, recent files
│   │   └── SearchService.hpp/.cpp    # Async text search across pages (ITextProvider-ready for OCR)
│   ├── ui/
│   │   ├── MainWindow.hpp/.cpp       # App shell, navigation sidebar, stacked workspace, drag-drop
│   │   ├── SidebarWidget.hpp/.cpp    # Home / Reader / Tools / Settings nav
│   │   ├── ToastBanner.hpp/.cpp      # Non-blocking error/success notifications
│   │   └── StyleHelpers.hpp/.cpp     # Consistent icon sizing, spacing tokens
│   └── modules/
│       ├── home/                     # Welcome, Open PDF, Recent files grid, Quick tool cards
│       ├── reader/                   # Tabbed PDF viewer, viewport, scroll modes, thumbnails, toolbar
│       ├── image_to_pdf/             # Thumbnail strip, large preview, drag-drop reorder, config panel
│       ├── merge_pdf/                # File queue, page counts, preview, reorder, merge action
│       ├── split_pdf/                # Range parser, every-N splitter, visual page selector
│       ├── page_organizer/           # Virtualized thumbnail grid, multi-select, rotate/delete/extract
│       └── settings/                 # Appearance, reading mode, zoom, history, output folder, about
├── tests/
│   ├── unit/                     # Range parser, PageCache, FileSafety, layout geometry
│   ├── integration/              # PDFium, QPDF, ImageToPdf against fixture PDFs/images
│   └── fixtures/                 # Minimal test PDFs (empty, 1p, multi, encrypted, damaged) & images
├── benchmarks/
│   └── BenchRunner.cpp           # Startup, open, render, thumbnail, merge, split, RSS measurements
├── CMakeLists.txt
├── CMakePresets.json
├── PROJECT_PLAN.md
├── ARCHITECTURE.md
├── COMPATIBILITY.md
├── TECHNOLOGY_COMPARISON.md
├── ROADMAP.md
└── DEVELOPMENT_LOG.md
```

---

## 4. Concurrency & Rendering Architecture

PDFium's C API is **not globally thread-safe**. Designing around that reality prevents subtle crashes and deadlocks:

```mermaid
sequenceDiagram
    participant UI as Qt UI Thread
    participant Cache as PageCache (LRU)
    participant Queue as RenderQueue (Priority)
    participant Worker as PDFium Render Worker
    participant PDFium as PDFium Engine

    UI->>Cache: lookup(docId, pageIdx, dpi, mode)
    alt Cache Hit
        Cache-->>UI: Return QImage immediately (< 1 ms)
    else Cache Miss
        UI->>Queue: enqueue(job, priority=Visible)
        UI-->>UI: Paint placeholder skeleton (never blocks)
        Worker->>Queue: popHighestPriority() (cancels stale offscreen jobs)
        Worker->>PDFium: renderPage(docHandle, pageIdx, dpi)
        PDFium-->>Worker: BGRA pixel buffer
        Worker->>Worker: Apply non-destructive ReadingMode filter if needed
        Worker->>Cache: insert(key, QImage, byteSize)
        Worker-->>UI: emit pageReady(docId, pageIdx, generation)
        UI->>UI: Repaint viewport region
    end
```

### Key Performance Decisions

- **Generation tokens:** When a user zooms rapidly or scrolls past pages, incrementing a viewport `generation` cancels queued stale render requests before PDFium wastes CPU rendering them.
- **Priority tiers:** `VisiblePage (0)` > `AdjacentPrefetch (1)` > `Thumbnail (2)`. Scrolling never waits behind thumbnail generation for page 400.
- **Tile readiness:** Stage 1 renders full pages scaled to viewport DPR (capped sensibly to prevent giant allocations on extreme zoom). The `PageCache` key includes optional tile coordinates so high-zoom tiling can be added cleanly if benchmarks show it's needed.
- **Non-destructive Reading Modes:**
  - *Light*: Original rendered pixels.
  - *Dark*: Fast SIMD/LUT luminance inversion with warm contrast clamping (optional toggle to invert images or keep photos uninverted later).
  - *Eye Comfort*: Soft warm paper multiply tint (e.g., `#F4ECD8` background).
  - Source PDF bytes are **never** modified.
- **QPDF worker pool:** Structural operations (`merge`, `split`, `rotate`, `extract`, `reorder`) run on `TaskManager` background threads independently from the PDFium render worker, so editing/merging never blocks reading.
- **Image-to-PDF fast path:** Baseline JPEGs with matching color space can be embedded directly as `/DCTDecode` streams without re-encoding (preserving exact quality and running near I/O speed). Other formats (PNG, BMP, TIFF, WEBP) decode via `QImageReader` (respecting EXIF `autoTransform`), resize/orient if requested, and encode cleanly with configurable quality.

---

## 5. Module Dependency Rules

- `core/` depends only on the C++ standard library, Qt Core (minimal), and `spdlog`.
- `engines/` may depend on `core/` and their native libraries (`PDFium`, `QPDF`, Qt Gui). They **never** include `ui/` or `modules/`.
- `services/` coordinate `engines/` and `core/`.
- `modules/` own their own widgets and talk to `services/` via signals/slots or typed commands.
- Cross-module communication goes through `MainWindow` / `DocumentManager` (e.g., clicking "Open in Reader" from Home or after Merge/Image-to-PDF).

---

## 6. Future-Proofing Hooks (Stages 2–7)

Without over-building Stage 1, these minimal boundaries keep future stages clean:

- **`ITextProvider` interface** in `SearchService`: Stage 1 reads PDFium text; Stage 5 attaches offline Tesseract OCR results seamlessly.
- **`ToolRegistry`** pattern for PDF Tools page: Adding Stage 2 tools (PDF→JPG, compress, watermark, metadata, protect) drops in as new self-contained modules under `src/modules/`.
- **Document permission flags** exposed from `PdfiumEngine` & `QpdfEngine` to support password-protected PDFs cleanly in Stage 1 (open with password prompt) and full encryption editing in Stage 2.
- **Annotation overlay model** decoupled from the PDF bitmap renderer for Stage 3 highlights, notes, and drawings.
