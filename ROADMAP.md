# Product Roadmap

Every stage must be built, tested, benchmarked, documented, and **explicitly approved by the user** before the next stage begins.

---

## Stage 0 — Research, Audit & Architecture *(Current — Complete)*
- [x] Inspect existing repository (`pdf.py`, `requirements.txt`, assets, git history)
- [x] Audit local Windows 11 development toolchain
- [x] Compare languages, GUI frameworks, PDF engines, and image libraries
- [x] Verify licensing (BSD/Apache/LGPL v3 vs AGPLv3/GPL)
- [x] Define architecture, directory structure, and compatibility matrix
- [x] Create `PROJECT_PLAN.md`, `ARCHITECTURE.md`, `COMPATIBILITY.md`, `TECHNOLOGY_COMPARISON.md`, `ROADMAP.md`, `DEVELOPMENT_LOG.md`
- [ ] **Gate:** User reviews and approves recommended stack (`C++20 + Qt 6 Widgets + CMake + PDFium + QPDF`)

## Stage 1 — Application Foundation & Essential PDF Features
- Preserve legacy Python app untouched (tag/branch `legacy-python-v0` or `legacy/` folder)
- Bootstrap toolchain (MSVC Build Tools, CMake/Ninja, Qt 6, pinned PDFium & QPDF)
- **App Shell:** Modern sidebar, top toolbar, Home screen, Recent Documents, multi-tab workspace, drag-and-drop, Settings persistence, Themes (Light / Dark / Eye Comfort)
- **PDF Reader:** Continuous/single/two-page scroll, zoom presets (Fit Width, Fit Page, Actual Size), lazy async rendering, priority queue, LRU page & thumbnail cache, keyboard shortcuts, full-screen, doc info, non-destructive reading modes
- **PDF Search:** `Ctrl+F`, word/phrase, case-sensitive, whole-word, next/prev, match count, highlight overlays (`ITextProvider`-ready)
- **Image to PDF:** JPG/JPEG/PNG/BMP/TIFF/WEBP, thumbnails, large preview, drag-drop reorder, rotate, remove, A4/A3/Letter/Legal/Original, Portrait/Landscape, Fit/Fill/Aspect, margins, quality, background color, progress & cancel
- **PDF Merge:** Multi-PDF list, page counts, preview, reorder, remove, graceful damaged-file handling
- **PDF Split:** Extract selected pages, split by range, split every N pages, preview, output folder
- **Page Organizer:** Virtualized thumbnail grid, multi-select, drag-drop reorder, rotate, delete, extract, save as new PDF
- **Quality & Release:** Automated unit/integration tests, performance benchmarks, reproducible `windeployqt` + Inno Setup installer + portable `.zip`

## Stage 2 — Everyday PDF Productivity
- PDF to JPG / PNG & embedded image extraction
- PDF compression (with size/quality profiles)
- Rotate, crop, metadata viewer & editor
- Watermarks & page numbering
- Password protection (encrypt/decrypt) & document properties

## Stage 3 — Reading & Annotation
- Highlight, underline, strikethrough, sticky notes, text boxes, freehand ink, shapes
- Bookmarks & Table of Contents sidebar navigation
- Annotation management panel & saving compliant PDF annotations
- Native printing dialog

## Stage 4 — Document Conversion
- PDF ↔ TXT, PDF ↔ DOCX, PDF ↔ Excel, PPTX → PDF, HTML → PDF
- Batch conversion with clear formatting-limitation notices

## Stage 5 — OCR & Scanned Documents
- Offline OCR engine evaluation (Tesseract)
- Searchable PDF generation & image-to-text extraction
- Optional downloadable language packs (no bloated default bundle)
- Batch OCR

## Stage 6 — Advanced PDF Editing
- Add text overlays, insert/move/resize images, edit links
- Form filling & digital signatures / signature images
- Honest distinction between overlay editing and native existing-text editing

## Stage 7 — Advanced Productivity (Future)
- Document comparison, advanced compression, batch workflows, accessibility checks
- Optional, privacy-first AI summarization/Q&A (strictly opt-in, never uploads without explicit consent)
