#include "d2d_renderer.hpp"

namespace {
    D2D1_COLOR_F HexC(uint32_t rgb, float a = 1.0f) {
        return D2D1::ColorF(((rgb >> 16) & 0xFF) / 255.0f,
                            ((rgb >> 8) & 0xFF) / 255.0f,
                            (rgb & 0xFF) / 255.0f, a);
    }

    D2D1_COLOR_F BgraToD2D(uint32_t bgra) {
        return D2D1::ColorF(Pixel::R(bgra) / 255.0f, Pixel::G(bgra) / 255.0f,
                            Pixel::B(bgra) / 255.0f, Pixel::A(bgra) / 255.0f);
    }

    bool PtInR(POINT pt, const D2D1_RECT_F& r) {
        return pt.x >= r.left && pt.x < r.right && pt.y >= r.top && pt.y < r.bottom;
    }

    std::wstring FormatBytes(size_t b) {
        wchar_t buf[64] = {};
        if (b < 1024) wsprintfW(buf, L"%u B", static_cast<unsigned>(b));
        else if (b < 1024 * 1024) {
            int tenths = static_cast<int>((b * 10) / 1024);
            wsprintfW(buf, L"%d.%d KB", tenths / 10, tenths % 10);
        } else {
            int tenths = static_cast<int>((b * 10) / (1024 * 1024));
            wsprintfW(buf, L"%d.%d MB", tenths / 10, tenths % 10);
        }
        return buf;
    }
}

ThemeColors D2DRenderer::GetTheme(bool isDark) {
    ThemeColors t;
    t.isDark = isDark;
    if (isDark) {
        t.workspaceBg   = HexC(0x18181B);
        t.chromeBg      = HexC(0x202024);
        t.ribbonBg      = HexC(0x27272C);
        t.cardBg        = HexC(0x26262C);
        t.controlBg     = HexC(0x32323A);
        t.controlHover  = HexC(0x3E3E48);
        t.controlActive = HexC(0x1D4ED8, 0.36f);
        t.border        = HexC(0x3F3F48);
        t.text          = HexC(0xF4F4F5);
        t.textMuted     = HexC(0xA1A1AA);
        t.accent        = HexC(0x3B82F6);
        t.accentHover   = HexC(0x60A5FA);
        t.danger        = HexC(0xEF4444);
        t.checkerA      = HexC(0x2B2B32);
        t.checkerB      = HexC(0x3A3A44);
    } else {
        t.workspaceBg   = HexC(0xE2E8F0);
        t.chromeBg      = HexC(0xF1F5F9);
        t.ribbonBg      = HexC(0xF8FAFC);
        t.cardBg        = HexC(0xFFFFFF);
        t.controlBg     = HexC(0xE9EEF5);
        t.controlHover  = HexC(0xDCE4EF);
        t.controlActive = HexC(0x2563EB, 0.16f);
        t.border        = HexC(0xCBD5E1);
        t.text          = HexC(0x0F172A);
        t.textMuted     = HexC(0x64748B);
        t.accent        = HexC(0x2563EB);
        t.accentHover   = HexC(0x1D4ED8);
        t.danger        = HexC(0xDC2626);
        t.checkerA      = HexC(0xFFFFFF);
        t.checkerB      = HexC(0xCBD5E1);
    }
    return t;
}

D2DRenderer::D2DRenderer() = default;
D2DRenderer::~D2DRenderer() { DiscardDeviceResources(); }

bool D2DRenderer::Initialize(HWND hWnd) {
    m_hWnd = hWnd;
    UINT dpi = GetDpiForWindow(hWnd);
    m_dpiScale = (dpi > 0) ? (dpi / 96.0f) : 1.0f;

    if (!CreateDeviceIndependentResources()) return false;
    RECT rc = {};
    GetClientRect(hWnd, &rc);
    m_width = std::max<UINT>(1, rc.right - rc.left);
    m_height = std::max<UINT>(1, rc.bottom - rc.top);
    return CreateDeviceResources();
}

bool D2DRenderer::CreateDeviceIndependentResources() {
    D2D1_FACTORY_OPTIONS opts = {};
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1), &opts,
                                 reinterpret_cast<void**>(m_d2dFactory.GetAddressOf())))) {
        return false;
    }
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(m_dwriteFactory.GetAddressOf())))) {
        return false;
    }

    float dashes[] = { 4.0f, 3.0f };
    D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties();
    props.dashStyle = D2D1_DASH_STYLE_CUSTOM;
    m_d2dFactory->CreateStrokeStyle(props, dashes, 2, &m_dashedStyle);

    D2D1_STROKE_STYLE_PROPERTIES roundProps = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
    m_d2dFactory->CreateStrokeStyle(roundProps, nullptr, 0, &m_roundStrokeStyle);

    UpdateDpi(m_dpiScale * 96.0f);
    return true;
}

void D2DRenderer::UpdateDpi(float dpi) {
    m_dpiScale = std::max(1.0f, dpi / 96.0f);
    if (!m_dwriteFactory) return;

    auto mkFmt = [&](float sz, DWRITE_FONT_WEIGHT w, const wchar_t* fam, ComPtr<IDWriteTextFormat>& out,
                     DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) {
        out.Reset();
        m_dwriteFactory->CreateTextFormat(fam, nullptr, w, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                          sz * m_dpiScale, L"", &out);
        if (out) {
            out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            out->SetTextAlignment(align);
            out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
    };

    mkFmt(12.5f, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI", m_fmtUi);
    mkFmt(11.0f, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI", m_fmtSmall);
    mkFmt(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, L"Segoe UI", m_fmtBold);
    mkFmt(16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, L"Segoe UI", m_fmtTitle);
    mkFmt(11.5f, DWRITE_FONT_WEIGHT_NORMAL, L"Consolas", m_fmtMono);
    mkFmt(11.5f, DWRITE_FONT_WEIGHT_NORMAL, L"Segoe UI", m_fmtCenter, DWRITE_TEXT_ALIGNMENT_CENTER);
}

bool D2DRenderer::CreateDeviceResources() {
    if (!m_hWnd || !m_d2dFactory) return false;
    DiscardDeviceResources();

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    D3D_FEATURE_LEVEL chosen = D3D_FEATURE_LEVEL_11_0;

    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags,
                                   levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                   &m_d3dDevice, &chosen, &m_d3dContext);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags,
                               levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                               &m_d3dDevice, &chosen, &m_d3dContext);
    }
    if (FAILED(hr)) return false;

    ComPtr<IDXGIDevice> dxgiDev;
    if (FAILED(m_d3dDevice.As(&dxgiDev))) return false;
    if (FAILED(m_d2dFactory->CreateDevice(dxgiDev.Get(), &m_d2dDevice))) return false;
    if (FAILED(m_d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &m_d2dContext))) return false;
    m_d2dContext->SetDpi(96.0f, 96.0f);

    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(dxgiDev->GetAdapter(&adapter))) return false;
    if (FAILED(adapter->GetParent(IID_PPV_ARGS(&factory)))) return false;

    DXGI_SWAP_CHAIN_DESC1 sd = {};
    sd.Width = std::max<UINT>(1, m_width);
    sd.Height = std::max<UINT>(1, m_height);
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.Scaling = DXGI_SCALING_STRETCH;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;

    hr = factory->CreateSwapChainForHwnd(m_d3dDevice.Get(), m_hWnd, &sd, nullptr, nullptr, &m_swapChain);
    if (FAILED(hr)) {
        sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        hr = factory->CreateSwapChainForHwnd(m_d3dDevice.Get(), m_hWnd, &sd, nullptr, nullptr, &m_swapChain);
    }
    if (FAILED(hr)) return false;

    m_d2dContext->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &m_brush);
    RecreateTargetBitmap();
    EnsureCheckerBitmaps();
    return m_d2dTargetBitmap != nullptr;
}

void D2DRenderer::DiscardDeviceResources() {
    m_canvasBitmap.Reset();
    m_floatingBitmap.Reset();
    m_floatingRevision = 0;
    m_checkerBrushLight.Reset();
    m_checkerBrushDark.Reset();
    m_checkerBitmapLight.Reset();
    m_checkerBitmapDark.Reset();
    m_colorWheelBitmap.Reset();
    m_d2dTargetBitmap.Reset();
    m_brush.Reset();
    m_d2dContext.Reset();
    m_d2dDevice.Reset();
    m_swapChain.Reset();
    m_d3dContext.Reset();
    m_d3dDevice.Reset();
}

void D2DRenderer::RecreateTargetBitmap() {
    if (!m_d2dContext || !m_swapChain) return;
    m_d2dContext->SetTarget(nullptr);
    m_d2dTargetBitmap.Reset();

    ComPtr<IDXGISurface> surface;
    if (FAILED(m_swapChain->GetBuffer(0, IID_PPV_ARGS(&surface)))) return;

    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE),
        96.0f, 96.0f);
    m_d2dContext->CreateBitmapFromDxgiSurface(surface.Get(), &bp, &m_d2dTargetBitmap);
    m_d2dContext->SetTarget(m_d2dTargetBitmap.Get());
}

void D2DRenderer::EnsureCheckerBitmaps() {
    if (!m_d2dContext) return;
    auto mk = [&](uint32_t cA, uint32_t cB, ComPtr<ID2D1Bitmap1>& outBmp, ComPtr<ID2D1BitmapBrush>& outBrush) {
        if (!outBmp) {
            const UINT sz = 16;
            uint32_t pixels[sz * sz];
            for (UINT y = 0; y < sz; ++y) {
                for (UINT x = 0; x < sz; ++x) {
                    bool odd = ((x / 8) + (y / 8)) % 2 == 1;
                    pixels[y * sz + x] = odd ? cB : cA;
                }
            }
            D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_NONE,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f);
            m_d2dContext->CreateBitmap(D2D1::SizeU(sz, sz), pixels, sz * 4, &bp, &outBmp);
        }
        if (outBmp && !outBrush) {
            D2D1_BITMAP_BRUSH_PROPERTIES bbp = D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP);
            m_d2dContext->CreateBitmapBrush(outBmp.Get(), bbp, &outBrush);
        }
    };
    mk(0xFFFFFFFFu, 0xFFCBD5E1u, m_checkerBitmapLight, m_checkerBrushLight);
    mk(0xFF2B2B32u, 0xFF3A3A44u, m_checkerBitmapDark, m_checkerBrushDark);

    if (!m_colorWheelBitmap) {
        constexpr UINT sz = 64;
        uint32_t pixels[sz * sz] = {};
        constexpr float center = 32.0f;
        constexpr float rOut = 29.0f;
        constexpr float rIn = 14.5f;
        for (UINT y = 0; y < sz; ++y) {
            float dy = static_cast<float>(y) + 0.5f - center;
            for (UINT x = 0; x < sz; ++x) {
                float dx = static_cast<float>(x) + 0.5f - center;
                float r = std::sqrt(dx * dx + dy * dy);
                float aOut = std::clamp((rOut + 0.6f - r) / 1.2f, 0.0f, 1.0f);
                float aIn  = std::clamp((r - (rIn - 0.6f)) / 1.2f, 0.0f, 1.0f);
                float alpha = aOut * aIn;
                if (alpha <= 0.0f) continue;
                float hue = std::fmod(std::atan2(dy, dx) * (180.0f / 3.14159265f) + 450.0f, 360.0f);
                uint32_t bgra = ColorConv::HsvaToBgra(ColorHsva{ hue, 0.92f, 0.98f, alpha });
                pixels[y * sz + x] = Pixel::ToPremultiplied(bgra);
            }
        }
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        m_d2dContext->CreateBitmap(D2D1::SizeU(sz, sz), pixels, sz * 4, &bp, &m_colorWheelBitmap);
    }
}

void D2DRenderer::Resize(UINT width, UINT height) {
    if (width == 0 || height == 0) return;
    m_width = width;
    m_height = height;
    if (!m_swapChain || !m_d2dContext) {
        CreateDeviceResources();
        return;
    }
    m_d2dContext->SetTarget(nullptr);
    m_d2dTargetBitmap.Reset();
    if (FAILED(m_swapChain->ResizeBuffers(0, m_width, m_height, DXGI_FORMAT_UNKNOWN, 0))) {
        CreateDeviceResources();
        return;
    }
    RecreateTargetBitmap();
}

void D2DRenderer::SyncCanvasBitmap(Canvas& canvas) {
    if (!m_d2dContext || canvas.IsEmpty()) return;
    uint32_t cw = canvas.GetWidth();
    uint32_t ch = canvas.GetHeight();

    bool recreate = (!m_canvasBitmap || m_bmpW != cw || m_bmpH != ch || canvas.NeedsFullUpload());
    if (recreate) {
        m_canvasBitmap.Reset();
        std::vector<uint32_t> pbgra;
        canvas.ExtractPremultipliedRect(canvas.FullRect(), pbgra);
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        if (SUCCEEDED(m_d2dContext->CreateBitmap(D2D1::SizeU(cw, ch), pbgra.data(), cw * 4, &bp, &m_canvasBitmap))) {
            m_bmpW = cw;
            m_bmpH = ch;
            canvas.ClearFullUploadFlag();
            RECT dummy = {};
            canvas.ConsumeDirtyRect(dummy);
        }
        return;
    }

    RECT dr = {};
    if (canvas.ConsumeDirtyRect(dr)) {
        std::vector<uint32_t> patch;
        canvas.ExtractPremultipliedRect(dr, patch);
        UINT pw = static_cast<UINT>(dr.right - dr.left);
        D2D1_RECT_U dst = D2D1::RectU(static_cast<UINT>(dr.left), static_cast<UINT>(dr.top),
                                      static_cast<UINT>(dr.right), static_cast<UINT>(dr.bottom));
        m_canvasBitmap->CopyFromMemory(&dst, patch.data(), pw * 4);
    }
}

D2D1_RECT_F D2DRenderer::GetViewportRect() const {
    float rSz = m_showRulers ? GetRulerSize() : 0.0f;
    float top = (m_fullScreen ? 0.0f : (GetMenuBarHeight() + GetRibbonHeight())) + rSz;
    float bot = std::max(top + 10.0f, static_cast<float>(m_height) - (m_fullScreen ? 0.0f : GetStatusBarHeight()));
    return D2D1::RectF(rSz, top, static_cast<float>(m_width), bot);
}

size_t D2DRenderer::HitTestTextCaret(const TextEditorState& ed, float localX, float localY) const {
    if (!m_dwriteFactory || ed.text.empty()) return 0;
    ComPtr<IDWriteTextFormat> tf;
    DWRITE_FONT_WEIGHT fw = ed.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
    DWRITE_FONT_STYLE fs = ed.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
    if (FAILED(m_dwriteFactory->CreateTextFormat(ed.fontFamily.c_str(), nullptr, fw, fs,
                                                 DWRITE_FONT_STRETCH_NORMAL, ed.fontSize, L"", &tf))) {
        return ed.caretPos;
    }
    tf->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(m_dwriteFactory->CreateTextLayout(ed.text.c_str(), static_cast<UINT32>(ed.text.size()),
                                                 tf.Get(), static_cast<float>(std::max(1, ed.w)),
                                                 static_cast<float>(std::max(1, ed.h)), &layout))) {
        return ed.caretPos;
    }
    BOOL isTrailing = FALSE;
    BOOL isInside = FALSE;
    DWRITE_HIT_TEST_METRICS htm = {};
    if (SUCCEEDED(layout->HitTestPoint(localX - 4.0f, localY - 2.0f, &isTrailing, &isInside, &htm))) {
        size_t pos = static_cast<size_t>(htm.textPosition) + (isTrailing ? static_cast<size_t>(htm.length) : 0);
        return std::min(pos, ed.text.size());
    }
    return ed.caretPos;
}

int D2DRenderer::MeasureTextHeight(const TextEditorState& ed) const {
    if (!m_dwriteFactory) return ed.h;
    ComPtr<IDWriteTextFormat> tf;
    DWRITE_FONT_WEIGHT fw = ed.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
    DWRITE_FONT_STYLE fs = ed.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
    if (FAILED(m_dwriteFactory->CreateTextFormat(ed.fontFamily.c_str(), nullptr, fw, fs,
                                                 DWRITE_FONT_STRETCH_NORMAL, ed.fontSize, L"", &tf))) {
        return ed.h;
    }
    tf->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    std::wstring txt = ed.text.empty() ? L"M" : ed.text;
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(m_dwriteFactory->CreateTextLayout(txt.c_str(), static_cast<UINT32>(txt.size()),
                                                 tf.Get(), static_cast<float>(std::max(16, ed.w - 8)), 10000.0f, &layout))) {
        return ed.h;
    }
    DWRITE_TEXT_METRICS tm = {};
    layout->GetMetrics(&tm);
    return std::max(40, static_cast<int>(std::ceil(tm.height)) + 16);
}

D2D1_RECT_F D2DRenderer::GetCanvasScreenRect(const Canvas& canvas, float zoom, float panX, float panY) const {
    D2D1_RECT_F vp = GetViewportRect();
    float cx = (vp.left + vp.right) * 0.5f + panX;
    float cy = (vp.top + vp.bottom) * 0.5f + panY;
    float cw = canvas.GetWidth() * zoom;
    float ch = canvas.GetHeight() * zoom;
    return D2D1::RectF(std::floor(cx - cw * 0.5f), std::floor(cy - ch * 0.5f),
                       std::floor(cx - cw * 0.5f) + cw, std::floor(cy - ch * 0.5f) + ch);
}

void D2DRenderer::ScreenToCanvas(POINT pt, const Canvas& canvas, float zoom, float panX, float panY, float& outX, float& outY) const {
    D2D1_RECT_F cr = GetCanvasScreenRect(canvas, zoom, panX, panY);
    float inv = (zoom > 1e-4f) ? (1.0f / zoom) : 1.0f;
    outX = (pt.x - cr.left) * inv;
    outY = (pt.y - cr.top) * inv;
}

float D2DRenderer::ComputeFitZoom(const Canvas& canvas) const {
    if (canvas.IsEmpty()) return 1.0f;
    D2D1_RECT_F vp = GetViewportRect();
    float pad = 48.0f * m_dpiScale;
    float aw = std::max(64.0f, (vp.right - vp.left) - pad);
    float ah = std::max(64.0f, (vp.bottom - vp.top) - pad);
    float zx = aw / static_cast<float>(canvas.GetWidth());
    float zy = ah / static_cast<float>(canvas.GetHeight());
    return std::clamp(std::min(zx, zy), 0.1f, 1.0f);
}

void D2DRenderer::GetMaxPan(const Canvas& canvas, float zoom, float& outMaxPanX, float& outMaxPanY) const {
    if (canvas.IsEmpty()) { outMaxPanX = 0.0f; outMaxPanY = 0.0f; return; }
    D2D1_RECT_F vp = GetViewportRect();
    float vpW = std::max(1.0f, vp.right - vp.left);
    float vpH = std::max(1.0f, vp.bottom - vp.top);
    float cw = static_cast<float>(canvas.GetWidth()) * zoom;
    float ch = static_cast<float>(canvas.GetHeight()) * zoom;
    float margin = 22.0f * m_dpiScale;
    outMaxPanX = std::max(0.0f, (cw - vpW) * 0.5f + margin);
    outMaxPanY = std::max(0.0f, (ch - vpH) * 0.5f + margin);
}

void D2DRenderer::AddHit(UiHitId id, D2D1_RECT_F rect, int itemIndex) {
    m_hits.push_back(UiHitBox{ id, itemIndex, rect });
}

UiHitBox D2DRenderer::HitTest(POINT pt) const {
    // Search in reverse draw order (topmost overlays/modals win)
    for (auto it = m_hits.rbegin(); it != m_hits.rend(); ++it) {
        if (PtInR(pt, it->rect)) return *it;
    }
    return UiHitBox{};
}

D2D1_RECT_F D2DRenderer::GetHitRect(UiHitId id, int itemIndex) const {
    for (auto it = m_hits.rbegin(); it != m_hits.rend(); ++it) {
        if (it->id == id && (itemIndex == -1 || it->itemIndex == itemIndex)) return it->rect;
    }
    return D2D1::RectF(0, 0, 0, 0);
}

void D2DRenderer::SetColor(const D2D1_COLOR_F& c) {
    if (m_brush) m_brush->SetColor(c);
}

void D2DRenderer::DrawRoundRect(D2D1_RECT_F rc, float r, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& border, float bw) {
    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, r, r);
    if (fill.a > 0.0f) {
        SetColor(fill);
        m_d2dContext->FillRoundedRectangle(rr, m_brush.Get());
    }
    if (border.a > 0.0f && bw > 0.0f) {
        SetColor(border);
        m_d2dContext->DrawRoundedRectangle(rr, m_brush.Get(), bw);
    }
}

void D2DRenderer::DrawCheckerRect(D2D1_RECT_F rc, bool isDark, float /*cellSize*/) {
    ID2D1BitmapBrush* br = isDark ? m_checkerBrushDark.Get() : m_checkerBrushLight.Get();
    if (!br) return;
    br->SetTransform(D2D1::Matrix3x2F::Translation(std::floor(rc.left), std::floor(rc.top)));
    m_d2dContext->FillRectangle(rc, br);
}

void D2DRenderer::DrawTextStr(const std::wstring& s, D2D1_RECT_F rc, IDWriteTextFormat* fmt, const D2D1_COLOR_F& col,
                              DWRITE_TEXT_ALIGNMENT align) {
    if (!fmt || s.empty()) return;
    DWRITE_TEXT_ALIGNMENT prev = fmt->GetTextAlignment();
    fmt->SetTextAlignment(align);
    SetColor(col);
    m_d2dContext->DrawText(s.c_str(), static_cast<UINT32>(s.size()), fmt, rc, m_brush.Get(),
                           D2D1_DRAW_TEXT_OPTIONS_CLIP);
    fmt->SetTextAlignment(prev);
}

void D2DRenderer::DrawSlider(D2D1_RECT_F trackRc, float t, const ThemeColors& th) {
    float s = m_dpiScale;
    t = std::clamp(t, 0.0f, 1.0f);
    float midY = (trackRc.top + trackRc.bottom) * 0.5f;
    float thH = 4.0f * s;
    D2D1_RECT_F bg = D2D1::RectF(trackRc.left, midY - thH * 0.5f, trackRc.right, midY + thH * 0.5f);
    DrawRoundRect(bg, 2.0f * s, th.border, D2D1::ColorF(0, 0, 0, 0), 0);

    float tx = trackRc.left + (trackRc.right - trackRc.left) * t;
    D2D1_RECT_F fg = D2D1::RectF(trackRc.left, bg.top, tx, bg.bottom);
    DrawRoundRect(fg, 2.0f * s, th.accent, D2D1::ColorF(0, 0, 0, 0), 0);

    D2D1_ELLIPSE knob = D2D1::Ellipse(D2D1::Point2F(tx, midY), 6.0f * s, 6.0f * s);
    SetColor(th.cardBg);
    m_d2dContext->FillEllipse(knob, m_brush.Get());
    SetColor(th.accent);
    m_d2dContext->DrawEllipse(knob, m_brush.Get(), 2.0f * s);
}

