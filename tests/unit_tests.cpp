#include "pch.hpp"
#include "canvas.hpp"
#include "history.hpp"
#include "image_io.hpp"
#include "tools.hpp"
#include "settings.hpp"
#include "cursors.hpp"
#include "tab_manager.hpp"

#include <cstdio>
#include <cstdlib>

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::printf("[FAIL] %s (line %d)\n", msg, __LINE__); \
        std::fflush(stdout); \
        ++g_failures; \
    } \
} while (0)

static void TestPixelAndAlpha() {
    uint32_t red50 = Pixel::MakeBgra(255, 0, 0, 128);
    uint32_t blue100 = Pixel::MakeBgra(0, 0, 255, 255);
    uint32_t blended = Pixel::BlendSrcOver(blue100, red50);
    CHECK(Pixel::A(blended) == 255, "SrcOver over opaque should stay opaque");
    CHECK(Pixel::R(blended) >= 125 && Pixel::R(blended) <= 131, "SrcOver red channel ~128");
    CHECK(Pixel::B(blended) >= 124 && Pixel::B(blended) <= 130, "SrcOver blue channel ~127");

    uint32_t premult = Pixel::ToPremultiplied(Pixel::MakeBgra(200, 100, 50, 128));
    uint32_t back = Pixel::FromPremultiplied(premult);
    CHECK(std::abs(int(Pixel::R(back)) - 200) <= 2, "Premult round-trip R");
    CHECK(std::abs(int(Pixel::G(back)) - 100) <= 2, "Premult round-trip G");
    CHECK(std::abs(int(Pixel::B(back)) - 50) <= 2, "Premult round-trip B");
    CHECK(Pixel::A(back) == 128, "Premult round-trip A");

    uint32_t hexParsed = 0;
    CHECK(ColorConv::HexToBgra(L"#11223380", hexParsed), "HexToBgra #RRGGBBAA");
    CHECK(Pixel::R(hexParsed) == 0x11 && Pixel::G(hexParsed) == 0x22 &&
          Pixel::B(hexParsed) == 0x33 && Pixel::A(hexParsed) == 0x80, "HexToBgra values");
}

static void TestCanvasDrawingAndEraser() {
    Canvas c;
    CHECK(c.Create(64, 64, 0x00000000u), "Create transparent 64x64 canvas");

    // Pencil Bresenham horizontal line
    c.BeginStroke(false);
    c.DrawPencilSegment(2, 5, 10, 5, Pixel::MakeBgra(0, 255, 0, 255), 1);
    RECT dr = {};
    std::vector<uint32_t> before, after;
    CHECK(c.EndStroke(dr, before, after), "Pencil EndStroke returns patch");
    CHECK(c.GetPixel(2, 5) == Pixel::MakeBgra(0, 255, 0, 255), "Pencil start pixel");
    CHECK(c.GetPixel(6, 5) == Pixel::MakeBgra(0, 255, 0, 255), "Pencil mid pixel");
    CHECK(c.GetPixel(10, 5) == Pixel::MakeBgra(0, 255, 0, 255), "Pencil end pixel");
    CHECK(Pixel::A(c.GetPixel(6, 6)) == 0, "Pencil does not leak to neighbor");

    // Brush max-alpha coverage (overlapping dabs must NOT double-darken)
    c.Create(64, 64, 0x00000000u);
    c.BeginStroke(false);
    c.DrawBrushSegment(32.0f, 32.0f, 32.0f, 32.0f, Pixel::MakeBgra(255, 0, 0, 255), 16.0f, 1.0f, 0.5f);
    c.DrawBrushSegment(32.0f, 32.0f, 34.0f, 32.0f, Pixel::MakeBgra(255, 0, 0, 255), 16.0f, 1.0f, 0.5f);
    c.EndStroke(dr, before, after);
    uint8_t midA = Pixel::A(c.GetPixel(32, 32));
    CHECK(midA >= 125 && midA <= 130, "Overlapping brush stroke preserves ~50% alpha (no double darkening)");

    // Eraser to alpha = 0
    c.BeginStroke(true);
    c.DrawEraserSegment(32.0f, 32.0f, 32.0f, 32.0f, 10.0f, false, true, 0xFFFFFFFFu);
    c.EndStroke(dr, before, after);
    CHECK(Pixel::A(c.GetPixel(32, 32)) == 0, "Square eraser clears to alpha=0");

    // Flood fill bounded by border
    c.Create(32, 32, Pixel::MakeBgra(255, 255, 255, 255));
    uint32_t wall = Pixel::MakeBgra(0, 0, 0, 255);
    c.DrawPencilSegment(10, 10, 20, 10, wall, 1);
    c.DrawPencilSegment(20, 10, 20, 20, wall, 1);
    c.DrawPencilSegment(20, 20, 10, 20, wall, 1);
    c.DrawPencilSegment(10, 20, 10, 10, wall, 1);
    uint32_t fillCol = Pixel::MakeBgra(37, 99, 235, 255);
    CHECK(c.FloodFill(15, 15, fillCol, 0, dr, before, after), "FloodFill inside box succeeds");
    CHECK(c.GetPixel(15, 15) == fillCol, "FloodFill filled interior");
    CHECK(c.GetPixel(5, 5) == Pixel::MakeBgra(255, 255, 255, 255), "FloodFill did not escape box");
}

