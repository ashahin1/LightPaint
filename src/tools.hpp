#pragma once

#include "pch.hpp"
#include "canvas.hpp"

enum class ToolType : int {
    Pencil = 0,
    Brush,
    Eraser,
    Fill,
    Eyedropper,
    Select,
    Text,
    Line,
    Rect,
    RoundedRect,
    Ellipse,
    Triangle,
    Arrow,
    Zoom,
    Count
};

inline bool IsShapeTool(ToolType t) {
    return t == ToolType::Line || t == ToolType::Rect || t == ToolType::RoundedRect ||
           t == ToolType::Ellipse || t == ToolType::Triangle || t == ToolType::Arrow;
}

enum class ShapeStyle : int {
    Outline = 0,
    Fill = 1,
    OutlineAndFill = 2
};

enum class EraserMode : int {
    Transparent = 0,
    SecondaryColor = 1
};

struct ColorHsva {
    float h = 0.0f; // 0..360
    float s = 0.0f; // 0..1
    float v = 0.0f; // 0..1
    float a = 1.0f; // 0..1
};

namespace ColorConv {
    ColorHsva BgraToHsva(uint32_t bgra);
    uint32_t HsvaToBgra(const ColorHsva& hsva);
    std::wstring BgraToHex(uint32_t bgra, bool includeAlpha = true);
    bool HexToBgra(const std::wstring& hex, uint32_t& outBgra);
}

struct FloatingSelection {
    bool active = false;
    bool lifted = false; // true if pixels are floating in `pixels`, false if just a marquee rectangle
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    std::vector<uint32_t> pixels; // straight BGRA8, size w * h
    bool useTransparentKey = false;
    uint32_t keyColor = 0xFFFFFFFFu;
    uint64_t revision = 1;

    // Single-step Undo & clean Esc cancel backup for canvas-lifted selections
    bool liftedFromCanvas = false;
    RECT liftOrigRect = { 0, 0, 0, 0 };
    std::vector<uint32_t> liftOrigCanvasPixels;

    RECT GetRect() const { return RECT{ x, y, x + w, y + h }; }
    void BumpRevision() { ++revision; }
    void Reset() {
        active = false;
        lifted = false;
        x = y = w = h = 0;
        pixels.clear();
        liftedFromCanvas = false;
        liftOrigRect = { 0, 0, 0, 0 };
        liftOrigCanvasPixels.clear();
        ++revision;
    }
};

struct TextEditorState {
    bool active = false;
    int x = 0;
    int y = 0;
    int w = 260;
    int h = 80;
    std::wstring text;
    size_t caretPos = 0;
    std::wstring fontFamily = L"Segoe UI";
    float fontSize = 28.0f;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    uint32_t color = 0xFF000000u;

    void Reset() {
        active = false;
        text.clear();
        caretPos = 0;
    }
};

struct ShapePreview {
    bool active = false;
    ToolType tool = ToolType::Line;
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
    uint32_t strokeColor = 0xFF000000u;
    uint32_t fillColor = 0xFFFFFFFFu;
    float strokeWidth = 2.0f;
    ShapeStyle style = ShapeStyle::Outline;
    bool antiAlias = true;
};

struct ToolState {
    ToolType activeTool = ToolType::Brush;
    ToolType previousTool = ToolType::Brush; // for eyedropper auto-return
    bool eyedropperAutoReturn = true;

    uint32_t primaryColor = Pixel::MakeBgra(15, 23, 42, 255);    // Color 1
    uint32_t secondaryColor = Pixel::MakeBgra(255, 255, 255, 255); // Color 2
    int editingColorSlot = 0; // 0 = primary, 1 = secondary

    // Drawing settings
    int pencilSize = 2;          // 1..16
    bool pencilAntiAlias = false;
    float brushSize = 10.0f;     // 1..160
    float brushOpacity = 1.0f;   // 0..1
    float brushHardness = 0.75f; // 0..1
    float eraserSize = 20.0f;    // 1..160
    bool eraserRound = true;
    EraserMode eraserMode = EraserMode::Transparent;
    int fillTolerance = 12;      // 0..100
    ShapeStyle shapeStyle = ShapeStyle::Outline;
    float shapeStrokeWidth = 3.0f;
    bool shapeAntiAlias = true;
    bool transparentSelection = false;

    // Recent custom colors (up to 6) + Shift+Click straight-line anchor
    std::vector<uint32_t> recentColors;
    bool hasLastStrokeEnd = false;
    float lastStrokeEndX = 0.0f;
    float lastStrokeEndY = 0.0f;

    // Live interactive previews
    ShapePreview shapePreview;
    FloatingSelection selection;
    TextEditorState textEditor;

    void AddRecentColor(uint32_t bgra);
    static const std::array<uint32_t, 20>& GetDefaultPalette();
    static const wchar_t* GetToolName(ToolType t);
    static const std::vector<std::wstring>& GetFontFamilies();
};
