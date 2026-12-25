#include "canvas.hpp"

Canvas::Canvas() = default;

void Canvas::ResetStrokeScratch() {
    m_strokeActive = false;
    m_strokeBounds = { 0, 0, 0, 0 };
    m_strokeSnapshot.clear();
    m_strokeCoverage.clear();
}

bool Canvas::Create(uint32_t width, uint32_t height, uint32_t fillBgra) {
    if (width == 0 || height == 0 || width > 16384 || height > 16384) return false;
    bool dimsChanged = (width != m_width || height != m_height);
    m_width = width;
    m_height = height;
    m_pixels.assign(static_cast<size_t>(width) * height, fillBgra);
    if (dimsChanged) ResetStrokeScratch();
    else m_strokeActive = false;
    m_needsFullUpload = true;
    MarkAllDirty();
    return true;
}

bool Canvas::SetPixels(uint32_t width, uint32_t height, const std::vector<uint32_t>& straightBgra) {
    if (width == 0 || height == 0 || straightBgra.size() != static_cast<size_t>(width) * height) return false;
    bool dimsChanged = (width != m_width || height != m_height);
    m_width = width;
    m_height = height;
    m_pixels = straightBgra;
    if (dimsChanged) ResetStrokeScratch();
    else m_strokeActive = false;
    m_needsFullUpload = true;
    MarkAllDirty();
    return true;
}

RECT Canvas::FullRect() const {
    return RECT{ 0, 0, static_cast<LONG>(m_width), static_cast<LONG>(m_height) };
}

RECT Canvas::ClampRect(const RECT& rc) const {
    RECT out;
    out.left   = std::clamp(rc.left,   0L, static_cast<LONG>(m_width));
    out.top    = std::clamp(rc.top,    0L, static_cast<LONG>(m_height));
    out.right  = std::clamp(rc.right,  0L, static_cast<LONG>(m_width));
    out.bottom = std::clamp(rc.bottom, 0L, static_cast<LONG>(m_height));
    if (out.right < out.left) out.right = out.left;
    if (out.bottom < out.top) out.bottom = out.top;
    return out;
}

uint32_t Canvas::GetPixel(int x, int y) const {
    if (x < 0 || y < 0 || x >= static_cast<int>(m_width) || y >= static_cast<int>(m_height)) return 0u;
    return m_pixels[static_cast<size_t>(y) * m_width + x];
}

void Canvas::SetPixelRaw(int x, int y, uint32_t bgra) {
    if (x < 0 || y < 0 || x >= static_cast<int>(m_width) || y >= static_cast<int>(m_height)) return;
    m_pixels[static_cast<size_t>(y) * m_width + x] = bgra;
    MarkDirty(x, y, x + 1, y + 1);
}

void Canvas::BlendPixel(int x, int y, uint32_t bgra) {
    if (x < 0 || y < 0 || x >= static_cast<int>(m_width) || y >= static_cast<int>(m_height)) return;
    size_t idx = static_cast<size_t>(y) * m_width + x;
    m_pixels[idx] = Pixel::BlendSrcOver(m_pixels[idx], bgra);
    MarkDirty(x, y, x + 1, y + 1);
}

uint32_t Canvas::SamplePixel(int x, int y) const {
    return GetPixel(x, y);
}

void Canvas::MarkDirty(int left, int top, int right, int bottom) {
    RECT clamped = ClampRect(RECT{ left, top, right, bottom });
    if (clamped.left >= clamped.right || clamped.top >= clamped.bottom) return;

    if (!m_gpuDirty) {
        m_dirtyRect = clamped;
        m_gpuDirty = true;
    } else {
        m_dirtyRect.left   = std::min(m_dirtyRect.left, clamped.left);
        m_dirtyRect.top    = std::min(m_dirtyRect.top, clamped.top);
        m_dirtyRect.right  = std::max(m_dirtyRect.right, clamped.right);
        m_dirtyRect.bottom = std::max(m_dirtyRect.bottom, clamped.bottom);
    }
}

void Canvas::MarkAllDirty() {
    m_dirtyRect = FullRect();
    m_gpuDirty = !IsEmpty();
}

bool Canvas::ConsumeDirtyRect(RECT& outRect) {
    if (!m_gpuDirty) return false;
    outRect = ClampRect(m_dirtyRect);
    m_gpuDirty = false;
    m_dirtyRect = { 0, 0, 0, 0 };
    return outRect.left < outRect.right && outRect.top < outRect.bottom;
}

void Canvas::CopyRegion(const RECT& rc, std::vector<uint32_t>& out) const {
    RECT c = ClampRect(rc);
    int w = c.right - c.left;
    int h = c.bottom - c.top;
    if (w <= 0 || h <= 0) { out.clear(); return; }
    out.resize(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        const uint32_t* srcRow = m_pixels.data() + static_cast<size_t>(c.top + y) * m_width + c.left;
        std::memcpy(out.data() + static_cast<size_t>(y) * w, srcRow, static_cast<size_t>(w) * sizeof(uint32_t));
    }
}

void Canvas::WriteRegionRaw(const RECT& rc, const std::vector<uint32_t>& src) {
    RECT c = ClampRect(rc);
    int w = c.right - c.left;
    int h = c.bottom - c.top;
    if (w <= 0 || h <= 0 || src.size() != static_cast<size_t>(w) * h) return;
    for (int y = 0; y < h; ++y) {
        uint32_t* dstRow = m_pixels.data() + static_cast<size_t>(c.top + y) * m_width + c.left;
        std::memcpy(dstRow, src.data() + static_cast<size_t>(y) * w, static_cast<size_t>(w) * sizeof(uint32_t));
    }
    MarkDirty(c.left, c.top, c.right, c.bottom);
}

void Canvas::CompositeRegion(int dstX, int dstY, int srcW, int srcH, const std::vector<uint32_t>& src,
                             bool useTransparentKey, uint32_t keyColor) {
    if (srcW <= 0 || srcH <= 0 || src.size() != static_cast<size_t>(srcW) * srcH) return;
    int x0 = std::max(0, dstX);
    int y0 = std::max(0, dstY);
    int x1 = std::min(static_cast<int>(m_width), dstX + srcW);
    int y1 = std::min(static_cast<int>(m_height), dstY + srcH);
    if (x0 >= x1 || y0 >= y1) return;

    for (int y = y0; y < y1; ++y) {
        size_t dstRow = static_cast<size_t>(y) * m_width;
        size_t srcRow = static_cast<size_t>(y - dstY) * srcW;
        for (int x = x0; x < x1; ++x) {
            uint32_t sp = src[srcRow + (x - dstX)];
            if (useTransparentKey && Pixel::SameRgb(sp, keyColor) && Pixel::A(sp) > 0) continue;
            m_pixels[dstRow + x] = Pixel::BlendSrcOver(m_pixels[dstRow + x], sp);
        }
    }
    MarkDirty(x0, y0, x1, y1);
}

void Canvas::ClearRegion(const RECT& rc, uint32_t fillBgra) {
    RECT c = ClampRect(rc);
    int w = c.right - c.left;
    if (w <= 0 || c.top >= c.bottom) return;
    for (int y = c.top; y < c.bottom; ++y) {
        uint32_t* row = m_pixels.data() + static_cast<size_t>(y) * m_width + c.left;
        std::fill_n(row, w, fillBgra);
    }
    MarkDirty(c.left, c.top, c.right, c.bottom);
}

