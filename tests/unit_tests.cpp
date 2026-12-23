#include "pch.hpp"
#include "canvas.hpp"
#include "history.hpp"
#include "image_io.hpp"
#include "tools.hpp"

#include <cstdio>
#include <cstdlib>

static int g_failures = 0;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        std::printf("[FAIL] %s (line %d)\n", msg, __LINE__); \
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
    const wchar_t* webpPath = L"c:\\AntiGravity_Projects\\LightPhotoViewer\\samples\\04_modern.webp";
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

int main() {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) {
        std::printf("[FAIL] CoInitializeEx failed\n");
        return 1;
    }

    TestPixelAndAlpha();
    TestCanvasDrawingAndEraser();
    TestHistoryAndTransforms();
    TestImageIOAndWebP();

    CoUninitialize();

    if (g_failures == 0) {
        std::printf("\nALL UNIT TESTS PASSED!\n");
        return 0;
    }
    std::printf("\nUNIT TESTS FAILED: %d failure(s)\n", g_failures);
    return 1;
}