void D2DRenderer::DrawToolIcon(ToolType t, D2D1_RECT_F rc, const D2D1_COLOR_F& col) {
    float iconSize = std::min(rc.right - rc.left, rc.bottom - rc.top) * 0.72f;
    float scale = iconSize / 24.0f;
    float ox = (rc.left + rc.right - iconSize) * 0.5f;
    float oy = (rc.top + rc.bottom - iconSize) * 0.5f;

    D2D1_MATRIX_3X2_F prevTransform;
    m_d2dContext->GetTransform(&prevTransform);
    m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) *
                               D2D1::Matrix3x2F::Translation(ox, oy) * prevTransform);

    D2D1_COLOR_F tint = D2D1::ColorF(col.r, col.g, col.b, col.a * 0.16f);
    D2D1_COLOR_F tintStrong = D2D1::ColorF(col.r, col.g, col.b, col.a * 0.34f);
    ID2D1StrokeStyle* rs = m_roundStrokeStyle.Get();
    constexpr float sw = 1.8f;

    auto drawPath = [&](const std::function<void(ID2D1GeometrySink*)>& build,
                        const D2D1_COLOR_F& fillCol, const D2D1_COLOR_F& strokeCol, float strokeW = 1.8f) {
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(m_d2dFactory->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        build(sink.Get());
        sink->Close();
        if (fillCol.a > 0.0f) {
            SetColor(fillCol);
            m_d2dContext->FillGeometry(geo.Get(), m_brush.Get());
        }
        if (strokeCol.a > 0.0f && strokeW > 0.0f) {
            SetColor(strokeCol);
            m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), strokeW, rs);
        }
    };

    switch (t) {
        case ToolType::Pencil: {
            // Classic 45-degree wooden pencil with rounded eraser cap & solid graphite tip
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(3.5f, 20.5f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(5.2f, 14.3f));
                s->AddLine(D2D1::Point2F(15.6f, 3.9f));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(17.1f, 2.4f), D2D1::Point2F(19.0f, 2.4f), D2D1::Point2F(20.3f, 3.7f)));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(21.6f, 5.0f), D2D1::Point2F(21.6f, 6.9f), D2D1::Point2F(20.1f, 8.4f)));
                s->AddLine(D2D1::Point2F(9.7f, 18.8f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tint, col, sw);
            // Solid graphite tip
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(3.5f, 20.5f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(4.4f, 17.2f));
                s->AddLine(D2D1::Point2F(6.8f, 19.6f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, col, D2D1::ColorF(0, 0, 0, 0), 0.0f);
            SetColor(col);
            // Wood collar & ferrule band
            m_d2dContext->DrawLine(D2D1::Point2F(5.2f, 14.3f), D2D1::Point2F(9.7f, 18.8f), m_brush.Get(), 1.4f, rs);
            m_d2dContext->DrawLine(D2D1::Point2F(13.8f, 5.7f), D2D1::Point2F(18.3f, 10.2f), m_brush.Get(), 1.4f, rs);
            break;
        }
        case ToolType::Brush: {
            // Artist paintbrush: slim handle, prominent angled metal ferrule, full round-bellied S-curved bristle tuft
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(11.3f, 10.1f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(19.4f, 2.2f));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(20.1f, 1.5f), D2D1::Point2F(21.1f, 1.7f), D2D1::Point2F(21.4f, 2.3f)));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(21.8f, 3.0f), D2D1::Point2F(21.6f, 3.8f), D2D1::Point2F(20.9f, 4.4f)));
                s->AddLine(D2D1::Point2F(13.1f, 11.9f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tint, col, 1.5f);
            // Prominent angled metal ferrule band
            SetColor(col);
            m_d2dContext->DrawLine(D2D1::Point2F(9.6f, 10.0f), D2D1::Point2F(14.0f, 14.4f), m_brush.Get(), 2.4f, rs);
            // Full round-bellied S-curved bristle tuft sweeping to a fine curved tip
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(9.8f, 10.4f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(6.2f, 13.0f), D2D1::Point2F(6.4f, 16.8f), D2D1::Point2F(3.2f, 20.6f)));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(8.6f, 20.4f), D2D1::Point2F(11.8f, 18.8f), D2D1::Point2F(13.4f, 14.0f)));
                s->AddLine(D2D1::Point2F(11.8f, 12.2f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, col, col, 0.7f);
            break;
        }
        case ToolType::Eraser: {
            // 45-degree tilted two-tone block eraser on an erase baseline
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(3.6f, 14.2f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(8.1f, 9.7f));
                s->AddLine(D2D1::Point2F(14.1f, 15.7f));
                s->AddLine(D2D1::Point2F(9.6f, 20.2f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tintStrong, D2D1::ColorF(0, 0, 0, 0), 0.0f);
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(3.6f, 14.2f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(13.4f, 4.4f));
                s->AddLine(D2D1::Point2F(19.4f, 10.4f));
                s->AddLine(D2D1::Point2F(9.6f, 20.2f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, D2D1::ColorF(0, 0, 0, 0), col, sw);
            SetColor(col);
            m_d2dContext->DrawLine(D2D1::Point2F(8.1f, 9.7f), D2D1::Point2F(14.1f, 15.7f), m_brush.Get(), 1.5f, rs);
            m_d2dContext->DrawLine(D2D1::Point2F(9.6f, 20.2f), D2D1::Point2F(20.6f, 20.2f), m_brush.Get(), sw, rs);
            break;
        }
        case ToolType::Fill: {
            // Tilted paint bucket body + bail handle + meniscus + pouring droplet
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(4.4f, 12.0f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(11.0f, 5.4f));
                s->AddLine(D2D1::Point2F(17.8f, 12.2f));
                s->AddLine(D2D1::Point2F(11.2f, 18.8f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tint, col, sw);
            // Filled lower liquid wedge
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(5.2f, 12.8f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(17.0f, 12.8f));
                s->AddLine(D2D1::Point2F(11.2f, 18.6f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tintStrong, D2D1::ColorF(0, 0, 0, 0), 0.0f);
            // Wire bail handle
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(11.0f, 5.4f), D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(8.6f, 2.6f), D2D1::Point2F(5.8f, 2.9f), D2D1::Point2F(5.8f, 5.4f)));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(5.8f, 7.0f), D2D1::Point2F(7.4f, 8.6f), D2D1::Point2F(9.0f, 9.6f)));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
            }, D2D1::ColorF(0, 0, 0, 0), col, 1.5f);
            // Solid teardrop droplet pouring from right spout
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(19.4f, 13.4f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(21.4f, 16.4f), D2D1::Point2F(21.4f, 19.8f), D2D1::Point2F(19.4f, 19.8f)));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(17.4f, 19.8f), D2D1::Point2F(17.4f, 16.4f), D2D1::Point2F(19.4f, 13.4f)));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, col, D2D1::ColorF(0, 0, 0, 0), 0.0f);
            break;
        }
        case ToolType::Eyedropper: {
            // Classic glass pipette with squeeze bulb & collar bar
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(3.5f, 20.5f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(4.8f, 16.4f));
                s->AddLine(D2D1::Point2F(12.2f, 9.0f));
                s->AddLine(D2D1::Point2F(15.0f, 11.8f));
                s->AddLine(D2D1::Point2F(7.6f, 19.2f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tint, col, sw);
            // Solid rounded squeeze bulb
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(12.8f, 8.2f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(16.2f, 4.8f));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(17.6f, 3.4f), D2D1::Point2F(19.8f, 3.4f), D2D1::Point2F(20.6f, 4.6f)));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(21.4f, 5.8f), D2D1::Point2F(20.8f, 7.2f), D2D1::Point2F(19.4f, 8.6f)));
                s->AddLine(D2D1::Point2F(15.8f, 11.2f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, col, D2D1::ColorF(0, 0, 0, 0), 0.0f);
            // Perpendicular collar bar
            SetColor(col);
            m_d2dContext->DrawLine(D2D1::Point2F(11.0f, 6.6f), D2D1::Point2F(17.4f, 13.0f), m_brush.Get(), 2.0f, rs);
            break;
        }
        case ToolType::Select: {
            // Crisp dashed marquee rectangle with 4 solid corner handles
            SetColor(col);
            // Top & bottom dashes
            for (float dx = 7.6f; dx < 16.4f; dx += 3.6f) {
                m_d2dContext->DrawLine(D2D1::Point2F(dx, 5.0f), D2D1::Point2F(std::min(dx + 1.9f, 16.8f), 5.0f), m_brush.Get(), 1.6f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(dx, 19.0f), D2D1::Point2F(std::min(dx + 1.9f, 16.8f), 19.0f), m_brush.Get(), 1.6f, rs);
            }
            // Left & right dashes
            for (float dy = 8.4f; dy < 15.8f; dy += 3.6f) {
                m_d2dContext->DrawLine(D2D1::Point2F(4.0f, dy), D2D1::Point2F(4.0f, std::min(dy + 1.9f, 16.0f)), m_brush.Get(), 1.6f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(20.0f, dy), D2D1::Point2F(20.0f, std::min(dy + 1.9f, 16.0f)), m_brush.Get(), 1.6f, rs);
            }
            // Corner handles
            const float hs = 1.6f;
            const D2D1_POINT_2F corners[4] = { {4.0f, 5.0f}, {20.0f, 5.0f}, {20.0f, 19.0f}, {4.0f, 19.0f} };
            for (const auto& c : corners) {
                m_d2dContext->FillRectangle(D2D1::RectF(c.x - hs, c.y - hs, c.x + hs, c.y + hs), m_brush.Get());
            }
            break;
        }
        case ToolType::Text: {
            // Crisp geometric serif capital T
            SetColor(col);
            m_d2dContext->DrawLine(D2D1::Point2F(5.0f, 5.5f), D2D1::Point2F(19.0f, 5.5f), m_brush.Get(), 2.1f, rs);
            m_d2dContext->DrawLine(D2D1::Point2F(5.0f, 5.5f), D2D1::Point2F(5.0f, 8.2f), m_brush.Get(), 1.9f, rs);
            m_d2dContext->DrawLine(D2D1::Point2F(19.0f, 5.5f), D2D1::Point2F(19.0f, 8.2f), m_brush.Get(), 1.9f, rs);
            m_d2dContext->DrawLine(D2D1::Point2F(12.0f, 5.5f), D2D1::Point2F(12.0f, 19.0f), m_brush.Get(), 2.1f, rs);
            m_d2dContext->DrawLine(D2D1::Point2F(8.5f, 19.0f), D2D1::Point2F(15.5f, 19.0f), m_brush.Get(), 1.9f, rs);
            break;
        }
        case ToolType::Line: {
            SetColor(col);
            m_d2dContext->DrawLine(D2D1::Point2F(5.8f, 18.2f), D2D1::Point2F(18.2f, 5.8f), m_brush.Get(), 1.9f, rs);
            m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(4.8f, 19.2f), 2.1f, 2.1f), m_brush.Get());
            m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(19.2f, 4.8f), 2.1f, 2.1f), m_brush.Get());
            break;
        }
        case ToolType::Rect: {
            D2D1_RECT_F r = D2D1::RectF(3.5f, 5.5f, 20.5f, 18.5f);
            SetColor(tint);
            m_d2dContext->FillRectangle(r, m_brush.Get());
            SetColor(col);
            m_d2dContext->DrawRectangle(r, m_brush.Get(), sw, rs);
            break;
        }
        case ToolType::RoundedRect: {
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(3.5f, 5.5f, 20.5f, 18.5f), 4.5f, 4.5f);
            SetColor(tint);
            m_d2dContext->FillRoundedRectangle(rr, m_brush.Get());
            SetColor(col);
            m_d2dContext->DrawRoundedRectangle(rr, m_brush.Get(), sw, rs);
            break;
        }
        case ToolType::Ellipse: {
            D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F(12.0f, 12.0f), 8.5f, 6.2f);
            SetColor(tint);
            m_d2dContext->FillEllipse(el, m_brush.Get());
            SetColor(col);
            m_d2dContext->DrawEllipse(el, m_brush.Get(), sw, rs);
            break;
        }
        case ToolType::Triangle: {
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(12.0f, 4.0f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(20.5f, 19.0f));
                s->AddLine(D2D1::Point2F(3.5f, 19.0f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tint, col, sw);
            break;
        }
        case ToolType::Arrow: {
            SetColor(col);
            m_d2dContext->DrawLine(D2D1::Point2F(4.5f, 19.5f), D2D1::Point2F(16.0f, 8.0f), m_brush.Get(), 2.0f, rs);
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(20.0f, 4.0f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(12.5f, 6.2f));
                s->AddLine(D2D1::Point2F(17.8f, 11.5f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, col, D2D1::ColorF(0, 0, 0, 0), 0.0f);
            break;
        }
        case ToolType::Curve: {
            // Smooth S-bezier curve with endpoints and subtle control handle
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(4.2f, 18.8f), D2D1_FIGURE_BEGIN_HOLLOW);
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(4.5f, 5.2f), D2D1::Point2F(19.5f, 18.8f), D2D1::Point2F(19.8f, 5.2f)));
                s->EndFigure(D2D1_FIGURE_END_OPEN);
            }, D2D1::ColorF(0, 0, 0, 0), col, 2.0f);
            SetColor(col);
            m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(4.2f, 18.8f), 1.9f, 1.9f), m_brush.Get());
            m_d2dContext->FillEllipse(D2D1::Ellipse(D2D1::Point2F(19.8f, 5.2f), 1.9f, 1.9f), m_brush.Get());
            break;
        }
        case ToolType::Polygon: {
            // Crisp closed 5-vertex irregular polygon with vertex nodes
            static const D2D1_POINT_2F kPts[5] = {
                { 6.0f, 5.0f }, { 18.5f, 4.5f }, { 20.0f, 14.5f }, { 12.5f, 19.5f }, { 4.2f, 15.0f }
            };
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(6.0f, 5.0f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(18.5f, 4.5f));
                s->AddLine(D2D1::Point2F(20.0f, 14.5f));
                s->AddLine(D2D1::Point2F(12.5f, 19.5f));
                s->AddLine(D2D1::Point2F(4.2f, 15.0f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tint, col, sw);
            SetColor(col);
            for (const auto& vp : kPts) {
                m_d2dContext->FillEllipse(D2D1::Ellipse(vp, 1.4f, 1.4f), m_brush.Get());
            }
            break;
        }
        case ToolType::Zoom: {
            D2D1_ELLIPSE lens = D2D1::Ellipse(D2D1::Point2F(10.2f, 10.2f), 6.1f, 6.1f);
            SetColor(tint);
            m_d2dContext->FillEllipse(lens, m_brush.Get());
            SetColor(col);
            m_d2dContext->DrawEllipse(lens, m_brush.Get(), sw, rs);
            // Plus sign inside lens
            m_d2dContext->DrawLine(D2D1::Point2F(7.6f, 10.2f), D2D1::Point2F(12.8f, 10.2f), m_brush.Get(), 1.5f, rs);
            m_d2dContext->DrawLine(D2D1::Point2F(10.2f, 7.6f), D2D1::Point2F(10.2f, 12.8f), m_brush.Get(), 1.5f, rs);
            // Thicker handle
            m_d2dContext->DrawLine(D2D1::Point2F(14.8f, 14.8f), D2D1::Point2F(20.0f, 20.0f), m_brush.Get(), 2.5f, rs);
            break;
        }
        default:
            break;
    }

    m_d2dContext->SetTransform(prevTransform);
}

void D2DRenderer::DrawShapeGeometry(const ShapePreview& p, float offX, float offY, float zoom) {
    D2D1_ANTIALIAS_MODE prevAa = m_d2dContext->GetAntialiasMode();
    m_d2dContext->SetAntialiasMode(p.antiAlias ? D2D1_ANTIALIAS_MODE_PER_PRIMITIVE : D2D1_ANTIALIAS_MODE_ALIASED);

    D2D1_POINT_2F p0 = D2D1::Point2F(offX + p.x0 * zoom, offY + p.y0 * zoom);
    D2D1_POINT_2F p1 = D2D1::Point2F(offX + p.x1 * zoom, offY + p.y1 * zoom);
    D2D1_RECT_F rc = D2D1::RectF(std::min(p0.x, p1.x), std::min(p0.y, p1.y), std::max(p0.x, p1.x), std::max(p0.y, p1.y));
    float sw = std::max(1.0f, p.strokeWidth * zoom);
    bool doFill = (p.style == ShapeStyle::Fill || p.style == ShapeStyle::OutlineAndFill);
    bool doStroke = (p.style == ShapeStyle::Outline || p.style == ShapeStyle::OutlineAndFill);
    D2D1_COLOR_F sc = BgraToD2D(p.strokeColor);
    D2D1_COLOR_F fc = BgraToD2D(p.fillColor);

    switch (p.tool) {
        case ToolType::Line:
            SetColor(sc);
            m_d2dContext->DrawLine(p0, p1, m_brush.Get(), sw);
            break;
        case ToolType::Rect:
            if (doFill) { SetColor(fc); m_d2dContext->FillRectangle(rc, m_brush.Get()); }
            if (doStroke) { SetColor(sc); m_d2dContext->DrawRectangle(rc, m_brush.Get(), sw); }
            break;
        case ToolType::RoundedRect: {
            float rad = std::min(std::min(rc.right - rc.left, rc.bottom - rc.top) * 0.22f, 24.0f * zoom);
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rc, rad, rad);
            if (doFill) { SetColor(fc); m_d2dContext->FillRoundedRectangle(rr, m_brush.Get()); }
            if (doStroke) { SetColor(sc); m_d2dContext->DrawRoundedRectangle(rr, m_brush.Get(), sw); }
            break;
        }
        case ToolType::Ellipse: {
            D2D1_ELLIPSE el = D2D1::Ellipse(D2D1::Point2F((rc.left + rc.right) * 0.5f, (rc.top + rc.bottom) * 0.5f),
                                            (rc.right - rc.left) * 0.5f, (rc.bottom - rc.top) * 0.5f);
            if (doFill) { SetColor(fc); m_d2dContext->FillEllipse(el, m_brush.Get()); }
            if (doStroke) { SetColor(sc); m_d2dContext->DrawEllipse(el, m_brush.Get(), sw); }
            break;
        }
        case ToolType::Triangle: {
            ComPtr<ID2D1PathGeometry> geo;
            if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo))) {
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(geo->Open(&sink))) {
                    sink->BeginFigure(D2D1::Point2F((rc.left + rc.right) * 0.5f, rc.top), D2D1_FIGURE_BEGIN_FILLED);
                    sink->AddLine(D2D1::Point2F(rc.right, rc.bottom));
                    sink->AddLine(D2D1::Point2F(rc.left, rc.bottom));
                    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                    sink->Close();
                    if (doFill) { SetColor(fc); m_d2dContext->FillGeometry(geo.Get(), m_brush.Get()); }
                    if (doStroke) { SetColor(sc); m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), sw); }
                }
            }
            break;
        }
        case ToolType::Arrow: {
            SetColor(sc);
            float dx = p1.x - p0.x, dy = p1.y - p0.y;
            float len = std::sqrt(dx * dx + dy * dy);
            if (len > 2.0f) {
                float ux = dx / len, uy = dy / len;
                float headLen = std::clamp(sw * 4.2f, 10.0f * zoom, 36.0f * zoom);
                float headW = headLen * 0.58f;
                D2D1_POINT_2F shaftEnd = (len > headLen * 0.75f)
                    ? D2D1::Point2F(p1.x - ux * (headLen * 0.72f), p1.y - uy * (headLen * 0.72f))
                    : p1;
                m_d2dContext->DrawLine(p0, shaftEnd, m_brush.Get(), sw);
                D2D1_POINT_2F left = D2D1::Point2F(p1.x - ux * headLen - uy * headW, p1.y - uy * headLen + ux * headW);
                D2D1_POINT_2F right = D2D1::Point2F(p1.x - ux * headLen + uy * headW, p1.y - uy * headLen - ux * headW);
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo))) {
                    ComPtr<ID2D1GeometrySink> sink;
                    if (SUCCEEDED(geo->Open(&sink))) {
                        sink->BeginFigure(p1, D2D1_FIGURE_BEGIN_FILLED);
                        sink->AddLine(left);
                        sink->AddLine(right);
                        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                        sink->Close();
                        m_d2dContext->FillGeometry(geo.Get(), m_brush.Get());
                    }
                }
            } else {
                m_d2dContext->DrawLine(p0, p1, m_brush.Get(), sw);
            }
            break;
        }
        case ToolType::Curve: {
            D2D1_POINT_2F c1 = D2D1::Point2F(offX + p.cx1 * zoom, offY + p.cy1 * zoom);
            D2D1_POINT_2F c2 = D2D1::Point2F(offX + p.cx2 * zoom, offY + p.cy2 * zoom);
            ComPtr<ID2D1PathGeometry> geo;
            if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo))) {
                ComPtr<ID2D1GeometrySink> sink;
                if (SUCCEEDED(geo->Open(&sink))) {
                    sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
                    sink->AddBezier(D2D1::BezierSegment(c1, c2, p1));
                    sink->EndFigure(D2D1_FIGURE_END_OPEN);
                    sink->Close();
                    SetColor(sc);
                    m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), sw);
                }
            }
            break;
        }
        case ToolType::Polygon: {
            if (!p.polyPoints.empty()) {
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo))) {
                    ComPtr<ID2D1GeometrySink> sink;
                    if (SUCCEEDED(geo->Open(&sink))) {
                        D2D1_POINT_2F first = D2D1::Point2F(offX + p.polyPoints[0].x * zoom, offY + p.polyPoints[0].y * zoom);
                        sink->BeginFigure(first, p.buildingPolygon ? D2D1_FIGURE_BEGIN_HOLLOW : D2D1_FIGURE_BEGIN_FILLED);
                        for (size_t i = 1; i < p.polyPoints.size(); ++i) {
                            sink->AddLine(D2D1::Point2F(offX + p.polyPoints[i].x * zoom, offY + p.polyPoints[i].y * zoom));
                        }
                        if (p.buildingPolygon) {
                            sink->AddLine(D2D1::Point2F(offX + p.hoverPt.x * zoom, offY + p.hoverPt.y * zoom));
                            sink->EndFigure(D2D1_FIGURE_END_OPEN);
                        } else {
                            sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                        }
                        sink->Close();
                        if (!p.buildingPolygon && doFill && p.polyPoints.size() >= 3) {
                            SetColor(fc);
                            m_d2dContext->FillGeometry(geo.Get(), m_brush.Get());
                        }
                        if (doStroke || p.buildingPolygon) {
                            SetColor(sc);
                            m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), sw);
                        }
                        if (p.buildingPolygon) {
                            SetColor(D2D1::ColorF(1, 1, 1, 0.9f));
                            m_d2dContext->FillEllipse(D2D1::Ellipse(first, 4.5f, 4.5f), m_brush.Get());
                            SetColor(D2D1::ColorF(0.23f, 0.51f, 0.96f, 1.0f));
                            m_d2dContext->DrawEllipse(D2D1::Ellipse(first, 4.5f, 4.5f), m_brush.Get(), 1.6f);
                        }
                    }
                }
            }
            break;
        }
        default: break;
    }

    m_d2dContext->SetAntialiasMode(prevAa);
}

void D2DRenderer::Render(Canvas& canvas, const ToolState& tools, RenderState& state) {
    if (!m_d2dContext || !m_swapChain || !m_d2dTargetBitmap) {
        if (!CreateDeviceResources()) return;
    }

    m_hits.clear();
    m_hoveredTooltip.clear();
    m_showRulers = state.showRulers;
    m_fullScreen = state.fullScreen;
    {
        float maxPanX = 0.0f, maxPanY = 0.0f;
        GetMaxPan(canvas, state.zoom, maxPanX, maxPanY);
        state.panX = std::clamp(state.panX, -maxPanX, maxPanX);
        state.panY = std::clamp(state.panY, -maxPanY, maxPanY);
    }
    ThemeColors th = GetTheme(state.isDark);
    SyncCanvasBitmap(canvas);

    m_d2dContext->BeginDraw();
    m_d2dContext->Clear(th.workspaceBg);

    RenderViewport(canvas, tools, state, th);
    RenderScrollbars(canvas, state, th);
    if (m_showRulers) {
        RenderRulers(canvas, state, th);
    }
    if (!m_fullScreen) {
        RenderMenuBar(state, th);
        RenderRibbon(canvas, tools, state, th);
        RenderStatusBar(canvas, tools, state, th);
        if (state.fontDropdownOpen && tools.activeTool == ToolType::Text && state.activeModal == ActiveModal::None) {
            RenderFontDropdown(tools, state, th);
        }
    } else if (state.mousePt.y >= 0 && state.mousePt.y < static_cast<LONG>(44.0f * m_dpiScale)) {
        float s = m_dpiScale;
        D2D1_RECT_F pill = D2D1::RectF(static_cast<float>(m_width) - 188.0f * s, 10.0f * s,
                                       static_cast<float>(m_width) - 12.0f * s, 34.0f * s);
        DrawRoundRect(pill, 6.0f * s, D2D1::ColorF(th.cardBg.r, th.cardBg.g, th.cardBg.b, 0.88f), th.border, 1.0f);
        DrawTextStr(L"Full Screen  (F11 / Esc)", pill, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    if (state.activeModal == ActiveModal::None && !state.fontDropdownOpen && !m_hoveredTooltip.empty()) {
        RenderTooltip(th);
    }

    switch (state.activeModal) {
        case ActiveModal::ColorPicker: RenderColorPickerModal(tools, state, th); break;
        case ActiveModal::NewCanvas:   RenderNewCanvasModal(state, th); break;
        case ActiveModal::Resize:      RenderResizeModal(state, th); break;
        case ActiveModal::Export:      RenderExportModal(canvas, state, th); break;
        case ActiveModal::Print:       RenderPrintModal(canvas, state, th); break;
        case ActiveModal::Recent:      RenderRecentModal(state, th); break;
        case ActiveModal::AdjustBC:    RenderAdjustBCModal(state, th); break;
        case ActiveModal::Help:        RenderHelpModal(state, th); break;
        default: break;
    }

    HRESULT hr = m_d2dContext->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        CreateDeviceResources();
        return;
    }

    DXGI_PRESENT_PARAMETERS params = {};
    m_swapChain->Present1(1, 0, &params);
}

void D2DRenderer::RenderMenuBar(const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    float h = GetMenuBarHeight();
    D2D1_RECT_F bar = D2D1::RectF(0, 0, static_cast<float>(m_width), h);
    SetColor(th.chromeBg);
    m_d2dContext->FillRectangle(bar, m_brush.Get());
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(0, h - 0.5f), D2D1::Point2F(static_cast<float>(m_width), h - 0.5f), m_brush.Get(), 1.0f);

    float x = 8.0f * s;
    auto menuBtn = [&](const wchar_t* label, UiHitId id, float w) {
        D2D1_RECT_F rc = D2D1::RectF(x, 4.0f * s, x + w * s, h - 4.0f * s);
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);
        if (hov) DrawRoundRect(rc, 4.0f * s, th.controlHover, D2D1::ColorF(0, 0, 0, 0), 0);
        DrawTextStr(label, rc, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(id, rc);
        x += w * s + 2.0f * s;
    };

    menuBtn(L"File",  UiHitId::MenuFile,  42.0f);
    menuBtn(L"Edit",  UiHitId::MenuEdit,  42.0f);
    menuBtn(L"View",  UiHitId::MenuView,  46.0f);
    menuBtn(L"Image", UiHitId::MenuImage, 52.0f);
    menuBtn(L"Help",  UiHitId::MenuHelp,  44.0f);

    x += 12.0f * s;
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(x, 8.0f * s), D2D1::Point2F(x, h - 8.0f * s), m_brush.Get(), 1.0f);
    x += 10.0f * s;

    auto quickBtn = [&](const wchar_t* label, const wchar_t* tooltip, UiHitId id, bool enabled, float w = 48.0f) {
        D2D1_RECT_F rc = D2D1::RectF(x, 5.0f * s, x + w * s, h - 5.0f * s);
        bool hov = enabled && (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);
        if (hov) {
            DrawRoundRect(rc, 4.0f * s, th.controlHover, D2D1::ColorF(0, 0, 0, 0), 0);
            m_hoveredTooltip = tooltip;
            m_hoveredTooltipAnchor = rc;
        }
        DrawTextStr(label, rc, m_fmtSmall.Get(), enabled ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (enabled) AddHit(id, rc);
        x += w * s + 4.0f * s;
    };

    quickBtn(L"New",   L"New Canvas (Ctrl+N)",   UiHitId::QuickNew,   true, 40.0f);
    quickBtn(L"Open",  L"Open Image (Ctrl+O)",   UiHitId::QuickOpen,  true, 46.0f);
    quickBtn(state.isModified ? L"Save*" : L"Save", L"Save Image (Ctrl+S)", UiHitId::QuickSave, true, 48.0f);
    quickBtn(L"Undo",  L"Undo (Ctrl+Z)",         UiHitId::QuickUndo,  state.canUndo, 44.0f);
    quickBtn(L"Redo",  L"Redo (Ctrl+Y)",         UiHitId::QuickRedo,  state.canRedo, 44.0f);

    // Right side: Print + Theme toggle
    float rx = static_cast<float>(m_width) - 10.0f * s;
    const wchar_t* themeLabel = (state.themeMode == ThemeMode::System) ? L"Theme: Auto"
        : (state.themeMode == ThemeMode::Dark ? L"Theme: Dark" : L"Theme: Light");
    float tw = 88.0f * s;
    D2D1_RECT_F themeRc = D2D1::RectF(rx - tw, 5.0f * s, rx, h - 5.0f * s);
    bool thHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, themeRc);
    DrawRoundRect(themeRc, 4.0f * s, thHov ? th.controlHover : th.controlBg, th.border, 1.0f);
    DrawTextStr(themeLabel, themeRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::QuickTheme, themeRc);
    if (thHov) {
        m_hoveredTooltip = L"Cycle Theme (Auto / Light / Dark)";
        m_hoveredTooltipAnchor = themeRc;
    }
    rx -= tw + 6.0f * s;

    float pw = 52.0f * s;
    D2D1_RECT_F prtRc = D2D1::RectF(rx - pw, 5.0f * s, rx, h - 5.0f * s);
    bool pHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, prtRc);
    DrawRoundRect(prtRc, 4.0f * s, pHov ? th.controlHover : th.controlBg, th.border, 1.0f);
    DrawTextStr(L"Print", prtRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::QuickPrint, prtRc);
    if (pHov) {
        m_hoveredTooltip = L"Print Preview (Ctrl+P)";
        m_hoveredTooltipAnchor = prtRc;
    }
}