void Canvas::ExpandStrokeBounds(int left, int top, int right, int bottom) {
    RECT c = ClampRect(RECT{ left, top, right, bottom });
    if (c.left >= c.right || c.top >= c.bottom) return;
    if (m_strokeBounds.left >= m_strokeBounds.right) {
        m_strokeBounds = c;
    } else {
        m_strokeBounds.left   = std::min(m_strokeBounds.left, c.left);
        m_strokeBounds.top    = std::min(m_strokeBounds.top, c.top);
        m_strokeBounds.right  = std::max(m_strokeBounds.right, c.right);
        m_strokeBounds.bottom = std::max(m_strokeBounds.bottom, c.bottom);
    }
}

void Canvas::BeginStroke(bool isEraserToTransparent) {
    if (IsEmpty()) return;
    m_strokeActive = true;
    m_strokeIsEraserTrans = isEraserToTransparent;
    m_strokeBounds = { 0, 0, 0, 0 };
    const size_t total = static_cast<size_t>(m_width) * m_height;
    if (m_strokeSnapshot.size() != total) {
        m_strokeSnapshot.resize(total);
    }
    std::memcpy(m_strokeSnapshot.data(), m_pixels.data(), total * sizeof(uint32_t));
    if (m_strokeCoverage.size() != total) {
        m_strokeCoverage.assign(total, 0);
    }
}

bool Canvas::EndStroke(RECT& outDirtyRect, std::vector<uint32_t>& outBefore, std::vector<uint32_t>& outAfter) {
    if (!m_strokeActive) return false;
    m_strokeActive = false;

    RECT b = ClampRect(m_strokeBounds);
    int w = b.right - b.left;
    int h = b.bottom - b.top;
    if (w <= 0 || h <= 0) {
        return false;
    }

    outDirtyRect = b;
    outBefore.resize(static_cast<size_t>(w) * h);
    outAfter.resize(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        size_t off = static_cast<size_t>(b.top + y) * m_width + b.left;
        std::memcpy(outBefore.data() + static_cast<size_t>(y) * w, m_strokeSnapshot.data() + off, static_cast<size_t>(w) * sizeof(uint32_t));
        std::memcpy(outAfter.data() + static_cast<size_t>(y) * w, m_pixels.data() + off, static_cast<size_t>(w) * sizeof(uint32_t));
        // Clear only the dirty rect of coverage so the scratch buffer is cleanly reused next stroke
        std::memset(m_strokeCoverage.data() + off, 0, static_cast<size_t>(w));
    }

    return true;
}