static void TestHistoryAndTransforms() {
    Canvas c;
    c.Create(20, 10, 0xFFFFFFFFu);
    HistoryManager h;

    c.BeginStroke(false);
    c.DrawPencilSegment(2, 2, 6, 2, Pixel::MakeBgra(255, 0, 0, 255), 1);
    RECT dr = {};
    std::vector<uint32_t> before, after;
    c.EndStroke(dr, before, after);
    h.PushPatch(dr, std::move(before), std::move(after));

    CHECK(h.CanUndo(), "CanUndo after patch");
    CHECK(h.Undo(c), "Undo patch");
    CHECK(c.GetPixel(4, 2) == 0xFFFFFFFFu, "Undo restored pixel");
    CHECK(h.Redo(c), "Redo patch");
    CHECK(c.GetPixel(4, 2) == Pixel::MakeBgra(255, 0, 0, 255), "Redo reapplied pixel");

    // Full snapshot transform undo/redo
    uint32_t bw = c.GetWidth(), bh = c.GetHeight();
    std::vector<uint32_t> fullBefore = c.GetPixels();
    c.Rotate90CW();
    std::vector<uint32_t> fullAfter = c.GetPixels();
    h.PushFull(bw, bh, std::move(fullBefore), c.GetWidth(), c.GetHeight(), std::move(fullAfter));
    CHECK(c.GetWidth() == 10 && c.GetHeight() == 20, "Rotate90CW swapped dims");
    CHECK(h.Undo(c), "Undo Rotate90CW");
    CHECK(c.GetWidth() == 20 && c.GetHeight() == 10, "Undo restored original dims");
    CHECK(h.Redo(c), "Redo Rotate90CW");
    CHECK(c.GetWidth() == 10 && c.GetHeight() == 20, "Redo reapplied dims");
}

static void TestImageIOAndWebP() {
    CHECK(ImageIO::EnsureWicInitialized(), "WIC initialized");

    const uint32_t w = 16, h = 16;
    std::vector<uint32_t> src(w * h, 0u);
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            uint8_t a = (x < 8) ? 0 : (y < 8 ? 128 : 255);
            src[y * w + x] = Pixel::MakeBgra(40, 140, 220, a);
        }
    }

    // PNG round-trip preserves alpha
    std::vector<uint8_t> pngBytes;
    CHECK(ImageIO::EncodeToMemory(src, w, h, ExportFormat::Png, 100, ExportMatte::KeepAlpha, pngBytes), "PNG encode");
    LoadedImage dec;
    CHECK(ImageIO::DecodeFromMemory(pngBytes.data(), pngBytes.size(), dec), "PNG decode");
    CHECK(dec.width == w && dec.height == h, "PNG dims match");
    CHECK(Pixel::A(dec.straightBgra[0]) == 0, "PNG preserves alpha=0");
    CHECK(Pixel::A(dec.straightBgra[12]) == 128, "PNG preserves alpha=128");
    CHECK(Pixel::A(dec.straightBgra[12 * w + 12]) == 255, "PNG preserves alpha=255");

    // JPEG flattens transparency onto White matte
    std::vector<uint8_t> jpgBytes;
    CHECK(ImageIO::EncodeToMemory(src, w, h, ExportFormat::Jpeg, 95, ExportMatte::White, jpgBytes), "JPEG encode");
    CHECK(ImageIO::DecodeFromMemory(jpgBytes.data(), jpgBytes.size(), dec), "JPEG decode");
    CHECK(Pixel::A(dec.straightBgra[0]) == 255, "JPEG output is opaque");
    CHECK(Pixel::R(dec.straightBgra[0]) > 240 && Pixel::G(dec.straightBgra[0]) > 240 && Pixel::B(dec.straightBgra[0]) > 240, "JPEG flattened transparent corner to white");

    // BMP & TIFF round-trip
    std::vector<uint8_t> bmpBytes, tiffBytes;
    CHECK(ImageIO::EncodeToMemory(src, w, h, ExportFormat::Bmp, 100, ExportMatte::KeepAlpha, bmpBytes), "BMP encode");
    CHECK(ImageIO::DecodeFromMemory(bmpBytes.data(), bmpBytes.size(), dec), "BMP decode");
    CHECK(ImageIO::EncodeToMemory(src, w, h, ExportFormat::Tiff, 100, ExportMatte::KeepAlpha, tiffBytes), "TIFF encode");
    CHECK(ImageIO::DecodeFromMemory(tiffBytes.data(), tiffBytes.size(), dec), "TIFF decode");

    // WebP decode test using sibling sample
    const wchar_t* webpPath = L"..\\LightPhotoViewer\\samples\\04_modern.webp";
    if (PathUtils::FileExists(webpPath)) {
        LoadedImage webp;
        bool loaded = ImageIO::LoadFromFile(webpPath, webp);
        CHECK(loaded, "WebP decode succeeded via WIC");
        if (loaded) {
            CHECK(webp.width > 0 && webp.height > 0, "WebP has positive dimensions");
            CHECK(webp.formatName == L"WebP", "WebP format identified");
            std::printf("[INFO] Decoded WebP: %u x %u px (%ls)\n", webp.width, webp.height, webp.formatName.c_str());
        }
    } else {
        std::printf("[WARN] WebP sample not found at %ls\n", webpPath);
    }
}