void D2DRenderer::RenderRibbon(const Canvas& canvas, const ToolState& tools, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    float top = GetMenuBarHeight();
    float h = GetRibbonHeight();
    D2D1_RECT_F rb = D2D1::RectF(0, top, static_cast<float>(m_width), top + h);
    SetColor(th.ribbonBg);
    m_d2dContext->FillRectangle(rb, m_brush.Get());
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(0, top + h - 0.5f), D2D1::Point2F(static_cast<float>(m_width), top + h - 0.5f), m_brush.Get(), 1.0f);

    bool compact = (m_width < static_cast<UINT>(1130.0f * s));
    float x = (compact ? 6.0f : 10.0f) * s;
    float btnW = (compact ? 27.0f : 30.0f) * s;
    float btnH = (compact ? 29.0f : 30.0f) * s;
    float gap = (compact ? 2.0f : 3.0f) * s;
    float gridTop = top + (h - (2.0f * btnH + gap)) * 0.5f;

    static const wchar_t* const kToolTooltips[] = {
        L"Pencil (P)", L"Brush (B)", L"Eraser (E)", L"Fill Bucket (G)", L"Color Picker (I)",
        L"Select: Rect / Lasso (S)", L"Text (T)", L"Line (L)", L"Rectangle (U)", L"Rounded Rect (R)",
        L"Ellipse (O)", L"Triangle (Y)", L"Arrow (A)", L"Curve (C)", L"Polygon (N)", L"Zoom (Z)"
    };

    // 2 rows x 8 cols for all 16 tools
    for (int i = 0; i < static_cast<int>(ToolType::Count); ++i) {
        int col = i % 8;
        int row = i / 8;
        float bx = x + col * (btnW + gap);
        float by = gridTop + row * (btnH + gap);
        D2D1_RECT_F rc = D2D1::RectF(bx, by, bx + btnW, by + btnH);
        ToolType tt = static_cast<ToolType>(i);
        bool active = (tools.activeTool == tt);
        bool hov = (state.activeModal == ActiveModal::None && !state.fontDropdownOpen) && PtInR(state.mousePt, rc);

        DrawRoundRect(rc, 5.0f * s,
                      active ? th.controlActive : (hov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0)),
                      active ? th.accent : (hov ? th.border : D2D1::ColorF(0, 0, 0, 0)),
                      1.0f);
        DrawToolIcon(tt, rc, active ? th.accent : th.text);
        AddHit(UiHitId::ToolBtn, rc, i);
        if (hov && i < static_cast<int>(ARRAYSIZE(kToolTooltips))) {
            m_hoveredTooltip = kToolTooltips[i];
            m_hoveredTooltipAnchor = rc;
        }
    }

    x += 8 * (btnW + gap) + (compact ? 6.0f : 8.0f) * s;
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(x, top + 10.0f * s), D2D1::Point2F(x, top + h - 10.0f * s), m_brush.Get(), 1.0f);
    x += (compact ? 8.0f : 10.0f) * s;

    // Context tool properties panel
    float ctxW = (compact ? 224.0f : 250.0f) * s;
    float slMax = ctxW - (compact ? 10.0f : 18.0f) * s;
    auto labelVal = [&](float lx, float ly, const std::wstring& txt) {
        DrawTextStr(txt, D2D1::RectF(lx, ly, lx + ctxW, ly + 18.0f * s), m_fmtSmall.Get(), th.textMuted);
    };
    auto drawInlineSlider = [&](float ry, const wchar_t* lbl, float t, const wchar_t* valStr, int idx) {
        float lblW = (compact ? 42.0f : 48.0f) * s;
        float valW = (compact ? 38.0f : 42.0f) * s;
        float rowH = 20.0f * s;
        DrawTextStr(lbl, D2D1::RectF(x, ry, x + lblW, ry + rowH), m_fmtSmall.Get(), th.textMuted);
        D2D1_RECT_F tr = D2D1::RectF(x + lblW + 4.0f * s, ry + 1.0f * s, x + slMax - valW - 4.0f * s, ry + rowH - 1.0f * s);
        DrawSlider(tr, t, th);
        AddHit(UiHitId::CtxSlider, tr, idx);
        DrawTextStr(valStr, D2D1::RectF(x + slMax - valW, ry, x + slMax, ry + rowH), m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_TRAILING);
    };
    auto smallChip = [&](D2D1_RECT_F rc, const wchar_t* label, bool active, UiHitId id, int idx = -1, const wchar_t* tip = nullptr) {
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);
        DrawRoundRect(rc, 4.0f * s, active ? th.controlActive : (hov ? th.controlHover : th.controlBg),
                      active ? th.accent : th.border, 1.0f);
        DrawTextStr(label, rc, m_fmtSmall.Get(), active ? th.accent : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (hov && tip) { m_hoveredTooltip = tip; m_hoveredTooltipAnchor = rc; }
        AddHit(id, rc, idx);
    };
    auto actionBtn = [&](D2D1_RECT_F rc, const wchar_t* label, bool enabled, bool dangerHover, UiHitId id, const wchar_t* tip = nullptr, int idx = -1) {
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);
        if (hov && tip) { m_hoveredTooltip = tip; m_hoveredTooltipAnchor = rc; }
        D2D1_COLOR_F fill = !enabled
            ? D2D1::ColorF(th.controlBg.r, th.controlBg.g, th.controlBg.b, 0.55f)
            : (hov ? (dangerHover ? D2D1::ColorF(th.danger.r, th.danger.g, th.danger.b, 0.18f) : th.controlHover) : th.controlBg);
        D2D1_COLOR_F bdr = !enabled
            ? D2D1::ColorF(th.border.r, th.border.g, th.border.b, 0.65f)
            : (hov ? (dangerHover ? th.danger : th.accent) : th.border);
        D2D1_COLOR_F txt = !enabled ? th.textMuted : ((hov && dangerHover) ? th.danger : th.text);
        DrawRoundRect(rc, 4.0f * s, fill, bdr, 1.0f);
        DrawTextStr(label, rc, m_fmtSmall.Get(), txt, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (enabled) AddHit(id, rc, idx);
    };

    ToolType at = tools.activeTool;
    if (at == ToolType::Pencil) {
        wchar_t val[32]; wsprintfW(val, L"%dpx", tools.pencilSize);
        drawInlineSlider(top + 12.0f * s, L"Size", (tools.pencilSize - 1) / 15.0f, val, 0);
        smallChip(D2D1::RectF(x, top + 42.0f * s, x + 40.0f * s, top + 66.0f * s), L"AA", tools.pencilAntiAlias, UiHitId::CtxToggle1, -1, L"Anti-Aliasing");
        labelVal(x + 48.0f * s, top + 45.0f * s, L"[ / ] size, Shift+Click line");
    } else if (at == ToolType::Brush) {
        wchar_t vSize[32], vOpac[32], vHard[32];
        wsprintfW(vSize, L"%dpx", static_cast<int>(tools.brushSize + 0.5f));
        wsprintfW(vOpac, L"%d%%", static_cast<int>(tools.brushOpacity * 100.0f + 0.5f));
        wsprintfW(vHard, L"%d%%", static_cast<int>(tools.brushHardness * 100.0f + 0.5f));
        float tSize = std::sqrt(std::clamp((tools.brushSize - 1.0f) / 159.0f, 0.0f, 1.0f));
        drawInlineSlider(top + 7.0f * s,  L"Size",    tSize,               vSize, 0);
        drawInlineSlider(top + 29.0f * s, L"Opacity", tools.brushOpacity,  vOpac, 1);
        drawInlineSlider(top + 51.0f * s, L"Hard",    tools.brushHardness, vHard, 2);
    } else if (at == ToolType::Eraser) {
        wchar_t val[32]; wsprintfW(val, L"%dpx", static_cast<int>(tools.eraserSize + 0.5f));
        float tSize = std::sqrt(std::clamp((tools.eraserSize - 1.0f) / 159.0f, 0.0f, 1.0f));
        drawInlineSlider(top + 12.0f * s, L"Size", tSize, val, 0);
        float ey = top + 42.0f * s;
        smallChip(D2D1::RectF(x, ey, x + 46.0f * s, ey + 24.0f * s), L"Round", tools.eraserRound, UiHitId::CtxToggle1, 0, L"Round Eraser Tip");
        smallChip(D2D1::RectF(x + 48.0f * s, ey, x + 96.0f * s, ey + 24.0f * s), L"Square", !tools.eraserRound, UiHitId::CtxToggle1, 1, L"Square Eraser Tip");
        smallChip(D2D1::RectF(x + 104.0f * s, ey, x + 160.0f * s, ey + 24.0f * s), L"Alpha=0", tools.eraserMode == EraserMode::Transparent, UiHitId::CtxToggle2, 0, L"Erase to Transparent (R-Drag replaces Col 1→2)");
        smallChip(D2D1::RectF(x + 162.0f * s, ey, x + 214.0f * s, ey + 24.0f * s), L"Color 2", tools.eraserMode == EraserMode::SecondaryColor, UiHitId::CtxToggle2, 1, L"Erase to Color 2 (R-Drag replaces Col 1→2)");
    } else if (at == ToolType::Fill) {
        wchar_t val[32]; wsprintfW(val, L"%d%%", tools.fillTolerance);
        drawInlineSlider(top + 16.0f * s, L"Toler.", tools.fillTolerance / 100.0f, val, 0);
        labelVal(x, top + 44.0f * s, L"Alpha-aware scanline flood fill");
    } else if (IsShapeTool(at)) {
        wchar_t val[32]; wsprintfW(val, L"%dpx", static_cast<int>(tools.shapeStrokeWidth + 0.5f));
        drawInlineSlider(top + 12.0f * s, L"Stroke", (tools.shapeStrokeWidth - 1.0f) / 31.0f, val, 0);
        if (at == ToolType::Line || at == ToolType::Arrow || at == ToolType::Curve) {
            smallChip(D2D1::RectF(x, top + 42.0f * s, x + 40.0f * s, top + 66.0f * s), L"AA", tools.shapeAntiAlias, UiHitId::CtxToggle2, -1, L"Anti-Aliasing");
            labelVal(x + 48.0f * s, top + 45.0f * s, at == ToolType::Curve ? L"Drag line, click 2 bends" : L"Shift+Drag snaps 45°");
        } else {
            smallChip(D2D1::RectF(x, top + 42.0f * s, x + 54.0f * s, top + 66.0f * s), L"Outline", tools.shapeStyle == ShapeStyle::Outline, UiHitId::CtxToggle1, 0);
            smallChip(D2D1::RectF(x + 58.0f * s, top + 42.0f * s, x + 98.0f * s, top + 66.0f * s), L"Fill", tools.shapeStyle == ShapeStyle::Fill, UiHitId::CtxToggle1, 1);
            smallChip(D2D1::RectF(x + 102.0f * s, top + 42.0f * s, x + 148.0f * s, top + 66.0f * s), L"Both", tools.shapeStyle == ShapeStyle::OutlineAndFill, UiHitId::CtxToggle1, 2);
            smallChip(D2D1::RectF(x + 154.0f * s, top + 42.0f * s, x + 194.0f * s, top + 66.0f * s), L"AA", tools.shapeAntiAlias, UiHitId::CtxToggle2, -1, L"Anti-Aliasing");
        }
    } else if (at == ToolType::Select) {
        smallChip(D2D1::RectF(x, top + 10.0f * s, x + 42.0f * s, top + 34.0f * s), L"Rect", !tools.freeformSelect, UiHitId::CtxToggle2, 0, L"Rectangle Selection");
        smallChip(D2D1::RectF(x + 44.0f * s, top + 10.0f * s, x + 88.0f * s, top + 34.0f * s), L"Lasso", tools.freeformSelect, UiHitId::CtxToggle2, 1, L"Free-Form Lasso Selection");
        actionBtn(D2D1::RectF(x + 93.0f * s, top + 10.0f * s, x + 127.0f * s, top + 34.0f * s), L"All", true, false, UiHitId::CtxSelectAll, L"Select All (Ctrl+A)");
        actionBtn(D2D1::RectF(x + 130.0f * s, top + 10.0f * s, x + 172.0f * s, top + 34.0f * s), L"Crop", tools.selection.active, false, UiHitId::CtxBtn1,
                  tools.selection.active ? L"Crop to Selection" : L"Crop to Selection (select an area first)");
        actionBtn(D2D1::RectF(x + 175.0f * s, top + 10.0f * s, x + 216.0f * s, top + 34.0f * s), L"Del", tools.selection.active, true, UiHitId::CtxBtn2,
                  tools.selection.active ? L"Delete Selection (Del)" : L"Delete Selection (select an area first)");
        smallChip(D2D1::RectF(x, top + 40.0f * s, x + 82.0f * s, top + 64.0f * s), L"Transp. BG", tools.transparentSelection, UiHitId::CtxToggle1, -1, L"Treat Color 2 as Transparent");
        labelVal(x + 88.0f * s, top + 43.0f * s, L"Ctrl+Drag clones");
    } else if (at == ToolType::Text) {
        std::wstring fontLbl = tools.textEditor.fontFamily + L" ▾";
        smallChip(D2D1::RectF(x, top + 10.0f * s, x + 116.0f * s, top + 34.0f * s), fontLbl.c_str(), false, UiHitId::CtxFontCycle, -1, L"Choose Font Family");
        smallChip(D2D1::RectF(x + 122.0f * s, top + 10.0f * s, x + 146.0f * s, top + 34.0f * s), L"-", false, UiHitId::CtxSizeMinus, -1, L"Decrease Font Size");
        wchar_t szBuf[24]; wsprintfW(szBuf, L"%d", static_cast<int>(tools.textEditor.fontSize + 0.5f));
        DrawTextStr(szBuf, D2D1::RectF(x + 146.0f * s, top + 10.0f * s, x + 180.0f * s, top + 34.0f * s), m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        smallChip(D2D1::RectF(x + 180.0f * s, top + 10.0f * s, x + 204.0f * s, top + 34.0f * s), L"+", false, UiHitId::CtxSizePlus, -1, L"Increase Font Size");

        smallChip(D2D1::RectF(x, top + 40.0f * s, x + 30.0f * s, top + 66.0f * s), L"B", tools.textEditor.bold, UiHitId::CtxToggle1, -1, L"Bold");
        smallChip(D2D1::RectF(x + 34.0f * s, top + 40.0f * s, x + 64.0f * s, top + 66.0f * s), L"I", tools.textEditor.italic, UiHitId::CtxToggle2, -1, L"Italic");
        smallChip(D2D1::RectF(x + 68.0f * s, top + 40.0f * s, x + 98.0f * s, top + 66.0f * s), L"U", tools.textEditor.underline, UiHitId::CtxToggle3, -1, L"Underline");
        if (tools.textEditor.active) {
            D2D1_RECT_F appRc = D2D1::RectF(x + 106.0f * s, top + 40.0f * s, x + 190.0f * s, top + 66.0f * s);
            bool appHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, appRc);
            DrawRoundRect(appRc, 4.0f * s, appHov ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
            DrawTextStr(L"Apply", appRc, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
            if (appHov) { m_hoveredTooltip = L"Apply Text (Ctrl+Enter)"; m_hoveredTooltipAnchor = appRc; }
            AddHit(UiHitId::CtxBtn1, appRc);
        } else {
            labelVal(x + 106.0f * s, top + 44.0f * s, L"Click canvas to type");
        }
    } else if (at == ToolType::Eyedropper) {
        bool inCanvas = (state.cursorCanvasX >= 0 && state.cursorCanvasY >= 0 &&
                         state.cursorCanvasX < static_cast<int>(canvas.GetWidth()) &&
                         state.cursorCanvasY < static_cast<int>(canvas.GetHeight()));
        if (inCanvas) {
            uint32_t pxCol = canvas.GetPixel(state.cursorCanvasX, state.cursorCanvasY);
            D2D1_RECT_F swRc = D2D1::RectF(x, top + 14.0f * s, x + 16.0f * s, top + 30.0f * s);
            DrawCheckerRect(swRc, th.isDark, 4.0f * s);
            SetColor(BgraToD2D(pxCol));
            m_d2dContext->FillRectangle(swRc, m_brush.Get());
            SetColor(th.border);
            m_d2dContext->DrawRectangle(swRc, m_brush.Get(), 1.0f);
            DrawTextStr(ColorConv::BgraToHex(pxCol, true), D2D1::RectF(x + 24.0f * s, top + 13.0f * s, x + ctxW - 4.0f * s, top + 31.0f * s),
                        m_fmtMono.Get(), th.text);
        } else {
            labelVal(x, top + 13.0f * s, L"Hover canvas to inspect pixel");
        }
        smallChip(D2D1::RectF(x, top + 42.0f * s, x + 88.0f * s, top + 66.0f * s), L"Auto-Return", tools.eyedropperAutoReturn, UiHitId::CtxToggle1, -1, L"Return to previous tool after picking");
        labelVal(x + 96.0f * s, top + 45.0f * s, L"L: Col 1  R: Col 2");
    } else if (at == ToolType::Zoom) {
        labelVal(x, top + 13.0f * s, L"Click: Zoom In   Right-click: Out");
        static const wchar_t* const kZLabels[5] = { L"Fit", L"50%", L"100%", L"200%", L"400%" };
        static const float kZWidths[5] = { 32.0f, 36.0f, 42.0f, 42.0f, 42.0f };
        static const float kZVals[5] = { 0.0f, 0.5f, 1.0f, 2.0f, 4.0f };
        float zx = x;
        for (int i = 0; i < 5; ++i) {
            float zw = kZWidths[i] * s;
            bool isCur = (i > 0 && std::fabs(state.zoom - kZVals[i]) < 0.005f);
            smallChip(D2D1::RectF(zx, top + 42.0f * s, zx + zw, top + 66.0f * s), kZLabels[i], isCur, UiHitId::CtxZoomPreset, i);
            zx += zw + 3.0f * s;
        }
    }

    x += ctxW;
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(x, top + 10.0f * s), D2D1::Point2F(x, top + h - 10.0f * s), m_brush.Get(), 1.0f);
    x += (compact ? 8.0f : 12.0f) * s;

    // Subtle inner contrast hairline so dark swatches remain sharply legible in Dark Mode
    D2D1_COLOR_F swatchInner = th.isDark ? D2D1::ColorF(1, 1, 1, 0.18f) : D2D1::ColorF(0, 0, 0, 0.12f);

    // Color 1 & Color 2 swatches + swap
    float swSz = (compact ? 32.0f : 36.0f) * s;
    D2D1_RECT_F c1Rc = D2D1::RectF(x, top + 12.0f * s, x + swSz, top + 12.0f * s + swSz);
    DrawCheckerRect(c1Rc, th.isDark, 6.0f * s);
    SetColor(BgraToD2D(tools.primaryColor));
    m_d2dContext->FillRectangle(c1Rc, m_brush.Get());
    SetColor(swatchInner);
    m_d2dContext->DrawRectangle(D2D1::RectF(c1Rc.left + 1.5f, c1Rc.top + 1.5f, c1Rc.right - 1.5f, c1Rc.bottom - 1.5f), m_brush.Get(), 1.0f);
    SetColor(tools.editingColorSlot == 0 ? th.accent : th.border);
    m_d2dContext->DrawRectangle(c1Rc, m_brush.Get(), tools.editingColorSlot == 0 ? 2.5f * s : 1.0f);
    AddHit(UiHitId::ColorSlot1, c1Rc);
    if ((state.activeModal == ActiveModal::None) && PtInR(state.mousePt, c1Rc)) {
        m_hoveredTooltip = L"Color 1 (Left-Click)  " + ColorConv::BgraToHex(tools.primaryColor, true);
        m_hoveredTooltipAnchor = c1Rc;
    }
    DrawTextStr(L"1", D2D1::RectF(c1Rc.left, c1Rc.bottom + 2.0f * s, c1Rc.right, c1Rc.bottom + 18.0f * s),
                tools.editingColorSlot == 0 ? m_fmtBold.Get() : m_fmtSmall.Get(),
                tools.editingColorSlot == 0 ? th.accent : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

    float c2x = x + swSz + (compact ? 4.0f : 6.0f) * s;
    D2D1_RECT_F c2Rc = D2D1::RectF(c2x, top + 12.0f * s, c2x + swSz, top + 12.0f * s + swSz);
    DrawCheckerRect(c2Rc, th.isDark, 6.0f * s);
    SetColor(BgraToD2D(tools.secondaryColor));
    m_d2dContext->FillRectangle(c2Rc, m_brush.Get());
    SetColor(swatchInner);
    m_d2dContext->DrawRectangle(D2D1::RectF(c2Rc.left + 1.5f, c2Rc.top + 1.5f, c2Rc.right - 1.5f, c2Rc.bottom - 1.5f), m_brush.Get(), 1.0f);
    SetColor(tools.editingColorSlot == 1 ? th.accent : th.border);
    m_d2dContext->DrawRectangle(c2Rc, m_brush.Get(), tools.editingColorSlot == 1 ? 2.5f * s : 1.0f);
    AddHit(UiHitId::ColorSlot2, c2Rc);
    if ((state.activeModal == ActiveModal::None) && PtInR(state.mousePt, c2Rc)) {
        m_hoveredTooltip = L"Color 2 (Right-Click)  " + ColorConv::BgraToHex(tools.secondaryColor, true);
        m_hoveredTooltipAnchor = c2Rc;
    }
    DrawTextStr(L"2", D2D1::RectF(c2Rc.left, c2Rc.bottom + 2.0f * s, c2Rc.right, c2Rc.bottom + 18.0f * s),
                tools.editingColorSlot == 1 ? m_fmtBold.Get() : m_fmtSmall.Get(),
                tools.editingColorSlot == 1 ? th.accent : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

    float swapX = c2x + swSz + (compact ? 4.0f : 6.0f) * s;
    D2D1_RECT_F swapRc = D2D1::RectF(swapX, top + 12.0f * s, swapX + 24.0f * s, top + 36.0f * s);
    bool swapHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, swapRc);
    DrawRoundRect(swapRc, 4.0f * s, swapHov ? th.controlHover : th.controlBg, th.border, 1.0f);
    DrawTextStr(L"⇄", swapRc, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ColorSwap, swapRc);
    if (swapHov) { m_hoveredTooltip = L"Swap Color 1 & 2 (X)"; m_hoveredTooltipAnchor = swapRc; }

    // 20-color palette (2 rows x 10 cols), dynamically sized to fit all ribbon groups cleanly at 1280px
    x = swapX + (compact ? 26.0f : 30.0f) * s;
    const auto& pal = ToolState::GetDefaultPalette();
    float pSz = (compact ? 19.0f : 22.0f) * s;
    float pGap = 3.0f * s;
    float palTop = top + (h - (2.0f * pSz + pGap)) * 0.5f;
    for (int i = 0; i < 20; ++i) {
        int col = i % 10;
        int row = i / 10;
        D2D1_RECT_F prc = D2D1::RectF(x + col * (pSz + pGap), palTop + row * (pSz + pGap),
                                      x + col * (pSz + pGap) + pSz, palTop + row * (pSz + pGap) + pSz);
        DrawCheckerRect(prc, th.isDark, 6.0f * s);
        SetColor(BgraToD2D(pal[i]));
        m_d2dContext->FillRectangle(prc, m_brush.Get());
        SetColor(swatchInner);
        m_d2dContext->DrawRectangle(D2D1::RectF(prc.left + 1.0f, prc.top + 1.0f, prc.right - 1.0f, prc.bottom - 1.0f), m_brush.Get(), 1.0f);
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, prc);
        SetColor(hov ? th.accent : th.border);
        m_d2dContext->DrawRectangle(prc, m_brush.Get(), hov ? 2.0f : 1.0f);
        AddHit(UiHitId::PaletteSwatch, prc, i);
    }

    // Edit Colors button (Rainbow HSV Color Wheel + baseline "Edit" caption)
    float editX = x + 10 * (pSz + pGap) + (compact ? 6.0f : 8.0f) * s;
    float editSz = swSz;
    D2D1_RECT_F editRc = D2D1::RectF(editX, top + 12.0f * s, editX + editSz, top + 12.0f * s + editSz);
    D2D1_RECT_F editHitRc = D2D1::RectF(editRc.left, editRc.top, editRc.right, editRc.bottom + 16.0f * s);
    bool edHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, editHitRc);
    DrawRoundRect(editRc, 6.0f * s, edHov ? th.controlHover : th.controlBg, edHov ? th.accent : th.border, 1.0f);

    float wheelPad = 4.0f * s;
    D2D1_RECT_F wheelRc = D2D1::RectF(editRc.left + wheelPad, editRc.top + wheelPad, editRc.right - wheelPad, editRc.bottom - wheelPad);
    float wcx = (wheelRc.left + wheelRc.right) * 0.5f;
    float wcy = (wheelRc.top + wheelRc.bottom) * 0.5f;
    float dotR = (editSz - wheelPad * 2.0f) * 0.21f;

    // Subtle checkerboard backing inside center dot so alpha shows clearly
    uint32_t activeCol = (tools.editingColorSlot == 0) ? tools.primaryColor : tools.secondaryColor;
    D2D1_ELLIPSE dotEl = D2D1::Ellipse(D2D1::Point2F(wcx, wcy), dotR, dotR);
    ID2D1BitmapBrush* chkBr = th.isDark ? m_checkerBrushDark.Get() : m_checkerBrushLight.Get();
    if (chkBr) {
        chkBr->SetTransform(D2D1::Matrix3x2F::Translation(std::floor(wcx - dotR), std::floor(wcy - dotR)));
        m_d2dContext->FillEllipse(dotEl, chkBr);
    }
    SetColor(BgraToD2D(activeCol));
    m_d2dContext->FillEllipse(dotEl, m_brush.Get());
    SetColor(swatchInner);
    m_d2dContext->DrawEllipse(dotEl, m_brush.Get(), 1.0f);

    if (m_colorWheelBitmap) {
        m_d2dContext->DrawBitmap(m_colorWheelBitmap.Get(), wheelRc, 1.0f, D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC);
    }

    DrawTextStr(L"Edit", D2D1::RectF(editRc.left - 4.0f * s, editRc.bottom + 2.0f * s, editRc.right + 4.0f * s, editRc.bottom + 18.0f * s),
                m_fmtSmall.Get(), edHov ? th.accent : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ColorEditBtn, editHitRc);
    if (edHov) {
        m_hoveredTooltip = L"Open RGBA / Hex Color Picker";
        m_hoveredTooltipAnchor = editRc;
    }

    // Recent custom colors strip (2 rows x 3 cols) when space allows
    float nextX = editX + editSz + 8.0f * s;
    float recNeed = 3.0f * (pSz + pGap) + 8.0f * s;
    if (!tools.recentColors.empty() && nextX + recNeed < static_cast<float>(m_width)) {
        for (size_t i = 0; i < tools.recentColors.size() && i < 6; ++i) {
            int col = static_cast<int>(i % 3);
            int row = static_cast<int>(i / 3);
            D2D1_RECT_F rrc = D2D1::RectF(nextX + col * (pSz + pGap), palTop + row * (pSz + pGap),
                                          nextX + col * (pSz + pGap) + pSz, palTop + row * (pSz + pGap) + pSz);
            DrawCheckerRect(rrc, th.isDark, 6.0f * s);
            SetColor(BgraToD2D(tools.recentColors[i]));
            m_d2dContext->FillRectangle(rrc, m_brush.Get());
            SetColor(swatchInner);
            m_d2dContext->DrawRectangle(D2D1::RectF(rrc.left + 1.0f, rrc.top + 1.0f, rrc.right - 1.0f, rrc.bottom - 1.0f), m_brush.Get(), 1.0f);
            bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rrc);
            SetColor(hov ? th.accent : th.border);
            m_d2dContext->DrawRectangle(rrc, m_brush.Get(), hov ? 2.0f : 1.0f);
            AddHit(UiHitId::RecentColorSwatch, rrc, static_cast<int>(i));
            if (hov) {
                m_hoveredTooltip = L"Recent " + ColorConv::BgraToHex(tools.recentColors[i], true);
                m_hoveredTooltipAnchor = rrc;
            }
        }
        nextX += recNeed;
    }

    // Quick Image Actions group (fills the right side of the ribbon cleanly when space allows)
    float qBtnW = 32.0f * s;
    float qBtnH = 32.0f * s;
    float qGap = 4.0f * s;
    float qGroupW = 14.0f * s + 5.0f * qBtnW + 4.0f * qGap;
    if (nextX + qGroupW < static_cast<float>(m_width) - 10.0f * s) {
        float sepX = nextX + 4.0f * s;
        SetColor(th.border);
        m_d2dContext->DrawLine(D2D1::Point2F(sepX, top + 10.0f * s), D2D1::Point2F(sepX, top + h - 10.0f * s), m_brush.Get(), 1.0f);
        float qx = sepX + 10.0f * s;
        float qy = top + 14.0f * s;
        DrawTextStr(L"Image", D2D1::RectF(qx, qy + qBtnH + 3.0f * s, qx + 5 * qBtnW + 4 * qGap, qy + qBtnH + 19.0f * s),
                    m_fmtSmall.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

        auto drawQuickImgIcon = [&](UiHitId id, const wchar_t* tip, bool enabled, int kind) {
            D2D1_RECT_F qrc = D2D1::RectF(qx, qy, qx + qBtnW, qy + qBtnH);
            bool rawHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, qrc);
            bool hov = enabled && rawHov;
            DrawRoundRect(qrc, 5.0f * s, hov ? th.controlHover : th.controlBg, hov ? th.accent : th.border, 1.0f);
            if (rawHov && tip) { m_hoveredTooltip = tip; m_hoveredTooltipAnchor = qrc; }
            if (enabled) AddHit(id, qrc);

            D2D1_COLOR_F ic = enabled ? th.text : th.textMuted;
            D2D1_COLOR_F icFill = D2D1::ColorF(ic.r, ic.g, ic.b, ic.a * 0.34f);
            float iconSize = 19.0f * s;
            float sc = iconSize / 24.0f;
            float ox = (qrc.left + qrc.right - iconSize) * 0.5f;
            float oy = (qrc.top + qrc.bottom - iconSize) * 0.5f;
            D2D1_MATRIX_3X2_F prev;
            m_d2dContext->GetTransform(&prev);
            m_d2dContext->SetTransform(D2D1::Matrix3x2F::Scale(sc, sc) * D2D1::Matrix3x2F::Translation(ox, oy) * prev);
            SetColor(ic);
            ID2D1StrokeStyle* rs = m_roundStrokeStyle.Get();
            if (kind == 0) { // Resize
                m_d2dContext->DrawRectangle(D2D1::RectF(4, 10, 14, 20), m_brush.Get(), 1.8f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(13, 11), D2D1::Point2F(20, 4), m_brush.Get(), 1.8f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(15, 4), D2D1::Point2F(20, 4), m_brush.Get(), 1.8f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(20, 4), D2D1::Point2F(20, 9), m_brush.Get(), 1.8f, rs);
            } else if (kind == 1) { // Crop
                m_d2dContext->DrawLine(D2D1::Point2F(7, 3), D2D1::Point2F(7, 17), m_brush.Get(), 1.9f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(7, 17), D2D1::Point2F(21, 17), m_brush.Get(), 1.9f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(3, 7), D2D1::Point2F(17, 7), m_brush.Get(), 1.9f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(17, 7), D2D1::Point2F(17, 21), m_brush.Get(), 1.9f, rs);
            } else if (kind == 2) { // Rotate 90 CW
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo))) {
                    ComPtr<ID2D1GeometrySink> snk;
                    if (SUCCEEDED(geo->Open(&snk))) {
                        snk->BeginFigure(D2D1::Point2F(12, 19), D2D1_FIGURE_BEGIN_HOLLOW);
                        snk->AddArc(D2D1::ArcSegment(D2D1::Point2F(5, 12), D2D1::SizeF(7, 7), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                        snk->AddArc(D2D1::ArcSegment(D2D1::Point2F(12, 5), D2D1::SizeF(7, 7), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                        snk->AddArc(D2D1::ArcSegment(D2D1::Point2F(18.5f, 9.5f), D2D1::SizeF(7, 7), 0, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
                        snk->EndFigure(D2D1_FIGURE_END_OPEN);
                        snk->Close();
                        m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), 1.9f, rs);
                    }
                }
                m_d2dContext->DrawLine(D2D1::Point2F(14.5f, 9.0f), D2D1::Point2F(18.5f, 9.5f), m_brush.Get(), 1.9f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(19.0f, 5.4f), D2D1::Point2F(18.5f, 9.5f), m_brush.Get(), 1.9f, rs);
            } else if (kind == 3) { // Flip Horizontal
                m_d2dContext->DrawLine(D2D1::Point2F(12, 3), D2D1::Point2F(12, 21), m_brush.Get(), 1.5f, m_dashedStyle.Get());
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo))) {
                    ComPtr<ID2D1GeometrySink> snk;
                    if (SUCCEEDED(geo->Open(&snk))) {
                        snk->BeginFigure(D2D1::Point2F(4, 17), D2D1_FIGURE_BEGIN_FILLED);
                        snk->AddLine(D2D1::Point2F(9, 7));
                        snk->AddLine(D2D1::Point2F(9, 17));
                        snk->EndFigure(D2D1_FIGURE_END_CLOSED);
                        snk->Close();
                        SetColor(icFill);
                        m_d2dContext->FillGeometry(geo.Get(), m_brush.Get());
                        SetColor(ic);
                        m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), 1.8f, rs);
                    }
                }
                m_d2dContext->DrawLine(D2D1::Point2F(20, 17), D2D1::Point2F(15, 7), m_brush.Get(), 1.8f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(15, 7), D2D1::Point2F(15, 17), m_brush.Get(), 1.8f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(15, 17), D2D1::Point2F(20, 17), m_brush.Get(), 1.8f, rs);
            } else if (kind == 4) { // Flip Vertical
                m_d2dContext->DrawLine(D2D1::Point2F(3, 12), D2D1::Point2F(21, 12), m_brush.Get(), 1.5f, m_dashedStyle.Get());
                ComPtr<ID2D1PathGeometry> geo;
                if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo))) {
                    ComPtr<ID2D1GeometrySink> snk;
                    if (SUCCEEDED(geo->Open(&snk))) {
                        snk->BeginFigure(D2D1::Point2F(7, 4), D2D1_FIGURE_BEGIN_FILLED);
                        snk->AddLine(D2D1::Point2F(17, 9));
                        snk->AddLine(D2D1::Point2F(7, 9));
                        snk->EndFigure(D2D1_FIGURE_END_CLOSED);
                        snk->Close();
                        SetColor(icFill);
                        m_d2dContext->FillGeometry(geo.Get(), m_brush.Get());
                        SetColor(ic);
                        m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), 1.8f, rs);
                    }
                }
                m_d2dContext->DrawLine(D2D1::Point2F(7, 20), D2D1::Point2F(17, 15), m_brush.Get(), 1.8f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(17, 15), D2D1::Point2F(7, 15), m_brush.Get(), 1.8f, rs);
                m_d2dContext->DrawLine(D2D1::Point2F(7, 15), D2D1::Point2F(7, 20), m_brush.Get(), 1.8f, rs);
            }
            m_d2dContext->SetTransform(prev);
            qx += qBtnW + qGap;
        };

        drawQuickImgIcon(UiHitId::QuickImgResize, L"Resize Image / Canvas (Ctrl+E)", true, 0);
        drawQuickImgIcon(UiHitId::QuickImgCrop,   tools.selection.active ? L"Crop to Selection" : L"Crop to Selection (select an area first)", tools.selection.active, 1);
        drawQuickImgIcon(UiHitId::QuickImgRotCW,  L"Rotate 90° Clockwise", true, 2);
        drawQuickImgIcon(UiHitId::QuickImgFlipH,  L"Flip Horizontal", true, 3);
        drawQuickImgIcon(UiHitId::QuickImgFlipV,  L"Flip Vertical", true, 4);
    }
}