void Canvas::DrawPencilSegment(int x0, int y0, int x1, int y1, uint32_t color, int sizePx) {
    if (IsEmpty()) return;
    sizePx = std::clamp(sizePx, 1, 16);
    int halfLo = (sizePx - 1) / 2;
    int halfHi = sizePx - 1 - halfLo;

    auto stamp = [&](int px, int py) {
        int l = px - halfLo;
        int t = py - halfLo;
        int r = px + halfHi + 1;
        int b = py + halfHi + 1;
        RECT c = ClampRect(RECT{ l, t, r, b });
        if (c.left >= c.right || c.top >= c.bottom) return;

        for (int y = c.top; y < c.bottom; ++y) {
            size_t rowOff = static_cast<size_t>(y) * m_width;
            for (int x = c.left; x < c.right; ++x) {
                if (m_strokeActive) {
                    if (m_strokeCoverage[rowOff + x] == 0) {
                        m_strokeCoverage[rowOff + x] = 255;
                        m_pixels[rowOff + x] = Pixel::BlendSrcOver(m_strokeSnapshot[rowOff + x], color);
                    }
                } else {
                    m_pixels[rowOff + x] = Pixel::BlendSrcOver(m_pixels[rowOff + x], color);
                }
            }
        }
        if (m_strokeActive) ExpandStrokeBounds(c.left, c.top, c.right, c.bottom);
        MarkDirty(c.left, c.top, c.right, c.bottom);
    };

    int dx = std::abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;

    while (true) {
        stamp(x0, y0);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static float DistPointToSegment(float px, float py, float x0, float y0, float x1, float y1) {
    float vx = x1 - x0;
    float vy = y1 - y0;
    float lenSq = vx * vx + vy * vy;
    if (lenSq <= 1e-6f) {
        float dx = px - x0;
        float dy = py - y0;
        return std::sqrt(dx * dx + dy * dy);
    }
    float t = ((px - x0) * vx + (py - y0) * vy) / lenSq;
    t = std::clamp(t, 0.0f, 1.0f);
    float cx = x0 + t * vx;
    float cy = y0 + t * vy;
    float dx = px - cx;
    float dy = py - cy;
    return std::sqrt(dx * dx + dy * dy);
}

void Canvas::DrawBrushSegment(float x0, float y0, float x1, float y1, uint32_t color,
                              float diameter, float hardness, float opacity) {
    if (IsEmpty()) return;
    diameter = std::clamp(diameter, 1.0f, 160.0f);
    hardness = std::clamp(hardness, 0.0f, 1.0f);
    opacity  = std::clamp(opacity, 0.0f, 1.0f);
    if (opacity <= 0.0f) return;

    float radius = diameter * 0.5f;
    float outerR = radius + 0.5f;
    float aaInnerR = std::max(0.0f, radius - 0.5f);
    float innerR = std::min(radius * hardness, aaInnerR);
    float feather = std::max(outerR - innerR, 1.0f);
    float pad = outerR + 1.0f;

    int l = static_cast<int>(std::floor(std::min(x0, x1) - pad));
    int t = static_cast<int>(std::floor(std::min(y0, y1) - pad));
    int r = static_cast<int>(std::ceil(std::max(x0, x1) + pad));
    int b = static_cast<int>(std::ceil(std::max(y0, y1) + pad));
    RECT c = ClampRect(RECT{ l, t, r, b });
    if (c.left >= c.right || c.top >= c.bottom) return;

    float srcBaseA = (Pixel::A(color) / 255.0f) * opacity;

    for (int y = c.top; y < c.bottom; ++y) {
        size_t rowOff = static_cast<size_t>(y) * m_width;
        float py = static_cast<float>(y) + 0.5f;
        for (int x = c.left; x < c.right; ++x) {
            float px = static_cast<float>(x) + 0.5f;
            float d = DistPointToSegment(px, py, x0, y0, x1, y1);
            if (d >= outerR) continue;

            float cov = 1.0f;
            if (d > innerR) {
                cov = std::clamp((outerR - d) / feather, 0.0f, 1.0f);
                // Smoothstep for pleasing soft falloff
                if (hardness < 0.99f) cov = cov * cov * (3.0f - 2.0f * cov);
            }
            if (cov <= 0.001f) continue;

            uint8_t covByte = static_cast<uint8_t>(std::clamp(cov * 255.0f + 0.5f, 0.0f, 255.0f));
            if (m_strokeActive) {
                uint8_t prevCov = m_strokeCoverage[rowOff + x];
                if (covByte <= prevCov) continue;
                m_strokeCoverage[rowOff + x] = covByte;
                uint8_t finalA = static_cast<uint8_t>(std::clamp(srcBaseA * (covByte / 255.0f) * 255.0f + 0.5f, 0.0f, 255.0f));
                uint32_t src = Pixel::WithAlpha(color, finalA);
                m_pixels[rowOff + x] = Pixel::BlendSrcOver(m_strokeSnapshot[rowOff + x], src);
            } else {
                uint8_t finalA = static_cast<uint8_t>(std::clamp(srcBaseA * cov * 255.0f + 0.5f, 0.0f, 255.0f));
                m_pixels[rowOff + x] = Pixel::BlendSrcOver(m_pixels[rowOff + x], Pixel::WithAlpha(color, finalA));
            }
        }
    }

    if (m_strokeActive) ExpandStrokeBounds(c.left, c.top, c.right, c.bottom);
    MarkDirty(c.left, c.top, c.right, c.bottom);
}

void Canvas::DrawEraserSegment(float x0, float y0, float x1, float y1,
                               float diameter, bool round, bool eraseToTransparent, uint32_t bgColor) {
    if (IsEmpty()) return;
    if (!eraseToTransparent && round) {
        DrawBrushSegment(x0, y0, x1, y1, Pixel::WithAlpha(bgColor, 255), diameter, 1.0f, 1.0f);
        return;
    }

    diameter = std::clamp(diameter, 1.0f, 160.0f);
    float radius = diameter * 0.5f;
    float pad = radius + 1.5f;
    int l = static_cast<int>(std::floor(std::min(x0, x1) - pad));
    int t = static_cast<int>(std::floor(std::min(y0, y1) - pad));
    int r = static_cast<int>(std::ceil(std::max(x0, x1) + pad));
    int b = static_cast<int>(std::ceil(std::max(y0, y1) + pad));
    RECT c = ClampRect(RECT{ l, t, r, b });
    if (c.left >= c.right || c.top >= c.bottom) return;

    if (round) {
        for (int y = c.top; y < c.bottom; ++y) {
            size_t rowOff = static_cast<size_t>(y) * m_width;
            float py = static_cast<float>(y) + 0.5f;
            for (int x = c.left; x < c.right; ++x) {
                float px = static_cast<float>(x) + 0.5f;
                float d = DistPointToSegment(px, py, x0, y0, x1, y1);
                if (d > radius + 0.5f) continue;
                float cov = std::clamp(radius + 0.5f - d, 0.0f, 1.0f);
                uint8_t covByte = static_cast<uint8_t>(cov * 255.0f + 0.5f);
                if (m_strokeActive) {
                    if (covByte <= m_strokeCoverage[rowOff + x]) continue;
                    m_strokeCoverage[rowOff + x] = covByte;
                    uint32_t orig = m_strokeSnapshot[rowOff + x];
                    uint8_t newA = static_cast<uint8_t>(Pixel::A(orig) * (1.0f - covByte / 255.0f) + 0.5f);
                    m_pixels[rowOff + x] = (newA == 0) ? 0u : Pixel::WithAlpha(orig, newA);
                } else {
                    uint32_t orig = m_pixels[rowOff + x];
                    uint8_t newA = static_cast<uint8_t>(Pixel::A(orig) * (1.0f - cov) + 0.5f);
                    m_pixels[rowOff + x] = (newA == 0) ? 0u : Pixel::WithAlpha(orig, newA);
                }
            }
        }
    } else {
        uint32_t fill = eraseToTransparent ? 0u : Pixel::WithAlpha(bgColor, 255);
        int sizePx = std::clamp(static_cast<int>(std::lround(diameter)), 1, 160);
        int halfLo = (sizePx - 1) / 2;
        int halfHi = sizePx - 1 - halfLo;
        int ix0 = static_cast<int>(std::lround(x0));
        int iy0 = static_cast<int>(std::lround(y0));
        int ix1 = static_cast<int>(std::lround(x1));
        int iy1 = static_cast<int>(std::lround(y1));
        int dx = std::abs(ix1 - ix0), sx = (ix0 < ix1) ? 1 : -1;
        int dy = -std::abs(iy1 - iy0), sy = (iy0 < iy1) ? 1 : -1;
        int err = dx + dy;
        while (true) {
            RECT sq = ClampRect(RECT{ ix0 - halfLo, iy0 - halfLo, ix0 + halfHi + 1, iy0 + halfHi + 1 });
            for (int y = sq.top; y < sq.bottom; ++y) {
                size_t rowOff = static_cast<size_t>(y) * m_width;
                for (int x = sq.left; x < sq.right; ++x) {
                    m_pixels[rowOff + x] = fill;
                    if (m_strokeActive) m_strokeCoverage[rowOff + x] = 255;
                }
            }
            if (ix0 == ix1 && iy0 == iy1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; ix0 += sx; }
            if (e2 <= dx) { err += dx; iy0 += sy; }
        }
    }

    if (m_strokeActive) ExpandStrokeBounds(c.left, c.top, c.right, c.bottom);
    MarkDirty(c.left, c.top, c.right, c.bottom);
}

static int ComputeCurveSteps(float ax, float ay, float cx, float cy, float bx, float by, float stepPx) {
    float len1 = std::hypot(cx - ax, cy - ay);
    float len2 = std::hypot(bx - cx, by - cy);
    float total = len1 + len2;
    return std::clamp(static_cast<int>(std::ceil(total / std::max(1.0f, stepPx))), 1, 64);
}

void Canvas::DrawPencilCurve(float ax, float ay, float cx, float cy, float bx, float by, uint32_t color, int sizePx) {
    int steps = ComputeCurveSteps(ax, ay, cx, cy, bx, by, 2.0f);
    float px = ax, py = ay;
    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        float u = 1.0f - t;
        float nx = u * u * ax + 2.0f * u * t * cx + t * t * bx;
        float ny = u * u * ay + 2.0f * u * t * cy + t * t * by;
        DrawPencilSegment(static_cast<int>(std::floor(px)), static_cast<int>(std::floor(py)),
                          static_cast<int>(std::floor(nx)), static_cast<int>(std::floor(ny)), color, sizePx);
        px = nx;
        py = ny;
    }
}

void Canvas::DrawBrushCurve(float ax, float ay, float cx, float cy, float bx, float by,
                            uint32_t color, float diameter, float hardness, float opacity) {
    int steps = ComputeCurveSteps(ax, ay, cx, cy, bx, by, std::clamp(diameter * 0.25f, 2.0f, 5.0f));
    float px = ax, py = ay;
    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        float u = 1.0f - t;
        float nx = u * u * ax + 2.0f * u * t * cx + t * t * bx;
        float ny = u * u * ay + 2.0f * u * t * cy + t * t * by;
        DrawBrushSegment(px, py, nx, ny, color, diameter, hardness, opacity);
        px = nx;
        py = ny;
    }
}

void Canvas::DrawEraserCurve(float ax, float ay, float cx, float cy, float bx, float by,
                             float diameter, bool round, bool eraseToTransparent, uint32_t bgColor) {
    int steps = ComputeCurveSteps(ax, ay, cx, cy, bx, by, std::clamp(diameter * 0.25f, 2.0f, 5.0f));
    float px = ax, py = ay;
    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        float u = 1.0f - t;
        float nx = u * u * ax + 2.0f * u * t * cx + t * t * bx;
        float ny = u * u * ay + 2.0f * u * t * cy + t * t * by;
        DrawEraserSegment(px, py, nx, ny, diameter, round, eraseToTransparent, bgColor);
        px = nx;
        py = ny;
    }
}

