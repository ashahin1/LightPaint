#pragma once

#include "pch.hpp"

// Straight BGRA8 pixel helpers (little-endian uint32_t: 0xAARRGGBB -> bytes [B, G, R, A])
namespace Pixel {
    inline constexpr uint32_t MakeBgra(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
        return (static_cast<uint32_t>(a) << 24) |
               (static_cast<uint32_t>(r) << 16) |
               (static_cast<uint32_t>(g) << 8)  |
               static_cast<uint32_t>(b);
    }

    inline constexpr uint8_t B(uint32_t c) { return static_cast<uint8_t>(c & 0xFFu); }
    inline constexpr uint8_t G(uint32_t c) { return static_cast<uint8_t>((c >> 8) & 0xFFu); }
    inline constexpr uint8_t R(uint32_t c) { return static_cast<uint8_t>((c >> 16) & 0xFFu); }
    inline constexpr uint8_t A(uint32_t c) { return static_cast<uint8_t>((c >> 24) & 0xFFu); }

    inline uint32_t WithAlpha(uint32_t c, uint8_t a) {
        return (c & 0x00FFFFFFu) | (static_cast<uint32_t>(a) << 24);
    }

    inline bool SameRgb(uint32_t a, uint32_t b) {
        return (a & 0x00FFFFFFu) == (b & 0x00FFFFFFu);
    }

    // Porter-Duff SrcOver in straight alpha space
    inline uint32_t BlendSrcOver(uint32_t dst, uint32_t src) {
        uint32_t sa = A(src);
        if (sa == 0) return dst;
        if (sa == 255) return src;
        uint32_t da = A(dst);
        if (da == 0) return src;

        float saf = sa / 255.0f;
        float daf = da / 255.0f;
        float outAf = saf + daf * (1.0f - saf);
        if (outAf <= 0.0f) return 0u;

        float invOut = 1.0f / outAf;
        float sr = R(src) * saf;
        float sg = G(src) * saf;
        float sb = B(src) * saf;
        float dr = R(dst) * daf * (1.0f - saf);
        float dg = G(dst) * daf * (1.0f - saf);
        float db = B(dst) * daf * (1.0f - saf);

        uint8_t outA = static_cast<uint8_t>(std::clamp(outAf * 255.0f + 0.5f, 0.0f, 255.0f));
        uint8_t outR = static_cast<uint8_t>(std::clamp((sr + dr) * invOut + 0.5f, 0.0f, 255.0f));
        uint8_t outG = static_cast<uint8_t>(std::clamp((sg + dg) * invOut + 0.5f, 0.0f, 255.0f));
        uint8_t outB = static_cast<uint8_t>(std::clamp((sb + db) * invOut + 0.5f, 0.0f, 255.0f));
        return MakeBgra(outR, outG, outB, outA);
    }

    inline uint32_t ToPremultiplied(uint32_t c) {
        uint32_t a = A(c);
        if (a == 255) return c;
        if (a == 0) return 0u;
        uint32_t r = (R(c) * a + 127u) / 255u;
        uint32_t g = (G(c) * a + 127u) / 255u;
        uint32_t b = (B(c) * a + 127u) / 255u;
        return (a << 24) | (r << 16) | (g << 8) | b;
    }

    inline uint32_t FromPremultiplied(uint32_t c) {
        uint32_t a = A(c);
        if (a == 255 || a == 0) return a == 0 ? 0u : c;
        uint32_t r = std::min(255u, (R(c) * 255u + a / 2u) / a);
        uint32_t g = std::min(255u, (G(c) * 255u + a / 2u) / a);
        uint32_t b = std::min(255u, (B(c) * 255u + a / 2u) / a);
        return (a << 24) | (r << 16) | (g << 8) | b;
    }

    inline uint32_t FlattenOver(uint32_t src, uint32_t matteRgb) {
        return BlendSrcOver(WithAlpha(matteRgb, 255), src);
    }
}

class Canvas {
public:
    Canvas();

    bool Create(uint32_t width, uint32_t height, uint32_t fillBgra);
    bool SetPixels(uint32_t width, uint32_t height, const std::vector<uint32_t>& straightBgra);

    uint32_t GetWidth() const { return m_width; }
    uint32_t GetHeight() const { return m_height; }
    bool IsEmpty() const { return m_width == 0 || m_height == 0 || m_pixels.empty(); }

    const std::vector<uint32_t>& GetPixels() const { return m_pixels; }
    std::vector<uint32_t>& GetPixelsMutable() { return m_pixels; }

    uint32_t GetPixel(int x, int y) const;
    void SetPixelRaw(int x, int y, uint32_t bgra);
    void BlendPixel(int x, int y, uint32_t bgra);
    uint32_t SamplePixel(int x, int y) const;

    // Dirty rect tracking for incremental GPU uploads
    bool IsDirty() const { return m_gpuDirty; }
    bool ConsumeDirtyRect(RECT& outRect);
    void MarkDirty(int left, int top, int right, int bottom);
    void MarkAllDirty();
    bool NeedsFullUpload() const { return m_needsFullUpload; }
    void ClearFullUploadFlag() { m_needsFullUpload = false; }

