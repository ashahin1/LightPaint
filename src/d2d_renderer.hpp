#pragma once

#include "pch.hpp"
#include "canvas.hpp"
#include "tools.hpp"
#include "image_io.hpp"
#include "print_controller.hpp"
#include "settings.hpp"
#include <unordered_map>

struct ThemeColors {
    bool isDark = true;
    D2D1_COLOR_F workspaceBg;
    D2D1_COLOR_F chromeBg;
    D2D1_COLOR_F ribbonBg;
    D2D1_COLOR_F cardBg;
    D2D1_COLOR_F controlBg;
    D2D1_COLOR_F controlHover;
    D2D1_COLOR_F controlActive;
    D2D1_COLOR_F border;
    D2D1_COLOR_F text;
    D2D1_COLOR_F textMuted;
    D2D1_COLOR_F accent;
    D2D1_COLOR_F accentHover;
    D2D1_COLOR_F danger;
    D2D1_COLOR_F checkerA;
    D2D1_COLOR_F checkerB;
};

enum class UiHitId : int {
    None = 0,
    // Menu / Quick access
    MenuFile, MenuEdit, MenuView, MenuImage, MenuHelp,
    QuickNew, QuickOpen, QuickSave, QuickUndo, QuickRedo, QuickPrint, QuickTheme, QuickOptions,
    // Tools
    ToolBtn,
    // Context controls (index/value encoded in itemIndex)
    CtxSlider,
    CtxToggle1,
    CtxToggle2,
    CtxToggle3,
    CtxBtn1,
    CtxBtn2,
    CtxSelectAll,
    CtxZoomPreset,
    CtxFontCycle,
    CtxSizeMinus,
    CtxSizePlus,
    FontDropList,
    FontDropItem,
    FontDropScroll,
    // Tab strip
    TabItem,
    TabClose,
    TabAdd,
    // Colors
    ColorSlot1,
    ColorSlot2,
    ColorSwap,
    PaletteSwatch,
    RecentColorSwatch,
    ColorEditBtn,
    // Quick image actions in ribbon
    QuickImgResize,
    QuickImgCrop,
    QuickImgRotCW,
    QuickImgFlipH,
    QuickImgFlipV,
    // Status bar
    StatusGrid,
    StatusRulers,
    StatusZoomFit,
    StatusZoom100,
    StatusZoomOut,
    StatusZoomSlider,
    StatusZoomIn,
    // Viewport scrollbars
    ScrollH,
    ScrollV,
    // Text box manipulation
    TextBoxMove,
    TextBoxResize,
    // Canvas resize handles (itemIndex 0..7: TL,T,TR,R,BR,B,BL,L)
    CanvasHandle,
    // Selection resize handles (itemIndex 0..7)
    SelHandle,
    // Interactive post-draw shape handles (0..7 bbox, 8 move, 10..13 endpoints/control pts)
    ShapeHandle,
    // Color picker popover
    PickerCard, PickerClose, PickerSv, PickerHue, PickerAlpha, PickerHexBox,
    PickerRBox, PickerGBox, PickerBBox, PickerABox, PickerApply,
    // New canvas modal
    NewCard, NewClose, NewWBox, NewWUp, NewWDown, NewHBox, NewHUp, NewHDown,
    NewPreset, NewBgWhite, NewBgTrans, NewCreate,
    // Resize modal
    ResizeCard, ResizeClose, ResizeModeImage, ResizeModeCanvas, ResizeUnitPx, ResizeUnitPct,
    ResizeWBox, ResizeWUp, ResizeWDown, ResizeHBox, ResizeHUp, ResizeHDown,
    ResizeLock, ResizePreset, ResizeAnchor, ResizeBicubic, ResizeNearest,
    ResizeFillTrans, ResizeFillWhite, ResizeFillColor2, ResizeReset, ResizeApply,
    // Export modal
    ExpCard, ExpClose, ExpFmtDrop, ExpFmtItem, ExpQualSlider, ExpQualMinus, ExpQualPlus,
    ExpMatteKeep, ExpMatteWhite, ExpMatteBlack, ExpSave,
    // Print modal
    PrtCard, PrtClose, PrtPrinterDrop, PrtPaperDrop, PrtDropItem,
    PrtOrientPort, PrtOrientLand, PrtScaleFit, PrtScaleFill, PrtScaleActual,
    PrtMarginNorm, PrtMarginNarr, PrtMarginNone, PrtCopiesMinus, PrtCopiesPlus,
    PrtSysDlg, PrtExecute,
    // Recent modal
    RecCard, RecClose, RecItem, RecClear, RecPrune,
    // Brightness / Contrast modal
    BcCard, BcClose, BcBriSlider, BcBriMinus, BcBriPlus, BcConSlider, BcConMinus, BcConPlus, BcReset, BcApply,
    // Help modal
    HelpCard, HelpClose, HelpTab,
    // Options modal
    OptCard, OptClose, OptTab,
    OptTheme, OptTabBar, OptGrid, OptRulers,
    OptCanvasPreset, OptCanvasBg, OptUndoCap,
    OptPencilAA, OptEyeAuto, OptEraserMode, OptFillTol,
    OptRegShell, OptUnregShell, OptKeepRecent, OptClearRecent, OptClearColors, OptOpenSettingsDir,
    OptReset, OptDone,
    // About modal
    AboutCard, AboutClose, AboutCopyDiag, AboutOk
};