static void TestStage2Upgrades() {
    // 1. Anchored canvas resize (expand top-left shifts content; crop top-left slices cleanly)
    Canvas c;
    c.Create(4, 4, Pixel::MakeBgra(10, 20, 30, 255));
    c.SetPixelRaw(0, 0, Pixel::MakeBgra(255, 0, 0, 255));
    CHECK(c.ResizeCanvasAnchored(8, 8, 3, 2, 0x00000000u), "ResizeCanvasAnchored expand top-left");
    CHECK(c.GetWidth() == 8 && c.GetHeight() == 8, "Anchored expanded dims 8x8");
    CHECK(Pixel::A(c.GetPixel(0, 0)) == 0, "Anchored new top-left corner is transparent");
    CHECK(c.GetPixel(3, 2) == Pixel::MakeBgra(255, 0, 0, 255), "Anchored pixel shifted to (3,2)");

    CHECK(c.ResizeCanvasAnchored(4, 4, -3, -2, 0x00000000u), "ResizeCanvasAnchored crop top-left");
    CHECK(c.GetPixel(0, 0) == Pixel::MakeBgra(255, 0, 0, 255), "Cropped pixel back at (0,0)");

    // 2. Separable anti-aliased downscaling (4x shrink of 1px black/white checkerboard -> ~mid-gray, not aliased)
    Canvas chk;
    chk.Create(32, 32, 0xFF000000u);
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            uint8_t v = ((x + y) & 1) ? 255 : 0;
            chk.SetPixelRaw(x, y, Pixel::MakeBgra(v, v, v, 255));
        }
    }
    CHECK(chk.ResizeImage(8, 8, true), "Separable bicubic 4x downscale");
    uint32_t mid = chk.GetPixel(4, 4);
    CHECK(Pixel::R(mid) >= 110 && Pixel::R(mid) <= 145, "4x downscaled checkerboard averages to mid-gray (~128)");

    // 3. Reusable stroke scratch buffers across consecutive strokes (no stale coverage bleed)
    Canvas s;
    s.Create(32, 32, 0x00000000u);
    RECT dr = {};
    std::vector<uint32_t> b1, a1, b2, a2;
    s.BeginStroke(false);
    s.DrawBrushSegment(10.0f, 10.0f, 10.0f, 10.0f, Pixel::MakeBgra(255, 0, 0, 255), 8.0f, 1.0f, 0.5f);
    CHECK(s.EndStroke(dr, b1, a1), "First reusable stroke succeeds");
    uint8_t alphaAfterFirst = Pixel::A(s.GetPixel(10, 10));
    s.BeginStroke(false);
    s.DrawBrushSegment(10.0f, 10.0f, 10.0f, 10.0f, Pixel::MakeBgra(255, 0, 0, 255), 8.0f, 1.0f, 0.5f);
    CHECK(s.EndStroke(dr, b2, a2), "Second reusable stroke succeeds");
    uint8_t alphaAfterSecond = Pixel::A(s.GetPixel(10, 10));
    CHECK(alphaAfterSecond > alphaAfterFirst + 40, "Second stroke composites cleanly on top of first (~75% alpha)");

    // 4. Selection buffer Flip & Rotate helpers
    int bw = 2, bh = 3;
    std::vector<uint32_t> buf = { 1, 2, 3, 4, 5, 6 };
    Canvas::FlipBufferHorizontal(buf, bw, bh);
    CHECK(buf[0] == 2 && buf[1] == 1 && buf[4] == 6 && buf[5] == 5, "FlipBufferHorizontal");
    Canvas::FlipBufferVertical(buf, bw, bh);
    CHECK(buf[0] == 6 && buf[1] == 5 && buf[4] == 2 && buf[5] == 1, "FlipBufferVertical");
    Canvas::RotateBuffer90CW(buf, bw, bh);
    CHECK(bw == 3 && bh == 2, "RotateBuffer90CW swapped dims");
    Canvas::RotateBuffer90CCW(buf, bw, bh);
    CHECK(bw == 2 && bh == 3 && buf[0] == 6 && buf[5] == 1, "RotateBuffer90CCW restored original");

    // 5. Recent custom colors deduplication and 6-slot cap
    ToolState ts;
    ts.AddRecentColor(ToolState::GetDefaultPalette()[0]); // ignored (already in default palette)
    CHECK(ts.recentColors.empty(), "Default palette color not duplicated in recentColors");
    for (uint8_t i = 1; i <= 8; ++i) {
        ts.AddRecentColor(Pixel::MakeBgra(i * 10, i * 15, i * 20, 255));
    }
    CHECK(ts.recentColors.size() == 6, "recentColors capped at 6");
    CHECK(ts.recentColors[0] == Pixel::MakeBgra(80, 120, 160, 255), "Most recent custom color is first");

    // 6. Smooth quadratic Bezier curve stroke bends toward control point
    Canvas curve;
    curve.Create(64, 64, 0x00000000u);
    curve.BeginStroke(false);
    // A=(4,50), C=(32,6), B=(60,50) -> curve midpoint at t=0.5 is (32, 28)
    curve.DrawBrushCurve(4.0f, 50.0f, 32.0f, 6.0f, 60.0f, 50.0f, Pixel::MakeBgra(0, 0, 255, 255), 4.0f, 1.0f, 1.0f);
    CHECK(curve.EndStroke(dr, b1, a1), "DrawBrushCurve EndStroke returns patch");
    CHECK(Pixel::A(curve.GetPixel(32, 28)) > 200, "Brush curve passes through curved midpoint (32,28)");
    CHECK(Pixel::A(curve.GetPixel(32, 50)) == 0, "Brush curve does NOT draw flat chord at (32,50)");

    curve.Create(64, 64, 0x00000000u);
    curve.BeginStroke(false);
    curve.DrawPencilCurve(4.0f, 50.0f, 32.0f, 6.0f, 60.0f, 50.0f, Pixel::MakeBgra(255, 0, 0, 255), 2);
    CHECK(curve.EndStroke(dr, b2, a2), "DrawPencilCurve EndStroke returns patch");
    CHECK(Pixel::A(curve.GetPixel(32, 28)) == 255, "Pencil curve passes through curved midpoint (32,28)");
    CHECK(Pixel::A(curve.GetPixel(32, 50)) == 0, "Pencil curve does NOT draw flat chord at (32,50)");
}