    // Region copy/patch helpers (used by History and Selection)
    void CopyRegion(const RECT& rc, std::vector<uint32_t>& out) const;
    void WriteRegionRaw(const RECT& rc, const std::vector<uint32_t>& src);
    void CompositeRegion(int dstX, int dstY, int srcW, int srcH, const std::vector<uint32_t>& src,
                         bool useTransparentKey = false, uint32_t keyColor = 0);
    void ClearRegion(const RECT& rc, uint32_t fillBgra);

    // Drawing primitives
    void DrawPencilSegment(int x0, int y0, int x1, int y1, uint32_t color, int sizePx);

    // Continuous brush/eraser stroke with max-alpha accumulation (prevents double-alpha darkening)
    void BeginStroke(bool isEraserToTransparent);
    void DrawBrushSegment(float x0, float y0, float x1, float y1, uint32_t color,
                          float diameter, float hardness, float opacity);
    void DrawEraserSegment(float x0, float y0, float x1, float y1,
                           float diameter, bool round, bool eraseToTransparent, uint32_t bgColor);
    void DrawPencilCurve(float ax, float ay, float cx, float cy, float bx, float by, uint32_t color, int sizePx);
    void DrawBrushCurve(float ax, float ay, float cx, float cy, float bx, float by,
                        uint32_t color, float diameter, float hardness, float opacity);
    void DrawEraserCurve(float ax, float ay, float cx, float cy, float bx, float by,
                         float diameter, bool round, bool eraseToTransparent, uint32_t bgColor);
    void DrawColorReplaceSegment(float x0, float y0, float x1, float y1,
                                 float diameter, bool round, uint32_t targetColor, uint32_t replaceColor, int tolerancePercent);
    void DrawColorReplaceCurve(float ax, float ay, float cx, float cy, float bx, float by,
                               float diameter, bool round, uint32_t targetColor, uint32_t replaceColor, int tolerancePercent);
    bool EndStroke(RECT& outDirtyRect, std::vector<uint32_t>& outBefore, std::vector<uint32_t>& outAfter);
    bool IsStrokeActive() const { return m_strokeActive; }

    // Flood fill (iterative scanline, alpha-aware)
    bool FloodFill(int startX, int startY, uint32_t fillColor, int tolerancePercent,
                   RECT& outDirtyRect, std::vector<uint32_t>& outBefore, std::vector<uint32_t>& outAfter);

    // Composite an arbitrary premultiplied BGRA bitmap patch onto the canvas (e.g., from WIC/D2D)
    void CompositePremultipliedPatch(int dstX, int dstY, int srcW, int srcH, const uint32_t* pbgra);

    // Geometry / Image operations
    bool ResizeCanvas(uint32_t newW, uint32_t newH, uint32_t fillBgra);
    bool ResizeCanvasAnchored(uint32_t newW, uint32_t newH, int offsetX, int offsetY, uint32_t fillBgra);
    bool ResizeImage(uint32_t newW, uint32_t newH, bool bicubic);
    bool Crop(const RECT& rc);
    void Rotate90CW();
    void Rotate90CCW();
    void Rotate180();
    void FlipHorizontal();
    void FlipVertical();
    void InvertColors();
    bool TrimTransparent();
    void ConvertToGrayscale();
    void AdjustBrightnessContrast(int brightness, int contrast);
    void PixelateRect(const RECT& rc, int blockSize = 10);
    void BoxBlurRect(const RECT& rc, int radius = 5);

    // Standalone pixel-buffer transforms (used for floating selections & lasso masks)
    static void FlipBufferHorizontal(std::vector<uint32_t>& buf, int w, int h);
    static void FlipBufferVertical(std::vector<uint32_t>& buf, int w, int h);
    static void RotateBuffer90CW(std::vector<uint32_t>& buf, int& w, int& h);
    static void RotateBuffer90CCW(std::vector<uint32_t>& buf, int& w, int& h);
    static void GrayscaleBuffer(std::vector<uint32_t>& buf);
    static void BrightnessContrastBuffer(std::vector<uint32_t>& buf, int brightness, int contrast);
    static void PixelateBuffer(std::vector<uint32_t>& buf, int w, int h, int blockSize = 10);
    static void BlurBuffer(std::vector<uint32_t>& buf, int w, int h, int radius = 5);
    static void BuildPolygonMask(int boxX, int boxY, int boxW, int boxH,
                                 const std::vector<POINT>& poly, std::vector<uint8_t>& outMask);

    // Utility: fill a premultiplied buffer for GPU upload
    void ExtractPremultipliedRect(const RECT& rc, std::vector<uint32_t>& out) const;
    RECT FullRect() const;

private:
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    std::vector<uint32_t> m_pixels;

    bool m_gpuDirty = false;
    bool m_needsFullUpload = true;
    RECT m_dirtyRect = { 0, 0, 0, 0 };

    // Active continuous stroke state
    bool m_strokeActive = false;
    bool m_strokeIsEraserTrans = false;
    RECT m_strokeBounds = { 0, 0, 0, 0 };
    std::vector<uint32_t> m_strokeSnapshot;
    std::vector<uint8_t> m_strokeCoverage;

    void ExpandStrokeBounds(int left, int top, int right, int bottom);
    void ResetStrokeScratch();
    RECT ClampRect(const RECT& rc) const;
};
