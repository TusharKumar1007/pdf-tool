# Technology & Dependency Comparison

**Status:** Stage 0 Evaluation — Complete

---

## 1. Language & GUI Framework Comparison

| Criterion | **C++20 + Qt 6 (Widgets)** ⭐ | Rust + Native GUI (`iced`/`egui`/`Slint`) | C# / .NET 8 + WinUI 3 / WPF | Python + PySide6 |
| :--- | :--- | :--- | :--- | :--- |
| **Cold Startup** | Excellent (~150–350 ms) | Excellent (~100–300 ms) | Good (~400–900 ms) | Poor (~1.2–2.5 s packaged) |
| **Runtime & Scroll Perf** | Excellent (native C++ + Qt painter) | Excellent | Very Good | Fair (GIL / wrapper overhead) |
| **Idle Memory** | Low (~35–65 MB) | Very Low (~20–45 MB) | Medium (~70–130 MB) | High (~90–180 MB) |
| **PDF Engine Integration** | Native C/C++ (zero FFI friction) | Good (`pdfium-render` FFI) | Fair (P/Invoke wrappers) | Fair (ctypes/C-ext) |
| **Desktop UI Maturity** | **Best-in-class** (tabs, drag-drop, DPI, native dialogs, accessibility, IME, printing) | Maturing (limited rich controls, dialogs, accessibility, printing) | Strong on Windows only | Strong (same Qt widgets) |
| **Windows 10/11 Support** | Official, rock-solid | Good (still needs MSVC linker) | Official | Official |
| **Windows 8.1 Support** | No (Qt 6 requires Win 10 1809+; Qt 5.15 legacy possible) | Possible with older Rust/MSVC targets | WPF yes; WinUI 3 no | No (PySide6 uses Qt 6) |
| **x86 / x64 Availability** | x64 official; x86 via source build | x64/x86 | x64/x86 | x64 official |
| **Cross-Platform Future** | **Excellent** (Win/Linux/macOS) | Good | Poor (Windows-only for WinUI/WPF) | Excellent |
| **Packaging Size** | Medium (~60–110 MB w/ Qt+PDFium+QPDF) | Small–Med (~25–60 MB) | Medium–Large (~80–160 MB self-contained) | Large (~120–250 MB) |
| **Dev Environment Ready?** | Needs Qt 6 + MSVC Build Tools + CMake | `rustc 1.85.0` installed (still needs MSVC linker) | Needs .NET SDK | Python 3.11 installed |
| **Licensing** | Qt 6 **LGPL v3** (commercial-safe dynamically linked) | MIT/Apache (`iced`/`egui`); **Slint** GPLv3/Royalty-free/Commercial | MIT | LGPL v3 |

### Why NOT the alternatives?

- **Why NOT Python + PySide6?** Directly conflicts with Priorities #1–#4 (responsiveness, rendering speed, cold start, low memory). Heavy PyInstaller bundles and GIL contention hurt large-document productivity UX.
- **Why NOT Rust right now?** While Rust (`1.85.0`) is installed and offers great memory safety, Rust's desktop GUI ecosystem still lacks mature equivalents to Qt 6 Widgets for complex desktop productivity apps (accessibility, drag-drop thumbnail grids, native printing, multi-window tabs, robust Windows IME/high-DPI edge cases). Choosing Rust would slow UI polish significantly without delivering meaningfully better PDF rendering speed (both call the same C/C++ PDFium library).
- **Why NOT C# / WinUI 3 or WPF?** Locks the app to Windows forever (killing future Linux/macOS goals), WinUI 3 adds MSIX deployment friction and drops Windows 8.1, and WPF is aging with no official modern Fluent look without third-party UI libraries.
- **Why NOT Electron / WebView2?** Violates native performance, low RAM, and fast cold-start priorities.

---

## 2. PDF Engine Comparison

| Criterion | **PDFium** ⭐ (Render/Search) | **QPDF** ⭐ (Structural Ops) | MuPDF (`fitz`) | Poppler |
| :--- | :--- | :--- | :--- | :--- |
| **License** | **BSD-3-Clause / Apache-2.0** | **Apache-2.0** | **AGPLv3** (or paid commercial) | **GPLv2 / GPLv3** |
| **Commercial Closed-Source Safe?** | **Yes (free)** | **Yes (free)** | No (requires Artifex license) | No (copyleft) |
| **Rendering Speed & Fidelity** | Excellent (Chrome/Edge engine) | N/A (not a rasterizer) | Excellent | Good |
| **Annotations / Forms / Text** | Strong | Partial (raw object level) | Strong | Good |
| **Lossless Merge / Split / Rotate** | Basic | **Best-in-class** | Good | Basic |
| **Encryption / Decryption** | Read (password open) | **Excellent** (RC4/AES-256) | Good | Read |
| **Damaged PDF Repair** | Good | **Excellent** | Good | Fair |
| **Windows Prebuilt Availability** | Easy (`bblanchon/pdfium-binaries`) | Easy (vcpkg / release / CMake) | Easy | Harder on Windows |

### Recommendation: **PDFium + QPDF Hybrid**

Combining **PDFium** (rendering, page metrics, text extraction/search, thumbnailing) with **QPDF** (merge, split, extract, rotate, reorder, repair, encryption) gives us:
1. **Zero copyleft risk** (BSD/Apache throughout the PDF layer).
2. **Chrome-grade rendering fidelity** for real-world complex PDFs.
3. **Lossless structural manipulation** that preserves vector paths, embedded fonts, hyperlinks, metadata, and bookmarks without re-rendering pages to images.

---

## 3. Image Processing Library Comparison

| Option | Formats Supported | License | Size Impact | Recommendation |
| :--- | :--- | :--- | :--- | :--- |
| **Qt ImageIO (`QImageReader` + imageformats plugins)** | JPG, PNG, BMP, TIFF, WEBP | LGPL v3 (+ libjpeg/libpng/libwebp BSD/Zlib) | Minimal (already ships with Qt 6) | **Primary for Stage 1** |
| **Direct JPEG pass-through (`/DCTDecode`)** | Baseline/progressive JPG | Custom (~150 LOC C++) | 0 KB | **Use in Stage 1** for lossless/fast JPG→PDF |
| **stb_image** | JPG, PNG, BMP (limited TIFF, no WEBP) | Public Domain / MIT | ~30 KB | Not needed with Qt ImageIO |
| **OpenCV** | Everything | Apache-2.0 | +40–80 MB | Way too heavy for Stage 1 (revisit only if Stage 5 OCR preprocessing needs it) |

---

## 4. License Compliance Summary (Proposed Stack)

| Component | License | Obligations for Distribution |
| :--- | :--- | :--- |
| Qt 6 Core / Gui / Widgets / Svg / PrintSupport | LGPL v3 | Dynamically link `.dll`s; include LGPL v3 notice & source link; allow DLL replacement |
| PDFium | BSD-3-Clause / Apache-2.0 | Include copyright & license notices |
| QPDF | Apache-2.0 | Include license & NOTICE file |
| spdlog | MIT | Include copyright notice |
| GoogleTest / Catch2 | BSD-3 / BSL-1.0 | Test-only (not shipped) |
| Inno Setup | Inno Setup License | Free for commercial and open-source use |

> **Action check:** Before any public release, verify the license of `pdf_svg.svg` (header notes `SVG Repo Mixer Tools`) and replace with original or MIT/Apache-licensed vector icons (e.g., Lucide/Fluent System Icons) if needed.
