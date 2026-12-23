# LightPaint

An ultra-fast, portable, zero-external-dependency Windows 10/11 Paint application built with **C++20**, **Direct2D 1.1**, **DirectWrite**, and **WIC**.

No AI bloat. No Microsoft account requirements. No third-party runtime DLLs.

---

## Features (v1.0)

* **Modern Windows 10/11 UI:** Flat Direct2D 1.1 + DirectWrite interface with procedurally drawn vector icons, `PerMonitorV2` High-DPI scaling, and system-synced **Dark / Light / Auto** theme.
* **Single Canvas with Full Alpha Transparency:** Straight-BGRA8 CPU pixel buffer synced incrementally to a GPU Direct2D bitmap over a checkerboard transparency backdrop.
* **Drawing & Editing Tools:**
  * **Pencil** (pixel-exact Bresenham, 1–16 px)
  * **Brush** (anti-aliased round brush with Size, Opacity, Hardness, and max-alpha stroke accumulation to prevent double-darkening)
  * **Eraser** (Round/Square, erase to transparent `alpha = 0` or Color 2)
  * **Fill (Bucket)** (alpha-aware scanline flood fill with tolerance)
  * **Color Picker (Eyedropper)** (auto-returns to previous tool)
  * **Shapes** (Line, Rectangle, Rounded Rectangle, Ellipse, Triangle, Arrow — live preview, `Shift` constrain, Outline/Fill/Both, AA toggle)
  * **Text Tool** (interactive DirectWrite box with font family, size, Bold, Italic, Underline, alpha)
  * **Rectangle Selection** (move floating selection, 8 resize handles, Crop, Delete to transparent, Transparent Selection toggle)
  * **RGBA / Hex Color Picker** popover + 20-color palette + Color 1 / Color 2 swap
* **Image Operations & Canvas Handles:** New Canvas (White/Transparent), Resize Image/Canvas (px or %, aspect lock, Bicubic/Nearest), 8 interactive canvas border resize handles, Rotate 90° CW/CCW/180°, Flip H/V, Invert Colors, Clear.
* **Undo / Redo:** Memory-capped (256 MB) dirty-rect patch + full-snapshot history manager.
* **File I/O & Clipboard:**
  * **Open:** PNG, JPEG, BMP, GIF (first frame), TIFF, ICO, JPEG XR, and **WebP** (native OS WIC decoder).
  * **Save / Export:** Atomic writes for PNG (32-bit RGBA), JPEG (quality slider + matte), BMP, TIFF, GIF, and JPEG XR.
  * **Clipboard:** Reads/writes both `"PNG"` (preserving full alpha) and `CF_DIBV5` / `CF_DIB`.
* **Print Preview & Spooling (`Ctrl+P`):** In-canvas WYSIWYG paper preview with printer/paper selection, orientation, Fit/Fill/1:1 scaling, margins, copies, and system dialog fallback.

---

## Shortcuts

| Shortcut | Action |
| :--- | :--- |
| `Ctrl+N` / `Ctrl+O` | New Canvas / Open Image (incl. WebP) |
| `Ctrl+S` / `Ctrl+Shift+S` | Save / Save As & Export Modal |
| `Ctrl+P` | Print Preview & Spooling |
| `Ctrl+R` | Recent Files |
| `Ctrl+Z` / `Ctrl+Y` | Undo / Redo |
| `Ctrl+C` / `Ctrl+X` / `Ctrl+V` | Copy / Cut / Paste (with alpha) |
| `Ctrl+A` / `Delete` | Select All / Clear Selection to Transparent |
| `Ctrl+E` | Resize Image / Canvas |
| `Ctrl+G` | Toggle Pixel Grid (auto-on at >= 800%) |
| `Ctrl+Wheel` / `Ctrl++` / `Ctrl+-` | Cursor-centered Zoom (`10%–3200%`) |
| `Ctrl+0` / `Ctrl+1` | Fit to Window / 100% Actual Size |
| `Space+Drag` / Middle Drag | Pan Canvas |
| `Shift` (Shapes) | Constrain Square / Circle / 45° Line |
| `Left` / `Right` Click | Draw with Color 1 / Color 2 |
| `Ctrl+Enter` / `Esc` | Commit Text / Cancel or Commit Selection |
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