void D2DRenderer::RenderFontDropdown(const ToolState& tools, const RenderState& state, const ThemeColors& th) {
    if (!m_dwriteFactory) return;
    float s = m_dpiScale;
    D2D1_RECT_F anchor = GetHitRect(UiHitId::CtxFontCycle);
    if (anchor.right <= anchor.left) return;

    const auto& fams = ToolState::GetSystemFontFamilies(m_dwriteFactory.Get());
    if (fams.empty()) return;

    constexpr int kVisRows = 10;
    int total = static_cast<int>(fams.size());
    int vis = std::min(total, kVisRows);
    int scroll = std::clamp(state.fontDropdownScroll, 0, std::max(0, total - vis));

    float rowH = 26.0f * s;
    float popW = 228.0f * s;
    float popH = vis * rowH + 6.0f * s;
    float px = std::clamp(anchor.left, 6.0f * s, std::max(6.0f * s, static_cast<float>(m_width) - popW - 6.0f * s));
    float py = anchor.bottom + 4.0f * s;

    D2D1_RECT_F sh = D2D1::RectF(px + 2 * s, py + 3 * s, px + popW + 2 * s, py + popH + 3 * s);
    DrawRoundRect(sh, 6 * s, D2D1::ColorF(0, 0, 0, th.isDark ? 0.45f : 0.2f), D2D1::ColorF(0, 0, 0, 0), 0);

    D2D1_RECT_F card = D2D1::RectF(px, py, px + popW, py + popH);
    DrawRoundRect(card, 6 * s, th.cardBg, th.accent, 1.2f);
    AddHit(UiHitId::FontDropList, card);

    float sbW = (total > vis) ? 8.0f * s : 0.0f;
    m_d2dContext->PushAxisAlignedClip(D2D1::RectF(card.left + 2, card.top + 2, card.right - 2, card.bottom - 2), D2D1_ANTIALIAS_MODE_ALIASED);
    for (int i = 0; i < vis; ++i) {
        int idx = scroll + i;
        D2D1_RECT_F ir = D2D1::RectF(card.left + 3 * s, card.top + 3 * s + i * rowH, card.right - 3 * s - sbW, card.top + 3 * s + (i + 1) * rowH);
        bool isCur = (_wcsicmp(fams[idx].c_str(), tools.textEditor.fontFamily.c_str()) == 0);
        bool hov = PtInR(state.mousePt, ir);
        if (isCur || hov) {
            DrawRoundRect(ir, 4 * s, isCur ? th.controlActive : th.controlHover, D2D1::ColorF(0, 0, 0, 0), 0);
        }
        if (isCur) {
            DrawTextStr(L"✓", D2D1::RectF(ir.left + 6 * s, ir.top, ir.left + 22 * s, ir.bottom), m_fmtSmall.Get(), th.isDark ? th.accentHover : th.accent);
        }
        ComPtr<IDWriteTextFormat> ff;
        if (SUCCEEDED(m_dwriteFactory->CreateTextFormat(fams[idx].c_str(), nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                                        DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.5f * s, L"", &ff))) {
            ff->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            ff->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        }
        DrawTextStr(fams[idx], D2D1::RectF(ir.left + 22 * s, ir.top, ir.right - 4 * s, ir.bottom),
                    ff ? ff.Get() : m_fmtUi.Get(), isCur ? (th.isDark ? th.accentHover : th.accent) : th.text);
        AddHit(UiHitId::FontDropItem, ir, idx);
    }
    m_d2dContext->PopAxisAlignedClip();

    if (total > vis) {
        D2D1_RECT_F tr = D2D1::RectF(card.right - sbW - 2 * s, card.top + 4 * s, card.right - 3 * s, card.bottom - 4 * s);
        float thRatio = std::clamp(static_cast<float>(vis) / static_cast<float>(total), 0.1f, 0.9f);
        float trackH = tr.bottom - tr.top;
        float thumbH = std::max(18.0f * s, trackH * thRatio);
        float t = static_cast<float>(scroll) / static_cast<float>(std::max(1, total - vis));
        float ty = tr.top + t * (trackH - thumbH);
        DrawRoundRect(D2D1::RectF(tr.left, ty, tr.right, ty + thumbH), 3 * s, th.textMuted, D2D1::ColorF(0, 0, 0, 0), 0);
    }
}