static bool ColorWithinTolerance(uint32_t a, uint32_t b, int maxDiffSq) {
    if (Pixel::A(a) == 0 && Pixel::A(b) == 0) return true;
    int da = static_cast<int>(Pixel::A(a)) - static_cast<int>(Pixel::A(b));
    int dr = static_cast<int>(Pixel::R(a)) - static_cast<int>(Pixel::R(b));
    int dg = static_cast<int>(Pixel::G(a)) - static_cast<int>(Pixel::G(b));
    int db = static_cast<int>(Pixel::B(a)) - static_cast<int>(Pixel::B(b));
    // Max possible distance squared is 4 * 255 * 255 = 260100
    int distSq = da * da + dr * dr + dg * dg + db * db;
    return distSq <= maxDiffSq;
}

static uint32_t LerpStraightBgra(uint32_t a, uint32_t b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    if (t <= 0.0f) return a;
    if (t >= 1.0f) return b;
    float u = 1.0f - t;
    float aa = (Pixel::A(a) / 255.0f) * u;
    float ab = (Pixel::A(b) / 255.0f) * t;
    float outA = aa + ab;
    if (outA <= 1e-5f) return 0u;
    float pr = Pixel::R(a) * aa + Pixel::R(b) * ab;
    float pg = Pixel::G(a) * aa + Pixel::G(b) * ab;
    float pb = Pixel::B(a) * aa + Pixel::B(b) * ab;
    uint8_t oa = static_cast<uint8_t>(std::clamp(outA * 255.0f + 0.5f, 0.0f, 255.0f));
    uint8_t or_ = static_cast<uint8_t>(std::clamp(pr / outA + 0.5f, 0.0f, 255.0f));
    uint8_t og = static_cast<uint8_t>(std::clamp(pg / outA + 0.5f, 0.0f, 255.0f));
    uint8_t ob = static_cast<uint8_t>(std::clamp(pb / outA + 0.5f, 0.0f, 255.0f));
    return Pixel::MakeBgra(or_, og, ob, oa);
}

void Canvas::DrawColorReplaceSegment(float x0, float y0, float x1, float y1,
                                     float diameter, bool round, uint32_t targetColor, uint32_t replaceColor, int tolerancePercent) {
    if (IsEmpty()) return;
    diameter = std::clamp(diameter, 1.0f, 160.0f);
    tolerancePercent = std::clamp(tolerancePercent, 0, 100);
    int maxDiff = static_cast<int>(std::lround((tolerancePercent / 100.0f) * 255.0f));
    int maxDiffSq = maxDiff * maxDiff * 4;

    float radius = diameter * 0.5f;
    float pad = radius + 1.5f;
    int l = static_cast<int>(std::floor(std::min(x0, x1) - pad));
    int t = static_cast<int>(std::floor(std::min(y0, y1) - pad));
    int r = static_cast<int>(std::ceil(std::max(x0, x1) + pad));
    int b = static_cast<int>(std::ceil(std::max(y0, y1) + pad));
    RECT c = ClampRect(RECT{ l, t, r, b });
    if (c.left >= c.right || c.top >= c.bottom) return;

    if (round) {
        float outerR = radius + 0.5f;
        for (int y = c.top; y < c.bottom; ++y) {
            size_t rowOff = static_cast<size_t>(y) * m_width;
            float py = static_cast<float>(y) + 0.5f;
            for (int x = c.left; x < c.right; ++x) {
                float px = static_cast<float>(x) + 0.5f;
                float d = DistPointToSegment(px, py, x0, y0, x1, y1);
                if (d >= outerR) continue;
                uint32_t orig = m_strokeActive ? m_strokeSnapshot[rowOff + x] : m_pixels[rowOff + x];
                if (!ColorWithinTolerance(orig, targetColor, maxDiffSq)) continue;
                float cov = std::clamp(outerR - d, 0.0f, 1.0f);
                uint8_t covByte = static_cast<uint8_t>(cov * 255.0f + 0.5f);
                if (m_strokeActive) {
                    if (covByte <= m_strokeCoverage[rowOff + x]) continue;
                    m_strokeCoverage[rowOff + x] = covByte;
                    m_pixels[rowOff + x] = LerpStraightBgra(orig, replaceColor, covByte / 255.0f);
                } else {
                    m_pixels[rowOff + x] = LerpStraightBgra(orig, replaceColor, cov);
                }
            }
        }
    } else {
        int sizePx = std::clamp(static_cast<int>(std::lround(diameter)), 1, 160);
        int halfLo = (sizePx - 1) / 2;
        int halfHi = sizePx - 1 - halfLo;
        int ix0 = static_cast<int>(std::lround(x0));
        int iy0 = static_cast<int>(std::lround(y0));
        int ix1 = static_cast<int>(std::lround(x1));
        int iy1 = static_cast<int>(std::lround(y1));
        int dx = std::abs(ix1 - ix0), sx = (ix0 < ix1) ? 1 : -1;
        int dy = -std::abs(iy1 - iy0), sy = (iy0 < iy1) ? 1 : -1;
        int err = dx + dy;
        while (true) {
            RECT sq = ClampRect(RECT{ ix0 - halfLo, iy0 - halfLo, ix0 + halfHi + 1, iy0 + halfHi + 1 });
            for (int y = sq.top; y < sq.bottom; ++y) {
                size_t rowOff = static_cast<size_t>(y) * m_width;
                for (int x = sq.left; x < sq.right; ++x) {
                    uint32_t orig = m_strokeActive ? m_strokeSnapshot[rowOff + x] : m_pixels[rowOff + x];
                    if (ColorWithinTolerance(orig, targetColor, maxDiffSq)) {
                        m_pixels[rowOff + x] = replaceColor;
                        if (m_strokeActive) m_strokeCoverage[rowOff + x] = 255;
                    }
                }
            }
            if (ix0 == ix1 && iy0 == iy1) break;
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; ix0 += sx; }
            if (e2 <= dx) { err += dx; iy0 += sy; }
        }
    }

    if (m_strokeActive) ExpandStrokeBounds(c.left, c.top, c.right, c.bottom);
    MarkDirty(c.left, c.top, c.right, c.bottom);
}

void Canvas::DrawColorReplaceCurve(float ax, float ay, float cx, float cy, float bx, float by,
                                   float diameter, bool round, uint32_t targetColor, uint32_t replaceColor, int tolerancePercent) {
    int steps = ComputeCurveSteps(ax, ay, cx, cy, bx, by, std::clamp(diameter * 0.25f, 2.0f, 5.0f));
    float px = ax, py = ay;
    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        float u = 1.0f - t;
        float nx = u * u * ax + 2.0f * u * t * cx + t * t * bx;
        float ny = u * u * ay + 2.0f * u * t * cy + t * t * by;
        DrawColorReplaceSegment(px, py, nx, ny, diameter, round, targetColor, replaceColor, tolerancePercent);
        px = nx;
        py = ny;
    }
}

