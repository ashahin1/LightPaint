# LightPaint

An ultra-fast, portable, zero-external-dependency Windows 10/11 Paint application built with **C++20**, **Direct2D 1.1**, **DirectWrite**, and **WIC**.

No AI bloat. No Microsoft account requirements. No third-party runtime DLLs.

---

## Features (v1.3)

* **Modern Windows 10/11 UI & Full-Screen Mode (`F11`):** Flat Direct2D 1.1 + DirectWrite interface using `Segoe UI Variable Text` (with automatic `Segoe UI` fallback), ellipsis trimming, crisp `24×24` vector tool icons, recessed **Icon Quick Access Toolbar** (`New / Open / Save / Undo / Redo` with amber modified dot), borderless ghost vector icons for **Print**, smart **Theme** (`Auto / Light / Dark`), and **Options (`Ctrl+,`)**, **DPI-aware custom vector mouse cursors** for every tool, 3D Fluent app icon, hover tooltips, responsive 16-tool ribbon layout, auto-hiding viewport scrollbars, optional pixel **Rulers**, `PerMonitorV2` High-DPI scaling, borderless **Full-Screen** canvas mode, categorized **Shortcuts overlay (`F1`)**, hardware-diagnostics **About dialog** (`Copy Diagnostics`), and `Alt+F/E/V/I/H` menu mnemonics.
* **Options & Preferences Dialog (`Ctrl+,`):** 4-tab Direct2D settings panel (`Appearance`, `Canvas`, `Tools`, `System & Data`) with instant live-apply and automatic INI persistence for theme, tab bar visibility (`Auto-Hide` / `Always`), grid, rulers, default canvas size/background, per-tab undo memory cap (`64 / 128 / 256 MB`), pencil AA, eyedropper auto-return, default eraser mode, flood fill tolerance, Explorer `"Open with"` registration, recent history controls, and settings folder shortcut.
* **Multi-Document Tabs (`Ctrl+T` / `Ctrl+W`):** Work on multiple images side-by-side with independent `Canvas` and `HistoryManager` stacks (`128 MB` per tab). Smart auto-hiding tab strip sits directly below the ribbon (appears at 2+ tabs), with amber modified dots, vector `×` close buttons, middle-click close, right-click menu (`Duplicate Tab`, `Close Others`, `Close Tabs to the Right`, `Copy File Path`, `Open Containing Folder`), and automatic new-tab opening for `Open`, drag-and-drop, clipboard paste, and screen capture.
* **True Portable Mode:** Automatically runs in portable mode when `settings.ini` or `portable.txt` is placed next to `LightPaint.exe` (falls back to `%LOCALAPPDATA%\LightPaint\settings.ini`), persisting window placement, defaults, recent files, and recent custom colors.
* **Single Canvas with Full Alpha Transparency:** Straight-BGRA8 CPU pixel buffer synced incrementally to a GPU Direct2D bitmap over a cached checkerboard transparency backdrop, with live `#RRGGBBAA` pixel inspection and shape/resize dimensions in the status bar.
* **16 Drawing & Editing Tools:**
  * **Pencil** (pixel-exact Bresenham or optional **AA** toggle, 1–16 px, quadratic Bezier curve smoothing) + `Shift+Click` straight lines
  * **Brush** (anti-aliased round brush with Size, Opacity, Hardness, Windows `WM_POINTER` **stylus pen-pressure** sizing, reusable zero-stutter stroke buffers, and max-alpha accumulation) + `Shift+Click` straight lines
  * **Eraser** (Round/Square, erase to transparent `alpha = 0` or Color 2, plus **Right-Click Color-Replacer** replacing Color 1 → Color 2 within tolerance)
  * **Fill (Bucket)** (alpha-aware scanline flood fill with tolerance)
  * **Color Picker (Eyedropper)** (floating **9×9 pixel magnifier loupe** with `#RRGGBBAA` readout, samples RGBA into Color 1/2, persists Recent Colors, optional Auto-Return)
  * **8 Vector Shapes with Post-Draw Interactive Handles** (**Line**, **Rectangle**, **Rounded Rectangle**, **Ellipse**, **Triangle**, **Arrow**, **3-Stage Cubic Bezier Curve**, and **Multi-Vertex Polygon** — remain editable after release with resize/move/endpoint/control-point handles, live color/stroke/fill/AA restyling, arrow-key nudging, `Enter` to commit, `Esc` to cancel)
  * **Text Tool** (movable/resizable DirectWrite box with click-to-place caret hit-testing, auto-grow height, scrollable **filtered Windows system font picker** with uniform names + live `Aa` previews, draggable scrollbar, and type-to-jump, size, Bold, Italic, Underline, alpha)
  * **Rectangle & Free-Form Lasso Selection** (`[Rect | Lasso]` toggle, **`Ctrl+Drag` instant selection cloning**, un-lifted marquee resize, floating move & `Shift` aspect-locked scale, single-step Undo & clean `Esc` cancel, arrow-key 1 px / 10 px nudging, right-click context menu with Flip H/V, Rotate 90°, Crop, Delete, and selection filters)
  * **RGBA / Hex Color Picker** popover (HSV Rainbow Wheel ribbon button, editable `#RRGGBBAA` hex + individual **R / G / B / A** numeric boxes with `Tab`/arrow/wheel stepping and `Ctrl+C`/`Ctrl+V` hex copy/paste) + 20-color palette + 6 persistent **Recent Custom Colors** + Color 1 / Color 2 swap