void D2DRenderer::RenderViewport(Canvas& canvas, const ToolState& tools, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    D2D1_RECT_F vp = GetViewportRect();
    m_d2dContext->PushAxisAlignedClip(vp, D2D1_ANTIALIAS_MODE_ALIASED);

    D2D1_RECT_F cr = GetCanvasScreenRect(canvas, state.zoom, state.panX, state.panY);

    // Drop shadow
    D2D1_RECT_F sh = D2D1::RectF(cr.left + 4.0f * s, cr.top + 4.0f * s, cr.right + 4.0f * s, cr.bottom + 4.0f * s);
    SetColor(D2D1::ColorF(0, 0, 0, state.isDark ? 0.45f : 0.18f));
    m_d2dContext->FillRectangle(sh, m_brush.Get());

    // Checkerboard transparency backdrop behind canvas
    DrawCheckerRect(cr, state.isDark, 8.0f * s);

    if (m_canvasBitmap) {
        D2D1_INTERPOLATION_MODE interp = (state.zoom >= 1.0f)
            ? D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR
            : D2D1_INTERPOLATION_MODE_HIGH_QUALITY_CUBIC;
        m_d2dContext->DrawBitmap(m_canvasBitmap.Get(), cr, 1.0f, interp);
    }

    // Live shape preview (+ post-draw interactive bounding box & handles)
    if (tools.shapePreview.active) {
        const auto& sp = tools.shapePreview;
        DrawShapeGeometry(sp, cr.left, cr.top, state.zoom);

        if (sp.interactive && state.activeModal == ActiveModal::None) {
            D2D1_RECT_F bnd = sp.GetBounds();
            D2D1_RECT_F sbr = D2D1::RectF(cr.left + bnd.left * state.zoom, cr.top + bnd.top * state.zoom,
                                          cr.left + bnd.right * state.zoom, cr.top + bnd.bottom * state.zoom);
            D2D1_RECT_F padBox = D2D1::RectF(sbr.left - 6.0f * s, sbr.top - 6.0f * s,
                                             sbr.right + 6.0f * s, sbr.bottom + 6.0f * s);
            AddHit(UiHitId::ShapeHandle, padBox, 8); // 8 = drag interior to move shape

            float hs = 5.0f * s;
            auto drawH = [&](D2D1_POINT_2F pt, int idx, bool roundKnob = false) {
                D2D1_RECT_F hr = D2D1::RectF(pt.x - hs, pt.y - hs, pt.x + hs, pt.y + hs);
                if (roundKnob) {
                    SetColor(D2D1::ColorF(1, 1, 1, 1));
                    m_d2dContext->FillEllipse(D2D1::Ellipse(pt, hs, hs), m_brush.Get());
                    SetColor(th.accent);
                    m_d2dContext->DrawEllipse(D2D1::Ellipse(pt, hs, hs), m_brush.Get(), 1.4f);
                } else {
                    SetColor(D2D1::ColorF(1, 1, 1, 1));
                    m_d2dContext->FillRectangle(hr, m_brush.Get());
                    SetColor(th.accent);
                    m_d2dContext->DrawRectangle(hr, m_brush.Get(), 1.3f);
                }
                AddHit(UiHitId::ShapeHandle, hr, idx);
            };

            if (sp.tool == ToolType::Line || sp.tool == ToolType::Arrow) {
                drawH(D2D1::Point2F(cr.left + sp.x0 * state.zoom, cr.top + sp.y0 * state.zoom), 10, true);
                drawH(D2D1::Point2F(cr.left + sp.x1 * state.zoom, cr.top + sp.y1 * state.zoom), 11, true);
            } else if (sp.tool == ToolType::Curve) {
                D2D1_POINT_2F p0 = D2D1::Point2F(cr.left + sp.x0 * state.zoom,  cr.top + sp.y0 * state.zoom);
                D2D1_POINT_2F p1 = D2D1::Point2F(cr.left + sp.x1 * state.zoom,  cr.top + sp.y1 * state.zoom);
                D2D1_POINT_2F c1 = D2D1::Point2F(cr.left + sp.cx1 * state.zoom, cr.top + sp.cy1 * state.zoom);
                D2D1_POINT_2F c2 = D2D1::Point2F(cr.left + sp.cx2 * state.zoom, cr.top + sp.cy2 * state.zoom);
                SetColor(th.accent);
                m_d2dContext->DrawLine(p0, c1, m_brush.Get(), 1.1f, m_dashedStyle.Get());
                m_d2dContext->DrawLine(p1, c2, m_brush.Get(), 1.1f, m_dashedStyle.Get());
                drawH(p0, 10, false);
                drawH(p1, 11, false);
                drawH(c1, 12, true);
                drawH(c2, 13, true);
            } else {
                SetColor(D2D1::ColorF(1, 1, 1, 0.9f));
                m_d2dContext->DrawRectangle(sbr, m_brush.Get(), 1.2f);
                SetColor(th.accent);
                m_d2dContext->DrawRectangle(sbr, m_brush.Get(), 1.3f, m_dashedStyle.Get());
                float mx = (sbr.left + sbr.right) * 0.5f;
                float my = (sbr.top + sbr.bottom) * 0.5f;
                D2D1_POINT_2F pts[8] = {
                    { sbr.left, sbr.top }, { mx, sbr.top }, { sbr.right, sbr.top },
                    { sbr.right, my }, { sbr.right, sbr.bottom }, { mx, sbr.bottom },
                    { sbr.left, sbr.bottom }, { sbr.left, my }
                };
                for (int i = 0; i < 8; ++i) drawH(pts[i], i, false);
            }
        }
    }

    // Free-form Lasso live drag polyline preview
    if (tools.activeTool == ToolType::Select && tools.lassoPath.size() >= 2) {
        ComPtr<ID2D1PathGeometry> geo;
        if (SUCCEEDED(m_d2dFactory->CreatePathGeometry(&geo))) {
            ComPtr<ID2D1GeometrySink> sink;
            if (SUCCEEDED(geo->Open(&sink))) {
                sink->BeginFigure(D2D1::Point2F(cr.left + (tools.lassoPath[0].x + 0.5f) * state.zoom,
                                                cr.top  + (tools.lassoPath[0].y + 0.5f) * state.zoom),
                                  D2D1_FIGURE_BEGIN_HOLLOW);
                for (size_t i = 1; i < tools.lassoPath.size(); ++i) {
                    sink->AddLine(D2D1::Point2F(cr.left + (tools.lassoPath[i].x + 0.5f) * state.zoom,
                                                cr.top  + (tools.lassoPath[i].y + 0.5f) * state.zoom));
                }
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
                sink->Close();
                SetColor(D2D1::ColorF(1, 1, 1, 0.92f));
                m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), 1.5f);
                SetColor(th.accent);
                m_d2dContext->DrawGeometry(geo.Get(), m_brush.Get(), 1.5f, m_dashedStyle.Get());
            }
        }
    }

    // Floating selection
    if (tools.selection.active && tools.selection.w > 0 && tools.selection.h > 0) {
        D2D1_RECT_F sr = D2D1::RectF(
            cr.left + tools.selection.x * state.zoom,
            cr.top + tools.selection.y * state.zoom,
            cr.left + (tools.selection.x + tools.selection.w) * state.zoom,
            cr.top + (tools.selection.y + tools.selection.h) * state.zoom);

        if (tools.selection.lifted && !tools.selection.pixels.empty()) {
            if (!m_floatingBitmap || m_floatingW != tools.selection.w || m_floatingH != tools.selection.h ||
                m_floatingRevision != tools.selection.revision) {
                m_floatingBitmap.Reset();
                std::vector<uint32_t> pbgra(tools.selection.pixels.size());
                for (size_t i = 0; i < pbgra.size(); ++i) {
                    uint32_t p = tools.selection.pixels[i];
                    if (tools.selection.useTransparentKey && Pixel::SameRgb(p, tools.selection.keyColor) && Pixel::A(p) > 0) {
                        pbgra[i] = 0;
                    } else {
                        pbgra[i] = Pixel::ToPremultiplied(p);
                    }
                }
                D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
                    D2D1_BITMAP_OPTIONS_NONE,
                    D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                    96.0f, 96.0f);
                m_d2dContext->CreateBitmap(D2D1::SizeU(tools.selection.w, tools.selection.h), pbgra.data(),
                                           tools.selection.w * 4, &bp, &m_floatingBitmap);
                m_floatingW = tools.selection.w;
                m_floatingH = tools.selection.h;
                m_floatingRevision = tools.selection.revision;
            }
            if (m_floatingBitmap) {
                m_d2dContext->DrawBitmap(m_floatingBitmap.Get(), sr, 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            }
        }

        // Marching-ants border
        SetColor(D2D1::ColorF(1, 1, 1, 0.95f));
        m_d2dContext->DrawRectangle(sr, m_brush.Get(), 1.5f);
        SetColor(th.accent);
        m_d2dContext->DrawRectangle(sr, m_brush.Get(), 1.5f, m_dashedStyle.Get());

        // Selection 8 handles
        float hs = 5.0f * s;
        float mx = (sr.left + sr.right) * 0.5f;
        float my = (sr.top + sr.bottom) * 0.5f;
        D2D1_POINT_2F pts[8] = {
            { sr.left, sr.top }, { mx, sr.top }, { sr.right, sr.top },
            { sr.right, my }, { sr.right, sr.bottom }, { mx, sr.bottom },
            { sr.left, sr.bottom }, { sr.left, my }
        };
        for (int i = 0; i < 8; ++i) {
            D2D1_RECT_F hr = D2D1::RectF(pts[i].x - hs, pts[i].y - hs, pts[i].x + hs, pts[i].y + hs);
            SetColor(D2D1::ColorF(1, 1, 1, 1));
            m_d2dContext->FillRectangle(hr, m_brush.Get());
            SetColor(th.accent);
            m_d2dContext->DrawRectangle(hr, m_brush.Get(), 1.2f);
            AddHit(UiHitId::SelHandle, hr, i);
        }
    }

    // Active DirectWrite text editor box (with move bar + bottom-right resize grip)
    if (tools.textEditor.active) {
        const auto& ed = tools.textEditor;
        D2D1_RECT_F tr = D2D1::RectF(cr.left + ed.x * state.zoom, cr.top + ed.y * state.zoom,
                                     cr.left + (ed.x + ed.w) * state.zoom, cr.top + (ed.y + ed.h) * state.zoom);
        // Subtle move bar along top border
        float barH = 14.0f * s;
        D2D1_RECT_F moveBar = D2D1::RectF(tr.left, tr.top - barH, std::max(tr.left + 44.0f * s, tr.right), tr.top);
        DrawRoundRect(moveBar, 3.0f * s, th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
        DrawTextStr(L"Move Text", moveBar, m_fmtSmall.Get(), D2D1::ColorF(1, 1, 1, 0.95f), DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(UiHitId::TextBoxMove, moveBar);

        SetColor(th.accent);
        m_d2dContext->DrawRectangle(tr, m_brush.Get(), 1.5f, m_dashedStyle.Get());

        // Bottom-right resize grip
        float ghSz = 5.5f * s;
        D2D1_RECT_F grip = D2D1::RectF(tr.right - ghSz, tr.bottom - ghSz, tr.right + ghSz, tr.bottom + ghSz);
        SetColor(D2D1::ColorF(1, 1, 1, 1));
        m_d2dContext->FillRectangle(grip, m_brush.Get());
        SetColor(th.accent);
        m_d2dContext->DrawRectangle(grip, m_brush.Get(), 1.4f);
        AddHit(UiHitId::TextBoxResize, grip);

        ComPtr<IDWriteTextFormat> tf;
        DWRITE_FONT_WEIGHT fw = ed.bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL;
        DWRITE_FONT_STYLE fs = ed.italic ? DWRITE_FONT_STYLE_ITALIC : DWRITE_FONT_STYLE_NORMAL;
        if (SUCCEEDED(m_dwriteFactory->CreateTextFormat(ed.fontFamily.c_str(), nullptr, fw, fs,
                                                        DWRITE_FONT_STRETCH_NORMAL, ed.fontSize * state.zoom, L"", &tf))) {
            tf->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
            std::wstring display = ed.text;
            ComPtr<IDWriteTextLayout> layout;
            if (SUCCEEDED(m_dwriteFactory->CreateTextLayout(display.c_str(), static_cast<UINT32>(display.size()),
                                                            tf.Get(), std::max(1.0f, tr.right - tr.left),
                                                            std::max(1.0f, tr.bottom - tr.top), &layout))) {
                if (ed.underline && !display.empty()) {
                    DWRITE_TEXT_RANGE rng = { 0, static_cast<UINT32>(display.size()) };
                    layout->SetUnderline(TRUE, rng);
                }
                SetColor(BgraToD2D(ed.color));
                m_d2dContext->DrawTextLayout(D2D1::Point2F(tr.left + 4.0f * state.zoom, tr.top + 2.0f * state.zoom),
                                             layout.Get(), m_brush.Get());
                if (state.caretVisible) {
                    DWRITE_HIT_TEST_METRICS htm = {};
                    float cx = 0, cy = 0;
                    size_t cpos = std::min(ed.caretPos, display.size());
                    layout->HitTestTextPosition(static_cast<UINT32>(cpos), FALSE, &cx, &cy, &htm);
                    float gx = tr.left + 4.0f * state.zoom + cx;
                    float gy = tr.top + 2.0f * state.zoom + cy;
                    float gh = std::max(12.0f, htm.height);
                    SetColor(th.accent);
                    m_d2dContext->DrawLine(D2D1::Point2F(gx, gy), D2D1::Point2F(gx, gy + gh), m_brush.Get(), 2.0f);
                }
            }
        }
    }

    // Adaptive Grid (1px pixel grid when zoomed >= 4x; clean composition grid at lower zooms)
    if (state.zoom >= 8.0f || (state.showGrid && state.zoom >= 4.0f)) {
        SetColor(D2D1::ColorF(0.45f, 0.48f, 0.55f, 0.28f));
        int x0 = std::max(0, static_cast<int>(std::floor((vp.left - cr.left) / state.zoom)));
        int x1 = std::min(static_cast<int>(canvas.GetWidth()), static_cast<int>(std::ceil((vp.right - cr.left) / state.zoom)));
        int y0 = std::max(0, static_cast<int>(std::floor((vp.top - cr.top) / state.zoom)));
        int y1 = std::min(static_cast<int>(canvas.GetHeight()), static_cast<int>(std::ceil((vp.bottom - cr.top) / state.zoom)));
        float topY = std::max(vp.top, cr.top), botY = std::min(vp.bottom, cr.bottom);
        float leftX = std::max(vp.left, cr.left), rightX = std::min(vp.right, cr.right);
        for (int gx = x0; gx <= x1; ++gx) {
            float sx = std::floor(cr.left + gx * state.zoom) + 0.5f;
            m_d2dContext->DrawLine(D2D1::Point2F(sx, topY), D2D1::Point2F(sx, botY), m_brush.Get(), 1.0f);
        }
        for (int gy = y0; gy <= y1; ++gy) {
            float sy = std::floor(cr.top + gy * state.zoom) + 0.5f;
            m_d2dContext->DrawLine(D2D1::Point2F(leftX, sy), D2D1::Point2F(rightX, sy), m_brush.Get(), 1.0f);
        }
    } else if (state.showGrid) {
        static const int kGridSteps[] = { 10, 25, 50, 100, 200 };
        int step = 200;
        for (int st : kGridSteps) {
            if (st * state.zoom >= 24.0f * s) { step = st; break; }
        }
        int majorStep = step * 5;
        float topY = std::max(vp.top, cr.top), botY = std::min(vp.bottom, cr.bottom);
        float leftX = std::max(vp.left, cr.left), rightX = std::min(vp.right, cr.right);
        int maxW = static_cast<int>(canvas.GetWidth());
        int maxH = static_cast<int>(canvas.GetHeight());
        for (int gx = step; gx < maxW; gx += step) {
            float sx = std::floor(cr.left + gx * state.zoom) + 0.5f;
            if (sx < vp.left || sx > vp.right) continue;
            bool major = (gx % majorStep == 0);
            SetColor(D2D1::ColorF(0.38f, 0.44f, 0.54f, major ? 0.36f : 0.22f));
            m_d2dContext->DrawLine(D2D1::Point2F(sx, topY), D2D1::Point2F(sx, botY), m_brush.Get(), 1.0f);
        }
        for (int gy = step; gy < maxH; gy += step) {
            float sy = std::floor(cr.top + gy * state.zoom) + 0.5f;
            if (sy < vp.top || sy > vp.bottom) continue;
            bool major = (gy % majorStep == 0);
            SetColor(D2D1::ColorF(0.38f, 0.44f, 0.54f, major ? 0.36f : 0.22f));
            m_d2dContext->DrawLine(D2D1::Point2F(leftX, sy), D2D1::Point2F(rightX, sy), m_brush.Get(), 1.0f);
        }
    }

    // Canvas border + crisp 8 resize handles
    SetColor(th.border);
    m_d2dContext->DrawRectangle(cr, m_brush.Get(), 1.0f);
    if (state.activeModal == ActiveModal::None && !tools.textEditor.active &&
        !(tools.shapePreview.active && (tools.shapePreview.interactive || tools.shapePreview.buildingPolygon))) {
        float hs = 4.5f * s;
        float mx = (cr.left + cr.right) * 0.5f;
        float my = (cr.top + cr.bottom) * 0.5f;
        D2D1_POINT_2F hpts[8] = {
            { cr.left, cr.top }, { mx, cr.top }, { cr.right, cr.top },
            { cr.right, my }, { cr.right, cr.bottom }, { mx, cr.bottom },
            { cr.left, cr.bottom }, { cr.left, my }
        };
        for (int i = 0; i < 8; ++i) {
            D2D1_RECT_F hr = D2D1::RectF(hpts[i].x - hs, hpts[i].y - hs, hpts[i].x + hs, hpts[i].y + hs);
            SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f));
            m_d2dContext->FillRectangle(hr, m_brush.Get());
            SetColor(th.accent);
            m_d2dContext->DrawRectangle(hr, m_brush.Get(), 1.4f);
            AddHit(UiHitId::CanvasHandle, hr, i);
        }
    }

    // Live canvas handle resize preview rectangle
    if (state.resizingCanvas) {
        D2D1_RECT_F pr = D2D1::RectF(cr.left + state.resizePreviewRect.left * state.zoom,
                                     cr.top + state.resizePreviewRect.top * state.zoom,
                                     cr.left + state.resizePreviewRect.right * state.zoom,
                                     cr.top + state.resizePreviewRect.bottom * state.zoom);
        SetColor(th.accent);
        m_d2dContext->DrawRectangle(pr, m_brush.Get(), 1.8f, m_dashedStyle.Get());
    }

    // Brush / Eraser / Pencil cursor outline preview
    bool showCursorOutline = state.mouseInViewport && state.activeModal == ActiveModal::None &&
        (tools.activeTool == ToolType::Brush || tools.activeTool == ToolType::Eraser ||
         (tools.activeTool == ToolType::Pencil && (tools.pencilSize >= 3 || state.zoom >= 3.0f)));
    if (showCursorOutline) {
        float dia = (tools.activeTool == ToolType::Brush) ? tools.brushSize
            : (tools.activeTool == ToolType::Eraser ? tools.eraserSize : static_cast<float>(tools.pencilSize));
        float r = std::max(2.0f, dia * 0.5f * state.zoom);
        D2D1_POINT_2F mp = D2D1::Point2F(static_cast<float>(state.mousePt.x), static_cast<float>(state.mousePt.y));
        bool square = (tools.activeTool == ToolType::Eraser && !tools.eraserRound) ||
                      (tools.activeTool == ToolType::Pencil && !tools.pencilAntiAlias);
        SetColor(D2D1::ColorF(1, 1, 1, 0.8f));
        if (square) {
            m_d2dContext->DrawRectangle(D2D1::RectF(mp.x - r, mp.y - r, mp.x + r, mp.y + r), m_brush.Get(), 1.0f);
            SetColor(D2D1::ColorF(0, 0, 0, 0.65f));
            m_d2dContext->DrawRectangle(D2D1::RectF(mp.x - r - 1, mp.y - r - 1, mp.x + r + 1, mp.y + r + 1), m_brush.Get(), 1.0f);
        } else {
            m_d2dContext->DrawEllipse(D2D1::Ellipse(mp, r, r), m_brush.Get(), 1.0f);
            SetColor(D2D1::ColorF(0, 0, 0, 0.65f));
            m_d2dContext->DrawEllipse(D2D1::Ellipse(mp, r + 1, r + 1), m_brush.Get(), 1.0f);
        }
    }

    // Eyedropper 9x9 Magnifier Loupe
    if (tools.activeTool == ToolType::Eyedropper && state.mouseInViewport &&
        state.activeModal == ActiveModal::None &&
        state.cursorCanvasX >= 0 && state.cursorCanvasY >= 0 &&
        state.cursorCanvasX < static_cast<int>(canvas.GetWidth()) &&
        state.cursorCanvasY < static_cast<int>(canvas.GetHeight())) {
        constexpr int kGrid = 9;
        constexpr int kHalf = kGrid / 2;
        float cell = 11.0f * s;
        float gridSz = kGrid * cell;
        float pad = 5.0f * s;
        float footH = 20.0f * s;
        float boxW = gridSz + pad * 2.0f;
        float boxH = gridSz + pad * 2.0f + footH;

        float lx = static_cast<float>(state.mousePt.x) + 18.0f * s;
        float ly = static_cast<float>(state.mousePt.y) + 18.0f * s;
        if (lx + boxW > vp.right - 8.0f * s) lx = static_cast<float>(state.mousePt.x) - boxW - 16.0f * s;
        if (ly + boxH > vp.bottom - 8.0f * s) ly = static_cast<float>(state.mousePt.y) - boxH - 16.0f * s;
        lx = std::max(vp.left + 4.0f * s, lx);
        ly = std::max(vp.top + 4.0f * s, ly);

        D2D1_RECT_F shRc = D2D1::RectF(lx + 2 * s, ly + 3 * s, lx + boxW + 2 * s, ly + boxH + 3 * s);
        DrawRoundRect(shRc, 7 * s, D2D1::ColorF(0, 0, 0, th.isDark ? 0.5f : 0.22f), D2D1::ColorF(0, 0, 0, 0), 0);

        D2D1_RECT_F cardRc = D2D1::RectF(lx, ly, lx + boxW, ly + boxH);
        DrawRoundRect(cardRc, 7 * s, th.cardBg, th.border, 1.2f);

        float gx0 = lx + pad;
        float gy0 = ly + pad;
        DrawCheckerRect(D2D1::RectF(gx0, gy0, gx0 + gridSz, gy0 + gridSz), th.isDark, 5.5f * s);

        int cw = static_cast<int>(canvas.GetWidth());
        int ch = static_cast<int>(canvas.GetHeight());
        for (int dy = -kHalf; dy <= kHalf; ++dy) {
            for (int dx = -kHalf; dx <= kHalf; ++dx) {
                int px = state.cursorCanvasX + dx;
                int py = state.cursorCanvasY + dy;
                D2D1_RECT_F prc = D2D1::RectF(gx0 + (dx + kHalf) * cell, gy0 + (dy + kHalf) * cell,
                                              gx0 + (dx + kHalf + 1) * cell, gy0 + (dy + kHalf + 1) * cell);
                if (px >= 0 && py >= 0 && px < cw && py < ch) {
                    uint32_t col = canvas.GetPixel(px, py);
                    if (Pixel::A(col) > 0) {
                        SetColor(BgraToD2D(col));
                        m_d2dContext->FillRectangle(prc, m_brush.Get());
                    }
                } else {
                    SetColor(D2D1::ColorF(th.workspaceBg.r, th.workspaceBg.g, th.workspaceBg.b, 0.85f));
                    m_d2dContext->FillRectangle(prc, m_brush.Get());
                }
                SetColor(D2D1::ColorF(0.5f, 0.5f, 0.55f, 0.22f));
                m_d2dContext->DrawRectangle(prc, m_brush.Get(), 0.8f);
            }
        }

        // Center target pixel double-contrast highlight
        D2D1_RECT_F centerRc = D2D1::RectF(gx0 + kHalf * cell, gy0 + kHalf * cell,
                                           gx0 + (kHalf + 1) * cell, gy0 + (kHalf + 1) * cell);
        SetColor(D2D1::ColorF(0, 0, 0, 0.9f));
        m_d2dContext->DrawRectangle(D2D1::RectF(centerRc.left - 1, centerRc.top - 1, centerRc.right + 1, centerRc.bottom + 1), m_brush.Get(), 1.2f);
        SetColor(D2D1::ColorF(1, 1, 1, 1.0f));
        m_d2dContext->DrawRectangle(centerRc, m_brush.Get(), 1.4f);

        SetColor(th.border);
        m_d2dContext->DrawRectangle(D2D1::RectF(gx0, gy0, gx0 + gridSz, gy0 + gridSz), m_brush.Get(), 1.0f);

        uint32_t centerCol = canvas.GetPixel(state.cursorCanvasX, state.cursorCanvasY);
        DrawTextStr(ColorConv::BgraToHex(centerCol, true),
                    D2D1::RectF(lx + 4 * s, gy0 + gridSz + 2 * s, lx + boxW - 4 * s, ly + boxH - 2 * s),
                    m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    m_d2dContext->PopAxisAlignedClip();
}

void D2DRenderer::RenderRulers(const Canvas& canvas, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    float rSz = GetRulerSize();
    float barTop = m_fullScreen ? 0.0f : (GetMenuBarHeight() + GetRibbonHeight());
    float statusTop = static_cast<float>(m_height) - (m_fullScreen ? 0.0f : GetStatusBarHeight());
    D2D1_RECT_F cr = GetCanvasScreenRect(canvas, state.zoom, state.panX, state.panY);

    // Choose adaptive major tick step in canvas pixels (>= 54 screen px apart)
    static const int kSteps[] = { 1, 2, 5, 10, 25, 50, 100, 200, 250, 500, 1000, 2000 };
    int majorStep = 100;
    for (int st : kSteps) {
        if (st * state.zoom >= 54.0f * s) { majorStep = st; break; }
    }
    int minorStep = std::max(1, majorStep / 5);

    // Top ruler background
    D2D1_RECT_F topRc = D2D1::RectF(rSz, barTop, static_cast<float>(m_width), barTop + rSz);
    SetColor(th.chromeBg);
    m_d2dContext->FillRectangle(topRc, m_brush.Get());
    m_d2dContext->PushAxisAlignedClip(topRc, D2D1_ANTIALIAS_MODE_ALIASED);

    int startX = static_cast<int>(std::floor((rSz - cr.left) / state.zoom / minorStep)) * minorStep;
    int endX = static_cast<int>(std::ceil((m_width - cr.left) / state.zoom));
    for (int gx = startX; gx <= endX; gx += minorStep) {
        float sx = std::floor(cr.left + gx * state.zoom) + 0.5f;
        bool isMajor = (gx % majorStep == 0);
        float tickTop = isMajor ? (barTop + 3.0f * s) : (barTop + rSz - 6.0f * s);
        SetColor(th.textMuted);
        m_d2dContext->DrawLine(D2D1::Point2F(sx, tickTop), D2D1::Point2F(sx, barTop + rSz), m_brush.Get(), 1.0f);
        if (isMajor) {
            DrawTextStr(std::to_wstring(gx), D2D1::RectF(sx + 3.0f * s, barTop, sx + 52.0f * s, barTop + rSz - 4.0f * s),
                        m_fmtSmall.Get(), th.textMuted);
        }
    }
    if (state.mouseInViewport) {
        float mx = std::floor(static_cast<float>(state.mousePt.x)) + 0.5f;
        SetColor(th.accent);
        m_d2dContext->DrawLine(D2D1::Point2F(mx, barTop), D2D1::Point2F(mx, barTop + rSz), m_brush.Get(), 1.5f);
    }
    m_d2dContext->PopAxisAlignedClip();

    // Left ruler background
    D2D1_RECT_F leftRc = D2D1::RectF(0.0f, barTop + rSz, rSz, statusTop);
    SetColor(th.chromeBg);
    m_d2dContext->FillRectangle(leftRc, m_brush.Get());
    m_d2dContext->PushAxisAlignedClip(leftRc, D2D1_ANTIALIAS_MODE_ALIASED);

    int startY = static_cast<int>(std::floor((barTop + rSz - cr.top) / state.zoom / minorStep)) * minorStep;
    int endY = static_cast<int>(std::ceil((statusTop - cr.top) / state.zoom));
    for (int gy = startY; gy <= endY; gy += minorStep) {
        float sy = std::floor(cr.top + gy * state.zoom) + 0.5f;
        bool isMajor = (gy % majorStep == 0);
        float tickLeft = isMajor ? (3.0f * s) : (rSz - 6.0f * s);
        SetColor(th.textMuted);
        m_d2dContext->DrawLine(D2D1::Point2F(tickLeft, sy), D2D1::Point2F(rSz, sy), m_brush.Get(), 1.0f);
        if (isMajor) {
            D2D1_MATRIX_3X2_F prev;
            m_d2dContext->GetTransform(&prev);
            m_d2dContext->SetTransform(D2D1::Matrix3x2F::Rotation(-90.0f, D2D1::Point2F(rSz * 0.5f, sy)) * prev);
            DrawTextStr(std::to_wstring(gy), D2D1::RectF(rSz * 0.5f + 2.0f * s, sy - rSz * 0.5f, rSz * 0.5f + 48.0f * s, sy + rSz * 0.4f),
                        m_fmtSmall.Get(), th.textMuted);
            m_d2dContext->SetTransform(prev);
        }
    }
    if (state.mouseInViewport) {
        float my = std::floor(static_cast<float>(state.mousePt.y)) + 0.5f;
        SetColor(th.accent);
        m_d2dContext->DrawLine(D2D1::Point2F(0.0f, my), D2D1::Point2F(rSz, my), m_brush.Get(), 1.5f);
    }
    m_d2dContext->PopAxisAlignedClip();

    // Corner box + borders
    D2D1_RECT_F corner = D2D1::RectF(0.0f, barTop, rSz, barTop + rSz);
    SetColor(th.chromeBg);
    m_d2dContext->FillRectangle(corner, m_brush.Get());
    DrawTextStr(L"px", corner, m_fmtSmall.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(0.0f, barTop + rSz - 0.5f), D2D1::Point2F(static_cast<float>(m_width), barTop + rSz - 0.5f), m_brush.Get(), 1.0f);
    m_d2dContext->DrawLine(D2D1::Point2F(rSz - 0.5f, barTop), D2D1::Point2F(rSz - 0.5f, statusTop), m_brush.Get(), 1.0f);
}

void D2DRenderer::RenderScrollbars(const Canvas& canvas, const RenderState& state, const ThemeColors& th) {
    m_scrollH = ScrollBarMetrics{};
    m_scrollV = ScrollBarMetrics{};
    if (canvas.IsEmpty()) return;

    float s = m_dpiScale;
    D2D1_RECT_F vp = GetViewportRect();
    float vpW = vp.right - vp.left;
    float vpH = vp.bottom - vp.top;
    float sbThick = 10.0f * s;
    float pad = 3.0f * s;

    float maxPanX = 0.0f, maxPanY = 0.0f;
    GetMaxPan(canvas, state.zoom, maxPanX, maxPanY);
    bool needH = (maxPanX > 0.5f);
    bool needV = (maxPanY > 0.5f);

    if (needH) {
        float rightEnd = vp.right - (needV ? (sbThick + pad * 2.0f) : pad);
        D2D1_RECT_F tr = D2D1::RectF(vp.left + pad, vp.bottom - sbThick - pad, rightEnd, vp.bottom - pad);
        float trackW = tr.right - tr.left;
        if (trackW > 40.0f * s) {
            float ratio = std::clamp(vpW / (vpW + maxPanX * 2.0f), 0.08f, 0.85f);
            float thumbW = std::max(28.0f * s, trackW * ratio);
            float t = std::clamp(0.5f - (state.panX / (2.0f * maxPanX)), 0.0f, 1.0f);
            float tx = tr.left + t * (trackW - thumbW);
            D2D1_RECT_F thRc = D2D1::RectF(tx, tr.top + 1.0f, tx + thumbW, tr.bottom - 1.0f);

            bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, tr);
            DrawRoundRect(tr, sbThick * 0.5f, D2D1::ColorF(th.chromeBg.r, th.chromeBg.g, th.chromeBg.b, 0.55f), D2D1::ColorF(0, 0, 0, 0), 0);
            DrawRoundRect(thRc, (sbThick - 2.0f) * 0.5f, hov ? th.accent : th.textMuted, D2D1::ColorF(0, 0, 0, 0), 0);

            m_scrollH = ScrollBarMetrics{ true, tr, thRc, maxPanX };
            AddHit(UiHitId::ScrollH, tr);
        }
    }

    if (needV) {
        float botEnd = vp.bottom - (needH ? (sbThick + pad * 2.0f) : pad);
        D2D1_RECT_F tr = D2D1::RectF(vp.right - sbThick - pad, vp.top + pad, vp.right - pad, botEnd);
        float trackH = tr.bottom - tr.top;
        if (trackH > 40.0f * s) {
            float ratio = std::clamp(vpH / (vpH + maxPanY * 2.0f), 0.08f, 0.85f);
            float thumbH = std::max(28.0f * s, trackH * ratio);
            float t = std::clamp(0.5f - (state.panY / (2.0f * maxPanY)), 0.0f, 1.0f);
            float ty = tr.top + t * (trackH - thumbH);
            D2D1_RECT_F thRc = D2D1::RectF(tr.left + 1.0f, ty, tr.right - 1.0f, ty + thumbH);

            bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, tr);
            DrawRoundRect(tr, sbThick * 0.5f, D2D1::ColorF(th.chromeBg.r, th.chromeBg.g, th.chromeBg.b, 0.55f), D2D1::ColorF(0, 0, 0, 0), 0);
            DrawRoundRect(thRc, (sbThick - 2.0f) * 0.5f, hov ? th.accent : th.textMuted, D2D1::ColorF(0, 0, 0, 0), 0);

            m_scrollV = ScrollBarMetrics{ true, tr, thRc, maxPanY };
            AddHit(UiHitId::ScrollV, tr);
        }
    }
}