bool Canvas::FloodFill(int startX, int startY, uint32_t fillColor, int tolerancePercent,
                       RECT& outDirtyRect, std::vector<uint32_t>& outBefore, std::vector<uint32_t>& outAfter) {
    if (startX < 0 || startY < 0 || startX >= static_cast<int>(m_width) || startY >= static_cast<int>(m_height)) {
        return false;
    }

    tolerancePercent = std::clamp(tolerancePercent, 0, 100);
    int maxDiff = static_cast<int>(std::lround((tolerancePercent / 100.0f) * 255.0f));
    int maxDiffSq = maxDiff * maxDiff * 4;

    uint32_t target = GetPixel(startX, startY);
    if (tolerancePercent == 0 && target == fillColor) return false;
    if (Pixel::A(target) == 0 && Pixel::A(fillColor) == 0) return false;

    const int w = static_cast<int>(m_width);
    const int h = static_cast<int>(m_height);
    std::vector<uint8_t> visited(static_cast<size_t>(w) * h, 0);
    std::vector<std::pair<int, int>> stack;
    stack.reserve(4096);
    stack.emplace_back(startX, startY);

    int minX = startX, maxX = startX, minY = startY, maxY = startY;
    std::vector<size_t> changedIndices;

    while (!stack.empty()) {
        auto [x, y] = stack.back();
        stack.pop_back();
        if (y < 0 || y >= h || x < 0 || x >= w) continue;

        size_t rowOff = static_cast<size_t>(y) * w;
        if (visited[rowOff + x] || !ColorWithinTolerance(m_pixels[rowOff + x], target, maxDiffSq)) continue;

        int lx = x;
        while (lx > 0 && !visited[rowOff + lx - 1] && ColorWithinTolerance(m_pixels[rowOff + lx - 1], target, maxDiffSq)) {
            --lx;
        }
        int rx = x;
        while (rx + 1 < w && !visited[rowOff + rx + 1] && ColorWithinTolerance(m_pixels[rowOff + rx + 1], target, maxDiffSq)) {
            ++rx;
        }

        bool aboveAdded = false;
        bool belowAdded = false;
        for (int cx = lx; cx <= rx; ++cx) {
            size_t idx = rowOff + cx;
            visited[idx] = 1;
            changedIndices.push_back(idx);
            if (cx < minX) minX = cx;
            if (cx > maxX) maxX = cx;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;

            if (y > 0) {
                size_t aIdx = idx - w;
                bool match = !visited[aIdx] && ColorWithinTolerance(m_pixels[aIdx], target, maxDiffSq);
                if (match && !aboveAdded) {
                    stack.emplace_back(cx, y - 1);
                    aboveAdded = true;
                } else if (!match) {
                    aboveAdded = false;
                }
            }
            if (y + 1 < h) {
                size_t bIdx = idx + w;
                bool match = !visited[bIdx] && ColorWithinTolerance(m_pixels[bIdx], target, maxDiffSq);
                if (match && !belowAdded) {
                    stack.emplace_back(cx, y + 1);
                    belowAdded = true;
                } else if (!match) {
                    belowAdded = false;
                }
            }
        }
    }

    if (changedIndices.empty()) return false;

    outDirtyRect = RECT{ minX, minY, maxX + 1, maxY + 1 };
    CopyRegion(outDirtyRect, outBefore);

    for (size_t idx : changedIndices) {
        m_pixels[idx] = (Pixel::A(fillColor) == 255 || Pixel::A(fillColor) == 0)
            ? fillColor
            : Pixel::BlendSrcOver(m_pixels[idx], fillColor);
    }

    CopyRegion(outDirtyRect, outAfter);
    MarkDirty(outDirtyRect.left, outDirtyRect.top, outDirtyRect.right, outDirtyRect.bottom);
    return true;
}

void Canvas::CompositePremultipliedPatch(int dstX, int dstY, int srcW, int srcH, const uint32_t* pbgra) {
    if (!pbgra || srcW <= 0 || srcH <= 0) return;
    int x0 = std::max(0, dstX);
    int y0 = std::max(0, dstY);
    int x1 = std::min(static_cast<int>(m_width), dstX + srcW);
    int y1 = std::min(static_cast<int>(m_height), dstY + srcH);
    if (x0 >= x1 || y0 >= y1) return;

    for (int y = y0; y < y1; ++y) {
        size_t dstRow = static_cast<size_t>(y) * m_width;
        size_t srcRow = static_cast<size_t>(y - dstY) * srcW;
        for (int x = x0; x < x1; ++x) {
            uint32_t sp = pbgra[srcRow + (x - dstX)];
            if (Pixel::A(sp) == 0) continue;
            uint32_t straight = Pixel::FromPremultiplied(sp);
            m_pixels[dstRow + x] = Pixel::BlendSrcOver(m_pixels[dstRow + x], straight);
        }
    }
    MarkDirty(x0, y0, x1, y1);
}

bool Canvas::ResizeCanvas(uint32_t newW, uint32_t newH, uint32_t fillBgra) {
    return ResizeCanvasAnchored(newW, newH, 0, 0, fillBgra);
}

bool Canvas::ResizeCanvasAnchored(uint32_t newW, uint32_t newH, int offsetX, int offsetY, uint32_t fillBgra) {
    if (newW == 0 || newH == 0 || newW > 16384 || newH > 16384) return false;
    if (newW == m_width && newH == m_height && offsetX == 0 && offsetY == 0) return true;

    std::vector<uint32_t> next(static_cast<size_t>(newW) * newH, fillBgra);
    int dstX0 = std::max(0, offsetX);
    int dstY0 = std::max(0, offsetY);
    int srcX0 = std::max(0, -offsetX);
    int srcY0 = std::max(0, -offsetY);
    int copyW = std::min(static_cast<int>(m_width) - srcX0, static_cast<int>(newW) - dstX0);
    int copyH = std::min(static_cast<int>(m_height) - srcY0, static_cast<int>(newH) - dstY0);

    if (copyW > 0 && copyH > 0) {
        for (int y = 0; y < copyH; ++y) {
            std::memcpy(next.data() + static_cast<size_t>(dstY0 + y) * newW + dstX0,
                        m_pixels.data() + static_cast<size_t>(srcY0 + y) * m_width + srcX0,
                        static_cast<size_t>(copyW) * sizeof(uint32_t));
        }
    }

    m_width = newW;
    m_height = newH;
    m_pixels = std::move(next);
    ResetStrokeScratch();
    m_needsFullUpload = true;
    MarkAllDirty();
    return true;
}

static float CubicWeight(float x) {
    // Catmull-Rom spline (a = -0.5)
    x = std::fabs(x);
    if (x < 1.0f) return (1.5f * x - 2.5f) * x * x + 1.0f;
    if (x < 2.0f) return ((-0.5f * x + 2.5f) * x - 4.0f) * x + 2.0f;
    return 0.0f;
}