static void TestStage5Upgrades() {
    RECT dr = {};
    std::vector<uint32_t> b, a;

    // 1. Brush Hardness = 100% centered 1 px AA check
    Canvas aa;
    aa.Create(32, 32, 0x00000000u);
    aa.BeginStroke(false);
    aa.DrawBrushSegment(4.0f, 4.0f, 28.0f, 20.0f, Pixel::MakeBgra(0, 0, 0, 255), 1.0f, 1.0f, 1.0f);
    CHECK(aa.EndStroke(dr, b, a), "Hard 1px diagonal brush EndStroke returns patch");
    int fullCount = 0;
    int partialCount = 0;
    for (uint32_t px : aa.GetPixels()) {
        uint8_t al = Pixel::A(px);
        if (al >= 200) ++fullCount;
        else if (al > 0 && al < 200) ++partialCount;
    }
    CHECK(fullCount > 0, "Hard 1px diagonal brush has strong interior/core alpha pixels");
    CHECK(partialCount > 0, "Hard 1px diagonal brush has smooth anti-aliased edge pixels");

    // 2. Square eraser to Color 2 at 40 px (must NOT clamp to 16 px)
    Canvas er;
    er.Create(64, 64, Pixel::MakeBgra(0, 0, 0, 255));
    uint32_t col2 = Pixel::MakeBgra(255, 200, 100, 255);
    er.BeginStroke(false);
    er.DrawEraserSegment(32.0f, 32.0f, 32.0f, 32.0f, 40.0f, false, false, col2);
    CHECK(er.EndStroke(dr, b, a), "40px square Color 2 eraser EndStroke returns patch");
    CHECK(er.GetPixel(32 - 18, 32) == col2, "40px square Color 2 eraser reaches -18px X");
    CHECK(er.GetPixel(32 + 18, 32) == col2, "40px square Color 2 eraser reaches +18px X");
    CHECK(er.GetPixel(32, 32 - 18) == col2, "40px square Color 2 eraser reaches -18px Y");
    CHECK(er.GetPixel(32, 32 + 18) == col2, "40px square Color 2 eraser reaches +18px Y");
    CHECK(er.GetPixel(32 - 22, 32) == Pixel::MakeBgra(0, 0, 0, 255), "40px square Color 2 eraser leaves -22px X untouched");

    // 3. HistoryManager::IsAtSavedState() tracking
    Canvas hc;
    hc.Create(16, 16, 0xFFFFFFFFu);
    HistoryManager hm;
    CHECK(hm.IsAtSavedState(), "Fresh history starts at saved state");

    hc.BeginStroke(false);
    hc.DrawPencilSegment(1, 1, 5, 1, Pixel::MakeBgra(255, 0, 0, 255), 1);
    hc.EndStroke(dr, b, a);
    hm.PushPatch(dr, std::move(b), std::move(a));
    CHECK(!hm.IsAtSavedState(), "After push patch, history is dirty");

    CHECK(hm.Undo(hc), "Undo to initial state");
    CHECK(hm.IsAtSavedState(), "After undo back to initial, history is clean");

    CHECK(hm.Redo(hc), "Redo to patch state");
    CHECK(!hm.IsAtSavedState(), "After redo past initial, history is dirty");

    hm.MarkSaved();
    CHECK(hm.IsAtSavedState(), "After MarkSaved, history is clean");

    CHECK(hm.Undo(hc), "Undo past saved state");
    CHECK(!hm.IsAtSavedState(), "Before saved state, history is dirty");

    CHECK(hm.Redo(hc), "Redo back to saved state");
    CHECK(hm.IsAtSavedState(), "Back at saved state, history is clean");

    hc.BeginStroke(false);
    hc.DrawPencilSegment(2, 2, 6, 2, Pixel::MakeBgra(0, 0, 255, 255), 1);
    hc.EndStroke(dr, b, a);
    hm.PushPatch(dr, std::move(b), std::move(a));
    CHECK(!hm.IsAtSavedState(), "After pushing new patch from saved state, history is dirty");
}

