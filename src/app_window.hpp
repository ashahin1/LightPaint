#pragma once

#include "pch.hpp"
#include "canvas.hpp"
#include "history.hpp"
#include "tools.hpp"
#include "d2d_renderer.hpp"
#include "settings.hpp"
#include "image_io.hpp"
#include "print_controller.hpp"
#include "cursors.hpp"
#include "tab_manager.hpp"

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
    ToolCursorManager m_cursors;
    TabManager m_tabs;
    Canvas m_canvas;
    HistoryManager m_history;
    ToolState m_tools;
    RenderState m_state;
    AppSettings m_settings;

    std::wstring m_currentPath;
    bool m_canSaveDirectly = false;
    ExportFormat m_currentSaveFormat = ExportFormat::Png;
    bool m_activeUntouchedBlank = true;
    std::wstring m_activeUntitledName = L"Untitled";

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
    bool m_draggingFontScroll = false;
    UiHitId m_heldSpinId = UiHitId::None;
    int m_spinRepeatDelayTicks = 0;

    bool m_draggingSelMove = false;
    bool m_draggingSelCreate = false;
    bool m_draggingLasso = false;
    int m_selDragStartX = 0, m_selDragStartY = 0;
    int m_selOrigX = 0, m_selOrigY = 0;
    int m_selResizeHandle = -1;
    RECT m_selOrigRect = { 0, 0, 0, 0 };

    int m_shapeDragHandle = -1;
    float m_shapeDragStartX = 0.0f;
    float m_shapeDragStartY = 0.0f;
    ShapePreview m_shapeOrig;

    bool m_penActive = false;
    float m_penPressure = 1.0f;

    WINDOWPLACEMENT m_prevPlacement = { sizeof(WINDOWPLACEMENT) };
    LONG_PTR m_prevStyle = 0;
    LONG_PTR m_prevExStyle = 0;

    std::vector<uint32_t> m_bcBackupPixels;
    bool m_bcOnSelection = false;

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

    // Multi-tab lifecycle
    void SyncActiveTabMetadata();
    void SyncActiveTabToStorage();
    void LoadActiveTabFromStorage();
    void SyncTabRenderList();
    void CreateNewTab(uint32_t w, uint32_t h, bool transparentBg, bool markUntouched = false);
    void SwitchToTab(int idx);
    bool CloseTab(int idx);
    void CloseOtherTabs(int keepIdx);
    void CloseTabsToRight(int idx);
    void DuplicateTab(int idx);
    void ShowTabContextMenu(int tabIdx, POINT clientPt);

    // Document operations
    void NewDocument(uint32_t w, uint32_t h, bool transparentBg, bool markUntouched = false);
    void NewFromClipboard();
    void CaptureScreen();
    void OpenFileDialog();
    void InsertImageDialog();
    bool InsertImageFromFile(const std::wstring& path);
    void PlaceFloatingImage(uint32_t pw, uint32_t ph, std::vector<uint32_t>&& pix);
    bool LoadFile(const std::wstring& path);
    void SaveDocument(bool forceSaveAs);
    void SetAsDesktopWallpaper();
    void OpenExportModal();
    void UpdateExportEstimate();
    void ExecuteExportSave();

    // Editing & History
    void DoUndo();
    void DoRedo();
    void CommitPendingShape();
    void SyncPendingShapeStyle();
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
    void ToggleFullScreen();
    void SaveRecentColors();

    // Image transforms & filters
    void PushFullAndTransform(const std::function<void()>& fn);
    void ApplyFilterToSelectionOrCanvas(const std::function<void(std::vector<uint32_t>&, int, int)>& selFn,
                                        const std::function<void()>& canvasFn);
    void TrimTransparentBorders();
    void ClearCanvas(uint32_t fillBgra);

    // Modal openers & handlers
    void OpenColorPicker();
    void OpenNewModal();
    void OpenResizeModal();
    void OpenPrintModal();
    void OpenRecentModal();
    void OpenAdjustBCModal();
    void OpenHelpModal();
    void OpenOptionsModal();
    void OpenAboutModal();
    void SyncOptionsRenderState();
    void ApplyUndoLimitToAllTabs();
    void CopyAboutDiagnostics();
    void CloseModal();

    void UpdateColorPickerFromPoint(POINT pt, int part);
    void UpdateContextSlider(POINT pt, int idx);
    void UpdateStatusZoomSlider(POINT pt);
    void UpdateExportQualitySlider(POINT pt);
    void UpdateAdjustBCPreview();
    void UpdateAdjustBCSlider(POINT pt, bool isContrast);
    void UpdateScrollFromPoint(POINT pt, int axis);
    void UpdateFontDropdownScrollFromPoint(POINT pt);
    bool TriggerRepeatableButton(UiHitId id);
    void ClampPan();
    void RefreshCursorNow();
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
