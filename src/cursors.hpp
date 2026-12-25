#pragma once

#include "pch.hpp"

enum class ToolCursorKind : int {
    Pencil = 0,
    BrushDot,
    BrushIcon,
    EraserDot,
    EraserIcon,
    FillBucket,
    Eyedropper,
    ZoomIn,
    PrecisionCross,
    LassoCross,
    HandOpen,
    HandGrab,
    Count
};

class ToolCursorManager {
public:
    ToolCursorManager() = default;
    ~ToolCursorManager();

    ToolCursorManager(const ToolCursorManager&) = delete;
    ToolCursorManager& operator=(const ToolCursorManager&) = delete;

    bool Initialize(ID2D1Factory1* d2dFactory, float dpiScale);
    void UpdateDpi(float dpiScale);
    void Destroy();

    HCURSOR Get(ToolCursorKind kind) const;

private:
    ID2D1Factory1* m_d2dFactory = nullptr;
    float m_dpiScale = 1.0f;
    std::array<HCURSOR, static_cast<size_t>(ToolCursorKind::Count)> m_cursors = {};

    void RebuildAll();
    HCURSOR CreateVectorCursor(IWICImagingFactory* wicFactory, ID2D1StrokeStyle* roundStyle,
                               ID2D1StrokeStyle* dashStyle, ToolCursorKind kind, int sz);
};