static void TestStage6V12Features() {
    // 1. TrimTransparent crops tight around non-transparent content
    Canvas tc;
    tc.Create(20, 20, 0x00000000u);
    CHECK(!tc.TrimTransparent(), "TrimTransparent on empty transparent canvas is no-op");
    uint32_t pA = Pixel::MakeBgra(250, 40, 60, 255);
    uint32_t pB = Pixel::MakeBgra(40, 180, 250, 128);
    tc.SetPixelRaw(5, 6, pA);
    tc.SetPixelRaw(12, 14, pB);
    CHECK(tc.TrimTransparent(), "TrimTransparent crops outer transparent borders");
    CHECK(tc.GetWidth() == 8 && tc.GetHeight() == 9, "TrimTransparent tight bounds 8x9");
    CHECK(tc.GetPixel(0, 0) == pA, "TrimTransparent top-left pixel preserved");
    CHECK(tc.GetPixel(7, 8) == pB, "TrimTransparent bottom-right semi-transparent pixel preserved");
    CHECK(!tc.TrimTransparent(), "Second TrimTransparent is already tight (returns false)");

    // 2. Grayscale & Brightness/Contrast preserve alpha channel
    Canvas fc;
    fc.Create(4, 1, 0x00000000u);
    fc.SetPixelRaw(0, 0, Pixel::MakeBgra(255, 0, 0, 200));   // pure red, alpha 200
    fc.SetPixelRaw(1, 0, Pixel::MakeBgra(0, 255, 0, 255));   // pure green
    fc.SetPixelRaw(2, 0, Pixel::MakeBgra(100, 100, 100, 0)); // transparent
    fc.ConvertToGrayscale();
    uint32_t g0 = fc.GetPixel(0, 0);
    uint32_t g1 = fc.GetPixel(1, 0);
    CHECK(Pixel::R(g0) == Pixel::G(g0) && Pixel::G(g0) == Pixel::B(g0), "Grayscale equalizes R=G=B");
    CHECK(Pixel::A(g0) == 200, "Grayscale preserves partial alpha=200");
    CHECK(Pixel::R(g1) > Pixel::R(g0) + 80, "BT.709 green luminance exceeds red luminance");
    CHECK(Pixel::A(fc.GetPixel(2, 0)) == 0, "Grayscale leaves transparent pixel alpha=0");

    uint8_t beforeBri = Pixel::R(g0);
    fc.AdjustBrightnessContrast(35, 20);
    CHECK(Pixel::R(fc.GetPixel(0, 0)) > beforeBri + 15, "Brightness/Contrast brightens midtone");
    CHECK(Pixel::A(fc.GetPixel(0, 0)) == 200, "Brightness/Contrast preserves alpha");
    CHECK(fc.GetPixel(2, 0) == Pixel::MakeBgra(100, 100, 100, 0), "Brightness/Contrast leaves alpha=0 pixel untouched");

    // 3. Pixelate & BoxBlur
    Canvas pb;
    pb.Create(16, 16, Pixel::MakeBgra(0, 0, 0, 255));
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
            pb.SetPixelRaw(x, y, ((x + y) & 1) ? Pixel::MakeBgra(200, 100, 0, 255) : Pixel::MakeBgra(0, 100, 200, 255));
    pb.PixelateRect(RECT{ 0, 0, 8, 8 }, 8);
    CHECK(pb.GetPixel(0, 0) == pb.GetPixel(7, 7), "Pixelate 8x8 block produces uniform block color");
    CHECK(std::abs(int(Pixel::R(pb.GetPixel(3, 3))) - 100) <= 3, "Pixelate averages block R channel ~100");

    Canvas bl;
    bl.Create(21, 21, 0x00000000u);
    bl.SetPixelRaw(10, 10, Pixel::MakeBgra(255, 255, 255, 255));
    bl.BoxBlurRect(bl.FullRect(), 2);
    CHECK(Pixel::A(bl.GetPixel(10, 10)) > 0 && Pixel::A(bl.GetPixel(10, 10)) < 50, "BoxBlur spreads single opaque pixel smoothly");
    CHECK(Pixel::A(bl.GetPixel(11, 10)) > 0, "BoxBlur reaches neighbor pixel");
    CHECK(Pixel::R(bl.GetPixel(10, 10)) >= 245, "Premultiplied BoxBlur preserves white RGB without dark fringe");

    // 4. Right-click Color-Replacer Eraser
    Canvas cr;
    uint32_t targetRed = Pixel::MakeBgra(220, 30, 30, 255);
    uint32_t replBlue  = Pixel::MakeBgra(30, 90, 240, 255);
    uint32_t keepGreen = Pixel::MakeBgra(20, 200, 60, 255);
    cr.Create(32, 32, targetRed);
    for (int x = 0; x < 32; ++x) cr.SetPixelRaw(x, 16, keepGreen);
    RECT dr = {};
    std::vector<uint32_t> b, a;
    cr.BeginStroke(false);
    cr.DrawColorReplaceSegment(4.0f, 16.0f, 28.0f, 16.0f, 12.0f, true, targetRed, replBlue, 10);
    CHECK(cr.EndStroke(dr, b, a), "DrawColorReplaceSegment produces undo patch");
    CHECK(cr.GetPixel(16, 14) == replBlue, "Color-Replacer replaces matching Color 1 with Color 2");
    CHECK(cr.GetPixel(16, 16) == keepGreen, "Color-Replacer leaves unrelated green pixels untouched");

    // 5. Free-form Lasso Polygon Mask (even-odd scanline fill)
    std::vector<POINT> tri = { { 2, 2 }, { 18, 2 }, { 10, 18 } };
    std::vector<uint8_t> mask;
    Canvas::BuildPolygonMask(0, 0, 20, 20, tri, mask);
    CHECK(mask.size() == 400, "BuildPolygonMask allocates 20x20 mask");
    CHECK(mask[6 * 20 + 10] == 255, "Polygon interior (10,6) is inside mask");
    CHECK(mask[18 * 20 + 2] == 0, "Polygon exterior (2,18) is outside mask");

    // 6. Direct2D Shape Rasterization for Curve & Polygon + DirectWrite System Font Enumeration
    ComPtr<ID2D1Factory1> d2dFactory;
    D2D1_FACTORY_OPTIONS fo = {};
    if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &fo,
                                    reinterpret_cast<void**>(d2dFactory.GetAddressOf())))) {
        Canvas sc;
        sc.Create(64, 64, 0x00000000u);
        ShapePreview cp;
        cp.active = true;
        cp.tool = ToolType::Curve;
        cp.x0 = 6.0f;  cp.y0 = 52.0f;
        cp.x1 = 58.0f; cp.y1 = 52.0f;
        cp.cx1 = 20.0f; cp.cy1 = 6.0f;
        cp.cx2 = 44.0f; cp.cy2 = 6.0f;
        cp.strokeColor = Pixel::MakeBgra(255, 120, 0, 255);
        cp.strokeWidth = 4.0f;
        cp.antiAlias = true;
        CHECK(ImageIO::RasterizeShape(d2dFactory.Get(), sc, cp, dr, b, a), "RasterizeShape Curve succeeds");
        // Cubic Bezier apex at t=0.5: y = 0.125*52 + 0.375*6 + 0.375*6 + 0.125*52 = 17.5
        CHECK(Pixel::A(sc.GetPixel(32, 18)) > 180, "Cubic Curve passes through arch apex ~(32,18)");
        CHECK(Pixel::A(sc.GetPixel(32, 52)) == 0, "Cubic Curve does not draw flat chord at (32,52)");

        sc.Create(64, 64, 0x00000000u);
        ShapePreview pp;
        pp.active = true;
        pp.tool = ToolType::Polygon;
        pp.buildingPolygon = false;
        pp.polyPoints = { { 10.0f, 10.0f }, { 54.0f, 10.0f }, { 54.0f, 54.0f }, { 10.0f, 54.0f } };
        pp.style = ShapeStyle::OutlineAndFill;
        pp.strokeColor = Pixel::MakeBgra(0, 0, 0, 255);
        pp.fillColor = Pixel::MakeBgra(0, 200, 120, 255);
        pp.strokeWidth = 2.0f;
        CHECK(ImageIO::RasterizeShape(d2dFactory.Get(), sc, pp, dr, b, a), "RasterizeShape Polygon succeeds");
        CHECK(sc.GetPixel(32, 32) == Pixel::MakeBgra(0, 200, 120, 255), "Closed Polygon fills interior");
    }

    ComPtr<IDWriteFactory> dw;
    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                      reinterpret_cast<IUnknown**>(dw.GetAddressOf())))) {
        const auto& fonts = ToolState::GetSystemFontFamilies(dw.Get());
        CHECK(fonts.size() >= 10, "GetSystemFontFamilies enumerates installed system fonts");
    }

    // 7. Settings INI round-trip (recentColors, flags, recentFiles)
    std::wstring iniPath = L"bin\\obj_test\\unit_test_settings.ini";
    AppSettings sOut;
    sOut.themeMode = ThemeMode::Dark;
    sOut.pencilAntiAlias = true;
    sOut.eyedropperAutoReturn = false;
    sOut.recentColors = { 0xFF112233u, 0x80AABBCCu };
    sOut.AddRecentFile(L"C:\\test\\sample.png");
    CHECK(sOut.SaveToFile(iniPath), "AppSettings::SaveToFile succeeds");

    AppSettings sIn;
    sIn.LoadFromFile(iniPath);
    CHECK(sIn.themeMode == ThemeMode::Dark, "Settings round-trip themeMode");
    CHECK(sIn.pencilAntiAlias == true, "Settings round-trip pencilAntiAlias");
    CHECK(sIn.eyedropperAutoReturn == false, "Settings round-trip eyedropperAutoReturn");
    CHECK(sIn.recentColors.size() == 2 && sIn.recentColors[0] == 0xFF112233u && sIn.recentColors[1] == 0x80AABBCCu,
          "Settings round-trip recentColors");
    CHECK(sIn.recentFiles.size() == 1 && sIn.recentFiles[0] == L"C:\\test\\sample.png",
          "Settings round-trip recentFiles");
    DeleteFileW(iniPath.c_str());
}