struct UiHitBox {
    UiHitId id = UiHitId::None;
    int itemIndex = -1;
    D2D1_RECT_F rect = { 0, 0, 0, 0 };
};

enum class ActiveModal : int {
    None = 0,
    ColorPicker,
    NewCanvas,
    Resize,
    Export,
    Print,
    Recent,
    AdjustBC,
    Help,
    Options,
    About
};

struct ColorPickerState {
    ColorHsva hsva;
    std::wstring hexBuffer;
    bool editingHex = false;
    int activeRgbaField = 0; // 0 none, 1 R, 2 G, 3 B, 4 A
    bool selectAll = false;
    std::wstring rgbaBuffer;
    int draggingPart = 0; // 0 none, 1 SV, 2 Hue, 3 Alpha
};

struct NewCanvasModalState {
    uint32_t width = 1280;
    uint32_t height = 720;
    bool transparentBg = false;
    int activeField = 0; // 0 none, 1 width, 2 height
    bool selectAll = false;
    std::wstring editBuffer;
};

struct ResizeModalState {
    bool resizeImage = true; // true = resample image, false = resize canvas bounds
    bool unitPercent = false;
    uint32_t origW = 1280;
    uint32_t origH = 720;
    uint32_t width = 1280;
    uint32_t height = 720;
    bool lockAspect = true;
    bool bicubic = true;
    int canvasFillMode = 0; // 0 = Transparent, 1 = White, 2 = Color 2
    int anchorMode = 0; // 0 = Top-Left, 1 = Center, 2 = Bottom-Right
    int activeField = 0; // 0 none, 1 width, 2 height
    bool selectAll = false;
    std::wstring editBuffer;
};

struct ExportModalState {
    ExportFormat format = ExportFormat::Png;
    int quality = 92;
    ExportMatte matte = ExportMatte::KeepAlpha;
    bool dropdownOpen = false;
    bool draggingQuality = false;
    std::vector<uint8_t> encodedBytes;
    bool encodeValid = false;
};

struct TabRenderItem {
    std::wstring title;
    std::wstring fullPath;
    bool isModified = false;
    bool isActive = false;
};

struct RenderState {
    bool isDark = true;
    ThemeMode themeMode = ThemeMode::System;
    bool canUndo = false;
    bool canRedo = false;
    bool isModified = false;
    std::vector<TabRenderItem> tabs;
    int activeTabIdx = 0;
    bool showGrid = false;
    bool showRulers = false;
    bool fullScreen = false;
    bool sourceFormatIsWebp = false;
    bool fontDropdownOpen = false;
    int fontDropdownScroll = 0;
    int bcBrightness = 0;
    int bcContrast = 0;
    bool bcDraggingBri = false;
    bool bcDraggingCon = false;
    float zoom = 1.0f;
    float panX = 0.0f;
    float panY = 0.0f;
    POINT mousePt = { 0, 0 };
    bool mouseInViewport = false;
    int cursorCanvasX = -1;
    int cursorCanvasY = -1;
    bool caretVisible = true;
    ULONGLONG animTick = 0;

    // Live canvas handle resize preview
    bool resizingCanvas = false;
    RECT resizePreviewRect = { 0, 0, 0, 0 };

    ActiveModal activeModal = ActiveModal::None;
    ColorPickerState colorPicker;
    NewCanvasModalState newModal;
    ResizeModalState resizeModal;
    ExportModalState exportModal;
    PrintSettings printSettings;
    std::vector<std::wstring> recentFiles;

