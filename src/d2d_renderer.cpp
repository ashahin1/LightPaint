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
    m_checkerBitmapLight.Reset();
    m_checkerBitmapDark.Reset();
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
    auto mk = [&](uint32_t cA, uint32_t cB, ComPtr<ID2D1Bitmap1>& out) {
        if (out) return;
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
        m_d2dContext->CreateBitmap(D2D1::SizeU(sz, sz), pixels, sz * 4, &bp, &out);
    };
    mk(0xFFFFFFFFu, 0xFFCBD5E1u, m_checkerBitmapLight);
    mk(0xFF2B2B32u, 0xFF3A3A44u, m_checkerBitmapDark);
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
    float top = GetMenuBarHeight() + GetRibbonHeight();
    float bot = std::max(top + 10.0f, static_cast<float>(m_height) - GetStatusBarHeight());
    return D2D1::RectF(0.0f, top, static_cast<float>(m_width), bot);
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
    ID2D1Bitmap1* bmp = isDark ? m_checkerBitmapDark.Get() : m_checkerBitmapLight.Get();
    if (!bmp) return;
    ComPtr<ID2D1BitmapBrush> br;
    D2D1_BITMAP_BRUSH_PROPERTIES bp = D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_WRAP, D2D1_EXTEND_MODE_WRAP);
    if (SUCCEEDED(m_d2dContext->CreateBitmapBrush(bmp, bp, &br))) {
        m_d2dContext->FillRectangle(rc, br.Get());
    }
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
            // Artist paintbrush: tapered handle, ferrule, curved teardrop bristle head
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(10.0f, 11.2f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddLine(D2D1::Point2F(18.4f, 2.8f));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(19.5f, 1.9f), D2D1::Point2F(21.1f, 2.1f), D2D1::Point2F(21.5f, 3.0f)));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(22.1f, 4.1f), D2D1::Point2F(21.8f, 5.0f), D2D1::Point2F(21.0f, 5.8f)));
                s->AddLine(D2D1::Point2F(12.8f, 14.0f));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, tint, col, 1.6f);
            // Ferrule band
            SetColor(col);
            m_d2dContext->DrawLine(D2D1::Point2F(9.4f, 10.6f), D2D1::Point2F(13.4f, 14.6f), m_brush.Get(), 1.6f, rs);
            // Solid teardrop bristle head sweeping to fine tip
            drawPath([](ID2D1GeometrySink* s) {
                s->BeginFigure(D2D1::Point2F(9.9f, 11.5f), D2D1_FIGURE_BEGIN_FILLED);
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(7.0f, 12.6f), D2D1::Point2F(6.1f, 16.0f), D2D1::Point2F(3.3f, 20.7f)));
                s->AddBezier(D2D1::BezierSegment(
                    D2D1::Point2F(8.0f, 20.0f), D2D1::Point2F(11.6f, 18.0f), D2D1::Point2F(12.5f, 14.1f)));
                s->EndFigure(D2D1_FIGURE_END_CLOSED);
            }, col, col, 0.8f);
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
            m_d2dContext->DrawLine(p0, p1, m_brush.Get(), sw);
            float dx = p1.x - p0.x, dy = p1.y - p0.y;
            float len = std::sqrt(dx * dx + dy * dy);
            if (len > 2.0f) {
                float ux = dx / len, uy = dy / len;
                float headLen = std::clamp(sw * 4.2f, 10.0f * zoom, 36.0f * zoom);
                float headW = headLen * 0.58f;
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
            }
            break;
        }
        default: break;
    }
}