static void TestStage7V13Features() {
    // 1. Filtered system font entries exclude OS icon/symbol fonts
    ComPtr<IDWriteFactory> dw;
    if (SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                      reinterpret_cast<IUnknown**>(dw.GetAddressOf())))) {
        const auto& entries = ToolState::GetSystemFontEntries(dw.Get());
        CHECK(entries.size() >= 10, "GetSystemFontEntries returns installed text fonts");
        bool hasSegoeUi = false;
        bool hasBlockedSymbol = false;
        for (const auto& e : entries) {
            if (_wcsicmp(e.name.c_str(), L"Segoe UI") == 0) {
                hasSegoeUi = true;
                CHECK(e.hasLatinPreview, "Segoe UI has Latin preview");
            }
            if (_wcsicmp(e.name.c_str(), L"Segoe MDL2 Assets") == 0 ||
                _wcsicmp(e.name.c_str(), L"Segoe Fluent Icons") == 0 ||
                _wcsicmp(e.name.c_str(), L"Marlett") == 0 ||
                _wcsicmp(e.name.c_str(), L"Wingdings") == 0 ||
                _wcsicmp(e.name.c_str(), L"Webdings") == 0 ||
                _wcsicmp(e.name.c_str(), L"Symbol") == 0) {
                hasBlockedSymbol = true;
            }
        }
        CHECK(hasSegoeUi, "Filtered font list contains Segoe UI");
        CHECK(!hasBlockedSymbol, "Filtered font list excludes symbol/icon-only fonts");
    }

    // 2. DPI-aware vector tool cursor creation & cleanup
    ComPtr<ID2D1Factory1> d2dFactory;
    D2D1_FACTORY_OPTIONS fo = {};
    if (SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &fo,
                                    reinterpret_cast<void**>(d2dFactory.GetAddressOf())))) {
        ToolCursorManager cm;
        CHECK(cm.Initialize(d2dFactory.Get(), 1.0f), "ToolCursorManager initializes at 100% DPI");
        HCURSOR crossFallback = LoadCursorW(nullptr, IDC_CROSS);
        for (int i = 0; i < static_cast<int>(ToolCursorKind::Count); ++i) {
            HCURSOR hCur = cm.Get(static_cast<ToolCursorKind>(i));
            CHECK(hCur != nullptr, "ToolCursorManager returns non-null cursor handle");
            CHECK(hCur != crossFallback, "ToolCursorManager creates custom vector cursor (not fallback)");
        }
        cm.UpdateDpi(1.5f);
        CHECK(cm.Get(ToolCursorKind::FillBucket) != nullptr, "FillBucket cursor valid after 150% DPI rebuild");
        cm.Destroy();
    }

    // 3. Multi-document TabManager lifecycle
    TabManager tm;
    CHECK(tm.Count() == 0 && !tm.ShouldShowTabBar(), "Empty TabManager hides tab bar");
    CHECK(tm.NextUntitledName() == L"Untitled", "First untitled tab name");
    CHECK(tm.NextUntitledName() == L"Untitled 2", "Second untitled tab name");

    auto t1 = std::make_unique<CanvasTab>();
    t1->filePath = L"C:\\Images\\PhotoOne.png";
    int idx1 = tm.AddTab(std::move(t1));
    CHECK(idx1 == 0 && tm.Count() == 1 && !tm.ShouldShowTabBar(), "Single tab keeps tab bar hidden");

    auto t2 = std::make_unique<CanvasTab>();
    t2->filePath = L"C:\\Images\\PhotoTwo.webp";
    int idx2 = tm.AddTab(std::move(t2));
    CHECK(idx2 == 1 && tm.Count() == 2 && tm.ShouldShowTabBar(), "Two tabs show tab bar");

    CHECK(tm.FindTabByPath(L"c:\\images\\photoone.png") == 0, "FindTabByPath matches case-insensitively");
    CHECK(tm.FindTabByPath(L"C:\\Images\\Missing.png") == -1, "FindTabByPath returns -1 for missing");

    tm.SetActiveIndex(0);
    CHECK(tm.NextIndex() == 1 && tm.PrevIndex() == 1, "NextIndex/PrevIndex wrap on 2 tabs");

    auto t3 = std::make_unique<CanvasTab>();
    t3->untitledName = L"Untitled 3";
    tm.AddTab(std::move(t3));
    tm.SetActiveIndex(2);
    CHECK(tm.NextIndex() == 0 && tm.PrevIndex() == 1, "NextIndex/PrevIndex wrap on 3 tabs");

    int afterRem = tm.RemoveTab(1);
    CHECK(afterRem == 1 && tm.Count() == 2, "RemoveTab adjusts active index downward");
    CHECK(tm.GetActive()->GetDisplayTitle() == L"Untitled 3", "Active tab remains Untitled 3 after removing neighbor");

    tm.RemoveTab(1);
    CHECK(tm.Count() == 1 && !tm.ShouldShowTabBar(), "Closing back to 1 tab auto-hides tab bar");

    // 4. New Options settings INI round-trip, keepRecentHistory guard, and ResetToDefaults
    std::wstring optIniPath = L"bin\\obj_test\\unit_test_options.ini";
    AppSettings optOut;
    optOut.themeMode = ThemeMode::Light;
    optOut.alwaysShowTabBar = true;
    optOut.defaultEraserMode = 1;
    optOut.defaultFillTolerance = 25;
    optOut.undoLimitMb = 256;
    optOut.keepRecentHistory = false;
    optOut.AddRecentFile(L"C:\\should\\not\\be\\added.png");
    CHECK(optOut.recentFiles.empty(), "AddRecentFile respects keepRecentHistory=false");
    CHECK(optOut.SaveToFile(optIniPath), "Options settings SaveToFile succeeds");

    AppSettings optIn;
    CHECK(optIn.LoadFromFile(optIniPath), "Options settings LoadFromFile succeeds");
    CHECK(optIn.alwaysShowTabBar == true, "Options round-trip alwaysShowTabBar");
    CHECK(optIn.defaultEraserMode == 1, "Options round-trip defaultEraserMode");
    CHECK(optIn.defaultFillTolerance == 25, "Options round-trip defaultFillTolerance");
    CHECK(optIn.undoLimitMb == 256, "Options round-trip undoLimitMb");
    CHECK(optIn.keepRecentHistory == false, "Options round-trip keepRecentHistory");
    DeleteFileW(optIniPath.c_str());

    optIn.ResetToDefaults();
    CHECK(optIn.themeMode == ThemeMode::System && !optIn.alwaysShowTabBar &&
          optIn.defaultEraserMode == 0 && optIn.defaultFillTolerance == 12 &&
          optIn.undoLimitMb == 128 && optIn.keepRecentHistory,
          "AppSettings::ResetToDefaults restores defaults");

    // 5. HistoryManager::SetMaxBytes live budget trimming
    HistoryManager hm(128ull * 1024 * 1024);
    constexpr uint32_t hw = 1024, hh = 512; // 2 MB per snapshot, 4 MB per PushFull entry
    for (int i = 0; i < 6; ++i) {
        std::vector<uint32_t> bef(hw * hh, static_cast<uint32_t>(i));
        std::vector<uint32_t> aft(hw * hh, static_cast<uint32_t>(i + 1));
        hm.PushFull(hw, hh, std::move(bef), hw, hh, std::move(aft));
    }
    size_t beforeTrim = hm.TotalMemoryBytes();
    CHECK(beforeTrim > 20ull * 1024 * 1024, "HistoryManager accumulates >20MB before cap tightening");
    hm.SetMaxBytes(16ull * 1024 * 1024);
    CHECK(hm.GetMaxBytes() == 16ull * 1024 * 1024, "HistoryManager::GetMaxBytes reports tightened limit");
    CHECK(hm.TotalMemoryBytes() <= 16ull * 1024 * 1024, "HistoryManager::SetMaxBytes trims immediately");
}

