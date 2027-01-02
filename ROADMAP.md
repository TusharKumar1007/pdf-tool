# Product Roadmap

Every stage must be built, tested, benchmarked, documented, and **explicitly approved by the user** before the next stage begins.

---

## Stage 0 — Research, Audit & Architecture *(Complete)*
- [x] Inspect existing repository (`pdf.py`, `requirements.txt`, assets, git history)
- [x] Audit local Windows 11 development toolchain
- [x] Compare languages, GUI frameworks, PDF engines, and image libraries
- [x] Verify licensing (BSD/Apache/LGPL v3 vs AGPLv3/GPL)
- [x] Define architecture, directory structure, and compatibility matrix
- [x] Create `PROJECT_PLAN.md`, `ARCHITECTURE.md`, `COMPATIBILITY.md`, `TECHNOLOGY_COMPARISON.md`, `ROADMAP.md`, `DEVELOPMENT_LOG.md`
- [x] **Gate:** User reviews and approves recommended stack (`C++20 + Qt 6 Widgets + CMake + PDFium + QPDF`)

## Stage 1 — Application Foundation & Essential PDF Features *(Complete — v2.0.0)*
- [x] Preserve legacy Python app untouched (tag `legacy-python-v0` and `legacy/` folder)
- [x] Bootstrap toolchain (MSVC Build Tools, CMake/Ninja, Qt 6, pinned PDFium & QPDF)
- [x] **App Shell:** Modern sidebar, top toolbar, Home screen, Recent Documents (with per-item remove & context menu), multi-tab workspace, single-instance IPC with minimized-window restore, drag-and-drop, Settings persistence, Themes (Light / Dark / Eye Comfort), rounded menus, brand-kit app icon
- [x] **PDF Reader:** Continuous/single/two-page scroll, zoom presets (Fit Width, Fit Page, Actual Size), lazy async rendering, priority queue, LRU page & thumbnail cache, keyboard shortcuts, full-screen, doc info, non-destructive reading modes, compact **`Tools`** dropdown + tab right-click menu
- [x] **PDF Search:** `Ctrl+F`, word/phrase, case-sensitive, whole-word, next/prev (`Enter`/`Shift+Enter`), match count, merged-line highlight overlays (`ITextProvider`-ready)
- [x] **Image to PDF:** JPG/JPEG/PNG/BMP/TIFF/WEBP, thumbnails, large preview, drag-drop reorder, rotate, remove, A4/A3/Letter/Legal/Original, Portrait/Landscape, Fit/Fill/Aspect, margins, round quality slider, background color, progress & cancel
- [x] **PDF Merge:** Multi-PDF list, page counts, preview, reorder, remove, graceful damaged-file handling, undo/redo
- [x] **PDF Split:** Extract selected pages, split by range, split every N pages, preview, output folder
- [x] **Page Organizer:** Uniform-canvas thumbnail grid, multi-select, drag-drop reorder with auto-scroll, rotate, delete, extract, undo/redo, Save As & Save In-Place (`Ctrl+S` with auto-reopen)
- [x] **Quality & Release:** 15/15 automated GoogleTest unit tests, performance benchmarks, reproducible `windeployqt` + Inno Setup installer (`pdf_studio_setup.exe`) + portable `.zip` (`PdfStudio-win64-portable.zip`)

## Stage 2 — Everyday PDF Productivity *(Complete — v2.1.0)*
- [x] PDF to JPG / PNG & embedded image extraction (lossless JPEG pass-through + RGB/Gray/CMYK→PNG)
- [x] PDF compression (High Quality / Balanced / Smallest Size with before/after savings)
- [x] Lossless rotate & crop (with live crop overlay preview)
- [x] Metadata viewer & editor (`Title`, `Author`, `Subject`, `Keywords`, `Creator`, `Producer`)
- [x] Watermarks & page numbering (with live HiDPI preview)
- [x] Password protection (AES-256 encrypt/unlock, password-first verify, universal protected-PDF editing across all tools with re-encrypted save-back)

## Stage 3 — Reading & Annotation *(Complete — v2.2.0)*
- [x] Highlight, underline, strikethrough (with PDFium text-snapped selection & Multiply blending), sticky notes, styled text boxes (size/Bold/Italic/Underline/align/color, mode-free drag & edit/delete), freehand ink (pencil cursor + eraser), shapes (rectangle, ellipse, line)
- [x] Bookmarks & Table of Contents (`Outline`) resizable sidebar navigation
- [x] Annotations (`Notes`) management panel with recoloring, click-to-jump, undo/redo, and ISO 32000-1 `/Annots` + `/AP` saving
- [x] Fluent native printing dialog (`All Pages`, `Current Page`, `Custom Range`, `Orientation`, `Copies`, temp-file cancel safety)
- [x] Browser-style mouse side-button navigation history & bottom-right output popup (`Show in Folder` + Settings toggle)

## Stage 4 — Document Conversion *(Complete — v2.3.0)*
- [x] PDF ↔ TXT, PDF ↔ DOCX (with multi-line table row merging & image-only page embedding), PDF ↔ Excel (`.xlsx` / `.csv`), PPTX → PDF, HTML → PDF
- [x] Batch conversion with overwrite confirmation, `OutputPopup` ("Show in Folder" + "Open"), custom format icons, and clear formatting-limitation notices
- [x] Tools Hub instant search bar & Unicode/emoji filename support across Reader and Converter

## Stage 5 — OCR & Scanned Documents *(Complete — v2.5.0)*
- [x] Offline built-in Windows OCR engine (`Windows.Media.Ocr`, zero extra installer bloat, guarded cleanly for 32-bit Windows 8.1)
- [x] Searchable PDF generation (lossless invisible `3 Tr` selectable/searchable text layer) & image/PDF-to-text extraction
- [x] Installed Windows language pack selector (no bloated default bundle)
- [x] Modern glass OCR tool with `[ Preview | Text ]` view toggle, mini-reader page preview, inline text search (`Enter`/`Shift+Enter`), side-by-side mode, and auto-reload on overwrite

## Stage 6 — Advanced PDF Editing *(Complete)*
- [x] Add text overlays, insert/move/resize/rotate images, edit links (clickable web URLs & page jumps, horizontal top-left layout, tight hitboxes)
- [x] Form filling & digital signatures / signature images (adaptive background removal, strength slider, page range scopes, on-box rotate handle)
- [x] Honest distinction between overlay editing and native existing-text editing

## Stage 7 — Native Existing-Text Editing *(Complete — v2.6.0)*
- [x] Edit existing PDF text in-place (replace/delete/add real vector text objects using PDFium's `FPDFPage_RemoveObject` / `FPDFPageObj_NewTextObj` / `FPDF_SaveAsCopy`)
- [x] Move-only edits (`TextEditKind::Move`) translate the existing matrix without altering original embedded fonts, kerning, or colors
- [x] Detected font-family matching, accurate font-size detection, live Bold/Italic & color chip, smart alignment snap guides, inline link editing, Save In-Place (`Ctrl+S`), and Undo/Redo
- [x] Honest handling of subsetted custom fonts and scanned image PDFs

## Stage 8 — Advanced Productivity (Future)
- Document comparison, advanced compression, batch workflows, accessibility checks
- Optional, privacy-first AI summarization/Q&A (strictly opt-in, never uploads without explicit consent)