* **Image Operations, Filters & Screen Capture:**
  * **Capture Screen (`F12`)** (auto-hides LightPaint, captures full virtual desktop, opens ready for annotation)
  * **Insert Image onto Canvas (`Ctrl+Shift+O` or `Shift+Drop`)** (places any image file directly as a movable/scalable floating layer)
  * **Set as Desktop Wallpaper** (one-click export from `File` menu)
  * **Trim Transparent Borders (`Ctrl+Shift+T`)** (auto-crops outer `alpha = 0` margins)
  * **Filters & Adjustments** (target active selection or whole canvas): **Live Brightness & Contrast (`Ctrl+B`)**, **Convert to Grayscale**, **Invert Colors (`Ctrl+I`)**, **Pixelate / Censor**, and **Soft Blur**
  * **Resize Image / Canvas (`Ctrl+E`) & All 8 Canvas Handles:** Spin-box `▲`/`▼` controls with press-and-hold auto-repeat, `25%–200%` presets, `Top-Left / Center / Bottom-Right` anchors, live output preview, separable Bicubic or Nearest-Neighbor resampling, Rotate 90° CW/CCW/180°, Flip H/V, Clear.
* **Undo / Redo:** Memory-capped (256 MB) dirty-rect patch + full-snapshot history manager with state-ID clean/saved tracking.
* **File I/O & Clipboard:**
  * **Open:** PNG, JPEG, BMP, GIF (first frame), TIFF, ICO, JPEG XR, and **WebP** (native OS WIC decoder).
  * **Save / Export:** Atomic writes for PNG (32-bit RGBA), JPEG (quality slider + matte), BMP, TIFF, GIF, and JPEG XR.
  * **Clipboard:** Reads/writes both `"PNG"` (preserving full alpha) and `CF_DIBV5` / `CF_DIB`.
* **Print Preview & Spooling (`Ctrl+P`):** In-canvas WYSIWYG paper preview with scrollable printer/paper selection, orientation, Fit/Fill/1:1 scaling, margins, copies, and system dialog fallback.

---

## Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `Ctrl+N` / `Ctrl+O` | New Canvas / Open Image (new tab if active tab is modified) |
| `Ctrl+T` / `Ctrl+W` | New Blank Tab / Close Current Tab (or Middle-Click Tab) |
| `Ctrl+Tab` / `Ctrl+Shift+Tab` | Next / Previous Tab (also `Ctrl+PageDown` / `Ctrl+PageUp`) |
| `Ctrl+Shift+O` / `Shift+Drop` | Insert Image File as Floating Layer |
| `Ctrl+Shift+V` / `F12` | New Canvas from Clipboard / Capture Desktop Screen |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As & Export Modal |
| `Ctrl+P` / `Ctrl+R` | Print Preview / Recent Files |
| `Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z` | Undo / Redo |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` | Copy / Cut / Paste (with alpha) |
| `Ctrl+A` / `Delete` | Select All / Clear Selection or Cancel Shape |
| `Ctrl+Drag` (inside Selection) | Clone / Stamp Floating Selection |
| `Arrows` / `Shift+Arrows` | Nudge Selection or Editable Shape `1 px` / `10 px` |
| `Ctrl+E` / `Ctrl+Shift+T` | Resize Image or Canvas / Trim Transparent Borders |
| `Ctrl+B` / `Ctrl+I` | Brightness & Contrast / Invert Colors |
| `Ctrl+G` / `Ctrl+Shift+R` / `F11` | Toggle Grid / Toggle Rulers / Toggle Full Screen |
| `Alt+F` `E` `V` `I` `H` | Open File, Edit, View, Image, or Help Menu |
| `P` `B` `E` `G` `I` `S` `T` | Pencil, Brush, Eraser, Fill, Picker, Select (Rect/Lasso), Text |
| `L` `U` `R` `O` `Y` `A` `C` `N` `Z` | Line, Rect, RoundRect, Ellipse, Triangle, Arrow, Curve, Polygon, Zoom |
| `X` | Swap Color 1 & Color 2 |
| `[` / `]` (`Shift` for larger step) | Decrease / Increase Active Tool Size |
| `Shift+Click` (Pencil/Brush/Eraser) | Draw Straight Line from Last Stroke Point |
| `Right-Drag` (Eraser) | Color-Replacer Eraser (Color 1 → Color 2) |
| `Shift+Drag` (Shapes / Selection) | Constrain Square / Circle / 45° Line / Lock Aspect |
| `Ctrl+Wheel` / `Ctrl++` / `Ctrl+-` | Cursor-centered Zoom (`10%–3200%`) |
| `Ctrl+0` / `Ctrl+1` | Fit to Window / 100% Actual Size |
| `Space+Drag` / Middle Drag | Pan Canvas |
| `Ctrl+Enter` / `Enter` / `Esc` | Commit Text / Commit Shape or Selection / Cancel |
| `Ctrl+,` | Open Options & Preferences Dialog |
| `F1` | Open Categorized Keyboard Shortcuts Overlay |

---

## Building & Testing

Reuses the shared portable MSVC toolchain from `..\LightPDF\tools\msvc\activate.ps1` (fallback: local `tools\msvc\` or `vswhere.exe`):

```cmd
:: Release build (single portable bin\LightPaint.exe, /MT, zero external DLLs)
build.bat /rebuild

:: Debug build
build.bat /debug

:: Run headless unit tests (Canvas, History, ImageIO + WebP decode)
powershell -ExecutionPolicy Bypass -File tools\test_all.ps1
```

---

## Shell Integration (Optional, Per-User)

```cmd
LightPaint.exe /register
LightPaint.exe /unregister
```

---

## License

MIT License.
