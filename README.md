# LightPaint

An ultra-fast, portable, zero-external-dependency Windows 10/11 Paint application built with **C++20**, **Direct2D 1.1**, **DirectWrite**, and **WIC**.

No AI bloat. No Microsoft account requirements. No third-party runtime DLLs.

---

## Features (v1.1)

* **Modern Windows 10/11 UI:** Flat Direct2D 1.1 + DirectWrite interface with crisp `24×24` vector tool icons, hover tooltips, responsive ribbon layout, auto-hiding viewport scrollbars, optional pixel **Rulers**, dynamic Win32 cursors, `PerMonitorV2` High-DPI scaling, and flicker-free system-synced **Dark / Light / Auto** theme.
* **Single Canvas with Full Alpha Transparency:** Straight-BGRA8 CPU pixel buffer synced incrementally to a GPU Direct2D bitmap over a cached checkerboard transparency backdrop, with live `#RRGGBBAA` pixel inspection in the status bar.
* **Drawing & Editing Tools:**
  * **Pencil** (pixel-exact Bresenham or optional **AA** toggle, 1–16 px) + `Shift+Click` straight lines
  * **Brush** (anti-aliased round brush with Size, Opacity, Hardness, reusable zero-stutter stroke buffers, and max-alpha accumulation) + `Shift+Click` straight lines
  * **Eraser** (Round/Square, erase to transparent `alpha = 0` or Color 2)
  * **Fill (Bucket)** (alpha-aware scanline flood fill with tolerance)
  * **Color Picker (Eyedropper)** (samples RGBA into Color 1/2, records custom color in Recent Colors, auto-returns to previous tool)
  * **Shapes** (Line, Rectangle, Rounded Rectangle, Ellipse, Triangle, Arrow — live preview, `Shift` constrain, Outline/Fill/Both, AA toggle)
  * **Text Tool** (movable/resizable DirectWrite box with auto-grow height, font family, size, Bold, Italic, Underline, alpha, `Home`/`End`/`Up`/`Down`/copy/cut/paste)
  * **Rectangle Selection** (un-lifted marquee resize, floating move & scale, single-step Undo & clean `Esc` cancel, arrow-key 1 px / 10 px nudging, right-click context menu with Flip H/V & Rotate 90°, Crop, Delete to transparent, live `Transp. BG` toggle)
  * **RGBA / Hex Color Picker** popover (double-click Color 1 or Color 2 swatch) + 20-color palette + 6 **Recent Custom Colors** + Color 1 / Color 2 swap
* **Image Operations & All 8 Canvas Handles:** New Canvas (White/Transparent), **New from Clipboard** (`Ctrl+Shift+V`), Resize Image/Canvas (px or %, aspect lock, anti-aliased separable Bicubic downsampling or Nearest-Neighbor), all 8 anchored canvas border resize handles, Rotate 90° CW/CCW/180°, Flip H/V, Invert Colors, Clear.
* **Undo / Redo:** Memory-capped (256 MB) dirty-rect patch + full-snapshot history manager.
* **File I/O & Clipboard:**
  * **Open:** PNG, JPEG, BMP, GIF (first frame), TIFF, ICO, JPEG XR, and **WebP** (native OS WIC decoder).
  * **Save / Export:** Atomic writes for PNG (32-bit RGBA), JPEG (quality slider + matte), BMP, TIFF, GIF, and JPEG XR.
  * **Clipboard:** Reads/writes both `"PNG"` (preserving full alpha) and `CF_DIBV5` / `CF_DIB`.
* **Print Preview & Spooling (`Ctrl+P`):** In-canvas WYSIWYG paper preview with printer/paper selection (including custom photo paper dimensions), orientation, Fit/Fill/1:1 scaling, margins, copies, and system dialog fallback.

---

## Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `Ctrl+N` / `Ctrl+O` | New Canvas / Open Image (incl. WebP) |
| `Ctrl+Shift+V` | New Canvas Directly from Clipboard |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As & Export Modal |
| `Ctrl+P` / `Ctrl+R` | Print Preview / Recent Files |
| `Ctrl+Z` / `Ctrl+Y` / `Ctrl+Shift+Z` | Undo / Redo |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` | Copy / Cut / Paste (with alpha) |
| `Ctrl+A` / `Delete` | Select All / Clear Selection to Transparent |
| `Arrows` / `Shift+Arrows` | Nudge Selection `1 px` / `10 px` |
| `Ctrl+E` | Resize Image / Canvas |
| `Ctrl+G` / `Ctrl+Shift+R` | Toggle Pixel Grid / Toggle Rulers |
| `P` `B` `E` `G` `I` `S` `T` | Pencil, Brush, Eraser, Fill, Picker, Select, Text |
| `L` `U` `R` `O` `Y` `A` `Z` / `X` | Line, Rect, RoundRect, Ellipse, Triangle, Arrow, Zoom / Swap Color 1 & 2 |
| `[` / `]` (`Shift` for larger step) | Decrease / Increase Active Tool Size |
| `Shift+Click` (Pencil/Brush/Eraser) | Draw Straight Line from Last Stroke Point |
| `Shift+Drag` (Shapes) | Constrain Square / Circle / 45° Line |
| `Ctrl+Wheel` / `Ctrl++` / `Ctrl+-` | Cursor-centered Zoom (`10%–3200%`) |
| `Ctrl+0` / `Ctrl+1` | Fit to Window / 100% Actual Size |
| `Space+Drag` / Middle Drag | Pan Canvas |
| `Ctrl+Enter` / `Enter` / `Esc` | Commit Text / Commit Selection / Cancel |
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
