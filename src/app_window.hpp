#pragma once

#include "pch.hpp"
#include "canvas.hpp"
#include "history.hpp"
#include "tools.hpp"
#include "d2d_renderer.hpp"
#include "settings.hpp"
#include "image_io.hpp"
#include "print_controller.hpp"

class AppWindow {
public:
    AppWindow();
    ~AppWindow();

    bool Create(int nCmdShow, const std::wstring& initialFile);
    HWND GetHwnd() const { return m_hWnd; }

    static void InitializeDarkMode();
    static bool IsSystemDarkMode();
    static void RegisterShellAssociations();
    static void UnregisterShellAssociations();

private:
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    HWND m_hWnd = nullptr;
    D2DRenderer m_renderer;
    Canvas m_canvas;
    HistoryManager m_history;
    ToolState m_tools;
    RenderState m_state;
    AppSettings m_settings;

    std::wstring m_currentPath;
    bool m_canSaveDirectly = false;
    ExportFormat m_currentSaveFormat = ExportFormat::Png;

    // Input drag tracking
    bool m_trackingMouseLeave = false;
    bool m_spaceHeld = false;
    bool m_isPanning = false;
    POINT m_lastPanPt = { 0, 0 };

    int m_draggingScrollAxis = 0; // 0 none, 1 H, 2 V
    float m_scrollDragThumbOffset = 0.0f;

    bool m_isDrawing = false;
    bool m_drawRightButton = false;
    float m_lastDrawX = 0.0f;
    float m_lastDrawY = 0.0f;
    float m_strokeMidX = 0.0f;
    float m_strokeMidY = 0.0f;
    float m_strokeCtrlX = 0.0f;
    float m_strokeCtrlY = 0.0f;
    bool m_strokeMoved = false;

    int m_draggingSliderIdx = -1; // -1 none, 0..2 ctx slider, 10 status zoom slider
    bool m_draggingSelMove = false;
    bool m_draggingSelCreate = false;
    int m_selDragStartX = 0, m_selDragStartY = 0;
    int m_selOrigX = 0, m_selOrigY = 0;
    int m_selResizeHandle = -1;
    RECT m_selOrigRect = { 0, 0, 0, 0 };

    int m_canvasResizeHandle = -1;
    int m_canvasResizeStartX = 0, m_canvasResizeStartY = 0;

    bool m_textDraggingBox = false;
    bool m_textDraggingMove = false;
    bool m_textDraggingResize = false;
    int m_textDragStartX = 0, m_textDragStartY = 0;
    int m_textOrigX = 0, m_textOrigY = 0, m_textOrigW = 0, m_textOrigH = 0;

    void Invalidate();
    void UpdateTitle();
    void ApplyTheme();
    void CycleThemeMode();

    bool ConfirmDiscardIfModified();
    void MarkModified(bool mod = true);
    void ResetViewFit();
    void SetZoomCentered(float newZoom, POINT anchorPt);

    // Document operations
    void NewDocument(uint32_t w, uint32_t h, bool transparentBg);
    void NewFromClipboard();
    void OpenFileDialog();
    bool LoadFile(const std::wstring& path);
    void SaveDocument(bool forceSaveAs);
    void OpenExportModal();
    void UpdateExportEstimate();
    void ExecuteExportSave();

    // Editing & History
    void DoUndo();
    void DoRedo();
    void CommitFloatingSelection();
    void CancelFloatingSelection();
    void LiftFloatingSelectionIfNeeded();
    void DeleteSelection();
    void CropToSelection();
    void FlipSelection(bool horizontal);
    void RotateSelection90(bool cw);
    void NudgeSelection(int dx, int dy);
    void SelectAll();
    void CopySelectionOrCanvas(bool cut);
    void PasteFromClipboard();
    void CommitTextEditor();
    void AutoGrowTextEditor();
    void SelectTool(ToolType next);
    void AdjustActiveToolSize(int delta);
    void ToggleRulers();

    // Image transforms with full Undo snapshot
    void PushFullAndTransform(const std::function<void()>& fn);
    void ClearCanvas(uint32_t fillBgra);

    // Modal openers & handlers
    void OpenColorPicker();
    void OpenNewModal();
    void OpenResizeModal();
    void OpenPrintModal();
    void OpenRecentModal();
    void OpenHelpModal();
    void CloseModal();

    void UpdateColorPickerFromPoint(POINT pt, int part);
    void UpdateContextSlider(POINT pt, int idx);
    void UpdateStatusZoomSlider(POINT pt);
    void UpdateExportQualitySlider(POINT pt);
    void UpdateScrollFromPoint(POINT pt, int axis);
    void ClampPan();
    bool HandleSetCursor();

    // Menus
    void ShowMenuPopup(UiHitId menuId, const D2D1_RECT_F& btnRect);
    void ShowSelectionContextMenu(POINT clientPt);
    void HandleMenuCommand(UINT cmdId);

    // Pointer / hit handlers
    void HandleUiClick(const UiHitBox& hit, bool rightButton);
    void HandleModalClick(const UiHitBox& hit, POINT pt);
    void HandleModalChar(wchar_t ch);
    void HandleModalKeyDown(WPARAM vk);
    void HandleCanvasMouseDown(POINT pt, bool rightButton);
    void HandleCanvasMouseMove(POINT pt);
    void HandleCanvasMouseUp(POINT pt);
};