void D2DRenderer::Render(Canvas& canvas, const ToolState& tools, RenderState& state) {
    if (!m_d2dContext || !m_swapChain || !m_d2dTargetBitmap) {
        if (!CreateDeviceResources()) return;
    }

    m_hits.clear();
    m_hoveredTooltip.clear();
    ThemeColors th = GetTheme(state.isDark);
    SyncCanvasBitmap(canvas);

    m_d2dContext->BeginDraw();
    m_d2dContext->Clear(th.workspaceBg);

    RenderViewport(canvas, tools, state, th);
    RenderMenuBar(state, th);
    RenderRibbon(tools, state, th);
    RenderStatusBar(canvas, tools, state, th);

    if (state.activeModal == ActiveModal::None && !m_hoveredTooltip.empty()) {
        RenderTooltip(th);
    }

    switch (state.activeModal) {
        case ActiveModal::ColorPicker: RenderColorPickerModal(tools, state, th); break;
        case ActiveModal::NewCanvas:   RenderNewCanvasModal(state, th); break;
        case ActiveModal::Resize:      RenderResizeModal(state, th); break;
        case ActiveModal::Export:      RenderExportModal(canvas, state, th); break;
        case ActiveModal::Print:       RenderPrintModal(canvas, state, th); break;
        case ActiveModal::Recent:      RenderRecentModal(state, th); break;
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

    auto quickBtn = [&](const wchar_t* label, UiHitId id, bool enabled, float w = 48.0f) {
        D2D1_RECT_F rc = D2D1::RectF(x, 5.0f * s, x + w * s, h - 5.0f * s);
        bool hov = enabled && (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);
        if (hov) DrawRoundRect(rc, 4.0f * s, th.controlHover, D2D1::ColorF(0, 0, 0, 0), 0);
        DrawTextStr(label, rc, m_fmtSmall.Get(), enabled ? th.text : th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        if (enabled) AddHit(id, rc);
        x += w * s + 4.0f * s;
    };

    quickBtn(L"New",   UiHitId::QuickNew,   true, 40.0f);
    quickBtn(L"Open",  UiHitId::QuickOpen,  true, 46.0f);
    quickBtn(state.isModified ? L"Save*" : L"Save", UiHitId::QuickSave, true, 48.0f);
    quickBtn(L"Undo",  UiHitId::QuickUndo,  state.canUndo, 44.0f);
    quickBtn(L"Redo",  UiHitId::QuickRedo,  state.canRedo, 44.0f);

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
    rx -= tw + 6.0f * s;

    float pw = 52.0f * s;
    D2D1_RECT_F prtRc = D2D1::RectF(rx - pw, 5.0f * s, rx, h - 5.0f * s);
    bool pHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, prtRc);
    DrawRoundRect(prtRc, 4.0f * s, pHov ? th.controlHover : th.controlBg, th.border, 1.0f);
    DrawTextStr(L"Print", prtRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::QuickPrint, prtRc);
}

void D2DRenderer::RenderRibbon(const ToolState& tools, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    float top = GetMenuBarHeight();
    float h = GetRibbonHeight();
    D2D1_RECT_F rb = D2D1::RectF(0, top, static_cast<float>(m_width), top + h);
    SetColor(th.ribbonBg);
    m_d2dContext->FillRectangle(rb, m_brush.Get());
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(0, top + h - 0.5f), D2D1::Point2F(static_cast<float>(m_width), top + h - 0.5f), m_brush.Get(), 1.0f);

    float x = 10.0f * s;
    float btnW = 32.0f * s;
    float btnH = 30.0f * s;
    float gap = 3.0f * s;
    float gridTop = top + (h - (2.0f * btnH + gap)) * 0.5f;

    static const wchar_t* const kToolTooltips[] = {
        L"Pencil", L"Brush", L"Eraser", L"Fill (Bucket)", L"Color Picker",
        L"Rectangle Select", L"Text", L"Line", L"Rectangle", L"Rounded Rectangle",
        L"Ellipse", L"Triangle", L"Arrow", L"Zoom"
    };

    // 2 rows x 7 cols for all 14 tools
    for (int i = 0; i < static_cast<int>(ToolType::Count); ++i) {
        int col = i % 7;
        int row = i / 7;
        float bx = x + col * (btnW + gap);
        float by = gridTop + row * (btnH + gap);
        D2D1_RECT_F rc = D2D1::RectF(bx, by, bx + btnW, by + btnH);
        ToolType tt = static_cast<ToolType>(i);
        bool active = (tools.activeTool == tt);
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);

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

    x += 7 * (btnW + gap) + 10.0f * s;
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(x, top + 10.0f * s), D2D1::Point2F(x, top + h - 10.0f * s), m_brush.Get(), 1.0f);
    x += 12.0f * s;

    // Context tool properties panel
    float ctxW = 248.0f * s;
    auto labelVal = [&](float lx, float ly, const std::wstring& txt) {
        DrawTextStr(txt, D2D1::RectF(lx, ly, lx + ctxW, ly + 18.0f * s), m_fmtSmall.Get(), th.textMuted);
    };
    auto smallChip = [&](D2D1_RECT_F rc, const wchar_t* label, bool active, UiHitId id, int idx = -1) {
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);
        DrawRoundRect(rc, 4.0f * s, active ? th.controlActive : (hov ? th.controlHover : th.controlBg),
                      active ? th.accent : th.border, 1.0f);
        DrawTextStr(label, rc, m_fmtSmall.Get(), active ? th.accent : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(id, rc, idx);
    };

    ToolType at = tools.activeTool;
    if (at == ToolType::Pencil) {
        wchar_t buf[64]; wsprintfW(buf, L"Pencil Size: %d px", tools.pencilSize);
        labelVal(x, top + 10.0f * s, buf);
        D2D1_RECT_F tr = D2D1::RectF(x, top + 30.0f * s, x + 200.0f * s, top + 48.0f * s);
        DrawSlider(tr, (tools.pencilSize - 1) / 15.0f, th);
        AddHit(UiHitId::CtxSlider, tr, 0);
    } else if (at == ToolType::Brush) {
        wchar_t buf[64];
        wsprintfW(buf, L"Size: %d px   Opacity: %d%%   Hard: %d%%",
                  static_cast<int>(tools.brushSize + 0.5f),
                  static_cast<int>(tools.brushOpacity * 100.0f + 0.5f),
                  static_cast<int>(tools.brushHardness * 100.0f + 0.5f));
        labelVal(x, top + 6.0f * s, buf);
        D2D1_RECT_F tr1 = D2D1::RectF(x, top + 24.0f * s, x + 215.0f * s, top + 40.0f * s);
        DrawSlider(tr1, (tools.brushSize - 1.0f) / 159.0f, th);
        AddHit(UiHitId::CtxSlider, tr1, 0);
        D2D1_RECT_F tr2 = D2D1::RectF(x, top + 44.0f * s, x + 102.0f * s, top + 60.0f * s);
        DrawSlider(tr2, tools.brushOpacity, th);
        AddHit(UiHitId::CtxSlider, tr2, 1);
        D2D1_RECT_F tr3 = D2D1::RectF(x + 114.0f * s, top + 44.0f * s, x + 215.0f * s, top + 60.0f * s);
        DrawSlider(tr3, tools.brushHardness, th);
        AddHit(UiHitId::CtxSlider, tr3, 2);
    } else if (at == ToolType::Eraser) {
        wchar_t buf[64]; wsprintfW(buf, L"Eraser Size: %d px", static_cast<int>(tools.eraserSize + 0.5f));
        labelVal(x, top + 6.0f * s, buf);
        D2D1_RECT_F tr = D2D1::RectF(x, top + 24.0f * s, x + 215.0f * s, top + 40.0f * s);
        DrawSlider(tr, (tools.eraserSize - 1.0f) / 159.0f, th);
        AddHit(UiHitId::CtxSlider, tr, 0);
        smallChip(D2D1::RectF(x, top + 44.0f * s, x + 64.0f * s, top + 68.0f * s), tools.eraserRound ? L"Round" : L"Square", true, UiHitId::CtxToggle1);
        smallChip(D2D1::RectF(x + 70.0f * s, top + 44.0f * s, x + 150.0f * s, top + 68.0f * s),
                  tools.eraserMode == EraserMode::Transparent ? L"Alpha = 0" : L"Color 2", true, UiHitId::CtxToggle2);
    } else if (at == ToolType::Fill) {
        wchar_t buf[64]; wsprintfW(buf, L"Fill Tolerance: %d%%", tools.fillTolerance);
        labelVal(x, top + 10.0f * s, buf);
        D2D1_RECT_F tr = D2D1::RectF(x, top + 30.0f * s, x + 205.0f * s, top + 48.0f * s);
        DrawSlider(tr, tools.fillTolerance / 100.0f, th);
        AddHit(UiHitId::CtxSlider, tr, 0);
    } else if (IsShapeTool(at)) {
        wchar_t buf[64]; wsprintfW(buf, L"Stroke Width: %d px", static_cast<int>(tools.shapeStrokeWidth + 0.5f));
        labelVal(x, top + 6.0f * s, buf);
        D2D1_RECT_F tr = D2D1::RectF(x, top + 24.0f * s, x + 215.0f * s, top + 40.0f * s);
        DrawSlider(tr, (tools.shapeStrokeWidth - 1.0f) / 31.0f, th);
        AddHit(UiHitId::CtxSlider, tr, 0);
        smallChip(D2D1::RectF(x, top + 44.0f * s, x + 58.0f * s, top + 68.0f * s), L"Outline", tools.shapeStyle == ShapeStyle::Outline, UiHitId::CtxToggle1, 0);
        smallChip(D2D1::RectF(x + 62.0f * s, top + 44.0f * s, x + 106.0f * s, top + 68.0f * s), L"Fill", tools.shapeStyle == ShapeStyle::Fill, UiHitId::CtxToggle1, 1);
        smallChip(D2D1::RectF(x + 110.0f * s, top + 44.0f * s, x + 158.0f * s, top + 68.0f * s), L"Both", tools.shapeStyle == ShapeStyle::OutlineAndFill, UiHitId::CtxToggle1, 2);
        smallChip(D2D1::RectF(x + 164.0f * s, top + 44.0f * s, x + 206.0f * s, top + 68.0f * s), L"AA", tools.shapeAntiAlias, UiHitId::CtxToggle2);
    } else if (at == ToolType::Select) {
        labelVal(x, top + 8.0f * s, L"Selection Actions");
        smallChip(D2D1::RectF(x, top + 34.0f * s, x + 64.0f * s, top + 60.0f * s), L"Crop", tools.selection.active, UiHitId::CtxBtn1);
        smallChip(D2D1::RectF(x + 70.0f * s, top + 34.0f * s, x + 156.0f * s, top + 60.0f * s), L"Transp. BG", tools.transparentSelection, UiHitId::CtxToggle1);
        smallChip(D2D1::RectF(x + 162.0f * s, top + 34.0f * s, x + 220.0f * s, top + 60.0f * s), L"Delete", tools.selection.active, UiHitId::CtxBtn2);
    } else if (at == ToolType::Text) {
        smallChip(D2D1::RectF(x, top + 10.0f * s, x + 112.0f * s, top + 34.0f * s), tools.textEditor.fontFamily.c_str(), false, UiHitId::CtxFontCycle);
        smallChip(D2D1::RectF(x + 118.0f * s, top + 10.0f * s, x + 142.0f * s, top + 34.0f * s), L"-", false, UiHitId::CtxSizeMinus);
        wchar_t szBuf[24]; wsprintfW(szBuf, L"%d", static_cast<int>(tools.textEditor.fontSize + 0.5f));
        DrawTextStr(szBuf, D2D1::RectF(x + 142.0f * s, top + 10.0f * s, x + 178.0f * s, top + 34.0f * s), m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        smallChip(D2D1::RectF(x + 178.0f * s, top + 10.0f * s, x + 202.0f * s, top + 34.0f * s), L"+", false, UiHitId::CtxSizePlus);

        smallChip(D2D1::RectF(x, top + 40.0f * s, x + 34.0f * s, top + 66.0f * s), L"B", tools.textEditor.bold, UiHitId::CtxToggle1);
        smallChip(D2D1::RectF(x + 38.0f * s, top + 40.0f * s, x + 72.0f * s, top + 66.0f * s), L"I", tools.textEditor.italic, UiHitId::CtxToggle2);
        smallChip(D2D1::RectF(x + 76.0f * s, top + 40.0f * s, x + 110.0f * s, top + 66.0f * s), L"U", tools.textEditor.underline, UiHitId::CtxToggle3);
        if (tools.textEditor.active) {
            smallChip(D2D1::RectF(x + 118.0f * s, top + 40.0f * s, x + 202.0f * s, top + 66.0f * s), L"Apply", true, UiHitId::CtxBtn1);
        }
    } else if (at == ToolType::Eyedropper) {
        labelVal(x, top + 16.0f * s, L"Click to pick Color 1 (right-click: Color 2)");
        labelVal(x, top + 36.0f * s, L"Auto-returns to previous tool.");
    } else if (at == ToolType::Zoom) {
        labelVal(x, top + 16.0f * s, L"Click to Zoom In (right-click: Out)");
        labelVal(x, top + 36.0f * s, L"Or hold Ctrl + Mouse Wheel.");
    }

    x += ctxW;
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(x, top + 10.0f * s), D2D1::Point2F(x, top + h - 10.0f * s), m_brush.Get(), 1.0f);
    x += 12.0f * s;

    // Color 1 & Color 2 swatches + swap
    float swSz = 36.0f * s;
    D2D1_RECT_F c1Rc = D2D1::RectF(x, top + 12.0f * s, x + swSz, top + 12.0f * s + swSz);
    DrawCheckerRect(c1Rc, th.isDark, 6.0f * s);
    SetColor(BgraToD2D(tools.primaryColor));
    m_d2dContext->FillRectangle(c1Rc, m_brush.Get());
    SetColor(tools.editingColorSlot == 0 ? th.accent : th.border);
    m_d2dContext->DrawRectangle(c1Rc, m_brush.Get(), tools.editingColorSlot == 0 ? 2.5f * s : 1.0f);
    AddHit(UiHitId::ColorSlot1, c1Rc);
    DrawTextStr(L"1", D2D1::RectF(c1Rc.left, c1Rc.bottom + 2.0f * s, c1Rc.right, c1Rc.bottom + 18.0f * s), m_fmtSmall.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

    float c2x = x + swSz + 6.0f * s;
    D2D1_RECT_F c2Rc = D2D1::RectF(c2x, top + 12.0f * s, c2x + swSz, top + 12.0f * s + swSz);
    DrawCheckerRect(c2Rc, th.isDark, 6.0f * s);
    SetColor(BgraToD2D(tools.secondaryColor));
    m_d2dContext->FillRectangle(c2Rc, m_brush.Get());
    SetColor(tools.editingColorSlot == 1 ? th.accent : th.border);
    m_d2dContext->DrawRectangle(c2Rc, m_brush.Get(), tools.editingColorSlot == 1 ? 2.5f * s : 1.0f);
    AddHit(UiHitId::ColorSlot2, c2Rc);
    DrawTextStr(L"2", D2D1::RectF(c2Rc.left, c2Rc.bottom + 2.0f * s, c2Rc.right, c2Rc.bottom + 18.0f * s), m_fmtSmall.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);

    float swapX = c2x + swSz + 6.0f * s;
    D2D1_RECT_F swapRc = D2D1::RectF(swapX, top + 12.0f * s, swapX + 26.0f * s, top + 36.0f * s);
    bool swapHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, swapRc);
    DrawRoundRect(swapRc, 4.0f * s, swapHov ? th.controlHover : th.controlBg, th.border, 1.0f);
    DrawTextStr(L"⇄", swapRc, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ColorSwap, swapRc);

    // 20-color palette (2 rows x 10 cols)
    x = swapX + 36.0f * s;
    const auto& pal = ToolState::GetDefaultPalette();
    float pSz = 24.0f * s;
    float pGap = 4.0f * s;
    for (int i = 0; i < 20; ++i) {
        int col = i % 10;
        int row = i / 10;
        D2D1_RECT_F prc = D2D1::RectF(x + col * (pSz + pGap), top + 12.0f * s + row * (pSz + pGap),
                                      x + col * (pSz + pGap) + pSz, top + 12.0f * s + row * (pSz + pGap) + pSz);
        DrawCheckerRect(prc, th.isDark, 6.0f * s);
        SetColor(BgraToD2D(pal[i]));
        m_d2dContext->FillRectangle(prc, m_brush.Get());
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, prc);
        SetColor(hov ? th.accent : th.border);
        m_d2dContext->DrawRectangle(prc, m_brush.Get(), hov ? 2.0f : 1.0f);
        AddHit(UiHitId::PaletteSwatch, prc, i);
    }

    // Edit Colors button
    float editX = x + 10 * (pSz + pGap) + 8.0f * s;
    D2D1_RECT_F editRc = D2D1::RectF(editX, top + 14.0f * s, editX + 68.0f * s, top + 62.0f * s);
    bool edHov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, editRc);
    DrawRoundRect(editRc, 6.0f * s, edHov ? th.controlHover : th.controlBg, th.border, 1.0f);
    DrawTextStr(L"RGBA\nPicker", editRc, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ColorEditBtn, editRc);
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

    // Live shape preview
    if (tools.shapePreview.active) {
        DrawShapeGeometry(tools.shapePreview, cr.left, cr.top, state.zoom);
    }

    // Floating selection
    if (tools.selection.active && tools.selection.w > 0 && tools.selection.h > 0) {
        D2D1_RECT_F sr = D2D1::RectF(
            cr.left + tools.selection.x * state.zoom,
            cr.top + tools.selection.y * state.zoom,
            cr.left + (tools.selection.x + tools.selection.w) * state.zoom,
            cr.top + (tools.selection.y + tools.selection.h) * state.zoom);

        if (tools.selection.lifted && !tools.selection.pixels.empty()) {
            size_t h = tools.selection.pixels.size() ^ (static_cast<size_t>(tools.selection.w) << 16) ^ tools.selection.pixels[0] ^ tools.selection.pixels.back();
            if (!m_floatingBitmap || m_floatingW != tools.selection.w || m_floatingH != tools.selection.h || m_floatingHash != h) {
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
                m_floatingHash = h;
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

    // Active DirectWrite text editor box
    if (tools.textEditor.active) {
        const auto& ed = tools.textEditor;
        D2D1_RECT_F tr = D2D1::RectF(cr.left + ed.x * state.zoom, cr.top + ed.y * state.zoom,
                                     cr.left + (ed.x + ed.w) * state.zoom, cr.top + (ed.y + ed.h) * state.zoom);
        SetColor(th.accent);
        m_d2dContext->DrawRectangle(tr, m_brush.Get(), 1.5f, m_dashedStyle.Get());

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

    // Pixel grid (when enabled or zoomed >= 800%)
    if ((state.showGrid || state.zoom >= 8.0f) && state.zoom >= 4.0f) {
        SetColor(D2D1::ColorF(0.5f, 0.5f, 0.55f, 0.30f));
        int x0 = std::max(0, static_cast<int>(std::floor((vp.left - cr.left) / state.zoom)));
        int x1 = std::min(static_cast<int>(canvas.GetWidth()), static_cast<int>(std::ceil((vp.right - cr.left) / state.zoom)));
        int y0 = std::max(0, static_cast<int>(std::floor((vp.top - cr.top) / state.zoom)));
        int y1 = std::min(static_cast<int>(canvas.GetHeight()), static_cast<int>(std::ceil((vp.bottom - cr.top) / state.zoom)));
        for (int gx = x0; gx <= x1; ++gx) {
            float sx = std::floor(cr.left + gx * state.zoom) + 0.5f;
            m_d2dContext->DrawLine(D2D1::Point2F(sx, std::max(vp.top, cr.top)), D2D1::Point2F(sx, std::min(vp.bottom, cr.bottom)), m_brush.Get(), 1.0f);
        }
        for (int gy = y0; gy <= y1; ++gy) {
            float sy = std::floor(cr.top + gy * state.zoom) + 0.5f;
            m_d2dContext->DrawLine(D2D1::Point2F(std::max(vp.left, cr.left), sy), D2D1::Point2F(std::min(vp.right, cr.right), sy), m_brush.Get(), 1.0f);
        }
    }

    // Canvas border + 8 resize handles
    SetColor(th.border);
    m_d2dContext->DrawRectangle(cr, m_brush.Get(), 1.0f);
    if (state.activeModal == ActiveModal::None && !tools.textEditor.active) {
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
            SetColor(th.cardBg);
            m_d2dContext->FillRectangle(hr, m_brush.Get());
            SetColor(th.textMuted);
            m_d2dContext->DrawRectangle(hr, m_brush.Get(), 1.2f);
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

    // Brush/Eraser cursor outline preview
    if (state.mouseInViewport && state.activeModal == ActiveModal::None &&
        (tools.activeTool == ToolType::Brush || tools.activeTool == ToolType::Eraser)) {
        float dia = (tools.activeTool == ToolType::Brush) ? tools.brushSize : tools.eraserSize;
        float r = std::max(2.0f, dia * 0.5f * state.zoom);
        D2D1_POINT_2F mp = D2D1::Point2F(static_cast<float>(state.mousePt.x), static_cast<float>(state.mousePt.y));
        SetColor(D2D1::ColorF(1, 1, 1, 0.8f));
        if (tools.activeTool == ToolType::Eraser && !tools.eraserRound) {
            m_d2dContext->DrawRectangle(D2D1::RectF(mp.x - r, mp.y - r, mp.x + r, mp.y + r), m_brush.Get(), 1.0f);
            SetColor(D2D1::ColorF(0, 0, 0, 0.65f));
            m_d2dContext->DrawRectangle(D2D1::RectF(mp.x - r - 1, mp.y - r - 1, mp.x + r + 1, mp.y + r + 1), m_brush.Get(), 1.0f);
        } else {
            m_d2dContext->DrawEllipse(D2D1::Ellipse(mp, r, r), m_brush.Get(), 1.0f);
            SetColor(D2D1::ColorF(0, 0, 0, 0.65f));
            m_d2dContext->DrawEllipse(D2D1::Ellipse(mp, r + 1, r + 1), m_brush.Get(), 1.0f);
        }
    }

    m_d2dContext->PopAxisAlignedClip();
}

void D2DRenderer::RenderStatusBar(const Canvas& canvas, const ToolState& tools, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    float h = GetStatusBarHeight();
    float top = static_cast<float>(m_height) - h;
    SetColor(th.chromeBg);
    m_d2dContext->FillRectangle(D2D1::RectF(0, top, static_cast<float>(m_width), static_cast<float>(m_height)), m_brush.Get());
    SetColor(th.border);
    m_d2dContext->DrawLine(D2D1::Point2F(0, top + 0.5f), D2D1::Point2F(static_cast<float>(m_width), top + 0.5f), m_brush.Get(), 1.0f);

    std::wstring info = ToolState::GetToolName(tools.activeTool);
    info += L"   |   ";
    wchar_t buf[160];
    if (state.cursorCanvasX >= 0 && state.cursorCanvasY >= 0 &&
        state.cursorCanvasX < static_cast<int>(canvas.GetWidth()) &&
        state.cursorCanvasY < static_cast<int>(canvas.GetHeight())) {
        wsprintfW(buf, L"%d, %d px", state.cursorCanvasX, state.cursorCanvasY);
        info += buf;
    } else {
        info += L"- , -";
    }
    if (tools.selection.active && tools.selection.w > 0 && tools.selection.h > 0) {
        wsprintfW(buf, L"   |   Sel: %d x %d", tools.selection.w, tools.selection.h);
        info += buf;
    }
    wsprintfW(buf, L"   |   Canvas: %u x %u px", canvas.GetWidth(), canvas.GetHeight());
    info += buf;

    DrawTextStr(info, D2D1::RectF(12.0f * s, top, static_cast<float>(m_width) - 340.0f * s, static_cast<float>(m_height)),
                m_fmtSmall.Get(), th.textMuted);

    // Right zoom controls
    float rx = static_cast<float>(m_width) - 10.0f * s;
    wchar_t zbuf[24];
    wsprintfW(zbuf, L"%d%%", static_cast<int>(state.zoom * 100.0f + 0.5f));
    DrawTextStr(zbuf, D2D1::RectF(rx - 46.0f * s, top, rx, static_cast<float>(m_height)), m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    rx -= 50.0f * s;

    auto zBtn = [&](const wchar_t* lbl, UiHitId id, float w, bool active = false) {
        D2D1_RECT_F rc = D2D1::RectF(rx - w * s, top + 4.0f * s, rx, static_cast<float>(m_height) - 4.0f * s);
        bool hov = (state.activeModal == ActiveModal::None) && PtInR(state.mousePt, rc);
        DrawRoundRect(rc, 3.0f * s, active ? th.controlActive : (hov ? th.controlHover : D2D1::ColorF(0, 0, 0, 0)),
                      active ? th.accent : th.border, 1.0f);
        DrawTextStr(lbl, rc, m_fmtSmall.Get(), active ? th.accent : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(id, rc);
        rx -= w * s + 4.0f * s;
    };

    zBtn(L"+", UiHitId::StatusZoomIn, 22.0f);
    float slW = 100.0f * s;
    D2D1_RECT_F slRc = D2D1::RectF(rx - slW, top + 4.0f * s, rx, static_cast<float>(m_height) - 4.0f * s);
    float logMin = std::log(0.1f), logMax = std::log(32.0f);
    float zt = (std::log(std::clamp(state.zoom, 0.1f, 32.0f)) - logMin) / (logMax - logMin);
    DrawSlider(slRc, zt, th);
    AddHit(UiHitId::StatusZoomSlider, slRc);
    rx -= slW + 4.0f * s;

    zBtn(L"-", UiHitId::StatusZoomOut, 22.0f);
    zBtn(L"100%", UiHitId::StatusZoom100, 38.0f);
    zBtn(L"Fit", UiHitId::StatusZoomFit, 32.0f);
    zBtn(L"Grid", UiHitId::StatusGrid, 36.0f, state.showGrid);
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

    float cw = 360.0f * s, ch = 350.0f * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10.0f * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::PickerCard, card);

    DrawTextStr(L"RGBA Color Picker", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 40 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 38 * s, cy + 12 * s, cx + cw - 12 * s, cy + 36 * s);
    DrawRoundRect(cl, 4 * s, PtInR(state.mousePt, cl) ? th.controlHover : D2D1::ColorF(0, 0, 0, 0), D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"X", cl, m_fmtCenter.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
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
    D2D1_RECT_F hueRc = D2D1::RectF(svRc.right + 14 * s, svY, svRc.right + 36 * s, svY + svS);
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
    D2D1_RECT_F aRc = D2D1::RectF(hueRc.right + 14 * s, svY, hueRc.right + 36 * s, svY + svS);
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

    // Preview swatch + hex + Apply
    uint32_t cur = ColorConv::HsvaToBgra(cp.hsva);
    D2D1_RECT_F prevRc = D2D1::RectF(svX, svRc.bottom + 14 * s, svX + 54 * s, svRc.bottom + 54 * s);
    DrawCheckerRect(prevRc, th.isDark, 6 * s);
    SetColor(BgraToD2D(cur));
    m_d2dContext->FillRectangle(prevRc, m_brush.Get());
    SetColor(th.border);
    m_d2dContext->DrawRectangle(prevRc, m_brush.Get(), 1.0f);

    D2D1_RECT_F hexRc = D2D1::RectF(prevRc.right + 12 * s, prevRc.top + 4 * s, cx + cw - 18 * s, prevRc.bottom - 4 * s);
    DrawRoundRect(hexRc, 5 * s, th.controlBg, cp.editingHex ? th.accent : th.border, cp.editingHex ? 2.0f : 1.0f);
    std::wstring hexStr = cp.editingHex ? (cp.hexBuffer + (state.caretVisible ? L"|" : L"")) : ColorConv::BgraToHex(cur, true);
    DrawTextStr(hexStr, hexRc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PickerHexBox, hexRc);

    wchar_t rgbaBuf[64];
    wsprintfW(rgbaBuf, L"R:%u  G:%u  B:%u  A:%u", Pixel::R(cur), Pixel::G(cur), Pixel::B(cur), Pixel::A(cur));
    DrawTextStr(rgbaBuf, D2D1::RectF(svX, prevRc.bottom + 6 * s, cx + cw - 18 * s, prevRc.bottom + 26 * s), m_fmtSmall.Get(), th.textMuted);

    D2D1_RECT_F okRc = D2D1::RectF(cx + cw - 108 * s, cy + ch - 46 * s, cx + cw - 18 * s, cy + ch - 14 * s);
    DrawRoundRect(okRc, 6 * s, PtInR(state.mousePt, okRc) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Apply", okRc, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PickerApply, okRc);
}

void D2DRenderer::RenderNewCanvasModal(const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 360 * s, ch = 260 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::NewCard, card);

    DrawTextStr(L"New Canvas", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 40 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 38 * s, cy + 12 * s, cx + cw - 12 * s, cy + 36 * s);
    DrawTextStr(L"X", cl, m_fmtCenter.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewClose, cl);

    const auto& nm = state.newModal;
    DrawTextStr(L"Width (px)", D2D1::RectF(cx + 18 * s, cy + 52 * s, cx + 120 * s, cy + 72 * s), m_fmtSmall.Get(), th.textMuted);
    D2D1_RECT_F wRc = D2D1::RectF(cx + 18 * s, cy + 74 * s, cx + 168 * s, cy + 104 * s);
    DrawRoundRect(wRc, 5 * s, th.controlBg, nm.activeField == 1 ? th.accent : th.border, nm.activeField == 1 ? 2.0f : 1.0f);
    DrawTextStr(nm.activeField == 1 ? nm.editBuffer : std::to_wstring(nm.width), wRc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewWBox, wRc);

    DrawTextStr(L"Height (px)", D2D1::RectF(cx + 190 * s, cy + 52 * s, cx + 300 * s, cy + 72 * s), m_fmtSmall.Get(), th.textMuted);
    D2D1_RECT_F hRc = D2D1::RectF(cx + 190 * s, cy + 74 * s, cx + cw - 18 * s, cy + 104 * s);
    DrawRoundRect(hRc, 5 * s, th.controlBg, nm.activeField == 2 ? th.accent : th.border, nm.activeField == 2 ? 2.0f : 1.0f);
    DrawTextStr(nm.activeField == 2 ? nm.editBuffer : std::to_wstring(nm.height), hRc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewHBox, hRc);

    const wchar_t* presets[4] = { L"800x600", L"1280x720", L"1920x1080", L"512x512" };
    float px = cx + 18 * s;
    for (int i = 0; i < 4; ++i) {
        D2D1_RECT_F pr = D2D1::RectF(px, cy + 118 * s, px + 76 * s, cy + 144 * s);
        DrawRoundRect(pr, 4 * s, PtInR(state.mousePt, pr) ? th.controlHover : th.controlBg, th.border, 1.0f);
        DrawTextStr(presets[i], pr, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(UiHitId::NewPreset, pr, i);
        px += 82 * s;
    }

    D2D1_RECT_F bgW = D2D1::RectF(cx + 18 * s, cy + 160 * s, cx + 174 * s, cy + 190 * s);
    DrawRoundRect(bgW, 5 * s, !nm.transparentBg ? th.controlActive : th.controlBg, !nm.transparentBg ? th.accent : th.border, 1.0f);
    DrawTextStr(L"White Background", bgW, m_fmtSmall.Get(), !nm.transparentBg ? th.accent : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewBgWhite, bgW);

    D2D1_RECT_F bgT = D2D1::RectF(cx + 184 * s, cy + 160 * s, cx + cw - 18 * s, cy + 190 * s);
    DrawRoundRect(bgT, 5 * s, nm.transparentBg ? th.controlActive : th.controlBg, nm.transparentBg ? th.accent : th.border, 1.0f);
    DrawTextStr(L"Transparent", bgT, m_fmtSmall.Get(), nm.transparentBg ? th.accent : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewBgTrans, bgT);

    D2D1_RECT_F ok = D2D1::RectF(cx + cw - 108 * s, cy + ch - 46 * s, cx + cw - 18 * s, cy + ch - 14 * s);
    DrawRoundRect(ok, 6 * s, PtInR(state.mousePt, ok) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Create", ok, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::NewCreate, ok);
}

void D2DRenderer::RenderResizeModal(const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 370 * s, ch = 290 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::ResizeCard, card);

    DrawTextStr(L"Resize Image / Canvas", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 40 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 38 * s, cy + 12 * s, cx + cw - 12 * s, cy + 36 * s);
    DrawTextStr(L"X", cl, m_fmtCenter.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ResizeClose, cl);

    const auto& rm = state.resizeModal;
    auto seg = [&](D2D1_RECT_F rc, const wchar_t* lbl, bool active, UiHitId id) {
        DrawRoundRect(rc, 5 * s, active ? th.controlActive : th.controlBg, active ? th.accent : th.border, 1.0f);
        DrawTextStr(lbl, rc, m_fmtSmall.Get(), active ? th.accent : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(id, rc);
    };

    seg(D2D1::RectF(cx + 18 * s, cy + 48 * s, cx + 180 * s, cy + 76 * s), L"Resize Image (Scale)", rm.resizeImage, UiHitId::ResizeModeImage);
    seg(D2D1::RectF(cx + 188 * s, cy + 48 * s, cx + cw - 18 * s, cy + 76 * s), L"Resize Canvas (Bounds)", !rm.resizeImage, UiHitId::ResizeModeCanvas);

    seg(D2D1::RectF(cx + 18 * s, cy + 86 * s, cx + 96 * s, cy + 112 * s), L"Pixels", !rm.unitPercent, UiHitId::ResizeUnitPx);
    seg(D2D1::RectF(cx + 102 * s, cy + 86 * s, cx + 180 * s, cy + 112 * s), L"Percent %", rm.unitPercent, UiHitId::ResizeUnitPct);
    seg(D2D1::RectF(cx + 210 * s, cy + 86 * s, cx + cw - 18 * s, cy + 112 * s), rm.lockAspect ? L"Aspect: Locked" : L"Aspect: Free", rm.lockAspect, UiHitId::ResizeLock);

    DrawTextStr(rm.unitPercent ? L"Width (%)" : L"Width (px)", D2D1::RectF(cx + 18 * s, cy + 122 * s, cx + 150 * s, cy + 140 * s), m_fmtSmall.Get(), th.textMuted);
    D2D1_RECT_F wRc = D2D1::RectF(cx + 18 * s, cy + 142 * s, cx + 174 * s, cy + 172 * s);
    DrawRoundRect(wRc, 5 * s, th.controlBg, rm.activeField == 1 ? th.accent : th.border, rm.activeField == 1 ? 2.0f : 1.0f);
    DrawTextStr(rm.activeField == 1 ? rm.editBuffer : std::to_wstring(rm.width), wRc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ResizeWBox, wRc);

    DrawTextStr(rm.unitPercent ? L"Height (%)" : L"Height (px)", D2D1::RectF(cx + 194 * s, cy + 122 * s, cx + 330 * s, cy + 140 * s), m_fmtSmall.Get(), th.textMuted);
    D2D1_RECT_F hRc = D2D1::RectF(cx + 194 * s, cy + 142 * s, cx + cw - 18 * s, cy + 172 * s);
    DrawRoundRect(hRc, 5 * s, th.controlBg, rm.activeField == 2 ? th.accent : th.border, rm.activeField == 2 ? 2.0f : 1.0f);
    DrawTextStr(rm.activeField == 2 ? rm.editBuffer : std::to_wstring(rm.height), hRc, m_fmtMono.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ResizeHBox, hRc);

    if (rm.resizeImage) {
        seg(D2D1::RectF(cx + 18 * s, cy + 188 * s, cx + 180 * s, cy + 216 * s), L"Bicubic (Smooth)", rm.bicubic, UiHitId::ResizeBicubic);
        seg(D2D1::RectF(cx + 188 * s, cy + 188 * s, cx + cw - 18 * s, cy + 216 * s), L"Nearest (Pixel Art)", !rm.bicubic, UiHitId::ResizeNearest);
    }

    D2D1_RECT_F ok = D2D1::RectF(cx + cw - 108 * s, cy + ch - 46 * s, cx + cw - 18 * s, cy + ch - 14 * s);
    DrawRoundRect(ok, 6 * s, PtInR(state.mousePt, ok) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Apply", ok, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ResizeApply, ok);
}

void D2DRenderer::RenderExportModal(const Canvas& canvas, const RenderState& state, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 400 * s, ch = 310 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::ExpCard, card);

    DrawTextStr(L"Save / Export Image", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 40 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 38 * s, cy + 12 * s, cx + cw - 12 * s, cy + 36 * s);
    DrawTextStr(L"X", cl, m_fmtCenter.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ExpClose, cl);

    const auto& em = state.exportModal;
    const auto& fmts = ImageIO::GetExportFormats();
    const ExportFormatInfo& curFmt = fmts[std::clamp(static_cast<int>(em.format), 0, static_cast<int>(fmts.size()) - 1)];

    DrawTextStr(L"Format", D2D1::RectF(cx + 18 * s, cy + 48 * s, cx + 100 * s, cy + 68 * s), m_fmtSmall.Get(), th.textMuted);
    D2D1_RECT_F dd = D2D1::RectF(cx + 18 * s, cy + 70 * s, cx + cw - 18 * s, cy + 100 * s);
    DrawRoundRect(dd, 5 * s, th.controlBg, th.border, 1.0f);
    DrawTextStr(std::wstring(curFmt.displayName) + L"   ▾", dd, m_fmtUi.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::ExpFmtDrop, dd);

    if (curFmt.supportsQuality) {
        wchar_t qbuf[48]; wsprintfW(qbuf, L"Quality: %d%%", em.quality);
        DrawTextStr(qbuf, D2D1::RectF(cx + 18 * s, cy + 114 * s, cx + 200 * s, cy + 134 * s), m_fmtSmall.Get(), th.textMuted);
        D2D1_RECT_F qm = D2D1::RectF(cx + 18 * s, cy + 136 * s, cx + 44 * s, cy + 160 * s);
        DrawRoundRect(qm, 4 * s, th.controlBg, th.border, 1.0f);
        DrawTextStr(L"-", qm, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(UiHitId::ExpQualMinus, qm);

        D2D1_RECT_F tr = D2D1::RectF(cx + 52 * s, cy + 136 * s, cx + cw - 52 * s, cy + 160 * s);
        DrawSlider(tr, (em.quality - 1) / 99.0f, th);
        AddHit(UiHitId::ExpQualSlider, tr);

        D2D1_RECT_F qp = D2D1::RectF(cx + cw - 44 * s, cy + 136 * s, cx + cw - 18 * s, cy + 160 * s);
        DrawRoundRect(qp, 4 * s, th.controlBg, th.border, 1.0f);
        DrawTextStr(L"+", qp, m_fmtCenter.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
        AddHit(UiHitId::ExpQualPlus, qp);
    }

    DrawTextStr(L"Transparency / Matte", D2D1::RectF(cx + 18 * s, cy + 174 * s, cx + 240 * s, cy + 194 * s), m_fmtSmall.Get(), th.textMuted);
    auto mbtn = [&](D2D1_RECT_F rc, const wchar_t* lbl, bool active, bool enabled, UiHitId id) {
        DrawRoundRect(rc, 5 * s, active ? th.controlActive : th.controlBg, active ? th.accent : th.border, 1.0f);
        DrawTextStr(lbl, rc, m_fmtSmall.Get(), !enabled ? th.textMuted : (active ? th.accent : th.text), DWRITE_TEXT_ALIGNMENT_CENTER);
        if (enabled) AddHit(id, rc);
    };
    mbtn(D2D1::RectF(cx + 18 * s, cy + 196 * s, cx + 136 * s, cy + 224 * s), L"Keep Alpha", em.matte == ExportMatte::KeepAlpha && curFmt.supportsAlpha, curFmt.supportsAlpha, UiHitId::ExpMatteKeep);
    mbtn(D2D1::RectF(cx + 142 * s, cy + 196 * s, cx + 260 * s, cy + 224 * s), L"White Matte", em.matte == ExportMatte::White || !curFmt.supportsAlpha && em.matte == ExportMatte::KeepAlpha, true, UiHitId::ExpMatteWhite);
    mbtn(D2D1::RectF(cx + 266 * s, cy + 196 * s, cx + cw - 18 * s, cy + 224 * s), L"Black Matte", em.matte == ExportMatte::Black, true, UiHitId::ExpMatteBlack);

    wchar_t dimBuf[128];
    wsprintfW(dimBuf, L"%u x %u px   |   Est. Size: ", canvas.GetWidth(), canvas.GetHeight());
    std::wstring est = dimBuf;
    est += em.encodeValid ? FormatBytes(em.encodedBytes.size()) : L"...";
    DrawTextStr(est, D2D1::RectF(cx + 18 * s, cy + 236 * s, cx + cw - 18 * s, cy + 256 * s), m_fmtMono.Get(), th.textMuted);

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
    DrawTextStr(L"Print Preview", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 40 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 38 * s, cy + 12 * s, cx + cw - 12 * s, cy + 36 * s);
    DrawTextStr(L"X", cl, m_fmtCenter.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PrtClose, cl);

    // Right controls panel
    float rx = cx + prevW + 18 * s;
    float rw = cw - prevW - 36 * s;
    float ry = cy + 50 * s;
    auto seg = [&](D2D1_RECT_F rc, const wchar_t* lbl, bool active, UiHitId id) {
        DrawRoundRect(rc, 5 * s, active ? th.controlActive : th.controlBg, active ? th.accent : th.border, 1.0f);
        DrawTextStr(lbl, rc, m_fmtSmall.Get(), active ? th.accent : th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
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
    DrawRoundRect(sysBtn, 5 * s, th.controlBg, th.border, 1.0f);
    DrawTextStr(L"System Print Dialog...", sysBtn, m_fmtSmall.Get(), th.text, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PrtSysDlg, sysBtn);

    D2D1_RECT_F goBtn = D2D1::RectF(rx, cy + ch - 48 * s, rx + rw, cy + ch - 16 * s);
    DrawRoundRect(goBtn, 6 * s, PtInR(state.mousePt, goBtn) ? th.accentHover : th.accent, D2D1::ColorF(0, 0, 0, 0), 0);
    DrawTextStr(L"Print", goBtn, m_fmtBold.Get(), D2D1::ColorF(1, 1, 1, 1), DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::PrtExecute, goBtn);

    // Dropdowns drawn last
    if (ps.openDropdown == PrintDropdownState::Printer && !ps.printers.empty()) {
        float ih = 26 * s;
        D2D1_RECT_F lr = D2D1::RectF(pdd.left, pdd.bottom + 2 * s, pdd.right, pdd.bottom + 2 * s + ih * std::min<size_t>(ps.printers.size(), 8));
        DrawRoundRect(lr, 5 * s, th.cardBg, th.accent, 1.0f);
        for (size_t i = 0; i < std::min<size_t>(ps.printers.size(), 8); ++i) {
            D2D1_RECT_F ir = D2D1::RectF(lr.left + 2, lr.top + i * ih, lr.right - 2, lr.top + (i + 1) * ih);
            if (PtInR(state.mousePt, ir)) { SetColor(th.controlHover); m_d2dContext->FillRectangle(ir, m_brush.Get()); }
            DrawTextStr(ps.printers[i], D2D1::RectF(ir.left + 8 * s, ir.top, ir.right, ir.bottom), m_fmtSmall.Get(), th.text);
            AddHit(UiHitId::PrtDropItem, ir, static_cast<int>(i));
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

    float cw = 520 * s, ch = 360 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::RecCard, card);

    DrawTextStr(L"Recent Files", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 40 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 38 * s, cy + 12 * s, cx + cw - 12 * s, cy + 36 * s);
    DrawTextStr(L"X", cl, m_fmtCenter.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::RecClose, cl);

    if (state.recentFiles.empty()) {
        DrawTextStr(L"No recent images yet.", D2D1::RectF(cx + 20 * s, cy + 80 * s, cx + cw - 20 * s, cy + 120 * s), m_fmtUi.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
        return;
    }

    float ry = cy + 50 * s;
    float ih = 28 * s;
    for (size_t i = 0; i < state.recentFiles.size() && i < 10; ++i) {
        D2D1_RECT_F ir = D2D1::RectF(cx + 14 * s, ry, cx + cw - 14 * s, ry + ih);
        if (PtInR(state.mousePt, ir)) DrawRoundRect(ir, 4 * s, th.controlHover, D2D1::ColorF(0, 0, 0, 0), 0);
        DrawTextStr(state.recentFiles[i], D2D1::RectF(ir.left + 8 * s, ir.top, ir.right - 8 * s, ir.bottom), m_fmtSmall.Get(), th.text);
        AddHit(UiHitId::RecItem, ir, static_cast<int>(i));
        ry += ih + 2 * s;
    }
}

void D2DRenderer::RenderHelpModal(const RenderState& /*state*/, const ThemeColors& th) {
    float s = m_dpiScale;
    DrawModalBackdrop(m_d2dContext.Get(), m_brush.Get(), m_width, m_height);

    float cw = 520 * s, ch = 420 * s;
    float cx = (m_width - cw) * 0.5f, cy = (m_height - ch) * 0.5f;
    D2D1_RECT_F card = D2D1::RectF(cx, cy, cx + cw, cy + ch);
    DrawRoundRect(card, 10 * s, th.cardBg, th.border, 1.0f);
    AddHit(UiHitId::HelpCard, card);

    DrawTextStr(L"Keyboard Shortcuts", D2D1::RectF(cx + 18 * s, cy + 12 * s, cx + cw - 48 * s, cy + 40 * s), m_fmtTitle.Get(), th.text);
    D2D1_RECT_F cl = D2D1::RectF(cx + cw - 38 * s, cy + 12 * s, cx + cw - 12 * s, cy + 36 * s);
    DrawTextStr(L"X", cl, m_fmtCenter.Get(), th.textMuted, DWRITE_TEXT_ALIGNMENT_CENTER);
    AddHit(UiHitId::HelpClose, cl);

    static const std::pair<const wchar_t*, const wchar_t*> kKeys[] = {
        { L"Ctrl+N / Ctrl+O",      L"New Canvas / Open Image (incl. WebP)" },
        { L"Ctrl+S / Ctrl+Shift+S",L"Save / Save As & Export Modal" },
        { L"Ctrl+P",               L"Print Preview & Spooling" },
        { L"Ctrl+R",               L"Recent Files" },
        { L"Ctrl+Z / Ctrl+Y",      L"Undo / Redo" },
        { L"Ctrl+C / X / V",       L"Copy / Cut / Paste (PNG + DIBV5 alpha)" },
        { L"Ctrl+A / Delete",      L"Select All / Clear Selection to Transparent" },
        { L"Ctrl+E",               L"Resize Image / Canvas" },
        { L"Ctrl+G",               L"Toggle Pixel Grid (auto on >= 800%)" },
        { L"Ctrl+Wheel / + / -",   L"Cursor-centered Zoom" },
        { L"Space+Drag / MidDrag", L"Pan Canvas" },
        { L"Shift (Shapes)",       L"Constrain Square / Circle / 45° Line" },
        { L"Left / Right Click",   L"Draw with Color 1 / Color 2" },
        { L"Ctrl+Enter / Esc",     L"Commit Text / Cancel Selection or Modal" },
        { L"F1",                   L"Toggle Shortcuts Help" },
    };

    float ry = cy + 50 * s;
    for (const auto& kv : kKeys) {
        DrawTextStr(kv.first, D2D1::RectF(cx + 18 * s, ry, cx + 195 * s, ry + 22 * s), m_fmtMono.Get(), th.accent);
        DrawTextStr(kv.second, D2D1::RectF(cx + 200 * s, ry, cx + cw - 18 * s, ry + 22 * s), m_fmtSmall.Get(), th.text);
        ry += 23 * s;
    }
}