static void TestWicComShutdownLifecycle() {
    // Regression test: releasing static g_wicFactory before CoUninitialize avoids
    // 0xC0000005 access violation when windowscodecs.dll is unloaded on exit.
    CHECK(ImageIO::EnsureWicInitialized(), "WIC initializes before shutdown test");
    CHECK(ImageIO::GetWicFactory() != nullptr, "GetWicFactory returns live pointer");
    ImageIO::ShutdownWic();
    CoUninitialize();

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    CHECK(SUCCEEDED(hr), "CoInitializeEx succeeds after clean ShutdownWic + CoUninitialize");
    if (SUCCEEDED(hr)) {
        CHECK(ImageIO::EnsureWicInitialized(), "WIC re-initializes cleanly after COM restart");
        std::vector<uint32_t> px(4, Pixel::MakeBgra(12, 34, 56, 255));
        std::vector<uint8_t> png;
        LoadedImage decoded;
        CHECK(ImageIO::EncodeToMemory(px, 2, 2, ExportFormat::Png, 100, ExportMatte::KeepAlpha, png),
              "PNG encode succeeds after WIC re-init");
        CHECK(ImageIO::DecodeFromMemory(png.data(), png.size(), decoded) && decoded.width == 2 && decoded.height == 2,
              "PNG decode succeeds after WIC re-init");
        ImageIO::ShutdownWic();
    }
}

int main() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) {
        std::printf("[FAIL] CoInitializeEx failed\n");
        std::fflush(stdout);
        return 1;
    }

    TestPixelAndAlpha();
    TestCanvasDrawingAndEraser();
    TestHistoryAndTransforms();
    TestImageIOAndWebP();
    TestStage2Upgrades();
    TestStage5Upgrades();
    TestStage6V12Features();
    TestStage7V13Features();
    TestWicComShutdownLifecycle();

    ImageIO::ShutdownWic();
    CoUninitialize();

    if (g_failures == 0) {
        std::printf("\nALL UNIT TESTS PASSED!\n");
        std::fflush(stdout);
        return 0;
    }
    std::printf("\nUNIT TESTS FAILED: %d failure(s)\n", g_failures);
    std::fflush(stdout);
    return 1;
}