void D2DRenderer::RenderStatusBar(const Canvas& canvas, const ToolState& tools, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    float h = GetStatusBarHeight();
    float top = static_cast<float>(m_height) - h;
    SetColor(th.chromeBg);
    m_d2dContext->FillRectangle(D2D1::RectF(0, top, static_cast<float>(m_width), static_cast<float>(m_height)), m_brush.Get());
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(0, top + 0.5f), D2D1::Point2F(static_cast<float>(m_width), top + 0.5f), m_brush.Get(), 1.0f);

    bool inCanvas = (state.cursorCanvasX >= 0 && state.cursorCanvasY >= 0 &&
                     state.cursorCanvasX < static_cast<int>(canvas.GetWidth()) &&
                     state.cursorCanvasY < static_cast<int>(canvas.GetHeight()));

    std::wstring info = ToolState::GetToolName(tools.activeTool);
    info += L"  |  ";
    wchar_t buf[160];
    if (inCanvas) {
        uint32_t pxCol = canvas.GetPixel(state.cursorCanvasX, state.cursorCanvasY);
        wsprintfW(buf, L"%d, %d px  %s", state.cursorCanvasX, state.cursorCanvasY, ColorConv::BgraToHex(pxCol, true).c_str());
        info += buf;
    } else {
        info += L"- , -";
    }
    if (tools.selection.active && tools.selection.w > 0 && tools.selection.h > 0) {
        wsprintfW(buf, L"  |  Sel: %d x %d", tools.selection.w, tools.selection.h);
        info += buf;
    }
    if (tools.shapePreview.active) {
        const auto& sp = tools.shapePreview;
        if (sp.tool == ToolType::Line || sp.tool == ToolType::Arrow) {
            float dx = sp.x1 - sp.x0, dy = sp.y1 - sp.y0;
            int len = static_cast<int>(std::hypot(dx, dy) + 0.5f);
            int deg = static_cast<int>(std::lround(std::atan2(dy, dx) * (180.0f / 3.14159265f)));
            wsprintfW(buf, L"  |  Line: %d px, %d°", len, deg);
        } else {
            D2D1_RECT_F bnd = sp.GetBounds();
            int sw = std::max(1, static_cast<int>(std::lround(bnd.right - bnd.left)));
            int sh = std::max(1, static_cast<int>(std::lround(bnd.bottom - bnd.top)));
            wsprintfW(buf, L"  |  Shape: %d x %d px", sw, sh);
        }
        info += buf;
    }
    if (state.resizingCanvas) {
        int rw = std::max(1L, state.resizePreviewRect.right - state.resizePreviewRect.left);
        int rh = std::max(1L, state.resizePreviewRect.bottom - state.resizePreviewRect.top);
        wsprintfW(buf, L"  |  Canvas → %d x %d px", rw, rh);
        info += buf;
    }
    wsprintfW(buf, L"  |  Canvas: %u x %u px", canvas.GetWidth(), canvas.GetHeight());
    info += buf;

    float textLeft = 12.0f * s;
    if (inCanvas) {
        uint32_t pxCol = canvas.GetPixel(state.cursorCanvasX, state.cursorCanvasY);
        float sw = 12.0f * s;
        D2D1_RECT_F swRc = D2D1::RectF(10.0f * s, top + (h - sw) * 0.5f, 10.0f * s + sw, top + (h + sw) * 0.5f);
        DrawCheckerRect(swRc, th.isDark, 4.0f * s);
        SetColor(BgraToD2D(pxCol));
        m_d2dContext->FillRectangle(swRc, m_brush.Get());
        SetColor(th.border);
        m_d2dContext->DrawRectangle(swRc, m_brush.Get(), 1.0f);
        textLeft = swRc.right + 7.0f * s;
    }

    DrawTextStr(info, D2D1::RectF(textLeft, top, static_cast<float>(m_width) - 392.0f * s, static_cast<float>(m_height)),
                m_fmtSmall.Get(), th.textMuted);

    // Right zoom controls
    float rx = static_cast<float>(m_width) - 10.0f * s;
    wchar_t zbuf[24];
    wsprintfW(zbuf, L"%d%%", static_cast<int>(state.zoom * 100.0f + 0.5f));
    DrawTextStr(zbuf, D2D1::RectF(rx - 46.0f * s, top, rx, static_cast<float>(m_height)), m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    rx -= 50.0f * s;

    auto zBtn = [&](const wchar_t* lbl, UiHitId id, float w, bool active = false, const wchar_t* tip = nullptr) {
        D2D1_RECT_F rc = D2D1::RectF(rx - w * s, top + 4.0f * s, rx, static_cast<float>(m_height) - 4.0f * s);
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);
        DrawRoundRect(rc, 3.0f * s, active ? th.controlActive : (hov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0)),
                      active ? th.accent : th.border, 1.0f);
        DrawTextStr(lbl, rc, m_fmtSmall.Get(), active ? th.accent : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (hov && tip) { m_hoveredTooltip = tip; m_hoveredTooltipAnchor = rc; }
        AddHit(id, rc);
        rx -= w * s + 4.0f * s;
    };

    zBtn(L"+", UiHitId::StatusZoomIn, 22.0f, false, L"Zoom In (Ctrl++)");
    float slW = 96.0f * s;
    D2D1_RECT_F slRc = D2D1::RectF(rx - slW, top + 4.0f * s, rx, static_cast<float>(m_height) - 4.0f * s);
    float logMin = std::log(0.1f), logMax = std::log(32.0f);
    float zt = (std::log(std::clamp(state.zoom, 0.1f, 32.0f)) - logMin) / (logMax - logMin);
    DrawSlider(slRc, zt, th);
    AddHit(UiHitId::StatusZoomSlider, slRc);
    rx -= slW + 4.0f * s;

    zBtn(L"-", UiHitId::StatusZoomOut, 22.0f, false, L"Zoom Out (Ctrl+-)");
    zBtn(L"100%", UiHitId::StatusZoom100, 38.0f, false, L"100% Actual Size (Ctrl+1)");
    zBtn(L"Fit", UiHitId::StatusZoomFit, 32.0f, false, L"Fit to Window (Ctrl+0)");
    zBtn(L"Grid", UiHitId::StatusGrid, 36.0f, state.showGrid, L"Toggle Grid (Ctrl+G)");
    zBtn(L"Rulers", UiHitId::StatusRulers, 46.0f, state.showRulers, L"Toggle Rulers (Ctrl+Shift+R)");
}

void D2DRenderer::RenderTooltip(const ThemeColors& th) {
    if (m_hoveredTooltip.empty() || !m_dwriteFactory || !m_fmtSmall) return;
    float s = m_dpiScale;

    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(m_dwriteFactory->CreateTextLayout(
            m_hoveredTooltip.c_str(), static_cast<UINT32>(m_hoveredTooltip.size()),
            m_fmtSmall.Get(), 300.0f * s, 32.0f * s, &layout))) {
        return;
    }
    DWRITE_TEXT_METRICS tm = {};
    layout->GetMetrics(&tm);

    float padX = 9.0f * s;
    float pillW = std::ceil(tm.widthIncludingTrailingWhitespace) + padX * 2.0f;
    float pillH = 22.0f * s;
    float px = (m_hoveredTooltipAnchor.left + m_hoveredTooltipAnchor.right - pillW) * 0.5f;
    px = std::clamp(px, 6.0f * s, std::max(6.0f * s, static_cast<float>(m_width) - pillW - 6.0f * s));
    float py = m_hoveredTooltipAnchor.bottom + 6.0f * s;
    float ribbonTop = GetMenuBarHeight();
    float ribbonBot = ribbonTop + GetRibbonHeight();
    if (m_hoveredTooltipAnchor.top >= ribbonTop && m_hoveredTooltipAnchor.bottom <= ribbonBot) {
        py = ribbonBot + 6.0f * s;
    } else if (py + pillH > static_cast<float>(m_height) - 4.0f * s) {
        py = m_hoveredTooltipAnchor.top - pillH - 6.0f * s;
    }

    D2D1_RECT_F shadowRc = D2D1::RectF(px, py + 2.0f * s, px + pillW, py + pillH + 2.0f * s);
    DrawRoundRect(shadowRc, 5.0f * s, D2D1::ColorF(0, 0, 0, th.isDark ? 0.45f : 0.18f), D2D1::ColorF(0, 0, 0, 0), 0);

    D2D1_RECT_F pillRc = D2D1::RectF(px, py, px + pillW, py + pillH);
    DrawRoundRect(pillRc, 5.0f * s, th.cardBg, th.border, 1.0f);
    DrawTextStr(m_hoveredTooltip, pillRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
}

static void DrawModalBackdrop(ID2D1DeviceContext* ctx, ID2D1SolidColorBrush* br, UINT w, UINT h) {
    br->SetColor(D2D1::ColorF(0, 0, 0, 0.52f));
    ctx->FillRectangle(D2D1::RectF(0, 0, static_cast<float>(w), static_cast<float>(h)), br);
}