bool Canvas::ResizeImage(uint32_t newW, uint32_t newH, bool bicubic) {
    if (newW == 0 || newH == 0 || newW > 16384 || newH > 16384 || IsEmpty()) return false;
    if (newW == m_width && newH == m_height) return true;

    std::vector<uint32_t> next(static_cast<size_t>(newW) * newH, 0u);
    const int sw = static_cast<int>(m_width);
    const int sh = static_cast<int>(m_height);

    if (!bicubic) {
        for (uint32_t y = 0; y < newH; ++y) {
            int sy = std::min(sh - 1, static_cast<int>((static_cast<uint64_t>(y) * sh) / newH));
            size_t dstRow = static_cast<size_t>(y) * newW;
            size_t srcRow = static_cast<size_t>(sy) * sw;
            for (uint32_t x = 0; x < newW; ++x) {
                int sx = std::min(sw - 1, static_cast<int>((static_cast<uint64_t>(x) * sw) / newW));
                next[dstRow + x] = m_pixels[srcRow + sx];
            }
        }
    } else {
        // 2-pass separable resampling with support scaled by downscale factor (anti-aliased downscaling,
        // premultiplied alpha weighting to eliminate dark alpha fringes)
        struct FPixel { float r, g, b, a; };
        const float scaleX = static_cast<float>(sw) / static_cast<float>(newW);
        const float scaleY = static_cast<float>(sh) / static_cast<float>(newH);
        const float filterScaleX = std::max(1.0f, scaleX);
        const float filterScaleY = std::max(1.0f, scaleY);
        const float radiusX = 2.0f * filterScaleX;
        const float radiusY = 2.0f * filterScaleY;
        const float invFilterX = 1.0f / filterScaleX;
        const float invFilterY = 1.0f / filterScaleY;

        // Pass 1: Horizontal (sw x sh -> newW x sh)
        std::vector<FPixel> temp(static_cast<size_t>(newW) * sh);
        std::vector<float> weights;
        for (uint32_t x = 0; x < newW; ++x) {
            float center = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
            int left = std::max(0, static_cast<int>(std::floor(center - radiusX)));
            int right = std::min(sw - 1, static_cast<int>(std::ceil(center + radiusX)));
            int count = right - left + 1;
            weights.resize(static_cast<size_t>(count));
            float wsum = 0.0f;
            for (int k = 0; k < count; ++k) {
                float w = CubicWeight((center - static_cast<float>(left + k)) * invFilterX);
                weights[k] = w;
                wsum += w;
            }
            if (std::fabs(wsum) > 1e-6f) {
                float invSum = 1.0f / wsum;
                for (float& w : weights) w *= invSum;
            }

            for (int y = 0; y < sh; ++y) {
                const uint32_t* srcRow = m_pixels.data() + static_cast<size_t>(y) * sw;
                float pr = 0.0f, pg = 0.0f, pb = 0.0f, pa = 0.0f;
                for (int k = 0; k < count; ++k) {
                    float w = weights[k];
                    if (w == 0.0f) continue;
                    uint32_t p = srcRow[left + k];
                    float a = Pixel::A(p) / 255.0f;
                    pr += Pixel::R(p) * a * w;
                    pg += Pixel::G(p) * a * w;
                    pb += Pixel::B(p) * a * w;
                    pa += a * w;
                }
                temp[static_cast<size_t>(y) * newW + x] = FPixel{ pr, pg, pb, pa };
            }
        }

        // Pass 2: Vertical (newW x sh -> newW x newH)
        for (uint32_t y = 0; y < newH; ++y) {
            float center = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
            int top = std::max(0, static_cast<int>(std::floor(center - radiusY)));
            int bot = std::min(sh - 1, static_cast<int>(std::ceil(center + radiusY)));
            int count = bot - top + 1;
            weights.resize(static_cast<size_t>(count));
            float wsum = 0.0f;
            for (int k = 0; k < count; ++k) {
                float w = CubicWeight((center - static_cast<float>(top + k)) * invFilterY);
                weights[k] = w;
                wsum += w;
            }
            if (std::fabs(wsum) > 1e-6f) {
                float invSum = 1.0f / wsum;
                for (float& w : weights) w *= invSum;
            }

            uint32_t* dstRow = next.data() + static_cast<size_t>(y) * newW;
            for (uint32_t x = 0; x < newW; ++x) {
                float pr = 0.0f, pg = 0.0f, pb = 0.0f, pa = 0.0f;
                for (int k = 0; k < count; ++k) {
                    float w = weights[k];
                    if (w == 0.0f) continue;
                    const FPixel& fp = temp[static_cast<size_t>(top + k) * newW + x];
                    pr += fp.r * w;
                    pg += fp.g * w;
                    pb += fp.b * w;
                    pa += fp.a * w;
                }
                pa = std::clamp(pa, 0.0f, 1.0f);
                uint8_t outA = static_cast<uint8_t>(pa * 255.0f + 0.5f);
                if (outA == 0) {
                    dstRow[x] = 0u;
                } else {
                    uint8_t outR = static_cast<uint8_t>(std::clamp(pr / pa + 0.5f, 0.0f, 255.0f));
                    uint8_t outG = static_cast<uint8_t>(std::clamp(pg / pa + 0.5f, 0.0f, 255.0f));
                    uint8_t outB = static_cast<uint8_t>(std::clamp(pb / pa + 0.5f, 0.0f, 255.0f));
                    dstRow[x] = Pixel::MakeBgra(outR, outG, outB, outA);
                }
            }
        }
    }

    m_width = newW;
    m_height = newH;
    m_pixels = std::move(next);
    ResetStrokeScratch();
    m_needsFullUpload = true;
    MarkAllDirty();
    return true;
}

bool Canvas::Crop(const RECT& rc) {
    RECT c = ClampRect(rc);
    int w = c.right - c.left;
    int h = c.bottom - c.top;
    if (w <= 0 || h <= 0) return false;
    std::vector<uint32_t> patch;
    CopyRegion(c, patch);
    return SetPixels(static_cast<uint32_t>(w), static_cast<uint32_t>(h), patch);
}

void Canvas::Rotate90CW() {
    if (IsEmpty()) return;
    std::vector<uint32_t> next(static_cast<size_t>(m_width) * m_height);
    for (uint32_t y = 0; y < m_height; ++y) {
        for (uint32_t x = 0; x < m_width; ++x) {
            uint32_t nx = m_height - 1 - y;
            uint32_t ny = x;
            next[static_cast<size_t>(ny) * m_height + nx] = m_pixels[static_cast<size_t>(y) * m_width + x];
        }
    }
    std::swap(m_width, m_height);
    m_pixels = std::move(next);
    ResetStrokeScratch();
    m_needsFullUpload = true;
    MarkAllDirty();
}

void Canvas::Rotate90CCW() {
    if (IsEmpty()) return;
    std::vector<uint32_t> next(static_cast<size_t>(m_width) * m_height);
    for (uint32_t y = 0; y < m_height; ++y) {
        for (uint32_t x = 0; x < m_width; ++x) {
            uint32_t nx = y;
            uint32_t ny = m_width - 1 - x;
            next[static_cast<size_t>(ny) * m_height + nx] = m_pixels[static_cast<size_t>(y) * m_width + x];
        }
    }
    std::swap(m_width, m_height);
    m_pixels = std::move(next);
    ResetStrokeScratch();
    m_needsFullUpload = true;
    MarkAllDirty();
}

void Canvas::Rotate180() {
    if (IsEmpty()) return;
    std::reverse(m_pixels.begin(), m_pixels.end());
    MarkAllDirty();
}

void Canvas::FlipHorizontal() {
    if (IsEmpty()) return;
    for (uint32_t y = 0; y < m_height; ++y) {
        auto row = m_pixels.begin() + static_cast<size_t>(y) * m_width;
        std::reverse(row, row + m_width);
    }
    MarkAllDirty();
}

