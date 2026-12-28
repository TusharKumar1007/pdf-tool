# Platform & Compatibility Matrix

**Status:** Stage 0 Assessment — Untested Targets Explicitly Marked

> **Policy:** No OS or architecture is claimed as "supported" until the actual packaged build has been tested on that OS/architecture (real hardware or VM).

---

## 1. Operating System Support Matrix

| Platform | Architecture | Priority | Qt 6 + PDFium + QPDF Status | Testing Status |
| :--- | :--- | :--- | :--- | :--- |
| **Windows 11** | x64 | **Primary** | Officially supported (Qt 6 min: Win 10 1809+) | Target for Stage 1 verification |
| **Windows 10 (1809+)** | x64 | **Primary** | Officially supported | Untested — verify in VM before release |
| **Windows 10** | x86 (32-bit) | Secondary | PDFium & QPDF support x86; **Qt 6 official prebuilt binaries dropped 32-bit Windows** — requires compiling Qt 6 from source (high effort) | Not planned for Stage 1 unless explicitly required |
| **Windows 8.1** | x64 | Secondary (Legacy) | **Not officially supported by Qt 6** (missing Win10 APIs) | Untested — see Section 2 |
| **Windows 8.1** | x86 | Optional Legacy | Not supported by Qt 6 | Not planned |
| **Linux (Ubuntu/Fedora)** | x64 | Future | Fully supported by Qt 6, CMake, PDFium, QPDF | Future stage |
| **macOS** | arm64 / x64 | Future | Fully supported by Qt 6, CMake, PDFium, QPDF | Future stage |

---

## 2. Windows 8.1 Compatibility Assessment

1. **Why Qt 6 does not run out-of-the-box on Windows 8.1:**
   Qt 6 officially dropped Windows 7 and Windows 8/8.1 starting at Qt 6.0. Its minimum supported Windows version is **Windows 10 1809 (build 17763)**. Standard Qt 6 binaries fail to load on Windows 8.1 due to Win10-only OS API dependencies.
2. **Engineering decision:**
   Per project priority order (#1 responsiveness → #7 Win 10/11 → #9 Win 8.1 where practical), we **will not** downgrade the primary architecture to Qt 5.15 just for Windows 8.1 (an OS whose Microsoft extended support ended in January 2023).
3. **Optional Legacy Path (if ever needed later):**
   Because all PDF rendering (`PDFium`), manipulation (`QPDF`), and business logic (`src/core`, `src/engines`, `src/services`) are pure C++/C-API and decoupled from Qt 6-only features, a separate **Qt 5.15 LTS** build configuration could theoretically be maintained on a legacy branch if real Windows 8.1 demand arises. This is **not** actively built or tested in Stage 1.

---

## 3. Hardware & Runtime Requirements (Stage 1 Targets)

### Primary Target (Windows 10/11 x64)
- **OS:** Windows 10 64-bit (version 1809 or newer) or Windows 11 64-bit.
- **CPU:** Any modern x64 processor (SSE4.2+ baseline; AVX2 optional).
- **RAM:** 4 GB system RAM minimum (8 GB+ recommended for very large PDFs / batch image conversions).
- **Storage:** ~120–180 MB installed footprint (estimated; exact size measured after Stage 1 packaging).
- **Display:** High-DPI aware (Per-Monitor DPI Awareness v2) across 100%–250% scaling.
- **Runtime Dependencies:** VC++ Redistributable (bundled or installed silently by Inno Setup). Zero requirement for Python, .NET, Java, or Node.js.
- **Network:** None required (100% offline-first).

---

## 4. Compatibility Layer Design

All Windows-specific integration lives in `src/platform/windows/`:
- Dark/Light native titlebar theming via `dwmapi.dll` (checked safely at runtime for Win10 vs Win11 attribute IDs).
- Reveal file in Explorer (`explorer.exe /select,...`).
- Default PDF handler registration (opt-in in future installer).
- Single-instance IPC (via `QLocalServer` / `QLocalSocket` — cross-platform).

This keeps `src/core/`, `src/engines/`, `src/services/`, and `src/modules/` portable to Linux and macOS in future releases.