    // Help / Options / About modal state & synced display snapshots
    int optionsCategory = 0; // 0 Appearance, 1 Canvas, 2 Tools, 3 System & Data
    int helpCategory = 0;    // 0 All, 1 Tools & Drawing, 2 Shapes & Selection, 3 View & Zoom, 4 Files & Tabs
    ULONGLONG aboutCopiedTick = 0;
    bool alwaysShowTabBar = false;
    uint32_t defaultCanvasW = 1280;
    uint32_t defaultCanvasH = 720;
    bool defaultTransparentBg = false;
    int undoLimitMb = 128;
    bool pencilAntiAlias = false;
    bool eyedropperAutoReturn = true;
    int defaultEraserMode = 0;
    int defaultFillTolerance = 12;
    bool keepRecentHistory = true;
    size_t recentColorsCount = 0;
    bool isPortableMode = false;
    std::wstring settingsDir;
    std::wstring binarySizeLabel;
    std::wstring shellFeedback;
};

struct ScrollBarMetrics {
    bool visible = false;
    D2D1_RECT_F track = { 0, 0, 0, 0 };
    D2D1_RECT_F thumb = { 0, 0, 0, 0 };
    float maxPan = 0.0f;
};

class D2DRenderer {
public:
    D2DRenderer();
    ~D2DRenderer();

    bool Initialize(HWND hWnd);
    void Resize(UINT width, UINT height);
    void UpdateDpi(float dpi);
    float GetDpiScale() const { return m_dpiScale; }

    ID2D1Factory1* GetD2DFactory() const { return m_d2dFactory.Get(); }
    IDWriteFactory* GetDWriteFactory() const { return m_dwriteFactory.Get(); }
    const std::wstring& GetGpuAdapterName() const { return m_gpuAdapterName; }

    void SyncCanvasBitmap(Canvas& canvas);
    void InvalidateCanvasBitmap() { m_canvasBitmap.Reset(); }
    void SetRulersVisible(bool v) { m_showRulers = v; }
    void SetTabBarVisible(bool v) { m_showTabBar = v; }
    void SetFullScreen(bool v) { m_fullScreen = v; }
    D2D1_RECT_F GetFontScrollTrack() const { return m_fontScrollTrack; }
    int MeasureTextHeight(const TextEditorState& ed) const;
    size_t HitTestTextCaret(const TextEditorState& ed, float localX, float localY) const;

    void Render(Canvas& canvas, const ToolState& tools, RenderState& state);

    // Coordinate conversion
    D2D1_RECT_F GetViewportRect() const;
    D2D1_RECT_F GetCanvasScreenRect(const Canvas& canvas, float zoom, float panX, float panY) const;
    void ScreenToCanvas(POINT pt, const Canvas& canvas, float zoom, float panX, float panY, float& outX, float& outY) const;
    float ComputeFitZoom(const Canvas& canvas) const;
    void GetMaxPan(const Canvas& canvas, float zoom, float& outMaxPanX, float& outMaxPanY) const;

    // Hit testing & scrollbar metrics from last rendered frame
    UiHitBox HitTest(POINT pt) const;
    D2D1_RECT_F GetHitRect(UiHitId id, int itemIndex = -1) const;
    const ScrollBarMetrics& GetScrollH() const { return m_scrollH; }
    const ScrollBarMetrics& GetScrollV() const { return m_scrollV; }

    float GetMenuBarHeight() const { return 34.0f * m_dpiScale; }
    float GetRibbonHeight() const { return 78.0f * m_dpiScale; }
    float GetTabBarHeight() const { return m_showTabBar ? (32.0f * m_dpiScale) : 0.0f; }
    float GetStatusBarHeight() const { return 28.0f * m_dpiScale; }
    float GetRulerSize() const { return 20.0f * m_dpiScale; }

    static ThemeColors GetTheme(bool isDark);

private:
    HWND m_hWnd = nullptr;
    float m_dpiScale = 1.0f;
    UINT m_width = 0;
    UINT m_height = 0;

    ComPtr<ID3D11Device> m_d3dDevice;
    ComPtr<ID3D11DeviceContext> m_d3dContext;
    ComPtr<IDXGISwapChain1> m_swapChain;

    ComPtr<ID2D1Factory1> m_d2dFactory;
    ComPtr<ID2D1Device> m_d2dDevice;
    ComPtr<ID2D1DeviceContext> m_d2dContext;
    ComPtr<ID2D1Bitmap1> m_d2dTargetBitmap;

    ComPtr<ID2D1Bitmap1> m_canvasBitmap;
    uint32_t m_bmpW = 0;
    uint32_t m_bmpH = 0;
    ComPtr<ID2D1Bitmap1> m_floatingBitmap;
    uint64_t m_floatingRevision = 0;
    int m_floatingW = 0;
    int m_floatingH = 0;

    ComPtr<ID2D1Bitmap1> m_checkerBitmapLight;
    ComPtr<ID2D1Bitmap1> m_checkerBitmapDark;
    ComPtr<ID2D1BitmapBrush> m_checkerBrushLight;
    ComPtr<ID2D1BitmapBrush> m_checkerBrushDark;
    ComPtr<ID2D1Bitmap1> m_colorWheelBitmap;