void Canvas::FlipVertical() {
    if (IsEmpty()) return;
    for (uint32_t y = 0; y < m_height / 2; ++y) {
        uint32_t* r0 = m_pixels.data() + static_cast<size_t>(y) * m_width;
        uint32_t* r1 = m_pixels.data() + static_cast<size_t>(m_height - 1 - y) * m_width;
        for (uint32_t x = 0; x < m_width; ++x) {
            std::swap(r0[x], r1[x]);
        }
    }
    MarkAllDirty();
}

void Canvas::InvertColors() {
    if (IsEmpty()) return;
    for (auto& p : m_pixels) {
        uint8_t a = Pixel::A(p);
        uint8_t r = static_cast<uint8_t>(255 - Pixel::R(p));
        uint8_t g = static_cast<uint8_t>(255 - Pixel::G(p));
        uint8_t b = static_cast<uint8_t>(255 - Pixel::B(p));
        p = Pixel::MakeBgra(r, g, b, a);
    }
    MarkAllDirty();
}

bool Canvas::TrimTransparent() {
    if (IsEmpty()) return false;
    int minX = static_cast<int>(m_width);
    int minY = static_cast<int>(m_height);
    int maxX = -1;
    int maxY = -1;

    for (uint32_t y = 0; y < m_height; ++y) {
        const uint32_t* row = m_pixels.data() + static_cast<size_t>(y) * m_width;
        for (uint32_t x = 0; x < m_width; ++x) {
            if (Pixel::A(row[x]) > 0) {
                int ix = static_cast<int>(x);
                int iy = static_cast<int>(y);
                if (ix < minX) minX = ix;
                if (ix > maxX) maxX = ix;
                if (iy < minY) minY = iy;
                if (iy > maxY) maxY = iy;
            }
        }
    }

    if (maxX < minX || maxY < minY) return false;
    if (minX == 0 && minY == 0 &&
        maxX == static_cast<int>(m_width) - 1 &&
        maxY == static_cast<int>(m_height) - 1) {
        return false;
    }
    return Crop(RECT{ minX, minY, maxX + 1, maxY + 1 });
}

void Canvas::GrayscaleBuffer(std::vector<uint32_t>& buf) {
    for (auto& p : buf) {
        uint8_t a = Pixel::A(p);
        if (a == 0) continue;
        uint8_t lum = static_cast<uint8_t>((54u * Pixel::R(p) + 183u * Pixel::G(p) + 19u * Pixel::B(p) + 128u) >> 8);
        p = Pixel::MakeBgra(lum, lum, lum, a);
    }
}

void Canvas::ConvertToGrayscale() {
    if (IsEmpty()) return;
    GrayscaleBuffer(m_pixels);
    MarkAllDirty();
}

void Canvas::BrightnessContrastBuffer(std::vector<uint32_t>& buf, int brightness, int contrast) {
    brightness = std::clamp(brightness, -100, 100);
    contrast = std::clamp(contrast, -100, 100);
    if (brightness == 0 && contrast == 0) return;

    float bOff = brightness * 2.55f;
    float c = contrast * 2.55f;
    float factor = (259.0f * (c + 255.0f)) / (255.0f * (259.0f - c));

    uint8_t lut[256];
    for (int i = 0; i < 256; ++i) {
        float v = factor * (static_cast<float>(i) - 128.0f) + 128.0f + bOff;
        lut[i] = static_cast<uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
    }

    for (auto& p : buf) {
        uint8_t a = Pixel::A(p);
        if (a == 0) continue;
        p = Pixel::MakeBgra(lut[Pixel::R(p)], lut[Pixel::G(p)], lut[Pixel::B(p)], a);
    }
}

void Canvas::AdjustBrightnessContrast(int brightness, int contrast) {
    if (IsEmpty()) return;
    BrightnessContrastBuffer(m_pixels, brightness, contrast);
    MarkAllDirty();
}

void Canvas::PixelateBuffer(std::vector<uint32_t>& buf, int w, int h, int blockSize) {
    if (w <= 0 || h <= 0 || buf.size() != static_cast<size_t>(w) * h) return;
    blockSize = std::clamp(blockSize, 2, 128);

    for (int by = 0; by < h; by += blockSize) {
        int yEnd = std::min(h, by + blockSize);
        for (int bx = 0; bx < w; bx += blockSize) {
            int xEnd = std::min(w, bx + blockSize);
            uint64_t sumR = 0, sumG = 0, sumB = 0, sumA = 0, count = 0;
            for (int y = by; y < yEnd; ++y) {
                const uint32_t* row = buf.data() + static_cast<size_t>(y) * w;
                for (int x = bx; x < xEnd; ++x) {
                    uint32_t p = row[x];
                    uint32_t a = Pixel::A(p);
                    sumR += static_cast<uint64_t>(Pixel::R(p)) * a;
                    sumG += static_cast<uint64_t>(Pixel::G(p)) * a;
                    sumB += static_cast<uint64_t>(Pixel::B(p)) * a;
                    sumA += a;
                    ++count;
                }
            }
            uint32_t blockCol = 0u;
            if (count > 0 && sumA > 0) {
                uint8_t outA = static_cast<uint8_t>(std::min<uint64_t>(255, (sumA + count / 2) / count));
                if (outA > 0) {
                    uint8_t outR = static_cast<uint8_t>(std::min<uint64_t>(255, (sumR + sumA / 2) / sumA));
                    uint8_t outG = static_cast<uint8_t>(std::min<uint64_t>(255, (sumG + sumA / 2) / sumA));
                    uint8_t outB = static_cast<uint8_t>(std::min<uint64_t>(255, (sumB + sumA / 2) / sumA));
                    blockCol = Pixel::MakeBgra(outR, outG, outB, outA);
                }
            }
            for (int y = by; y < yEnd; ++y) {
                uint32_t* row = buf.data() + static_cast<size_t>(y) * w;
                for (int x = bx; x < xEnd; ++x) row[x] = blockCol;
            }
        }
    }
}

void Canvas::PixelateRect(const RECT& rc, int blockSize) {
    RECT c = ClampRect(rc);
    int w = c.right - c.left;
    int h = c.bottom - c.top;
    if (w <= 0 || h <= 0) return;
    std::vector<uint32_t> patch;
    CopyRegion(c, patch);
    PixelateBuffer(patch, w, h, blockSize);
    WriteRegionRaw(c, patch);
}

