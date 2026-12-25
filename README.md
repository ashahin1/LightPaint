# LightPaint

An ultra-fast, portable, zero-external-dependency Windows 10/11 Paint application built with **C++20**, **Direct2D 1.1**, **DirectWrite**, and **WIC**.

No AI bloat. No Microsoft account requirements. No third-party runtime DLLs.

---

## Features (v1.2)

* **Modern Windows 10/11 UI & Full-Screen Mode (`F11`):** Flat Direct2D 1.1 + DirectWrite interface with crisp `24×24` vector tool icons, 3D Fluent app icon, hover tooltips, responsive 16-tool ribbon layout, auto-hiding viewport scrollbars, optional pixel **Rulers**, dynamic Win32 cursors, `PerMonitorV2` High-DPI scaling, borderless **Full-Screen** canvas mode, `Alt+F/E/V/I/H` menu mnemonics, and system-synced **Dark / Light / Auto** theme.
* **True Portable Mode:** Automatically runs in portable mode when `settings.ini` or `portable.txt` is placed next to `LightPaint.exe` (falls back to `%LOCALAPPDATA%\LightPaint\settings.ini`), persisting window placement, defaults, recent files, and recent custom colors.
* **Single Canvas with Full Alpha Transparency:** Straight-BGRA8 CPU pixel buffer synced incrementally to a GPU Direct2D bitmap over a cached checkerboard transparency backdrop, with live `#RRGGBBAA` pixel inspection and shape/resize dimensions in the status bar.
* **16 Drawing & Editing Tools:**
  * **Pencil** (pixel-exact Bresenham or optional **AA** toggle, 1–16 px, quadratic Bezier curve smoothing) + `Shift+Click` straight lines
  * **Brush** (anti-aliased round brush with Size, Opacity, Hardness, Windows `WM_POINTER` **stylus pen-pressure** sizing, reusable zero-stutter stroke buffers, and max-alpha accumulation) + `Shift+Click` straight lines
  * **Eraser** (Round/Square, erase to transparent `alpha = 0` or Color 2, plus **Right-Click Color-Replacer** replacing Color 1 → Color 2 within tolerance)
  * **Fill (Bucket)** (alpha-aware scanline flood fill with tolerance)
  * **Color Picker (Eyedropper)** (floating **9×9 pixel magnifier loupe** with `#RRGGBBAA` readout, samples RGBA into Color 1/2, persists Recent Colors, optional Auto-Return)
  * **8 Vector Shapes with Post-Draw Interactive Handles** (**Line**, **Rectangle**, **Rounded Rectangle**, **Ellipse**, **Triangle**, **Arrow**, **3-Stage Cubic Bezier Curve**, and **Multi-Vertex Polygon** — remain editable after release with resize/move/endpoint/control-point handles, live color/stroke/fill/AA restyling, arrow-key nudging, `Enter` to commit, `Esc` to cancel)
  * **Text Tool** (movable/resizable DirectWrite box with click-to-place caret hit-testing, auto-grow height, scrollable **full Windows system font picker** rendered in each font's own typeface, size, Bold, Italic, Underline, alpha)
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
| `Ctrl+N` / `Ctrl+O` | New Canvas / Open Image (incl. WebP) |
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
| `F1` | Toggle Keyboard Shortcuts Overlay |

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