void D2DRenderer::RenderColorPickerModal(const ToolState& /*tools*/, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 376.0f * s, ch = 392.0f * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10.0f * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::PickerCard, card);

    DrawTextStr(L"RGBA Color Picker", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 38 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 40 * s, cy + 12 * s, cx + cw - 14 * s, cy + 38 * s);
    bool clHov = PtInR(state.mousePt, cl);
    DrawRoundRect(cl, 5 * s, clHov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"✕", cl, m_fmtCenter.Get(), clHov ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PickerClose, cl);

    const auto& cp = state.colorPicker;
    // SV square
    float svX = cx + 18 * s, svY = cy + 48 * s, svS = 200 * s;
    D2D1_RECT_F svRc = D2D1::RectF(svX, svY, svX + svS, svY + svS);
    uint32_t pureHue = ColorConv::HsvaToBgra(ColorHsva{ cp.hsva.h, 1.0f, 1.0f, 1.0f });
    SetColor(BgraToD2D(pureHue));
    m_d2dContext->FillRectangle(svRc, m_brush.Get());

    // White horizontal gradient
    ComPtr<ID2D1GradientStopCollection> stopsW;
    D2D1_GRADIENT_STOP wArr[2] = { { 0.0f, D2D1::ColorF(1, 1, 1, 1) }, { 1.0f, D2D1::ColorF(1, 1, 1, 0) } };
    if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(wArr, 2, &stopsW))) {
        ComPtr<ID2D1LinearGradientBrush> lgW;
        if (SUCCEEDED(m_d2dContext->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(svRc.left, 0), D2D1::Point2F(svRc.right, 0)), stopsW.Get(), &lgW))) {
            m_d2dContext->FillRectangle(svRc, lgW.Get());
        }
    }
    // Black vertical gradient
    ComPtr<ID2D1GradientStopCollection> stopsB;
    D2D1_GRADIENT_STOP bArr[2] = { { 0.0f, D2D1::ColorF(0, 0, 0, 0) }, { 1.0f, D2D1::ColorF(0, 0, 0, 1) } };
    if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(bArr, 2, &stopsB))) {
        ComPtr<ID2D1LinearGradientBrush> lgB;
        if (SUCCEEDED(m_d2dContext->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, svRc.top), D2D1::Point2F(0, svRc.bottom)), stopsB.Get(), &lgB))) {
            m_d2dContext->FillRectangle(svRc, lgB.Get());
        }
    }
    SetColor(th.border);
    m_d2dContext->DrawRectangle(svRc, m_brush.Get(), 1.0f);
    float kx = svRc.left + cp.hsva.s * svS;
    float ky = svRc.top + (1.0f - cp.hsva.v) * svS;
    SetColor(D2D1::ColorF(1, 1, 1, 1));
    m_d2dContext->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(kx, ky), 6 * s, 6 * s), m_brush.Get(), 2.0f);
    AddHit(UiHitId::PickerSv, svRc);

    // Hue bar
    D2D1_RECT_F hueRc = D2D1::RectF(svRc.right + 16 * s, svY, svRc.right + 40 * s, svY + svS);
    D2D1_GRADIENT_STOP hStops[7] = {
        { 0.00f, D2D1::ColorF(1,0,0,1) }, { 0.17f, D2D1::ColorF(1,1,0,1) },
        { 0.33f, D2D1::ColorF(0,1,0,1) }, { 0.50f, D2D1::ColorF(0,1,1,1) },
        { 0.67f, D2D1::ColorF(0,0,1,1) }, { 0.83f, D2D1::ColorF(1,0,1,1) },
        { 1.00f, D2D1::ColorF(1,0,0,1) }
    };
    ComPtr<ID2D1GradientStopCollection> hs;
    if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(hStops, 7, &hs))) {
        ComPtr<ID2D1LinearGradientBrush> lgH;
        if (SUCCEEDED(m_d2dContext->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, hueRc.top), D2D1::Point2F(0, hueRc.bottom)), hs.Get(), &lgH))) {
            m_d2dContext->FillRectangle(hueRc, lgH.Get());
        }
    }
    SetColor(th.border);
    m_d2dContext->DrawRectangle(hueRc, m_brush.Get(), 1.0f);
    float hy = hueRc.top + (cp.hsva.h / 360.0f) * svS;
    SetColor(D2D1::ColorF(1, 1, 1, 1));
    m_d2dContext->DrawRectangle(D2D1::RectF(hueRc.left - 2, hy - 2 * s, hueRc.right + 2, hy + 2 * s), m_brush.Get(), 2.0f);
    AddHit(UiHitId::PickerHue, hueRc);

    // Alpha bar
    D2D1_RECT_F aRc = D2D1::RectF(hueRc.right + 16 * s, svY, hueRc.right + 40 * s, svY + svS);
    DrawCheckerRect(aRc, th.isDark, 6 * s);
    uint32_t opaqueCol = Pixel::WithAlpha(ColorConv::HsvaToBgra(cp.hsva), 255);
    D2D1_GRADIENT_STOP aStops[2] = { { 0.0f, BgraToD2D(opaqueCol) }, { 1.0f, D2D1::ColorF(0, 0, 0, 0) } };
    ComPtr<ID2D1GradientStopCollection> as;
    if (SUCCEEDED(m_d2dContext->CreateGradientStopCollection(aStops, 2, &as))) {
        ComPtr<ID2D1LinearGradientBrush> lgA;
        if (SUCCEEDED(m_d2dContext->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, aRc.top), D2D1::Point2F(0, aRc.bottom)), as.Get(), &lgA))) {
            m_d2dContext->FillRectangle(aRc, lgA.Get());
        }
    }
    SetColor(th.border);
    m_d2dContext->DrawRectangle(aRc, m_brush.Get(), 1.0f);
    float ay = aRc.top + (1.0f - cp.hsva.a) * svS;
    SetColor(D2D1::ColorF(1, 1, 1, 1));
    m_d2dContext->DrawRectangle(D2D1::RectF(aRc.left - 2, ay - 2 * s, aRc.right + 2, ay + 2 * s), m_brush.Get(), 2.0f);
    AddHit(UiHitId::PickerAlpha, aRc);

    // Preview swatch + Hex box
    uint32_t cur = ColorConv::HsvaToBgra(cp.hsva);
    D2D1_RECT_F prevRc = D2D1::RectF(svX, svRc.bottom + 12 * s, svX + 52 * s, svRc.bottom + 46 * s);
    DrawCheckerRect(prevRc, th.isDark, 6 * s);
    SetColor(BgraToD2D(cur));
    m_d2dContext->FillRectangle(prevRc, m_brush.Get());
    SetColor(th.border);
    m_d2dContext->DrawRectangle(prevRc, m_brush.Get(), 1.0f);

    D2D1_RECT_F hexRc = D2D1::RectF(prevRc.right + 10 * s, prevRc.top + 2 * s, cx + cw - 18 * s, prevRc.bottom - 2 * s);
    DrawRoundRect(hexRc, 5 * s, th.controlBg, cp.editingHex ? th.accent : th.border, cp.editingHex ? 2.0f : 1.0f);
    std::wstring hexStr = cp.editingHex
        ? (cp.selectAll ? cp.hexBuffer : (cp.hexBuffer + (state.caretVisible ? L"|" : L"")))
        : ColorConv::BgraToHex(cur, true);
    if (cp.editingHex && cp.selectAll && !cp.hexBuffer.empty()) {
        float hw = std::min((hexRc.right - hexRc.left) - 16 * s, static_cast<float>(cp.hexBuffer.size()) * 8.2f * s + 10 * s);
        float hcx = (hexRc.left + hexRc.right) * 0.5f, hcy = (hexRc.top + hexRc.bottom) * 0.5f;
        DrawRoundRect(D2D1::RectF(hcx - hw * 0.5f, hcy - 9 * s, hcx + hw * 0.5f, hcy + 9 * s), 3 * s,
                      D2D1::ColorF(th.accent.r, th.accent.g, th.accent.b, 0.28f), D2D1::ColorF(0, 0, 0, 0), 0);
    }
    DrawTextStr(hexStr, hexRc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PickerHexBox, hexRc);

    // 4 Editable R / G / B / A numeric boxes (click, type, Tab, Up/Down, or Mouse Wheel)
    static const wchar_t* const kChNames[4] = { L"R", L"G", L"B", L"A" };
    const uint8_t chVals[4] = { Pixel::R(cur), Pixel::G(cur), Pixel::B(cur), Pixel::A(cur) };
    const UiHitId chIds[4] = { UiHitId::PickerRBox, UiHitId::PickerGBox, UiHitId::PickerBBox, UiHitId::PickerABox };
    float boxGap = 8.0f * s;
    float boxW = ((cx + cw - 18 * s - svX) - boxGap * 3.0f) / 4.0f;
    float rowY = prevRc.bottom + 10 * s;
    for (int i = 0; i < 4; ++i) {
        float bx = svX + i * (boxW + boxGap);
        D2D1_RECT_F brc = D2D1::RectF(bx, rowY, bx + boxW, rowY + 28 * s);
        bool foc = (cp.activeRgbaField == i + 1);
        DrawRoundRect(brc, 5 * s, th.controlBg, foc ? th.accent : th.border, foc ? 2.0f : 1.0f);
        DrawTextStr(kChNames[i], D2D1::RectF(brc.left + 7 * s, brc.top, brc.left + 20 * s, brc.bottom), m_fmtSmall.Get(), th.textMuted);
        D2D1_RECT_F vrc = D2D1::RectF(brc.left + 18 * s, brc.top, brc.right - 4 * s, brc.bottom);
        std::wstring vStr = foc
            ? (cp.selectAll ? cp.rgbaBuffer : (cp.rgbaBuffer + (state.caretVisible ? L"|" : L"")))
            : std::to_wstring(chVals[i]);
        if (foc && cp.selectAll && !cp.rgbaBuffer.empty()) {
            DrawRoundRect(D2D1::RectF(vrc.left + 4 * s, vrc.top + 5 * s, vrc.right - 4 * s, vrc.bottom - 5 * s),
                          3 * s, D2D1::ColorF(th.accent.r, th.accent.g, th.accent.b, 0.28f), D2D1::ColorF(0, 0, 0, 0), 0);
        }
        DrawTextStr(vStr, vrc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(chIds[i], brc);
    }

    // Footer: Ctrl+C/V hint + Cancel + Apply
    DrawTextStr(L"Ctrl+C / V Hex", D2D1::RectF(svX, cy + ch - 44 * s, svX + 130 * s, cy + ch - 14 * s), m_fmtSmall.Get(), th.textMuted);
    D2D1_RECT_F canRc = D2D1::RectF(cx + cw - 196 * s, cy + ch - 46 * s, cx + cw - 116 * s, cy + ch - 14 * s);
    bool canHov = PtInR(state.mousePt, canRc);
    DrawRoundRect(canRc, 6 * s, canHov ? th.controlHover : th.controlBg, canHov ? th.textMuted : th.border, 1.0f);
    DrawTextStr(L"Cancel", canRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PickerClose, canRc);

    D2D1_RECT_F okRc = D2D1::RectF(cx + cw - 108 * s, cy + ch - 46 * s, cx + cw - 18 * s, cy + ch - 14 * s);
    DrawRoundRect(okRc, 6 * s, PtInR(state.mousePt, okRc) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Apply", okRc, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PickerApply, okRc);
}

void D2DRenderer::RenderNewCanvasModal(const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 384 * s, ch = 268 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::NewCard, card);

    float leftX = cx + 18 * s, rightX = cx + cw - 18 * s;
    float colGap = 10 * s;
    float colW = (rightX - leftX - colGap) * 0.5f;
    float col2X = leftX + colW + colGap;
    D2D1_COLOR_F activeTxt = th.isDark ? th.accentHover : th.accent;

    DrawTextStr(L"New Canvas", D2D1::RectF(leftX, cy + 12 * s, cx + cw - 48 * s, cy + 38 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 40 * s, cy + 12 * s, cx + cw - 14 * s, cy + 38 * s);
    bool clHov = PtInR(state.mousePt, cl);
    DrawRoundRect(cl, 5 * s, clHov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"✕", cl, m_fmtCenter.Get(), clHov ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewClose, cl);

    const auto& nm = state.newModal;
    auto drawSpin = [&](D2D1_RECT_F rc, int fieldId, uint32_t val, UiHitId boxId, UiHitId upId, UiHitId downId) {
        bool focused = (nm.activeField == fieldId);
        DrawRoundRect(rc, 5 * s, th.controlBg, focused ? th.accent : th.border, focused ? 2.0f : 1.0f);
        float spinW = 26.0f * s;
        float midY = (rc.top + rc.bottom) * 0.5f;
        D2D1_RECT_F textRc = D2D1::RectF(rc.left + 2, rc.top + 2, rc.right - spinW, rc.bottom - 2);
        D2D1_RECT_F upRc   = D2D1::RectF(rc.right - spinW, rc.top + 1, rc.right - 1, midY);
        D2D1_RECT_F downRc = D2D1::RectF(rc.right - spinW, midY, rc.right - 1, rc.bottom - 1);
        bool upHov = PtInR(state.mousePt, upRc), dnHov = PtInR(state.mousePt, downRc);
        if (upHov) { SetColor(th.controlHover); m_d2dContext->FillRectangle(upRc, m_brush.Get()); }
        if (dnHov) { SetColor(th.controlHover); m_d2dContext->FillRectangle(downRc, m_brush.Get()); }
        SetColor(th.border);
        m_d2dContext->DrawLine(D2D1::Point2F(rc.right - spinW, rc.top + 1), D2D1::Point2F(rc.right - spinW, rc.bottom - 1), m_brush.Get(), 1.0f);
        m_d2dContext->DrawLine(D2D1::Point2F(rc.right - spinW, midY), D2D1::Point2F(rc.right - 1, midY), m_brush.Get(), 1.0f);
        ID2D1StrokeStyle* rs = m_roundStrokeStyle.Get();
        float ucx = (upRc.left + upRc.right) * 0.5f, ucy = (upRc.top + upRc.bottom) * 0.5f;
        SetColor(upHov ? th.text : th.textMuted);
        m_d2dContext->DrawLine(D2D1::Point2F(ucx - 3.5f * s, ucy + 1.8f * s), D2D1::Point2F(ucx, ucy - 1.8f * s), m_brush.Get(), 1.6f * s, rs);
        m_d2dContext->DrawLine(D2D1::Point2F(ucx, ucy - 1.8f * s), D2D1::Point2F(ucx + 3.5f * s, ucy + 1.8f * s), m_brush.Get(), 1.6f * s, rs);
        float dcx = (downRc.left + downRc.right) * 0.5f, dcy = (downRc.top + downRc.bottom) * 0.5f;
        SetColor(dnHov ? th.text : th.textMuted);
        m_d2dContext->DrawLine(D2D1::Point2F(dcx - 3.5f * s, dcy - 1.8f * s), D2D1::Point2F(dcx, dcy + 1.8f * s), m_brush.Get(), 1.6f * s, rs);
        m_d2dContext->DrawLine(D2D1::Point2F(dcx, dcy + 1.8f * s), D2D1::Point2F(dcx + 3.5f * s, dcy - 1.8f * s), m_brush.Get(), 1.6f * s, rs);

        std::wstring display = focused
            ? (nm.selectAll ? nm.editBuffer : (nm.editBuffer + (state.caretVisible ? L"|" : L"")))
            : std::to_wstring(val);
        if (focused && nm.selectAll && !nm.editBuffer.empty()) {
            float approxW = std::clamp(static_cast<float>(nm.editBuffer.size()) * 8.2f * s + 10 * s, 22 * s, (textRc.right - textRc.left) - 10 * s);
            float tcx = (textRc.left + textRc.right) * 0.5f, tcy = (textRc.top + textRc.bottom) * 0.5f;
            DrawRoundRect(D2D1::RectF(tcx - approxW * 0.5f, tcy - 9 * s, tcx + approxW * 0.5f, tcy + 9 * s),
                          3 * s, D2D1::ColorF(th.accent.r, th.accent.g, th.accent.b, 0.28f), D2D1::ColorF(0, 0, 0, 0), 0);
        }
        DrawTextStr(display, textRc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(boxId, textRc);
        AddHit(upId, upRc);
        AddHit(downId, downRc);
    };

    DrawTextStr(L"Width (px)", D2D1::RectF(leftX, cy + 50 * s, leftX + colW, cy + 70 * s), m_fmtSmall.Get(), th.textMuted);
    drawSpin(D2D1::RectF(leftX, cy + 72 * s, leftX + colW, cy + 104 * s), 1, nm.width, UiHitId::NewWBox, UiHitId::NewWUp, UiHitId::NewWDown);

    DrawTextStr(L"Height (px)", D2D1::RectF(col2X, cy + 50 * s, rightX, cy + 70 * s), m_fmtSmall.Get(), th.textMuted);
    drawSpin(D2D1::RectF(col2X, cy + 72 * s, rightX, cy + 104 * s), 2, nm.height, UiHitId::NewHBox, UiHitId::NewHUp, UiHitId::NewHDown);

    static const uint32_t kP[4][2] = { {800,600}, {1280,720}, {1920,1080}, {512,512} };
    const wchar_t* presets[4] = { L"800×600", L"1280×720", L"1920×1080", L"512×512" };
    float pGap = 6 * s;
    float pW = ((rightX - leftX) - pGap * 3.0f) / 4.0f;
    for (int i = 0; i < 4; ++i) {
        D2D1_RECT_F pr = D2D1::RectF(leftX + i * (pW + pGap), cy + 118 * s, leftX + i * (pW + pGap) + pW, cy + 144 * s);
        bool act = (nm.width == kP[i][0] && nm.height == kP[i][1]);
        bool hov = PtInR(state.mousePt, pr);
        DrawRoundRect(pr, 5 * s, act ? th.controlActive : (hov ? th.controlHover : th.controlBg),
                      act ? th.accent : (hov ? th.textMuted : th.border), 1.0f);
        DrawTextStr(presets[i], pr, m_fmtSmall.Get(), act ? activeTxt : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(UiHitId::NewPreset, pr, i);
    }

    D2D1_RECT_F bgW = D2D1::RectF(leftX, cy + 160 * s, leftX + colW, cy + 190 * s);
    bool bgWHov = PtInR(state.mousePt, bgW);
    DrawRoundRect(bgW, 5 * s, !nm.transparentBg ? th.controlActive : (bgWHov ? th.controlHover : th.controlBg),
                  !nm.transparentBg ? th.accent : (bgWHov ? th.textMuted : th.border), 1.0f);
    DrawTextStr(L"White Background", bgW, m_fmtSmall.Get(), !nm.transparentBg ? activeTxt : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewBgWhite, bgW);

    D2D1_RECT_F bgT = D2D1::RectF(col2X, cy + 160 * s, rightX, cy + 190 * s);
    bool bgTHov = PtInR(state.mousePt, bgT);
    DrawRoundRect(bgT, 5 * s, nm.transparentBg ? th.controlActive : (bgTHov ? th.controlHover : th.controlBg),
                  nm.transparentBg ? th.accent : (bgTHov ? th.textMuted : th.border), 1.0f);
    DrawTextStr(L"Transparent", bgT, m_fmtSmall.Get(), nm.transparentBg ? activeTxt : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewBgTrans, bgT);

    D2D1_RECT_F canRc = D2D1::RectF(rightX - 178 * s, cy + ch - 46 * s, rightX - 98 * s, cy + ch - 14 * s);
    bool canHov = PtInR(state.mousePt, canRc);
    DrawRoundRect(canRc, 6 * s, canHov ? th.controlHover : th.controlBg, canHov ? th.textMuted : th.border, 1.0f);
    DrawTextStr(L"Cancel", canRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewClose, canRc);

    D2D1_RECT_F ok = D2D1::RectF(rightX - 90 * s, cy + ch - 46 * s, rightX, cy + ch - 14 * s);
    DrawRoundRect(ok, 6 * s, PtInR(state.mousePt, ok) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Create", ok, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewCreate, ok);
}

void D2DRenderer::RenderResizeModal(const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 400 * s, ch = 348 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::ResizeCard, card);

    float leftX = cx + 18 * s;
    float rightX = cx + cw - 18 * s;
    float fullW = rightX - leftX;
    float colGap = 10 * s;
    float colW = (fullW - colGap) * 0.5f;
    float col2X = leftX + colW + colGap;
    D2D1_COLOR_F activeTxt = th.isDark ? th.accentHover : th.accent;

    // Header
    DrawTextStr(L"Resize Image / Canvas", D2D1::RectF(leftX, cy + 12 * s, cx + cw - 48 * s, cy + 38 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 40 * s, cy + 12 * s, cx + cw - 14 * s, cy + 38 * s);
    bool clHov = PtInR(state.mousePt, cl);
    DrawRoundRect(cl, 5 * s, clHov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"✕", cl, m_fmtCenter.Get(), clHov ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ResizeClose, cl);

    const auto& rm = state.resizeModal;
    auto seg = [&](D2D1_RECT_F rc, const wchar_t* lbl, bool active, UiHitId id, int idx = -1) {
        bool hov = PtInR(state.mousePt, rc);
        DrawRoundRect(rc, 5 * s, active ? th.controlActive : (hov ? th.controlHover : th.controlBg),
                      active ? th.accent : (hov ? th.textMuted : th.border), 1.0f);
        DrawTextStr(lbl, rc, m_fmtSmall.Get(), active ? activeTxt : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(id, rc, idx);
    };

    // Row 1: Mode
    seg(D2D1::RectF(leftX, cy + 48 * s, leftX + colW, cy + 76 * s), L"Resize Image (Scale)", rm.resizeImage, UiHitId::ResizeModeImage);
    seg(D2D1::RectF(col2X, cy + 48 * s, rightX, cy + 76 * s), L"Resize Canvas (Bounds)", !rm.resizeImage, UiHitId::ResizeModeCanvas);

    // Row 2: Units + Aspect lock
    float halfCol = (colW - 5 * s) * 0.5f;
    seg(D2D1::RectF(leftX, cy + 86 * s, leftX + halfCol, cy + 112 * s), L"Pixels", !rm.unitPercent, UiHitId::ResizeUnitPx);
    seg(D2D1::RectF(leftX + halfCol + 5 * s, cy + 86 * s, leftX + colW, cy + 112 * s), L"Percent %", rm.unitPercent, UiHitId::ResizeUnitPct);
    seg(D2D1::RectF(col2X, cy + 86 * s, rightX, cy + 112 * s), rm.lockAspect ? L"✓ Aspect: Locked" : L"Aspect: Free", rm.lockAspect, UiHitId::ResizeLock);

    // Row 3: Width & Height spin boxes
    auto drawSpinBox = [&](D2D1_RECT_F rc, int fieldId, uint32_t val, UiHitId boxId, UiHitId upId, UiHitId downId) {
        bool focused = (rm.activeField == fieldId);
        DrawRoundRect(rc, 5 * s, th.controlBg, focused ? th.accent : th.border, focused ? 2.0f : 1.0f);

        float spinW = 26.0f * s;
        float midY = (rc.top + rc.bottom) * 0.5f;
        D2D1_RECT_F textRc = D2D1::RectF(rc.left + 2.0f, rc.top + 2.0f, rc.right - spinW, rc.bottom - 2.0f);
        D2D1_RECT_F upRc = D2D1::RectF(rc.right - spinW, rc.top + 1.0f, rc.right - 1.0f, midY);
        D2D1_RECT_F downRc = D2D1::RectF(rc.right - spinW, midY, rc.right - 1.0f, rc.bottom - 1.0f);

        bool upHov = PtInR(state.mousePt, upRc);
        bool dnHov = PtInR(state.mousePt, downRc);
        if (upHov) {
            SetColor(th.controlHover);
            m_d2dContext->FillRectangle(upRc, m_brush.Get());
        }
        if (dnHov) {
            SetColor(th.controlHover);
            m_d2dContext->FillRectangle(downRc, m_brush.Get());
        }

        // Dividers for spin column
        SetColor(th.border);
        m_d2dContext->DrawLine(D2D1::Point2F(rc.right - spinW, rc.top + 1.0f),
                               D2D1::Point2F(rc.right - spinW, rc.bottom - 1.0f), m_brush.Get(), 1.0f);
        m_d2dContext->DrawLine(D2D1::Point2F(rc.right - spinW, midY),
                               D2D1::Point2F(rc.right - 1.0f, midY), m_brush.Get(), 1.0f);

        // Crisp vector chevrons
        ID2D1StrokeStyle* rs = m_roundStrokeStyle.Get();
        float ucx = (upRc.left + upRc.right) * 0.5f;
        float ucy = (upRc.top + upRc.bottom) * 0.5f;
        SetColor(upHov ? th.text : th.textMuted);
        m_d2dContext->DrawLine(D2D1::Point2F(ucx - 3.5f * s, ucy + 1.8f * s), D2D1::Point2F(ucx, ucy - 1.8f * s), m_brush.Get(), 1.6f * s, rs);
        m_d2dContext->DrawLine(D2D1::Point2F(ucx, ucy - 1.8f * s), D2D1::Point2F(ucx + 3.5f * s, ucy + 1.8f * s), m_brush.Get(), 1.6f * s, rs);

        float dcx = (downRc.left + downRc.right) * 0.5f;
        float dcy = (downRc.top + downRc.bottom) * 0.5f;
        SetColor(dnHov ? th.text : th.textMuted);
        m_d2dContext->DrawLine(D2D1::Point2F(dcx - 3.5f * s, dcy - 1.8f * s), D2D1::Point2F(dcx, dcy + 1.8f * s), m_brush.Get(), 1.6f * s, rs);
        m_d2dContext->DrawLine(D2D1::Point2F(dcx, dcy + 1.8f * s), D2D1::Point2F(dcx + 3.5f * s, dcy - 1.8f * s), m_brush.Get(), 1.6f * s, rs);

        // Value text (with selection highlight when selectAll is active)
        std::wstring display = focused
            ? (rm.selectAll ? rm.editBuffer : (rm.editBuffer + (state.caretVisible ? L"|" : L"")))
            : std::to_wstring(val);
        if (focused && rm.selectAll && !rm.editBuffer.empty()) {
            float approxW = std::clamp(static_cast<float>(rm.editBuffer.size()) * 8.2f * s + 10.0f * s, 22.0f * s, (textRc.right - textRc.left) - 10.0f * s);
            float tcx = (textRc.left + textRc.right) * 0.5f;
            float tcy = (textRc.top + textRc.bottom) * 0.5f;
            DrawRoundRect(D2D1::RectF(tcx - approxW * 0.5f, tcy - 9.0f * s, tcx + approxW * 0.5f, tcy + 9.0f * s),
                          3.0f * s, D2D1::ColorF(th.accent.r, th.accent.g, th.accent.b, 0.28f), D2D1::ColorF(0, 0, 0, 0), 0.0f);
        }
        DrawTextStr(display, textRc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);

        AddHit(boxId, textRc);
        AddHit(upId, upRc);
        AddHit(downId, downRc);
    };

    DrawTextStr(rm.unitPercent ? L"Width (%)" : L"Width (px)", D2D1::RectF(leftX, cy + 122 * s, leftX + colW, cy + 140 * s), m_fmtSmall.Get(), th.textMuted);
    drawSpinBox(D2D1::RectF(leftX, cy + 142 * s, leftX + colW, cy + 174 * s), 1, rm.width,
                UiHitId::ResizeWBox, UiHitId::ResizeWUp, UiHitId::ResizeWDown);

    DrawTextStr(rm.unitPercent ? L"Height (%)" : L"Height (px)", D2D1::RectF(col2X, cy + 122 * s, rightX, cy + 140 * s), m_fmtSmall.Get(), th.textMuted);
    drawSpinBox(D2D1::RectF(col2X, cy + 142 * s, rightX, cy + 174 * s), 2, rm.height,
                UiHitId::ResizeHBox, UiHitId::ResizeHUp, UiHitId::ResizeHDown);

    // Compute live target pixels for preset highlight, preview strip, and Reset enablement
    uint32_t effW = rm.width;
    uint32_t effH = rm.height;
    if (rm.activeField == 1 && !rm.editBuffer.empty()) {
        int pv = _wtoi(rm.editBuffer.c_str());
        if (pv > 0) effW = std::clamp<uint32_t>(static_cast<uint32_t>(pv), 1u, rm.unitPercent ? 1000u : 8192u);
    } else if (rm.activeField == 2 && !rm.editBuffer.empty()) {
        int pv = _wtoi(rm.editBuffer.c_str());
        if (pv > 0) effH = std::clamp<uint32_t>(static_cast<uint32_t>(pv), 1u, rm.unitPercent ? 1000u : 8192u);
    }
    uint32_t outW = rm.unitPercent ? static_cast<uint32_t>(rm.origW * (effW / 100.0) + 0.5) : effW;
    uint32_t outH = rm.unitPercent ? static_cast<uint32_t>(rm.origH * (effH / 100.0) + 0.5) : effH;
    outW = std::clamp<uint32_t>(outW, 1u, 8192u);
    outH = std::clamp<uint32_t>(outH, 1u, 8192u);

    // Row 4: Quick scale presets (Image mode) OR Anchor selector (Canvas mode)
    if (rm.resizeImage) {
        static const uint32_t kPcts[5] = { 25, 50, 75, 150, 200 };
        static const wchar_t* const kPLabels[5] = { L"25%", L"50%", L"75%", L"150%", L"200%" };
        float pGap = 6 * s;
        float pW = (fullW - pGap * 4.0f) / 5.0f;
        for (int i = 0; i < 5; ++i) {
            uint32_t targetW = std::max<uint32_t>(1, static_cast<uint32_t>(rm.origW * (kPcts[i] / 100.0) + 0.5));
            uint32_t targetH = std::max<uint32_t>(1, static_cast<uint32_t>(rm.origH * (kPcts[i] / 100.0) + 0.5));
            bool active = rm.unitPercent ? (effW == kPcts[i] && effH == kPcts[i]) : (outW == targetW && outH == targetH);
            float px = leftX + i * (pW + pGap);
            seg(D2D1::RectF(px, cy + 184 * s, px + pW, cy + 210 * s), kPLabels[i], active, UiHitId::ResizePreset, i);
        }
    } else {
        DrawTextStr(L"Anchor", D2D1::RectF(leftX, cy + 184 * s, leftX + 52 * s, cy + 210 * s), m_fmtSmall.Get(), th.textMuted);
        float aLeft = leftX + 54 * s;
        float aGap = 6 * s;
        float aW = (rightX - aLeft - aGap * 2.0f) / 3.0f;
        seg(D2D1::RectF(aLeft, cy + 184 * s, aLeft + aW, cy + 210 * s), L"Top-Left", rm.anchorMode == 0, UiHitId::ResizeAnchor, 0);
        seg(D2D1::RectF(aLeft + aW + aGap, cy + 184 * s, aLeft + aW * 2 + aGap, cy + 210 * s), L"Center", rm.anchorMode == 1, UiHitId::ResizeAnchor, 1);
        seg(D2D1::RectF(aLeft + aW * 2 + aGap * 2, cy + 184 * s, rightX, cy + 210 * s), L"Bottom-Right", rm.anchorMode == 2, UiHitId::ResizeAnchor, 2);
    }

    // Row 5: Resampling filter (Image mode) OR Fill color (Canvas mode)
    if (rm.resizeImage) {
        seg(D2D1::RectF(leftX, cy + 220 * s, leftX + colW, cy + 248 * s), L"Bicubic (Smooth)", rm.bicubic, UiHitId::ResizeBicubic);
        seg(D2D1::RectF(col2X, cy + 220 * s, rightX, cy + 248 * s), L"Nearest (Pixel Art)", !rm.bicubic, UiHitId::ResizeNearest);
    } else {
        float fw = (fullW - 12 * s) / 3.0f;
        seg(D2D1::RectF(leftX, cy + 220 * s, leftX + fw, cy + 248 * s), L"Fill: Transp.", rm.canvasFillMode == 0, UiHitId::ResizeFillTrans);
        seg(D2D1::RectF(leftX + fw + 6 * s, cy + 220 * s, leftX + fw * 2 + 6 * s, cy + 248 * s), L"Fill: White", rm.canvasFillMode == 1, UiHitId::ResizeFillWhite);
        seg(D2D1::RectF(leftX + fw * 2 + 12 * s, cy + 220 * s, rightX, cy + 248 * s), L"Fill: Color 2", rm.canvasFillMode == 2, UiHitId::ResizeFillColor2);
    }

    // Row 6: Live Output Dimension Preview strip
    D2D1_RECT_F prevRc = D2D1::RectF(leftX, cy + 258 * s, rightX, cy + 284 * s);
    DrawRoundRect(prevRc, 5 * s, th.workspaceBg, th.border, 1.0f);
    bool changed = (outW != rm.origW || outH != rm.origH);
    wchar_t prevBuf[128] = {};
    if (!changed) {
        wsprintfW(prevBuf, L"Current: %u × %u px  (100%%)", rm.origW, rm.origH);
    } else {
        int pctW = static_cast<int>(static_cast<double>(outW) * 100.0 / std::max<uint32_t>(1, rm.origW) + 0.5);
        int pctH = static_cast<int>(static_cast<double>(outH) * 100.0 / std::max<uint32_t>(1, rm.origH) + 0.5);
        if (pctW == pctH) {
            wsprintfW(prevBuf, L"%u × %u  →  %u × %u px  (%d%%)", rm.origW, rm.origH, outW, outH, pctW);
        } else {
            wsprintfW(prevBuf, L"%u × %u  →  %u × %u px  (%d%% × %d%%)", rm.origW, rm.origH, outW, outH, pctW, pctH);
        }
    }
    DrawTextStr(prevBuf, prevRc, m_fmtMono.Get(), changed ? activeTxt : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

    // Row 7: Footer (Reset | Cancel | Apply)
    D2D1_RECT_F rstRc = D2D1::RectF(leftX, cy + 300 * s, leftX + 68 * s, cy + 332 * s);
    bool rstHov = changed && PtInR(state.mousePt, rstRc);
    DrawRoundRect(rstRc, 6 * s,
                  !changed ? D2D1::ColorF(th.controlBg.r, th.controlBg.g, th.controlBg.b, 0.55f) : (rstHov ? th.controlHover : th.controlBg),
                  !changed ? D2D1::ColorF(th.border.r, th.border.g, th.border.b, 0.65f) : (rstHov ? th.accent : th.border), 1.0f);
    DrawTextStr(L"Reset", rstRc, m_fmtSmall.Get(), changed ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (changed) AddHit(UiHitId::ResizeReset, rstRc);

    D2D1_RECT_F canRc = D2D1::RectF(rightX - 178 * s, cy + 300 * s, rightX - 98 * s, cy + 332 * s);
    bool canHov = PtInR(state.mousePt, canRc);
    DrawRoundRect(canRc, 6 * s, canHov ? th.controlHover : th.controlBg, canHov ? th.textMuted : th.border, 1.0f);
    DrawTextStr(L"Cancel", canRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ResizeClose, canRc);

    D2D1_RECT_F ok = D2D1::RectF(rightX - 90 * s, cy + 300 * s, rightX, cy + 332 * s);
    DrawRoundRect(ok, 6 * s, PtInR(state.mousePt, ok) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Apply", ok, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ResizeApply, ok);
}

void D2DRenderer::RenderExportModal(const Canvas& canvas, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 404 * s, ch = (state.sourceFormatIsWebp ? 332 : 314) * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::ExpCard, card);
    D2D1_COLOR_F activeTxt = th.isDark ? th.accentHover : th.accent;

    DrawTextStr(L"Save / Export Image", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 38 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 40 * s, cy + 12 * s, cx + cw - 14 * s, cy + 38 * s);
    bool clHov = PtInR(state.mousePt, cl);
    DrawRoundRect(cl, 5 * s, clHov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"✕", cl, m_fmtCenter.Get(), clHov ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ExpClose, cl);

    const auto& em = state.exportModal;
    const auto& fmts = ImageIO::GetExportFormats();
    const ExportFormatInfo& curFmt = fmts[std::clamp(static_cast<int>(em.format), 0, static_cast<int>(fmts.size()) - 1)];

    DrawTextStr(L"Format", D2D1::RectF(cx + 18 * s, cy + 48 * s, cx + 100 * s, cy + 68 * s), m_fmtSmall.Get(), th.textMuted);
    D2D1_RECT_F dd = D2D1::RectF(cx + 18 * s, cy + 70 * s, cx + cw - 18 * s, cy + 100 * s);
    bool ddHov = PtInR(state.mousePt, dd);
    DrawRoundRect(dd, 5 * s, ddHov ? th.controlHover : th.controlBg, ddHov ? th.accent : th.border, 1.0f);
    DrawTextStr(std::wstring(curFmt.displayName) + L"   ▾", dd, m_fmtUi.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ExpFmtDrop, dd);

    if (curFmt.supportsQuality) {
        wchar_t qbuf[48]; wsprintfW(qbuf, L"Quality: %d%%", em.quality);
        DrawTextStr(qbuf, D2D1::RectF(cx + 18 * s, cy + 114 * s, cx + 200 * s, cy + 134 * s), m_fmtSmall.Get(), th.textMuted);
        D2D1_RECT_F qm = D2D1::RectF(cx + 18 * s, cy + 136 * s, cx + 44 * s, cy + 160 * s);
        DrawRoundRect(qm, 4 * s, PtInR(state.mousePt, qm) ? th.controlHover : th.controlBg, th.border, 1.0f);
        DrawTextStr(L"-", qm, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(UiHitId::ExpQualMinus, qm);

        D2D1_RECT_F tr = D2D1::RectF(cx + 52 * s, cy + 136 * s, cx + cw - 52 * s, cy + 160 * s);
        DrawSlider(tr, (em.quality - 1) / 99.0f, th);
        AddHit(UiHitId::ExpQualSlider, tr);

        D2D1_RECT_F qp = D2D1::RectF(cx + cw - 44 * s, cy + 136 * s, cx + cw - 18 * s, cy + 160 * s);
        DrawRoundRect(qp, 4 * s, PtInR(state.mousePt, qp) ? th.controlHover : th.controlBg, th.border, 1.0f);
        DrawTextStr(L"+", qp, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(UiHitId::ExpQualPlus, qp);
    }

    DrawTextStr(L"Transparency / Matte", D2D1::RectF(cx + 18 * s, cy + 174 * s, cx + 240 * s, cy + 194 * s), m_fmtSmall.Get(), th.textMuted);
    auto mbtn = [&](D2D1_RECT_F rc, const wchar_t* lbl, bool active, bool enabled, UiHitId id) {
        bool hov = enabled && PtInR(state.mousePt, rc);
        DrawRoundRect(rc, 5 * s, active ? th.controlActive : (hov ? th.controlHover : th.controlBg),
                      active ? th.accent : (hov ? th.textMuted : th.border), 1.0f);
        DrawTextStr(lbl, rc, m_fmtSmall.Get(), !enabled ? th.textMuted : (active ? activeTxt : th.text), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (enabled) AddHit(id, rc);
    };
    mbtn(D2D1::RectF(cx + 18 * s, cy + 196 * s, cx + 136 * s, cy + 224 * s), L"Keep Alpha", em.matte == ExportMatte::KeepAlpha && curFmt.supportsAlpha, curFmt.supportsAlpha, UiHitId::ExpMatteKeep);
    mbtn(D2D1::RectF(cx + 142 * s, cy + 196 * s, cx + 260 * s, cy + 224 * s), L"White Matte", em.matte == ExportMatte::White || (!curFmt.supportsAlpha && em.matte == ExportMatte::KeepAlpha), true, UiHitId::ExpMatteWhite);
    mbtn(D2D1::RectF(cx + 266 * s, cy + 196 * s, cx + cw - 18 * s, cy + 224 * s), L"Black Matte", em.matte == ExportMatte::Black, true, UiHitId::ExpMatteBlack);

    wchar_t dimBuf[128];
    wsprintfW(dimBuf, L"%u x %u px   |   Est. Size: ", canvas.GetWidth(), canvas.GetHeight());
    std::wstring est = dimBuf;
    est += em.encodeValid ? FormatBytes(em.encodedBytes.size()) : L"...";
    DrawTextStr(est, D2D1::RectF(cx + 18 * s, cy + 234 * s, cx + cw - 18 * s, cy + 254 * s), m_fmtMono.Get(), th.textMuted);

    if (state.sourceFormatIsWebp) {
        DrawTextStr(L"Note: WebP is open-only — exporting in the selected format above.",
                    D2D1::RectF(cx + 18 * s, cy + 254 * s, cx + cw - 18 * s, cy + 272 * s), m_fmtSmall.Get(), activeTxt);
    }

    D2D1_RECT_F canRc = D2D1::RectF(cx + cw - 216 * s, cy + ch - 46 * s, cx + cw - 136 * s, cy + ch - 14 * s);
    bool canHov = PtInR(state.mousePt, canRc);
    DrawRoundRect(canRc, 6 * s, canHov ? th.controlHover : th.controlBg, canHov ? th.textMuted : th.border, 1.0f);
    DrawTextStr(L"Cancel", canRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ExpClose, canRc);

    D2D1_RECT_F sv = D2D1::RectF(cx + cw - 128 * s, cy + ch - 46 * s, cx + cw - 18 * s, cy + ch - 14 * s);
    DrawRoundRect(sv, 6 * s, PtInR(state.mousePt, sv) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Save As...", sv, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ExpSave, sv);

    if (em.dropdownOpen) {
        float itemH = 28 * s;
        D2D1_RECT_F listRc = D2D1::RectF(dd.left, dd.bottom + 2 * s, dd.right, dd.bottom + 2 * s + itemH * fmts.size());
        DrawRoundRect(listRc, 6 * s, th.cardBg, th.accent, 1.0f);
        for (size_t i = 0; i < fmts.size(); ++i) {
            D2D1_RECT_F ir = D2D1::RectF(listRc.left + 2, listRc.top + i * itemH, listRc.right - 2, listRc.top + (i + 1) * itemH);
            if (PtInR(state.mousePt, ir)) {
                SetColor(th.controlHover);
                m_d2dContext->FillRectangle(ir, m_brush.Get());
            }
            DrawTextStr(fmts[i].displayName, D2D1::RectF(ir.left + 10 * s, ir.top, ir.right, ir.bottom), m_fmtUi.Get(), th.text);
            AddHit(UiHitId::ExpFmtItem, ir, static_cast<int>(i));
        }
    }
}

void D2DRenderer::RenderPrintModal(const Canvas& canvas, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = std::min(780.0f * s, m_width - 40.0f * s);
    float ch = std::min(520.0f * s, m_height - 40.0f * s);
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::PrtCard, card);

    const auto& ps = state.printSettings;
    const auto& presets = PrintSettings::GetPaperPresets();
    int pIdx = std::clamp(ps.paperPresetIdx, 0, static_cast<int>(presets.size()) - 1);

    // Left: Virtual WYSIWYG paper preview
    float prevW = cw - 300 * s;
    D2D1_RECT_F prevBox = D2D1::RectF(cx + 18 * s, cy + 50 * s, cx + prevW, cy + ch - 20 * s);
    DrawRoundRect(prevBox, 6 * s, th.workspaceBg, th.border, 1.0f);

    float paperWmm = presets[pIdx].widthMm;
    float paperHmm = presets[pIdx].heightMm;
    if (ps.orientation == PrintOrientation::Landscape) std::swap(paperWmm, paperHmm);

    float pad = 24 * s;
    float scalePaper = std::min(((prevBox.right - prevBox.left) - pad * 2) / paperWmm,
                                ((prevBox.bottom - prevBox.top) - pad * 2) / paperHmm);
    float pw = paperWmm * scalePaper, ph = paperHmm * scalePaper;
    float px0 = ((prevBox.left + prevBox.right) - pw) * 0.5f;
    float py0 = ((prevBox.top + prevBox.bottom) - ph) * 0.5f;
    D2D1_RECT_F paperRc = D2D1::RectF(px0, py0, px0 + pw, py0 + ph);
    SetColor(D2D1::ColorF(1, 1, 1, 1));
    m_d2dContext->FillRectangle(paperRc, m_brush.Get());
    SetColor(th.border);
    m_d2dContext->DrawRectangle(paperRc, m_brush.Get(), 1.0f);

    float mMm = (ps.marginMode == PrintMarginMode::Normal) ? 12.7f : ((ps.marginMode == PrintMarginMode::Narrow) ? 6.35f : 0.0f);
    float mPx = mMm * scalePaper;
    D2D1_RECT_F contentRc = D2D1::RectF(paperRc.left + mPx, paperRc.top + mPx, paperRc.right - mPx, paperRc.bottom - mPx);
    if (m_canvasBitmap && contentRc.right > contentRc.left && contentRc.bottom > contentRc.top) {
        m_d2dContext->PushAxisAlignedClip(contentRc, D2D1_ANTIALIAS_MODE_ALIASED);
        float aw = contentRc.right - contentRc.left;
        float ah = contentRc.bottom - contentRc.top;
        float iw = static_cast<float>(canvas.GetWidth());
        float ih = static_cast<float>(canvas.GetHeight());
        float dw = aw, dh = ah;
        if (ps.scaleMode == PrintScaleMode::FitToPage) {
            float sc = std::min(aw / iw, ah / ih);
            dw = iw * sc; dh = ih * sc;
        } else if (ps.scaleMode == PrintScaleMode::FillPage) {
            float sc = std::max(aw / iw, ah / ih);
            dw = iw * sc; dh = ih * sc;
        } else {
            float mmPerPx = 25.4f / 96.0f;
            dw = iw * mmPerPx * scalePaper;
            dh = ih * mmPerPx * scalePaper;
        }
        float dx = contentRc.left + (aw - dw) * 0.5f;
        float dy = contentRc.top + (ah - dh) * 0.5f;
        m_d2dContext->DrawBitmap(m_canvasBitmap.Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh), 1.0f, D2D1_INTERPOLATION_MODE_LINEAR);
        m_d2dContext->PopAxisAlignedClip();
    }

    // Header
    D2D1_COLOR_F activeTxt = th.isDark ? th.accentHover : th.accent;
    DrawTextStr(L"Print Preview", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 38 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 40 * s, cy + 12 * s, cx + cw - 14 * s, cy + 38 * s);
    bool clHov = PtInR(state.mousePt, cl);
    DrawRoundRect(cl, 5 * s, clHov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"✕", cl, m_fmtCenter.Get(), clHov ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PrtClose, cl);

    // Right controls panel
    float rx = cx + prevW + 18 * s;
    float rw = cw - prevW - 36 * s;
    float ry = cy + 50 * s;
    auto seg = [&](D2D1_RECT_F rc, const wchar_t* lbl, bool active, UiHitId id) {
        bool hov = PtInR(state.mousePt, rc);
        DrawRoundRect(rc, 5 * s, active ? th.controlActive : (hov ? th.controlHover : th.controlBg),
                      active ? th.accent : (hov ? th.textMuted : th.border), 1.0f);
        DrawTextStr(lbl, rc, m_fmtSmall.Get(), active ? activeTxt : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(id, rc);
    };

    DrawTextStr(L"Printer", D2D1::RectF(rx, ry, rx + rw, ry + 18 * s), m_fmtSmall.Get(), th.textMuted);
    ry += 20 * s;
    std::wstring prtName = ps.printers.empty() ? L"No printers" : ps.printers[std::clamp(ps.selectedPrinterIdx, 0, static_cast<int>(ps.printers.size()) - 1)];
    D2D1_RECT_F pdd = D2D1::RectF(rx, ry, rx + rw, ry + 28 * s);
    DrawRoundRect(pdd, 5 * s, th.controlBg, th.border, 1.0f);
    DrawTextStr(prtName, D2D1::RectF(pdd.left + 8 * s, pdd.top, pdd.right - 20 * s, pdd.bottom), m_fmtSmall.Get(), th.text);
    AddHit(UiHitId::PrtPrinterDrop, pdd);
    ry += 38 * s;

    DrawTextStr(L"Paper Size", D2D1::RectF(rx, ry, rx + rw, ry + 18 * s), m_fmtSmall.Get(), th.textMuted);
    ry += 20 * s;
    D2D1_RECT_F sdd = D2D1::RectF(rx, ry, rx + rw, ry + 28 * s);
    DrawRoundRect(sdd, 5 * s, th.controlBg, th.border, 1.0f);
    DrawTextStr(presets[pIdx].name, D2D1::RectF(sdd.left + 8 * s, sdd.top, sdd.right - 20 * s, sdd.bottom), m_fmtSmall.Get(), th.text);
    AddHit(UiHitId::PrtPaperDrop, sdd);
    ry += 38 * s;

    DrawTextStr(L"Orientation", D2D1::RectF(rx, ry, rx + rw, ry + 18 * s), m_fmtSmall.Get(), th.textMuted);
    ry += 20 * s;
    seg(D2D1::RectF(rx, ry, rx + (rw - 6 * s) * 0.5f, ry + 28 * s), L"Portrait", ps.orientation == PrintOrientation::Portrait, UiHitId::PrtOrientPort);
    seg(D2D1::RectF(rx + (rw + 6 * s) * 0.5f, ry, rx + rw, ry + 28 * s), L"Landscape", ps.orientation == PrintOrientation::Landscape, UiHitId::PrtOrientLand);
    ry += 38 * s;

    DrawTextStr(L"Scaling", D2D1::RectF(rx, ry, rx + rw, ry + 18 * s), m_fmtSmall.Get(), th.textMuted);
    ry += 20 * s;
    float tw = (rw - 8 * s) / 3.0f;
    seg(D2D1::RectF(rx, ry, rx + tw, ry + 28 * s), L"Fit", ps.scaleMode == PrintScaleMode::FitToPage, UiHitId::PrtScaleFit);
    seg(D2D1::RectF(rx + tw + 4 * s, ry, rx + tw * 2 + 4 * s, ry + 28 * s), L"Fill", ps.scaleMode == PrintScaleMode::FillPage, UiHitId::PrtScaleFill);
    seg(D2D1::RectF(rx + tw * 2 + 8 * s, ry, rx + rw, ry + 28 * s), L"1:1", ps.scaleMode == PrintScaleMode::ActualSize, UiHitId::PrtScaleActual);
    ry += 38 * s;

    DrawTextStr(L"Margins", D2D1::RectF(rx, ry, rx + rw, ry + 18 * s), m_fmtSmall.Get(), th.textMuted);
    ry += 20 * s;
    seg(D2D1::RectF(rx, ry, rx + tw, ry + 28 * s), L"Normal", ps.marginMode == PrintMarginMode::Normal, UiHitId::PrtMarginNorm);
    seg(D2D1::RectF(rx + tw + 4 * s, ry, rx + tw * 2 + 4 * s, ry + 28 * s), L"Narrow", ps.marginMode == PrintMarginMode::Narrow, UiHitId::PrtMarginNarr);
    seg(D2D1::RectF(rx + tw * 2 + 8 * s, ry, rx + rw, ry + 28 * s), L"None", ps.marginMode == PrintMarginMode::Borderless, UiHitId::PrtMarginNone);
    ry += 40 * s;

    DrawTextStr(L"Copies", D2D1::RectF(rx, ry, rx + 70 * s, ry + 26 * s), m_fmtSmall.Get(), th.textMuted);
    seg(D2D1::RectF(rx + rw - 92 * s, ry, rx + rw - 66 * s, ry + 26 * s), L"-", false, UiHitId::PrtCopiesMinus);
    DrawTextStr(std::to_wstring(ps.copies), D2D1::RectF(rx + rw - 64 * s, ry, rx + rw - 28 * s, ry + 26 * s), m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    seg(D2D1::RectF(rx + rw - 26 * s, ry, rx + rw, ry + 26 * s), L"+", false, UiHitId::PrtCopiesPlus);

    D2D1_RECT_F sysBtn = D2D1::RectF(rx, cy + ch - 84 * s, rx + rw, cy + ch - 54 * s);
    bool sysHov = PtInR(state.mousePt, sysBtn);
    DrawRoundRect(sysBtn, 5 * s, sysHov ? th.controlHover : th.controlBg, sysHov ? th.textMuted : th.border, 1.0f);
    DrawTextStr(L"System Print Dialog...", sysBtn, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PrtSysDlg, sysBtn);

    float halfBtn = (rw - 8 * s) * 0.5f;
    D2D1_RECT_F canBtn = D2D1::RectF(rx, cy + ch - 48 * s, rx + halfBtn, cy + ch - 16 * s);
    bool canHov = PtInR(state.mousePt, canBtn);
    DrawRoundRect(canBtn, 6 * s, canHov ? th.controlHover : th.controlBg, canHov ? th.textMuted : th.border, 1.0f);
    DrawTextStr(L"Cancel", canBtn, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PrtClose, canBtn);

    D2D1_RECT_F goBtn = D2D1::RectF(rx + halfBtn + 8 * s, cy + ch - 48 * s, rx + rw, cy + ch - 16 * s);
    DrawRoundRect(goBtn, 6 * s, PtInR(state.mousePt, goBtn) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Print", goBtn, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PrtExecute, goBtn);

    // Dropdowns drawn last (scrollable when > 8 printers)
    if (ps.openDropdown == PrintDropdownState::Printer && !ps.printers.empty()) {
        float ih = 26 * s;
        int total = static_cast<int>(ps.printers.size());
        int vis = std::min(total, 8);
        int scroll = std::clamp(ps.printerScroll, 0, std::max(0, total - vis));
        D2D1_RECT_F lr = D2D1::RectF(pdd.left, pdd.bottom + 2 * s, pdd.right, pdd.bottom + 2 * s + ih * vis);
        DrawRoundRect(lr, 5 * s, th.cardBg, th.accent, 1.0f);
        for (int i = 0; i < vis; ++i) {
            int idx = scroll + i;
            D2D1_RECT_F ir = D2D1::RectF(lr.left + 2, lr.top + i * ih, lr.right - (total > vis ? 9 * s : 2.0f), lr.top + (i + 1) * ih);
            if (PtInR(state.mousePt, ir)) { SetColor(th.controlHover); m_d2dContext->FillRectangle(ir, m_brush.Get()); }
            DrawTextStr(ps.printers[idx], D2D1::RectF(ir.left + 8 * s, ir.top, ir.right, ir.bottom), m_fmtSmall.Get(), th.text);
            AddHit(UiHitId::PrtDropItem, ir, idx);
        }
    } else if (ps.openDropdown == PrintDropdownState::PaperSize) {
        float ih = 24 * s;
        D2D1_RECT_F lr = D2D1::RectF(sdd.left, sdd.bottom + 2 * s, sdd.right, sdd.bottom + 2 * s + ih * presets.size());
        DrawRoundRect(lr, 5 * s, th.cardBg, th.accent, 1.0f);
        for (size_t i = 0; i < presets.size(); ++i) {
            D2D1_RECT_F ir = D2D1::RectF(lr.left + 2, lr.top + i * ih, lr.right - 2, lr.top + (i + 1) * ih);
            if (PtInR(state.mousePt, ir)) { SetColor(th.controlHover); m_d2dContext->FillRectangle(ir, m_brush.Get()); }
            DrawTextStr(presets[i].name, D2D1::RectF(ir.left + 8 * s, ir.top, ir.right, ir.bottom), m_fmtSmall.Get(), th.text);
            AddHit(UiHitId::PrtDropItem, ir, static_cast<int>(i));
        }
    }
}

void D2DRenderer::RenderRecentModal(const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 540 * s, ch = 394 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::RecCard, card);

    DrawTextStr(L"Recent Files", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 38 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 40 * s, cy + 12 * s, cx + cw - 14 * s, cy + 38 * s);
    bool clHov = PtInR(state.mousePt, cl);
    DrawRoundRect(cl, 5 * s, clHov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"✕", cl, m_fmtCenter.Get(), clHov ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::RecClose, cl);

    bool anyMissing = false;
    if (state.recentFiles.empty()) {
        DrawTextStr(L"No recent images yet.", D2D1::RectF(cx + 20 * s, cy + 120 * s, cx + cw - 20 * s, cy + 160 * s), m_fmtUi.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    } else {
        float ry = cy + 48 * s;
        float ih = 27 * s;
        for (size_t i = 0; i < state.recentFiles.size() && i < 10; ++i) {
            bool exists = PathUtils::FileExists(state.recentFiles[i]);
            if (!exists) anyMissing = true;
            D2D1_RECT_F ir = D2D1::RectF(cx + 14 * s, ry, cx + cw - 14 * s, ry + ih);
            if (PtInR(state.mousePt, ir)) DrawRoundRect(ir, 4 * s, th.controlHover, D2D1::ColorF(0, 0, 0, 0), 0);
            std::wstring lbl = exists ? state.recentFiles[i] : (state.recentFiles[i] + L"  (missing)");
            DrawTextStr(lbl, D2D1::RectF(ir.left + 8 * s, ir.top, ir.right - 8 * s, ir.bottom), m_fmtSmall.Get(), exists ? th.text : th.textMuted);
            AddHit(UiHitId::RecItem, ir, static_cast<int>(i));
            ry += ih + 2 * s;
        }
    }

    // Footer: Remove Missing | Clear List | Close
    if (!state.recentFiles.empty()) {
        D2D1_RECT_F clrRc = D2D1::RectF(cx + 18 * s, cy + ch - 44 * s, cx + 104 * s, cy + ch - 14 * s);
        bool clrHov = PtInR(state.mousePt, clrRc);
        DrawRoundRect(clrRc, 5 * s, clrHov ? D2D1::ColorF(th.danger.r, th.danger.g, th.danger.b, 0.18f) : th.controlBg,
                      clrHov ? th.danger : th.border, 1.0f);
        DrawTextStr(L"Clear List", clrRc, m_fmtSmall.Get(), clrHov ? th.danger : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(UiHitId::RecClear, clrRc);

        if (anyMissing) {
            D2D1_RECT_F prnRc = D2D1::RectF(cx + 112 * s, cy + ch - 44 * s, cx + 228 * s, cy + ch - 14 * s);
            bool prnHov = PtInR(state.mousePt, prnRc);
            DrawRoundRect(prnRc, 5 * s, prnHov ? th.controlHover : th.controlBg, prnHov ? th.accent : th.border, 1.0f);
            DrawTextStr(L"Remove Missing", prnRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
            AddHit(UiHitId::RecPrune, prnRc);
        }
    }
    D2D1_RECT_F closeRc = D2D1::RectF(cx + cw - 98 * s, cy + ch - 44 * s, cx + cw - 18 * s, cy + ch - 14 * s);
    bool cHov = PtInR(state.mousePt, closeRc);
    DrawRoundRect(closeRc, 6 * s, cHov ? th.controlHover : th.controlBg, cHov ? th.textMuted : th.border, 1.0f);
    DrawTextStr(L"Close", closeRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::RecClose, closeRc);
}

void D2DRenderer::RenderAdjustBCModal(const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    // Light semi-transparent backdrop so the live canvas adjustment remains clearly visible underneath
    m_brush->SetColor(D2D1::ColorF(0, 0, 0, 0.22f));
    m_d2dContext->FillRectangle(D2D1::RectF(0, 0, static_cast<float>(m_width), static_cast<float>(m_height)), m_brush.Get());

    float cw = 392 * s, ch = 236 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::BcCard, card);

    DrawTextStr(L"Brightness & Contrast", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 38 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 40 * s, cy + 12 * s, cx + cw - 14 * s, cy + 38 * s);
    bool clHov = PtInR(state.mousePt, cl);
    DrawRoundRect(cl, 5 * s, clHov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"✕", cl, m_fmtCenter.Get(), clHov ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::BcClose, cl);

    auto drawRow = [&](float ry, const wchar_t* lbl, int val, UiHitId minusId, UiHitId sliderId, UiHitId plusId) {
        wchar_t vbuf[32];
        wsprintfW(vbuf, L"%s%d", val > 0 ? L"+" : L"", val);
        DrawTextStr(lbl, D2D1::RectF(cx + 18 * s, ry, cx + 160 * s, ry + 18 * s), m_fmtSmall.Get(), th.textMuted);
        DrawTextStr(vbuf, D2D1::RectF(cx + cw - 90 * s, ry, cx + cw - 18 * s, ry + 18 * s), m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_TRAILING);

        float by = ry + 22 * s;
        D2D1_RECT_F mRc = D2D1::RectF(cx + 18 * s, by, cx + 44 * s, by + 24 * s);
        DrawRoundRect(mRc, 4 * s, PtInR(state.mousePt, mRc) ? th.controlHover : th.controlBg, th.border, 1.0f);
        DrawTextStr(L"-", mRc, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(minusId, mRc);

        D2D1_RECT_F sRc = D2D1::RectF(cx + 52 * s, by, cx + cw - 52 * s, by + 24 * s);
        DrawSlider(sRc, (val + 100) / 200.0f, th);
        AddHit(sliderId, sRc);

        D2D1_RECT_F pRc = D2D1::RectF(cx + cw - 44 * s, by, cx + cw - 18 * s, by + 24 * s);
        DrawRoundRect(pRc, 4 * s, PtInR(state.mousePt, pRc) ? th.controlHover : th.controlBg, th.border, 1.0f);
        DrawTextStr(L"+", pRc, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(plusId, pRc);
    };

    drawRow(cy + 50 * s,  L"Brightness", state.bcBrightness, UiHitId::BcBriMinus, UiHitId::BcBriSlider, UiHitId::BcBriPlus);
    drawRow(cy + 112 * s, L"Contrast",   state.bcContrast,   UiHitId::BcConMinus, UiHitId::BcConSlider, UiHitId::BcConPlus);

    bool changed = (state.bcBrightness != 0 || state.bcContrast != 0);
    D2D1_RECT_F rstRc = D2D1::RectF(cx + 18 * s, cy + ch - 46 * s, cx + 86 * s, cy + ch - 14 * s);
    bool rstHov = changed && PtInR(state.mousePt, rstRc);
    DrawRoundRect(rstRc, 6 * s,
                  !changed ? D2D1::ColorF(th.controlBg.r, th.controlBg.g, th.controlBg.b, 0.55f) : (rstHov ? th.controlHover : th.controlBg),
                  !changed ? D2D1::ColorF(th.border.r, th.border.g, th.border.b, 0.65f) : (rstHov ? th.accent : th.border), 1.0f);
    DrawTextStr(L"Reset", rstRc, m_fmtSmall.Get(), changed ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    if (changed) AddHit(UiHitId::BcReset, rstRc);

    D2D1_RECT_F canRc = D2D1::RectF(cx + cw - 196 * s, cy + ch - 46 * s, cx + cw - 116 * s, cy + ch - 14 * s);
    bool canHov = PtInR(state.mousePt, canRc);
    DrawRoundRect(canRc, 6 * s, canHov ? th.controlHover : th.controlBg, canHov ? th.textMuted : th.border, 1.0f);
    DrawTextStr(L"Cancel", canRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::BcClose, canRc);

    D2D1_RECT_F okRc = D2D1::RectF(cx + cw - 108 * s, cy + ch - 46 * s, cx + cw - 18 * s, cy + ch - 14 * s);
    DrawRoundRect(okRc, 6 * s, PtInR(state.mousePt, okRc) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Apply", okRc, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::BcApply, okRc);
}

void D2DRenderer::RenderHelpModal(const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 568 * s, ch = 532 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::HelpCard, card);

    DrawTextStr(L"Keyboard Shortcuts", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 38 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 40 * s, cy + 12 * s, cx + cw - 14 * s, cy + 38 * s);
    bool clHov = PtInR(state.mousePt, cl);
    DrawRoundRect(cl, 5 * s, clHov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"✕", cl, m_fmtCenter.Get(), clHov ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::HelpClose, cl);

    static const std::pair<const wchar_t*, const wchar_t*> kKeys[] = {
        { L"Ctrl+N / Ctrl+O",       L"New Canvas / Open Image (incl. WebP)" },
        { L"Ctrl+Shift+V / F12",    L"New from Clipboard / New from Screen Capture" },
        { L"Ctrl+Shift+O",          L"Insert Image as Floating Layer (or Shift+Drop)" },
        { L"Ctrl+S / Ctrl+Shift+S", L"Save / Save As & Export Modal" },
        { L"Ctrl+P / Ctrl+R",       L"Print Preview / Recent Files" },
        { L"Ctrl+Z / Y / Shift+Z",  L"Undo / Redo" },
        { L"Ctrl+C / X / V",        L"Copy / Cut / Paste (PNG + DIBV5 alpha)" },
        { L"Ctrl+A / Ctrl+Drag",    L"Select All / Clone Active Selection" },
        { L"Arrows / Shift+Arrows", L"Nudge Selection 1 px / 10 px" },
        { L"Ctrl+E / Ctrl+Shift+T", L"Resize Image or Canvas / Trim Transparent" },
        { L"F11 / Ctrl+G / Shift+R",L"Full Screen / Toggle Grid / Toggle Rulers" },
        { L"P B E G I S T",         L"Pencil, Brush, Eraser, Fill, Picker, Select, Text" },
        { L"L U R O Y A C N Z / X", L"Line, Rect, RRect, Ellipse, Tri, Arrow, Curve, Poly, Zoom" },
        { L"Right-Drag (Eraser)",   L"Color-Replacer (replaces Color 1 with Color 2)" },
        { L"[ / ] (Shift faster)",  L"Decrease / Increase Active Tool Size" },
        { L"Shift+Click / Drag",    L"Straight Line / Constrain Shape & Aspect Ratio" },
        { L"Enter / Esc (Shapes)",  L"Commit Interactive Shape / Cancel Shape or Modal" },
        { L"Ctrl+Wheel / Space+Drag",L"Cursor-centered Zoom / Pan Canvas" },
        { L"Alt+F E V I H / F1",    L"Open Top Menus / Show Keyboard Shortcuts" },
    };

    float ry = cy + 46 * s;
    D2D1_COLOR_F keyCol = th.isDark ? th.accentHover : th.accent;
    for (const auto& kv : kKeys) {
        DrawTextStr(kv.first, D2D1::RectF(cx + 18 * s, ry, cx + 220 * s, ry + 22 * s), m_fmtMono.Get(), keyCol);
        DrawTextStr(kv.second, D2D1::RectF(cx + 224 * s, ry, cx + cw - 18 * s, ry + 22 * s), m_fmtSmall.Get(), th.text);
        ry += 24.5f * s;
    }
}