void Canvas::BlurBuffer(std::vector<uint32_t>& buf, int w, int h, int radius) {
    if (w <= 0 || h <= 0 || buf.size() != static_cast<size_t>(w) * h) return;
    radius = std::clamp(radius, 1, 32);

    struct Premult { uint32_t r, g, b, a; };
    std::vector<Premult> src(buf.size()), tmp(buf.size());
    for (size_t i = 0; i < buf.size(); ++i) {
        uint32_t p = buf[i];
        uint32_t a = Pixel::A(p);
        src[i] = Premult{ Pixel::R(p) * a, Pixel::G(p) * a, Pixel::B(p) * a, a };
    }

    // 2 iterations of separable H + V box blur for smooth Gaussian-like quality
    for (int iter = 0; iter < 2; ++iter) {
        // Horizontal pass: src -> tmp
        for (int y = 0; y < h; ++y) {
            const Premult* sRow = src.data() + static_cast<size_t>(y) * w;
            Premult* dRow = tmp.data() + static_cast<size_t>(y) * w;
            for (int x = 0; x < w; ++x) {
                int x0 = std::max(0, x - radius);
                int x1 = std::min(w - 1, x + radius);
                uint32_t cnt = static_cast<uint32_t>(x1 - x0 + 1);
                uint64_t sr = 0, sg = 0, sb = 0, sa = 0;
                for (int k = x0; k <= x1; ++k) {
                    sr += sRow[k].r; sg += sRow[k].g; sb += sRow[k].b; sa += sRow[k].a;
                }
                dRow[x] = Premult{
                    static_cast<uint32_t>((sr + cnt / 2) / cnt),
                    static_cast<uint32_t>((sg + cnt / 2) / cnt),
                    static_cast<uint32_t>((sb + cnt / 2) / cnt),
                    static_cast<uint32_t>((sa + cnt / 2) / cnt)
                };
            }
        }
        // Vertical pass: tmp -> src
        for (int y = 0; y < h; ++y) {
            int y0 = std::max(0, y - radius);
            int y1 = std::min(h - 1, y + radius);
            uint32_t cnt = static_cast<uint32_t>(y1 - y0 + 1);
            Premult* dRow = src.data() + static_cast<size_t>(y) * w;
            for (int x = 0; x < w; ++x) {
                uint64_t sr = 0, sg = 0, sb = 0, sa = 0;
                for (int k = y0; k <= y1; ++k) {
                    const Premult& pm = tmp[static_cast<size_t>(k) * w + x];
                    sr += pm.r; sg += pm.g; sb += pm.b; sa += pm.a;
                }
                dRow[x] = Premult{
                    static_cast<uint32_t>((sr + cnt / 2) / cnt),
                    static_cast<uint32_t>((sg + cnt / 2) / cnt),
                    static_cast<uint32_t>((sb + cnt / 2) / cnt),
                    static_cast<uint32_t>((sa + cnt / 2) / cnt)
                };
            }
        }
    }

    for (size_t i = 0; i < buf.size(); ++i) {
        uint32_t a = std::min<uint32_t>(255, src[i].a);
        if (a == 0) {
            buf[i] = 0u;
        } else {
            uint8_t r = static_cast<uint8_t>(std::min<uint32_t>(255, (src[i].r + a / 2) / a));
            uint8_t g = static_cast<uint8_t>(std::min<uint32_t>(255, (src[i].g + a / 2) / a));
            uint8_t b = static_cast<uint8_t>(std::min<uint32_t>(255, (src[i].b + a / 2) / a));
            buf[i] = Pixel::MakeBgra(r, g, b, static_cast<uint8_t>(a));
        }
    }
}

void Canvas::BoxBlurRect(const RECT& rc, int radius) {
    RECT c = ClampRect(rc);
    int w = c.right - c.left;
    int h = c.bottom - c.top;
    if (w <= 0 || h <= 0) return;
    std::vector<uint32_t> patch;
    CopyRegion(c, patch);
    BlurBuffer(patch, w, h, radius);
    WriteRegionRaw(c, patch);
}

void Canvas::BuildPolygonMask(int boxX, int boxY, int boxW, int boxH,
                              const std::vector<POINT>& poly, std::vector<uint8_t>& outMask) {
    if (boxW <= 0 || boxH <= 0) { outMask.clear(); return; }
    outMask.assign(static_cast<size_t>(boxW) * boxH, 0);
    if (poly.size() < 3) return;

    std::vector<float> nodes;
    nodes.reserve(poly.size());
    const size_t n = poly.size();

    for (int ry = 0; ry < boxH; ++ry) {
        float py = static_cast<float>(boxY + ry) + 0.5f;
        nodes.clear();
        size_t j = n - 1;
        for (size_t i = 0; i < n; ++i) {
            float yi = static_cast<float>(poly[i].y) + 0.5f;
            float yj = static_cast<float>(poly[j].y) + 0.5f;
            if ((yi < py && yj >= py) || (yj < py && yi >= py)) {
                float xi = static_cast<float>(poly[i].x) + 0.5f;
                float xj = static_cast<float>(poly[j].x) + 0.5f;
                nodes.push_back(xi + (py - yi) / (yj - yi) * (xj - xi));
            }
            j = i;
        }
        std::sort(nodes.begin(), nodes.end());
        uint8_t* row = outMask.data() + static_cast<size_t>(ry) * boxW;
        for (size_t k = 0; k + 1 < nodes.size(); k += 2) {
            int xStart = std::max(0, static_cast<int>(std::ceil(nodes[k] - 0.5f)) - boxX);
            int xEnd   = std::min(boxW - 1, static_cast<int>(std::floor(nodes[k + 1] - 0.5f)) - boxX);
            for (int rx = xStart; rx <= xEnd; ++rx) {
                row[rx] = 255;
            }
        }
    }
}

void Canvas::ExtractPremultipliedRect(const RECT& rc, std::vector<uint32_t>& out) const {
    RECT c = ClampRect(rc);
    int w = c.right - c.left;
    int h = c.bottom - c.top;
    if (w <= 0 || h <= 0) { out.clear(); return; }
    out.resize(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        const uint32_t* srcRow = m_pixels.data() + static_cast<size_t>(c.top + y) * m_width + c.left;
        uint32_t* dstRow = out.data() + static_cast<size_t>(y) * w;
        for (int x = 0; x < w; ++x) {
            dstRow[x] = Pixel::ToPremultiplied(srcRow[x]);
        }
    }
}

void Canvas::FlipBufferHorizontal(std::vector<uint32_t>& buf, int w, int h) {
    if (w <= 0 || h <= 0 || buf.size() != static_cast<size_t>(w) * h) return;
    for (int y = 0; y < h; ++y) {
        auto row = buf.begin() + static_cast<size_t>(y) * w;
        std::reverse(row, row + w);
    }
}

void Canvas::FlipBufferVertical(std::vector<uint32_t>& buf, int w, int h) {
    if (w <= 0 || h <= 0 || buf.size() != static_cast<size_t>(w) * h) return;
    for (int y = 0; y < h / 2; ++y) {
        uint32_t* r0 = buf.data() + static_cast<size_t>(y) * w;
        uint32_t* r1 = buf.data() + static_cast<size_t>(h - 1 - y) * w;
        for (int x = 0; x < w; ++x) std::swap(r0[x], r1[x]);
    }
}

void Canvas::RotateBuffer90CW(std::vector<uint32_t>& buf, int& w, int& h) {
    if (w <= 0 || h <= 0 || buf.size() != static_cast<size_t>(w) * h) return;
    std::vector<uint32_t> next(buf.size());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int nx = h - 1 - y;
            int ny = x;
            next[static_cast<size_t>(ny) * h + nx] = buf[static_cast<size_t>(y) * w + x];
        }
    }
    std::swap(w, h);
    buf = std::move(next);
}

void Canvas::RotateBuffer90CCW(std::vector<uint32_t>& buf, int& w, int& h) {
    if (w <= 0 || h <= 0 || buf.size() != static_cast<size_t>(w) * h) return;
    std::vector<uint32_t> next(buf.size());
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            int nx = y;
            int ny = w - 1 - x;
            next[static_cast<size_t>(ny) * h + nx] = buf[static_cast<size_t>(y) * w + x];
        }
    }
    std::swap(w, h);
    buf = std::move(next);
}