    bool m_showRulers = false;
    bool m_showTabBar = false;
    bool m_fullScreen = false;
    ScrollBarMetrics m_scrollH;
    ScrollBarMetrics m_scrollV;
    D2D1_RECT_F m_fontScrollTrack = { 0, 0, 0, 0 };

    ComPtr<IDWriteFactory> m_dwriteFactory;
    ComPtr<IDWriteInlineObject> m_trimmingEllipsis;
    std::unordered_map<std::wstring, ComPtr<IDWriteTextFormat>> m_fontSpecimenCache;
    ComPtr<IDWriteTextFormat> m_fmtUi;
    ComPtr<IDWriteTextFormat> m_fmtSmall;
    ComPtr<IDWriteTextFormat> m_fmtBold;
    ComPtr<IDWriteTextFormat> m_fmtTitle;
    ComPtr<IDWriteTextFormat> m_fmtAboutTitle;
    ComPtr<IDWriteTextFormat> m_fmtSectionHeader;
    ComPtr<IDWriteTextFormat> m_fmtMono;
    ComPtr<IDWriteTextFormat> m_fmtMonoBold;
    ComPtr<IDWriteTextFormat> m_fmtCenter;
    std::wstring m_gpuAdapterName = L"Hardware Direct3D 11";

    ComPtr<ID2D1SolidColorBrush> m_brush;
    ComPtr<ID2D1StrokeStyle> m_dashedStyle;
    ComPtr<ID2D1StrokeStyle> m_roundStrokeStyle;

    std::vector<UiHitBox> m_hits;
    std::wstring m_hoveredTooltip;
    D2D1_RECT_F m_hoveredTooltipAnchor = { 0, 0, 0, 0 };

    bool CreateDeviceIndependentResources();
    bool CreateDeviceResources();
    void DiscardDeviceResources();
    void RecreateTargetBitmap();
    void EnsureCheckerBitmaps();

    void AddHit(UiHitId id, D2D1_RECT_F rect, int itemIndex = -1);
    void SetColor(const D2D1_COLOR_F& c);
    void DrawRoundRect(D2D1_RECT_F rc, float r, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& border, float bw = 1.0f);
    void DrawCheckerRect(D2D1_RECT_F rc, bool isDark, float cellSize = 8.0f);
    void DrawTextStr(const std::wstring& s, D2D1_RECT_F rc, IDWriteTextFormat* fmt, const D2D1_COLOR_F& col,
                     DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    void DrawSlider(D2D1_RECT_F trackRc, float t, const ThemeColors& th);
    void DrawToolIcon(ToolType t, D2D1_RECT_F rc, const D2D1_COLOR_F& col);
    void DrawQuickActionIcon(int kind, D2D1_RECT_F rc, const D2D1_COLOR_F& col, bool showModifiedDot = false);
    void DrawShapeGeometry(const ShapePreview& p, float offX, float offY, float zoom);

    void RenderMenuBar(const RenderState& state, const ThemeColors& th);
    void RenderRibbon(const Canvas& canvas, const ToolState& tools, const RenderState& state, const ThemeColors& th);
    void RenderTabBar(const RenderState& state, const ThemeColors& th);
    void RenderFontDropdown(const ToolState& tools, const RenderState& state, const ThemeColors& th);
    void RenderViewport(Canvas& canvas, const ToolState& tools, const RenderState& state, const ThemeColors& th);
    void RenderRulers(const Canvas& canvas, const RenderState& state, const ThemeColors& th);
    void RenderScrollbars(const Canvas& canvas, const RenderState& state, const ThemeColors& th);
    void RenderStatusBar(const Canvas& canvas, const ToolState& tools, const RenderState& state, const ThemeColors& th);
    void RenderTooltip(const ThemeColors& th);

    void RenderColorPickerModal(const ToolState& tools, const RenderState& state, const ThemeColors& th);
    void RenderNewCanvasModal(const RenderState& state, const ThemeColors& th);
    void RenderResizeModal(const RenderState& state, const ThemeColors& th);
    void RenderExportModal(const Canvas& canvas, const RenderState& state, const ThemeColors& th);
    void RenderPrintModal(const Canvas& canvas, const RenderState& state, const ThemeColors& th);
    void RenderRecentModal(const RenderState& state, const ThemeColors& th);
    void RenderAdjustBCModal(const RenderState& state, const ThemeColors& th);
    void RenderHelpModal(const RenderState& state, const ThemeColors& th);
    void RenderOptionsModal(const RenderState& state, const ThemeColors& th);
    void RenderAboutModal(const RenderState& state, const ThemeColors& th);
};
