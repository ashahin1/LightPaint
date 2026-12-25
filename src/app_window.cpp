#include "app_window.hpp"
#include "../resources/resource_ids.hpp"

namespace {
    constexpr UINT_PTR kTimerCaret = 1;
    constexpr wchar_t kWndClass[] = L"LightPaintMainWindow";

    // Dark mode undocumented uxtheme ordinals (Windows 10 1903+ / Windows 11)
    enum class PreferredAppMode { Default = 0, AllowDark = 1, ForceDark = 2, ForceLight = 3, Max = 4 };
    using fnSetPreferredAppMode = PreferredAppMode(WINAPI*)(PreferredAppMode);
    using fnAllowDarkModeForWindow = BOOL(WINAPI*)(HWND, BOOL);
    static fnSetPreferredAppMode s_fnSetPreferredAppMode = nullptr;
    static fnAllowDarkModeForWindow s_fnAllowDarkModeForWindow = nullptr;

    // Popup menu command IDs
    enum MenuCmd : UINT {
        IDM_FILE_NEW = 1001,
        IDM_FILE_NEW_CLIP,
        IDM_FILE_OPEN,
        IDM_FILE_RECENT,
        IDM_FILE_SAVE,
        IDM_FILE_SAVEAS,
        IDM_FILE_PRINT,
        IDM_FILE_EXIT,

        IDM_EDIT_UNDO = 1101,
        IDM_EDIT_REDO,
        IDM_EDIT_CUT,
        IDM_EDIT_COPY,
        IDM_EDIT_PASTE,
        IDM_EDIT_SELECTALL,
        IDM_EDIT_DELETE,

        IDM_VIEW_ZOOMIN = 1201,
        IDM_VIEW_ZOOMOUT,
        IDM_VIEW_ZOOM100,
        IDM_VIEW_ZOOMFIT,
        IDM_VIEW_GRID,
        IDM_VIEW_RULERS,
        IDM_VIEW_THEME_AUTO,
        IDM_VIEW_THEME_LIGHT,
        IDM_VIEW_THEME_DARK,

        IDM_IMG_RESIZE = 1301,
        IDM_IMG_CROP,
        IDM_IMG_ROT90,
        IDM_IMG_ROT270,
        IDM_IMG_ROT180,
        IDM_IMG_FLIPH,
        IDM_IMG_FLIPV,
        IDM_IMG_INVERT,
        IDM_IMG_CLEAR_TRANS,
        IDM_IMG_CLEAR_WHITE,

        IDM_SEL_FLIPH = 1351,
        IDM_SEL_FLIPV,
        IDM_SEL_ROT90,
        IDM_SEL_ROT270,

        IDM_HELP_SHORTCUTS = 1401,
        IDM_HELP_REGISTER,
        IDM_HELP_UNREGISTER,
        IDM_HELP_ABOUT
    };

    void ConstrainShape(ToolType t, float x0, float y0, float& x1, float& y1) {
        float dx = x1 - x0;
        float dy = y1 - y0;
        if (t == ToolType::Line || t == ToolType::Arrow) {
            float angle = std::atan2(dy, dx);
            float snap = std::round(angle / (3.14159265f / 4.0f)) * (3.14159265f / 4.0f);
            float len = std::sqrt(dx * dx + dy * dy);
            x1 = x0 + std::cos(snap) * len;
            y1 = y0 + std::sin(snap) * len;
        } else {
            float m = std::max(std::fabs(dx), std::fabs(dy));
            x1 = x0 + (dx >= 0 ? m : -m);
            y1 = y0 + (dy >= 0 ? m : -m);
        }
    }

    void SetRegStr(HKEY root, const std::wstring& subKey, const std::wstring& valueName, const std::wstring& data) {
        HKEY hKey = nullptr;
        if (RegCreateKeyExW(root, subKey.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
            RegSetValueExW(hKey, valueName.empty() ? nullptr : valueName.c_str(), 0, REG_SZ,
                           reinterpret_cast<const BYTE*>(data.c_str()),
                           static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
            RegCloseKey(hKey);
        }
    }

    void ApplyResizeFieldValue(ResizeModalState& rm, int field, uint32_t v) {
        uint32_t maxV = rm.unitPercent ? 1000u : 8192u;
        v = std::clamp<uint32_t>(v, 1u, maxV);
        if (field == 1) {
            rm.width = v;
            if (rm.lockAspect) {
                if (rm.unitPercent) rm.height = v;
                else rm.height = std::clamp<uint32_t>(static_cast<uint32_t>(static_cast<double>(v) * rm.origH / std::max<uint32_t>(1, rm.origW) + 0.5), 1u, 8192u);
            }
        } else if (field == 2) {
            rm.height = v;
            if (rm.lockAspect) {
                if (rm.unitPercent) rm.width = v;
                else rm.width = std::clamp<uint32_t>(static_cast<uint32_t>(static_cast<double>(v) * rm.origW / std::max<uint32_t>(1, rm.origH) + 0.5), 1u, 8192u);
            }
        }
    }

    void StepResizeField(ResizeModalState& rm, int field, int delta) {
        if (rm.activeField != 0 && !rm.editBuffer.empty()) {
            int parsed = _wtoi(rm.editBuffer.c_str());
            if (parsed > 0) ApplyResizeFieldValue(rm, rm.activeField, static_cast<uint32_t>(parsed));
        }
        int cur = (field == 1) ? static_cast<int>(rm.width) : static_cast<int>(rm.height);
        int maxV = rm.unitPercent ? 1000 : 8192;
        uint32_t next = static_cast<uint32_t>(std::clamp(cur + delta, 1, maxV));
        ApplyResizeFieldValue(rm, field, next);
        rm.activeField = field;
        rm.editBuffer = std::to_wstring(field == 1 ? rm.width : rm.height);
        rm.selectAll = false;
    }
}

void AppWindow::InitializeDarkMode() {
    HMODULE hUx = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (hUx) {
        s_fnSetPreferredAppMode = reinterpret_cast<fnSetPreferredAppMode>(GetProcAddress(hUx, MAKEINTRESOURCEA(135)));
        s_fnAllowDarkModeForWindow = reinterpret_cast<fnAllowDarkModeForWindow>(GetProcAddress(hUx, MAKEINTRESOURCEA(133)));
        if (s_fnSetPreferredAppMode) {
            s_fnSetPreferredAppMode(PreferredAppMode::AllowDark);
        }
    }
}

bool AppWindow::IsSystemDarkMode() {
    DWORD value = 1;
    DWORD sz = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &sz) == ERROR_SUCCESS) {
        return value == 0;
    }
    return false;
}

void AppWindow::RegisterShellAssociations() {
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring exe(exePath);
    std::wstring cmd = L"\"" + exe + L"\" \"%1\"";

    static const wchar_t* const kExts[] = { L".png", L".jpg", L".jpeg", L".bmp", L".gif", L".tif", L".tiff", L".ico", L".webp" };
    SetRegStr(HKEY_CURRENT_USER, L"Software\\Classes\\LightPaint.Image", L"", L"LightPaint Image");
    SetRegStr(HKEY_CURRENT_USER, L"Software\\Classes\\LightPaint.Image\\DefaultIcon", L"", exe + L",0");
    SetRegStr(HKEY_CURRENT_USER, L"Software\\Classes\\LightPaint.Image\\shell\\open\\command", L"", cmd);
    SetRegStr(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\LightPaint.exe\\shell\\open\\command", L"", cmd);
    SetRegStr(HKEY_CURRENT_USER, L"Software\\LightPaint\\Capabilities", L"ApplicationName", L"LightPaint");
    SetRegStr(HKEY_CURRENT_USER, L"Software\\LightPaint\\Capabilities", L"ApplicationDescription", L"Ultra-fast portable Windows Paint editor");
    SetRegStr(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", L"LightPaint", L"Software\\LightPaint\\Capabilities");

    for (auto* ext : kExts) {
        SetRegStr(HKEY_CURRENT_USER, std::wstring(L"Software\\Classes\\") + ext + L"\\OpenWithProgids", L"LightPaint.Image", L"");
        SetRegStr(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\LightPaint.exe\\SupportedTypes", ext, L"");
        SetRegStr(HKEY_CURRENT_USER, L"Software\\LightPaint\\Capabilities\\FileAssociations", ext, L"LightPaint.Image");
    }
}

void AppWindow::UnregisterShellAssociations() {
    static const wchar_t* const kExts[] = { L".png", L".jpg", L".jpeg", L".bmp", L".gif", L".tif", L".tiff", L".ico", L".webp" };
    for (auto* ext : kExts) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, (std::wstring(L"Software\\Classes\\") + ext + L"\\OpenWithProgids").c_str(),
                          0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
            RegDeleteValueW(hKey, L"LightPaint.Image");
            RegCloseKey(hKey);
        }
    }
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\LightPaint.Image");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\Applications\\LightPaint.exe");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\LightPaint");
    HKEY hReg = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\RegisteredApplications", 0, KEY_SET_VALUE, &hReg) == ERROR_SUCCESS) {
        RegDeleteValueW(hReg, L"LightPaint");
        RegCloseKey(hReg);
    }
}

AppWindow::AppWindow() = default;
AppWindow::~AppWindow() = default;

bool AppWindow::Create(int nCmdShow, const std::wstring& initialFile) {
    m_settings.Load();
    m_state.themeMode = m_settings.themeMode;
    m_state.showGrid = m_settings.showGrid;
    m_state.showRulers = m_settings.showRulers;
    m_tools.pencilAntiAlias = m_settings.pencilAntiAlias;
    m_tools.eyedropperAutoReturn = m_settings.eyedropperAutoReturn;
    m_state.recentFiles = m_settings.recentFiles;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWndClass;
    RegisterClassExW(&wc);

    m_hWnd = CreateWindowExW(
        WS_EX_APPWINDOW, kWndClass, L"Untitled - LightPaint",
        WS_OVERLAPPEDWINDOW,
        m_settings.windowX, m_settings.windowY, m_settings.windowW, m_settings.windowH,
        nullptr, nullptr, wc.hInstance, this);
    if (!m_hWnd) return false;

    DragAcceptFiles(m_hWnd, TRUE);

    if (!m_renderer.Initialize(m_hWnd)) {
        MessageBoxW(m_hWnd, L"Failed to initialize Direct2D / Direct3D 11 renderer.", L"LightPaint", MB_OK | MB_ICONERROR);
        return false;
    }
    m_renderer.SetRulersVisible(m_state.showRulers);

    ApplyTheme();

    if (!initialFile.empty() && PathUtils::FileExists(initialFile)) {
        if (!LoadFile(initialFile)) {
            NewDocument(m_settings.defaultCanvasWidth, m_settings.defaultCanvasHeight, m_settings.defaultTransparentBg);
        }
    } else {
        NewDocument(m_settings.defaultCanvasWidth, m_settings.defaultCanvasHeight, m_settings.defaultTransparentBg);
    }

    SetTimer(m_hWnd, kTimerCaret, 530, nullptr);
    ShowWindow(m_hWnd, m_settings.maximized ? SW_SHOWMAXIMIZED : nCmdShow);
    UpdateWindow(m_hWnd);
    return true;
}

void AppWindow::Invalidate() {
    if (m_hWnd) InvalidateRect(m_hWnd, nullptr, FALSE);
}

void AppWindow::UpdateTitle() {
    if (!m_hWnd) return;
    std::wstring name = m_currentPath.empty() ? L"Untitled" : PathUtils::GetFileName(m_currentPath);
    std::wstring title = name + (m_state.isModified ? L"*" : L"") + L" - LightPaint";
    SetWindowTextW(m_hWnd, title.c_str());
}

void AppWindow::ApplyTheme() {
    bool isDark = (m_state.themeMode == ThemeMode::Dark) ||
                  (m_state.themeMode == ThemeMode::System && IsSystemDarkMode());
    m_state.isDark = isDark;

    if (s_fnSetPreferredAppMode) {
        s_fnSetPreferredAppMode(isDark ? PreferredAppMode::ForceDark : PreferredAppMode::ForceLight);
    }
    if (m_hWnd) {
        BOOL val = isDark ? TRUE : FALSE;
        constexpr DWORD DWMWA_DARK = 20;
        constexpr DWORD DWMWA_DARK_OLD = 19;
        DwmSetWindowAttribute(m_hWnd, DWMWA_DARK, &val, sizeof(val));
        DwmSetWindowAttribute(m_hWnd, DWMWA_DARK_OLD, &val, sizeof(val));
        if (s_fnAllowDarkModeForWindow) {
            s_fnAllowDarkModeForWindow(m_hWnd, val);
        }
    }
    Invalidate();
}

void AppWindow::CycleThemeMode() {
    int next = (static_cast<int>(m_state.themeMode) + 1) % 3;
    m_state.themeMode = static_cast<ThemeMode>(next);
    m_settings.themeMode = m_state.themeMode;
    m_settings.Save();
    ApplyTheme();
}

void AppWindow::MarkModified(bool mod) {
    m_state.isModified = mod;
    m_state.canUndo = m_history.CanUndo();
    m_state.canRedo = m_history.CanRedo();
    UpdateTitle();
}

void AppWindow::ResetViewFit() {
    m_state.panX = 0.0f;
    m_state.panY = 0.0f;
    m_state.zoom = m_renderer.ComputeFitZoom(m_canvas);
    Invalidate();
}

void AppWindow::SetZoomCentered(float newZoom, POINT anchorPt) {
    newZoom = std::clamp(newZoom, 0.1f, 32.0f);
    if (std::fabs(newZoom - m_state.zoom) < 1e-4f) return;

    float cx = 0, cy = 0;
    m_renderer.ScreenToCanvas(anchorPt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);

    D2D1_RECT_F vp = m_renderer.GetViewportRect();
    float vpCx = (vp.left + vp.right) * 0.5f;
    float vpCy = (vp.top + vp.bottom) * 0.5f;

    float newLeft = anchorPt.x - cx * newZoom;
    float newTop  = anchorPt.y - cy * newZoom;
    m_state.panX = newLeft + (m_canvas.GetWidth() * newZoom) * 0.5f - vpCx;
    m_state.panY = newTop  + (m_canvas.GetHeight() * newZoom) * 0.5f - vpCy;
    m_state.zoom = newZoom;
    ClampPan();
    Invalidate();
}

bool AppWindow::ConfirmDiscardIfModified() {
    CommitTextEditor();
    CommitFloatingSelection();
    if (!m_state.isModified) return true;
    int res = MessageBoxW(m_hWnd,
                          L"Do you want to save changes to your image before continuing?",
                          L"LightPaint", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (res == IDCANCEL) return false;
    if (res == IDYES) {
        SaveDocument(false);
        return !m_state.isModified;
    }
    return true;
}

void AppWindow::NewDocument(uint32_t w, uint32_t h, bool transparentBg) {
    uint32_t fill = transparentBg ? 0x00000000u : 0xFFFFFFFFu;
    m_canvas.Create(w, h, fill);
    m_history.Clear();
    m_tools.selection.Reset();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.active = false;
    m_tools.hasLastStrokeEnd = false;
    m_currentPath.clear();
    m_canSaveDirectly = false;
    m_currentSaveFormat = ExportFormat::Png;
    m_renderer.InvalidateCanvasBitmap();
    ResetViewFit();
    MarkModified(false);
}

void AppWindow::NewFromClipboard() {
    uint32_t pw = 0, ph = 0;
    std::vector<uint32_t> pix;
    if (!ImageIO::PastePixelsFromClipboard(m_hWnd, pw, ph, pix)) {
        MessageBoxW(m_hWnd, L"No image found in the Windows clipboard.", L"LightPaint", MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (!ConfirmDiscardIfModified()) return;
    m_canvas.SetPixels(pw, ph, pix);
    m_history.Clear();
    m_history.MarkUnsaved();
    m_tools.selection.Reset();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.active = false;
    m_tools.hasLastStrokeEnd = false;
    m_currentPath.clear();
    m_canSaveDirectly = false;
    m_currentSaveFormat = ExportFormat::Png;
    m_renderer.InvalidateCanvasBitmap();
    ResetViewFit();
    MarkModified(true);
}

void AppWindow::OpenFileDialog() {
    if (!ConfirmDiscardIfModified()) return;
    wchar_t fileBuf[MAX_PATH * 2] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hWnd;
    ofn.lpstrFilter =
        L"All Supported Images\0*.png;*.jpg;*.jpeg;*.jpe;*.jfif;*.bmp;*.dib;*.gif;*.tif;*.tiff;*.ico;*.webp;*.jxr\0"
        L"PNG (*.png)\0*.png\0JPEG (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0WebP (*.webp)\0*.webp\0"
        L"BMP (*.bmp)\0*.bmp\0GIF (*.gif)\0*.gif\0TIFF (*.tif;*.tiff)\0*.tif;*.tiff\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = ARRAYSIZE(fileBuf);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) {
        LoadFile(fileBuf);
    }
}

bool AppWindow::LoadFile(const std::wstring& path) {
    LoadedImage img;
    if (!ImageIO::LoadFromFile(path, img)) {
        MessageBoxW(m_hWnd, (L"Could not open image:\n" + path + L"\n\nMake sure the file is a valid image format (for WebP, Windows' WebP Image Extension is required).").c_str(),
                    L"LightPaint", MB_OK | MB_ICONERROR);
        return false;
    }

    m_canvas.SetPixels(img.width, img.height, img.straightBgra);
    m_history.Clear();
    m_tools.selection.Reset();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.active = false;
    m_currentPath = path;
    m_canSaveDirectly = img.canSaveDirectly;
    m_currentSaveFormat = img.saveFormat;

    m_settings.AddRecentFile(path);
    m_settings.Save();
    m_state.recentFiles = m_settings.recentFiles;

    m_renderer.InvalidateCanvasBitmap();
    ResetViewFit();
    MarkModified(false);
    return true;
}

void AppWindow::SaveDocument(bool forceSaveAs) {
    CommitTextEditor();
    CommitFloatingSelection();
    if (forceSaveAs || m_currentPath.empty() || !m_canSaveDirectly) {
        OpenExportModal();
        return;
    }
    ExportMatte matte = (m_currentSaveFormat == ExportFormat::Jpeg || m_currentSaveFormat == ExportFormat::Gif)
        ? ExportMatte::White : ExportMatte::KeepAlpha;
    std::vector<uint8_t> bytes;
    if (ImageIO::EncodeToMemory(m_canvas.GetPixels(), m_canvas.GetWidth(), m_canvas.GetHeight(),
                                m_currentSaveFormat, 92, matte, bytes) &&
        ImageIO::WriteBytesToFileAtomic(m_currentPath, bytes)) {
        m_history.MarkSaved();
        MarkModified(false);
    } else {
        MessageBoxW(m_hWnd, L"Failed to save image.", L"LightPaint", MB_OK | MB_ICONERROR);
    }
}

void AppWindow::OpenExportModal() {
    CommitTextEditor();
    CommitFloatingSelection();
    m_state.activeModal = ActiveModal::Export;
    m_state.exportModal.dropdownOpen = false;
    if (m_canSaveDirectly) {
        m_state.exportModal.format = m_currentSaveFormat;
    } else {
        m_state.exportModal.format = ExportFormat::Png;
    }
    UpdateExportEstimate();
    Invalidate();
}

void AppWindow::UpdateExportEstimate() {
    auto& em = m_state.exportModal;
    em.encodeValid = ImageIO::EncodeToMemory(
        m_canvas.GetPixels(), m_canvas.GetWidth(), m_canvas.GetHeight(),
        em.format, em.quality, em.matte, em.encodedBytes);
}

void AppWindow::ExecuteExportSave() {
    auto& em = m_state.exportModal;
    const auto& fmts = ImageIO::GetExportFormats();
    const auto& fi = fmts[std::clamp(static_cast<int>(em.format), 0, static_cast<int>(fmts.size()) - 1)];

    std::wstring defaultName = m_currentPath.empty() ? L"Untitled" : PathUtils::GetStem(m_currentPath);
    defaultName += fi.defaultExt;

    wchar_t fileBuf[MAX_PATH * 2] = {};
    wcsncpy_s(fileBuf, defaultName.c_str(), _TRUNCATE);

    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hWnd;
    ofn.lpstrFilter = fi.filterSpec;
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = ARRAYSIZE(fileBuf);
    ofn.lpstrDefExt = (fi.defaultExt[0] == L'.') ? (fi.defaultExt + 1) : fi.defaultExt;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;

    if (!GetSaveFileNameW(&ofn)) return;

    UpdateExportEstimate();
    if (!em.encodeValid || !ImageIO::WriteBytesToFileAtomic(fileBuf, em.encodedBytes)) {
        MessageBoxW(m_hWnd, L"Failed to save the image file.", L"LightPaint", MB_OK | MB_ICONERROR);
        return;
    }

    m_currentPath = fileBuf;
    m_canSaveDirectly = true;
    m_currentSaveFormat = em.format;
    m_settings.AddRecentFile(m_currentPath);
    m_settings.Save();
    m_state.recentFiles = m_settings.recentFiles;
    CloseModal();
    m_history.MarkSaved();
    MarkModified(false);
}

void AppWindow::DoUndo() {
    CommitTextEditor();
    CommitFloatingSelection();
    if (m_history.Undo(m_canvas)) {
        MarkModified(!m_history.IsAtSavedState());
        Invalidate();
    }
}

void AppWindow::DoRedo() {
    CommitTextEditor();
    CommitFloatingSelection();
    if (m_history.Redo(m_canvas)) {
        MarkModified(!m_history.IsAtSavedState());
        Invalidate();
    }
}

void AppWindow::LiftFloatingSelectionIfNeeded() {
    auto& sel = m_tools.selection;
    if (!sel.active || sel.lifted || sel.w <= 0 || sel.h <= 0) return;
    RECT rc = sel.GetRect();
    m_canvas.CopyRegion(rc, sel.pixels);
    uint32_t clearCol = m_tools.eraserMode == EraserMode::Transparent ? 0x00000000u : m_tools.secondaryColor;
    sel.useTransparentKey = m_tools.transparentSelection;
    sel.keyColor = m_tools.secondaryColor;
    sel.liftedFromCanvas = true;
    sel.liftOrigRect = rc;
    sel.liftOrigCanvasPixels = sel.pixels;
    m_canvas.ClearRegion(rc, clearCol);
    sel.lifted = true;
    sel.BumpRevision();
    Invalidate();
}

void AppWindow::CancelFloatingSelection() {
    auto& sel = m_tools.selection;
    if (!sel.active) return;
    if (sel.lifted && sel.liftedFromCanvas && !sel.liftOrigCanvasPixels.empty()) {
        m_canvas.WriteRegionRaw(sel.liftOrigRect, sel.liftOrigCanvasPixels);
    }
    sel.Reset();
    Invalidate();
}

void AppWindow::CommitFloatingSelection() {
    auto& sel = m_tools.selection;
    if (!sel.active) return;
    if (sel.lifted && !sel.pixels.empty() && sel.w > 0 && sel.h > 0) {
        RECT dstRc = {
            std::clamp(sel.x, 0, static_cast<int>(m_canvas.GetWidth())),
            std::clamp(sel.y, 0, static_cast<int>(m_canvas.GetHeight())),
            std::clamp(sel.x + sel.w, 0, static_cast<int>(m_canvas.GetWidth())),
            std::clamp(sel.y + sel.h, 0, static_cast<int>(m_canvas.GetHeight()))
        };
        RECT unionRc = dstRc;
        if (sel.liftedFromCanvas) {
            if (unionRc.left >= unionRc.right || unionRc.top >= unionRc.bottom) {
                unionRc = sel.liftOrigRect;
            } else {
                unionRc.left   = std::min(unionRc.left,   sel.liftOrigRect.left);
                unionRc.top    = std::min(unionRc.top,    sel.liftOrigRect.top);
                unionRc.right  = std::max(unionRc.right,  sel.liftOrigRect.right);
                unionRc.bottom = std::max(unionRc.bottom, sel.liftOrigRect.bottom);
            }
        }
        if (unionRc.left < unionRc.right && unionRc.top < unionRc.bottom) {
            std::vector<uint32_t> before, after;
            m_canvas.CopyRegion(unionRc, before);
            // Reconstruct exact pre-lift pixels inside `before` so the entire move/resize is 1 single Undo step
            if (sel.liftedFromCanvas && !sel.liftOrigCanvasPixels.empty()) {
                int uw = unionRc.right - unionRc.left;
                int ow = sel.liftOrigRect.right - sel.liftOrigRect.left;
                int oh = sel.liftOrigRect.bottom - sel.liftOrigRect.top;
                int ox = sel.liftOrigRect.left - unionRc.left;
                int oy = sel.liftOrigRect.top - unionRc.top;
                for (int y = 0; y < oh; ++y) {
                    std::memcpy(before.data() + static_cast<size_t>(oy + y) * uw + ox,
                                sel.liftOrigCanvasPixels.data() + static_cast<size_t>(y) * ow,
                                static_cast<size_t>(ow) * sizeof(uint32_t));
                }
            }
            m_canvas.CompositeRegion(sel.x, sel.y, sel.w, sel.h, sel.pixels,
                                     sel.useTransparentKey, sel.keyColor);
            m_canvas.CopyRegion(unionRc, after);
            m_history.PushPatch(unionRc, std::move(before), std::move(after));
            MarkModified(true);
        }
    }
    sel.Reset();
    Invalidate();
}

void AppWindow::DeleteSelection() {
    auto& sel = m_tools.selection;
    if (!sel.active) return;
    if (sel.lifted) {
        if (sel.liftedFromCanvas && !sel.liftOrigCanvasPixels.empty()) {
            std::vector<uint32_t> after;
            m_canvas.CopyRegion(sel.liftOrigRect, after);
            m_history.PushPatch(sel.liftOrigRect, std::move(sel.liftOrigCanvasPixels), std::move(after));
            MarkModified(true);
        }
        sel.Reset();
        Invalidate();
        return;
    }
    RECT rc = sel.GetRect();
    std::vector<uint32_t> before, after;
    m_canvas.CopyRegion(rc, before);
    m_canvas.ClearRegion(rc, 0x00000000u);
    m_canvas.CopyRegion(rc, after);
    m_history.PushPatch(rc, std::move(before), std::move(after));
    sel.Reset();
    MarkModified(true);
    Invalidate();
}

void AppWindow::FlipSelection(bool horizontal) {
    auto& sel = m_tools.selection;
    if (!sel.active || sel.w <= 0 || sel.h <= 0) return;
    LiftFloatingSelectionIfNeeded();
    if (horizontal) Canvas::FlipBufferHorizontal(sel.pixels, sel.w, sel.h);
    else            Canvas::FlipBufferVertical(sel.pixels, sel.w, sel.h);
    sel.BumpRevision();
    Invalidate();
}

void AppWindow::RotateSelection90(bool cw) {
    auto& sel = m_tools.selection;
    if (!sel.active || sel.w <= 0 || sel.h <= 0) return;
    LiftFloatingSelectionIfNeeded();
    int cx = sel.x + sel.w / 2;
    int cy = sel.y + sel.h / 2;
    if (cw) Canvas::RotateBuffer90CW(sel.pixels, sel.w, sel.h);
    else    Canvas::RotateBuffer90CCW(sel.pixels, sel.w, sel.h);
    sel.x = cx - sel.w / 2;
    sel.y = cy - sel.h / 2;
    sel.BumpRevision();
    Invalidate();
}

void AppWindow::NudgeSelection(int dx, int dy) {
    auto& sel = m_tools.selection;
    if (!sel.active || sel.w <= 0 || sel.h <= 0) return;
    LiftFloatingSelectionIfNeeded();
    sel.x += dx;
    sel.y += dy;
    Invalidate();
}

void AppWindow::CropToSelection() {
    auto& sel = m_tools.selection;
    if (!sel.active || sel.w <= 0 || sel.h <= 0) return;
    RECT rc = sel.GetRect();
    if (sel.lifted) CommitFloatingSelection();
    uint32_t bw = m_canvas.GetWidth(), bh = m_canvas.GetHeight();
    std::vector<uint32_t> before = m_canvas.GetPixels();
    if (m_canvas.Crop(rc)) {
        std::vector<uint32_t> after = m_canvas.GetPixels();
        m_history.PushFull(bw, bh, std::move(before), m_canvas.GetWidth(), m_canvas.GetHeight(), std::move(after));
        sel.Reset();
        ResetViewFit();
        MarkModified(true);
    }
}

void AppWindow::SelectAll() {
    CommitTextEditor();
    CommitFloatingSelection();
    m_tools.activeTool = ToolType::Select;
    m_tools.selection.active = true;
    m_tools.selection.lifted = false;
    m_tools.selection.x = 0;
    m_tools.selection.y = 0;
    m_tools.selection.w = static_cast<int>(m_canvas.GetWidth());
    m_tools.selection.h = static_cast<int>(m_canvas.GetHeight());
    m_tools.selection.pixels.clear();
    Invalidate();
}

void AppWindow::CopySelectionOrCanvas(bool cut) {
    if (m_tools.selection.active && m_tools.selection.w > 0 && m_tools.selection.h > 0) {
        if (m_tools.selection.lifted && !m_tools.selection.pixels.empty()) {
            ImageIO::CopyPixelsToClipboard(m_hWnd, m_tools.selection.pixels, m_tools.selection.w, m_tools.selection.h);
        } else {
            std::vector<uint32_t> patch;
            m_canvas.CopyRegion(m_tools.selection.GetRect(), patch);
            if (!patch.empty()) {
                ImageIO::CopyPixelsToClipboard(m_hWnd, patch, m_tools.selection.w, m_tools.selection.h);
            }
        }
        if (cut) DeleteSelection();
    } else {
        ImageIO::CopyPixelsToClipboard(m_hWnd, m_canvas.GetPixels(), m_canvas.GetWidth(), m_canvas.GetHeight());
    }
}

void AppWindow::PasteFromClipboard() {
    if (m_tools.textEditor.active) {
        std::wstring txt;
        if (ImageIO::PasteTextFromClipboard(m_hWnd, txt)) {
            m_tools.textEditor.text.insert(m_tools.textEditor.caretPos, txt);
            m_tools.textEditor.caretPos += txt.size();
            Invalidate();
        }
        return;
    }

    uint32_t pw = 0, ph = 0;
    std::vector<uint32_t> pix;
    if (!ImageIO::PastePixelsFromClipboard(m_hWnd, pw, ph, pix)) return;

    CommitFloatingSelection();

    // Expand canvas if pasted image exceeds canvas size
    if (pw > m_canvas.GetWidth() || ph > m_canvas.GetHeight()) {
        uint32_t bw = m_canvas.GetWidth(), bh = m_canvas.GetHeight();
        std::vector<uint32_t> before = m_canvas.GetPixels();
        m_canvas.ResizeCanvas(std::max(bw, pw), std::max(bh, ph), 0x00000000u);
        std::vector<uint32_t> after = m_canvas.GetPixels();
        m_history.PushFull(bw, bh, std::move(before), m_canvas.GetWidth(), m_canvas.GetHeight(), std::move(after));
    }

    D2D1_RECT_F vp = m_renderer.GetViewportRect();
    POINT vpCenter = { static_cast<LONG>((vp.left + vp.right) * 0.5f), static_cast<LONG>((vp.top + vp.bottom) * 0.5f) };
    float vcx = 0.0f, vcy = 0.0f;
    m_renderer.ScreenToCanvas(vpCenter, m_canvas, m_state.zoom, m_state.panX, m_state.panY, vcx, vcy);

    m_tools.activeTool = ToolType::Select;
    auto& sel = m_tools.selection;
    sel.Reset();
    sel.active = true;
    sel.lifted = true;
    sel.liftedFromCanvas = false;
    sel.x = std::clamp(static_cast<int>(std::floor(vcx - pw * 0.5f)), 0, std::max(0, static_cast<int>(m_canvas.GetWidth()) - static_cast<int>(pw)));
    sel.y = std::clamp(static_cast<int>(std::floor(vcy - ph * 0.5f)), 0, std::max(0, static_cast<int>(m_canvas.GetHeight()) - static_cast<int>(ph)));
    sel.w = static_cast<int>(pw);
    sel.h = static_cast<int>(ph);
    sel.pixels = std::move(pix);
    sel.useTransparentKey = m_tools.transparentSelection;
    sel.keyColor = m_tools.secondaryColor;
    sel.BumpRevision();
    MarkModified(true);
    Invalidate();
}

void AppWindow::AutoGrowTextEditor() {
    auto& ed = m_tools.textEditor;
    if (!ed.active) return;
    int needed = m_renderer.MeasureTextHeight(ed);
    if (needed > ed.h) ed.h = needed;
}

void AppWindow::SelectTool(ToolType next) {
    if (m_tools.activeTool == ToolType::Text && next != ToolType::Text) CommitTextEditor();
    if (m_tools.activeTool == ToolType::Select && next != ToolType::Select) CommitFloatingSelection();
    if (next != ToolType::Eyedropper) m_tools.previousTool = next;
    m_tools.activeTool = next;
    Invalidate();
}

void AppWindow::AdjustActiveToolSize(int delta) {
    ToolType at = m_tools.activeTool;
    if (at == ToolType::Pencil) {
        m_tools.pencilSize = std::clamp(m_tools.pencilSize + delta, 1, 16);
    } else if (at == ToolType::Brush) {
        m_tools.brushSize = std::clamp(m_tools.brushSize + static_cast<float>(delta), 1.0f, 160.0f);
    } else if (at == ToolType::Eraser) {
        m_tools.eraserSize = std::clamp(m_tools.eraserSize + static_cast<float>(delta), 1.0f, 160.0f);
    } else if (IsShapeTool(at)) {
        m_tools.shapeStrokeWidth = std::clamp(m_tools.shapeStrokeWidth + static_cast<float>(delta), 1.0f, 32.0f);
    } else if (at == ToolType::Text) {
        m_tools.textEditor.fontSize = std::clamp(m_tools.textEditor.fontSize + static_cast<float>(delta * 2), 8.0f, 200.0f);
        AutoGrowTextEditor();
    }
    Invalidate();
}

void AppWindow::ToggleRulers() {
    m_state.showRulers = !m_state.showRulers;
    m_renderer.SetRulersVisible(m_state.showRulers);
    m_settings.showRulers = m_state.showRulers;
    m_settings.Save();
    ClampPan();
    Invalidate();
}

void AppWindow::CommitTextEditor() {
    auto& ed = m_tools.textEditor;
    if (!ed.active) return;
    if (!ed.text.empty()) {
        RECT dr = {};
        std::vector<uint32_t> before, after;
        if (ImageIO::RasterizeText(m_renderer.GetD2DFactory(), m_renderer.GetDWriteFactory(),
                                   m_canvas, ed, dr, before, after)) {
            m_history.PushPatch(dr, std::move(before), std::move(after));
            MarkModified(true);
        }
    }
    ed.Reset();
    Invalidate();
}

void AppWindow::PushFullAndTransform(const std::function<void()>& fn) {
    CommitTextEditor();
    CommitFloatingSelection();
    uint32_t bw = m_canvas.GetWidth(), bh = m_canvas.GetHeight();
    std::vector<uint32_t> before = m_canvas.GetPixels();
    fn();
    std::vector<uint32_t> after = m_canvas.GetPixels();
    m_history.PushFull(bw, bh, std::move(before), m_canvas.GetWidth(), m_canvas.GetHeight(), std::move(after));
    MarkModified(true);
    Invalidate();
}

void AppWindow::ClearCanvas(uint32_t fillBgra) {
    PushFullAndTransform([&]() {
        m_canvas.ClearRegion(m_canvas.FullRect(), fillBgra);
    });
}

void AppWindow::OpenColorPicker() {
    uint32_t col = (m_tools.editingColorSlot == 0) ? m_tools.primaryColor : m_tools.secondaryColor;
    m_state.colorPicker.hsva = ColorConv::BgraToHsva(col);
    m_state.colorPicker.hexBuffer = ColorConv::BgraToHex(col, true);
    m_state.colorPicker.editingHex = false;
    m_state.activeModal = ActiveModal::ColorPicker;
    Invalidate();
}

void AppWindow::OpenNewModal() {
    if (!ConfirmDiscardIfModified()) return;
    m_state.newModal.width = m_settings.defaultCanvasWidth;
    m_state.newModal.height = m_settings.defaultCanvasHeight;
    m_state.newModal.transparentBg = m_settings.defaultTransparentBg;
    m_state.newModal.activeField = 0;
    m_state.activeModal = ActiveModal::NewCanvas;
    Invalidate();
}

void AppWindow::OpenResizeModal() {
    CommitTextEditor();
    CommitFloatingSelection();
    auto& rm = m_state.resizeModal;
    rm.origW = rm.width = m_canvas.GetWidth();
    rm.origH = rm.height = m_canvas.GetHeight();
    rm.unitPercent = false;
    rm.anchorMode = 0;
    rm.activeField = 1;
    rm.editBuffer = std::to_wstring(rm.width);
    rm.selectAll = true;
    bool hasTransCorner = false;
    if (!m_canvas.IsEmpty()) {
        int w = static_cast<int>(m_canvas.GetWidth()), h = static_cast<int>(m_canvas.GetHeight());
        hasTransCorner = (Pixel::A(m_canvas.GetPixel(0, 0)) < 255) ||
                         (Pixel::A(m_canvas.GetPixel(w - 1, 0)) < 255) ||
                         (Pixel::A(m_canvas.GetPixel(0, h - 1)) < 255) ||
                         (Pixel::A(m_canvas.GetPixel(w - 1, h - 1)) < 255);
    }
    rm.canvasFillMode = hasTransCorner ? 0 : 2;
    m_state.activeModal = ActiveModal::Resize;
    Invalidate();
}

void AppWindow::OpenPrintModal() {
    CommitTextEditor();
    CommitFloatingSelection();
    m_state.printSettings.RefreshPrinters();
    m_state.printSettings.openDropdown = PrintDropdownState::None;
    m_state.activeModal = ActiveModal::Print;
    Invalidate();
}

void AppWindow::OpenRecentModal() {
    m_state.recentFiles = m_settings.recentFiles;
    m_state.activeModal = ActiveModal::Recent;
    Invalidate();
}

void AppWindow::OpenHelpModal() {
    m_state.activeModal = ActiveModal::Help;
    Invalidate();
}

void AppWindow::CloseModal() {
    m_state.activeModal = ActiveModal::None;
    m_state.colorPicker.draggingPart = 0;
    m_state.exportModal.draggingQuality = false;
    m_state.exportModal.dropdownOpen = false;
    m_state.printSettings.openDropdown = PrintDropdownState::None;
    Invalidate();
}

void AppWindow::UpdateColorPickerFromPoint(POINT pt, int part) {
    auto& cp = m_state.colorPicker;
    if (part == 1) {
        D2D1_RECT_F r = m_renderer.GetHitRect(UiHitId::PickerSv);
        if (r.right > r.left) {
            cp.hsva.s = std::clamp((pt.x - r.left) / (r.right - r.left), 0.0f, 1.0f);
            cp.hsva.v = 1.0f - std::clamp((pt.y - r.top) / (r.bottom - r.top), 0.0f, 1.0f);
        }
    } else if (part == 2) {
        D2D1_RECT_F r = m_renderer.GetHitRect(UiHitId::PickerHue);
        if (r.bottom > r.top) {
            cp.hsva.h = std::clamp((pt.y - r.top) / (r.bottom - r.top), 0.0f, 1.0f) * 360.0f;
        }
    } else if (part == 3) {
        D2D1_RECT_F r = m_renderer.GetHitRect(UiHitId::PickerAlpha);
        if (r.bottom > r.top) {
            cp.hsva.a = 1.0f - std::clamp((pt.y - r.top) / (r.bottom - r.top), 0.0f, 1.0f);
        }
    }
    cp.editingHex = false;
    cp.hexBuffer = ColorConv::BgraToHex(ColorConv::HsvaToBgra(cp.hsva), true);
    Invalidate();
}

void AppWindow::UpdateContextSlider(POINT pt, int idx) {
    D2D1_RECT_F r = m_renderer.GetHitRect(UiHitId::CtxSlider, idx);
    if (r.right <= r.left) return;
    float t = std::clamp((pt.x - r.left) / (r.right - r.left), 0.0f, 1.0f);
    ToolType at = m_tools.activeTool;
    if (at == ToolType::Pencil) {
        m_tools.pencilSize = std::clamp(static_cast<int>(1 + t * 15.0f + 0.5f), 1, 16);
    } else if (at == ToolType::Brush) {
        if (idx == 0) m_tools.brushSize = 1.0f + 159.0f * t * t; // perceptual curve
        else if (idx == 1) m_tools.brushOpacity = t;
        else if (idx == 2) m_tools.brushHardness = t;
    } else if (at == ToolType::Eraser) {
        m_tools.eraserSize = 1.0f + 159.0f * t * t; // perceptual curve
    } else if (at == ToolType::Fill) {
        m_tools.fillTolerance = static_cast<int>(t * 100.0f + 0.5f);
    } else if (IsShapeTool(at)) {
        m_tools.shapeStrokeWidth = 1.0f + t * 31.0f;
    }
    Invalidate();
}

void AppWindow::UpdateStatusZoomSlider(POINT pt) {
    D2D1_RECT_F r = m_renderer.GetHitRect(UiHitId::StatusZoomSlider);
    if (r.right <= r.left) return;
    float t = std::clamp((pt.x - r.left) / (r.right - r.left), 0.0f, 1.0f);
    float logMin = std::log(0.1f), logMax = std::log(32.0f);
    float newZ = std::exp(logMin + t * (logMax - logMin));
    D2D1_RECT_F vp = m_renderer.GetViewportRect();
    POINT center = { static_cast<LONG>((vp.left + vp.right) * 0.5f), static_cast<LONG>((vp.top + vp.bottom) * 0.5f) };
    SetZoomCentered(newZ, center);
}

void AppWindow::UpdateExportQualitySlider(POINT pt) {
    D2D1_RECT_F r = m_renderer.GetHitRect(UiHitId::ExpQualSlider);
    if (r.right <= r.left) return;
    float t = std::clamp((pt.x - r.left) / (r.right - r.left), 0.0f, 1.0f);
    m_state.exportModal.quality = std::clamp(static_cast<int>(1 + t * 99.0f + 0.5f), 1, 100);
    UpdateExportEstimate();
    Invalidate();
}

void AppWindow::ClampPan() {
    float maxX = 0.0f, maxY = 0.0f;
    m_renderer.GetMaxPan(m_canvas, m_state.zoom, maxX, maxY);
    m_state.panX = std::clamp(m_state.panX, -maxX, maxX);
    m_state.panY = std::clamp(m_state.panY, -maxY, maxY);
}

void AppWindow::UpdateScrollFromPoint(POINT pt, int axis) {
    if (axis == 1) {
        const auto& sb = m_renderer.GetScrollH();
        if (!sb.visible) return;
        float thumbW = sb.thumb.right - sb.thumb.left;
        float avail = (sb.track.right - sb.track.left) - thumbW;
        if (avail <= 1.0f) return;
        float thumbLeft = pt.x - m_scrollDragThumbOffset;
        float t = std::clamp((thumbLeft - sb.track.left) / avail, 0.0f, 1.0f);
        m_state.panX = (0.5f - t) * 2.0f * sb.maxPan;
        ClampPan();
        Invalidate();
    } else if (axis == 2) {
        const auto& sb = m_renderer.GetScrollV();
        if (!sb.visible) return;
        float thumbH = sb.thumb.bottom - sb.thumb.top;
        float avail = (sb.track.bottom - sb.track.top) - thumbH;
        if (avail <= 1.0f) return;
        float thumbTop = pt.y - m_scrollDragThumbOffset;
        float t = std::clamp((thumbTop - sb.track.top) / avail, 0.0f, 1.0f);
        m_state.panY = (0.5f - t) * 2.0f * sb.maxPan;
        ClampPan();
        Invalidate();
    }
}

bool AppWindow::HandleSetCursor() {
    auto handleCursor = [](int h) -> LPCWSTR {
        if (h == 0 || h == 4) return IDC_SIZENWSE;
        if (h == 2 || h == 6) return IDC_SIZENESW;
        if (h == 1 || h == 5) return IDC_SIZENS;
        return IDC_SIZEWE;
    };

    if (m_isPanning || m_spaceHeld || m_draggingSelMove || m_textDraggingMove) {
        SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
        return true;
    }
    if (m_canvasResizeHandle >= 0) {
        SetCursor(LoadCursorW(nullptr, handleCursor(m_canvasResizeHandle)));
        return true;
    }
    if (m_selResizeHandle >= 0) {
        SetCursor(LoadCursorW(nullptr, handleCursor(m_selResizeHandle)));
        return true;
    }
    if (m_textDraggingResize) {
        SetCursor(LoadCursorW(nullptr, IDC_SIZENWSE));
        return true;
    }

    POINT pt = {};
    GetCursorPos(&pt);
    ScreenToClient(m_hWnd, &pt);
    UiHitBox hit = m_renderer.HitTest(pt);

    if (hit.id == UiHitId::CanvasHandle || hit.id == UiHitId::SelHandle) {
        SetCursor(LoadCursorW(nullptr, handleCursor(hit.itemIndex)));
        return true;
    }
    if (hit.id == UiHitId::TextBoxMove) {
        SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
        return true;
    }
    if (hit.id == UiHitId::TextBoxResize) {
        SetCursor(LoadCursorW(nullptr, IDC_SIZENWSE));
        return true;
    }
    if (hit.id == UiHitId::PickerHexBox || hit.id == UiHitId::NewWBox || hit.id == UiHitId::NewHBox ||
        hit.id == UiHitId::ResizeWBox || hit.id == UiHitId::ResizeHBox) {
        SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
        return true;
    }
    if (hit.id == UiHitId::PickerCard || hit.id == UiHitId::NewCard || hit.id == UiHitId::ResizeCard ||
        hit.id == UiHitId::ExpCard || hit.id == UiHitId::PrtCard || hit.id == UiHitId::RecCard || hit.id == UiHitId::HelpCard) {
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        return true;
    }
    if (hit.id != UiHitId::None) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return true;
    }

    if (m_state.activeModal != ActiveModal::None) {
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        return true;
    }

    D2D1_RECT_F vp = m_renderer.GetViewportRect();
    if (pt.x >= vp.left && pt.x < vp.right && pt.y >= vp.top && pt.y < vp.bottom) {
        if (m_tools.activeTool == ToolType::Text) {
            SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
            return true;
        }
        if (m_tools.activeTool == ToolType::Select && m_tools.selection.active) {
            float cx = 0, cy = 0;
            m_renderer.ScreenToCanvas(pt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);
            int ix = static_cast<int>(std::floor(cx));
            int iy = static_cast<int>(std::floor(cy));
            if (ix >= m_tools.selection.x && ix < m_tools.selection.x + m_tools.selection.w &&
                iy >= m_tools.selection.y && iy < m_tools.selection.y + m_tools.selection.h) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return true;
            }
        }
        SetCursor(LoadCursorW(nullptr, IDC_CROSS));
        return true;
    }

    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    return true;
}

void AppWindow::ShowSelectionContextMenu(POINT clientPt) {
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;
    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_CUT,       L"Cu&t\tCtrl+X");
    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_COPY,      L"&Copy\tCtrl+C");
    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_PASTE,     L"&Paste\tCtrl+V");
    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_DELETE,    L"&Delete\tDel");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_IMG_CROP,       L"Cr&op to Selection");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_SEL_FLIPH,      L"Flip Selection &Horizontal");
    AppendMenuW(hMenu, MF_STRING, IDM_SEL_FLIPV,      L"Flip Selection &Vertical");
    AppendMenuW(hMenu, MF_STRING, IDM_SEL_ROT90,      L"Rotate Selection 90° CW");
    AppendMenuW(hMenu, MF_STRING, IDM_SEL_ROT270,     L"Rotate Selection 90° CCW");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_SELECTALL, L"Select &All\tCtrl+A");

    POINT screenPt = clientPt;
    ClientToScreen(m_hWnd, &screenPt);
    UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, screenPt.x, screenPt.y, 0, m_hWnd, nullptr);
    DestroyMenu(hMenu);
    if (cmd) HandleMenuCommand(cmd);
}

void AppWindow::ShowMenuPopup(UiHitId menuId, const D2D1_RECT_F& btnRect) {
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    if (menuId == UiHitId::MenuFile) {
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_NEW,      L"&New Canvas...\tCtrl+N");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_NEW_CLIP, L"New from Clip&board\tCtrl+Shift+V");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_OPEN,     L"&Open...\tCtrl+O");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_RECENT,   L"&Recent Files...\tCtrl+R");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_SAVE,     L"&Save\tCtrl+S");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_SAVEAS,   L"Save &As / Export...\tCtrl+Shift+S");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_PRINT,    L"&Print...\tCtrl+P");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_EXIT,     L"E&xit\tAlt+F4");
    } else if (menuId == UiHitId::MenuEdit) {
        AppendMenuW(hMenu, MF_STRING | (m_history.CanUndo() ? 0 : MF_GRAYED), IDM_EDIT_UNDO, L"&Undo\tCtrl+Z");
        AppendMenuW(hMenu, MF_STRING | (m_history.CanRedo() ? 0 : MF_GRAYED), IDM_EDIT_REDO, L"&Redo\tCtrl+Y");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_EDIT_CUT,       L"Cu&t\tCtrl+X");
        AppendMenuW(hMenu, MF_STRING, IDM_EDIT_COPY,      L"&Copy\tCtrl+C");
        AppendMenuW(hMenu, MF_STRING, IDM_EDIT_PASTE,     L"&Paste\tCtrl+V");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_EDIT_SELECTALL, L"Select &All\tCtrl+A");
        AppendMenuW(hMenu, MF_STRING | (m_tools.selection.active ? 0 : MF_GRAYED), IDM_EDIT_DELETE, L"&Delete Selection\tDel");
    } else if (menuId == UiHitId::MenuView) {
        AppendMenuW(hMenu, MF_STRING, IDM_VIEW_ZOOMIN,  L"Zoom &In\tCtrl++");
        AppendMenuW(hMenu, MF_STRING, IDM_VIEW_ZOOMOUT, L"Zoom &Out\tCtrl+-");
        AppendMenuW(hMenu, MF_STRING, IDM_VIEW_ZOOM100, L"&100% Actual Size");
        AppendMenuW(hMenu, MF_STRING, IDM_VIEW_ZOOMFIT, L"&Fit to Window");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | (m_state.showGrid ? MF_CHECKED : 0), IDM_VIEW_GRID, L"Pixel &Grid\tCtrl+G");
        AppendMenuW(hMenu, MF_STRING | (m_state.showRulers ? MF_CHECKED : 0), IDM_VIEW_RULERS, L"&Rulers\tCtrl+Shift+R");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | (m_state.themeMode == ThemeMode::System ? MF_CHECKED : 0), IDM_VIEW_THEME_AUTO, L"Theme: Follow System");
        AppendMenuW(hMenu, MF_STRING | (m_state.themeMode == ThemeMode::Light  ? MF_CHECKED : 0), IDM_VIEW_THEME_LIGHT, L"Theme: Light");
        AppendMenuW(hMenu, MF_STRING | (m_state.themeMode == ThemeMode::Dark   ? MF_CHECKED : 0), IDM_VIEW_THEME_DARK, L"Theme: Dark");
    } else if (menuId == UiHitId::MenuImage) {
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_RESIZE, L"&Resize Image / Canvas...\tCtrl+E");
        AppendMenuW(hMenu, MF_STRING | (m_tools.selection.active ? 0 : MF_GRAYED), IDM_IMG_CROP, L"&Crop to Selection");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_ROT90,  L"Rotate 90° Clockwise");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_ROT270, L"Rotate 90° Counter-Clockwise");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_ROT180, L"Rotate 180°");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_FLIPH,  L"Flip &Horizontal");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_FLIPV,  L"Flip &Vertical");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_INVERT, L"&Invert Colors");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_CLEAR_TRANS, L"Clear to &Transparent");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_CLEAR_WHITE, L"Clear to &White");
    } else if (menuId == UiHitId::MenuHelp) {
        AppendMenuW(hMenu, MF_STRING, IDM_HELP_SHORTCUTS,  L"&Keyboard Shortcuts\tF1");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_HELP_REGISTER,   L"Register Explorer 'Open with'");
        AppendMenuW(hMenu, MF_STRING, IDM_HELP_UNREGISTER, L"Remove Explorer Association");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_HELP_ABOUT,      L"&About LightPaint");
    }

    POINT screenPt = { static_cast<LONG>(btnRect.left), static_cast<LONG>(btnRect.bottom) };
    ClientToScreen(m_hWnd, &screenPt);
    UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, screenPt.x, screenPt.y, 0, m_hWnd, nullptr);
    DestroyMenu(hMenu);
    if (cmd) HandleMenuCommand(cmd);
}

void AppWindow::HandleMenuCommand(UINT cmdId) {
    D2D1_RECT_F vp = m_renderer.GetViewportRect();
    POINT vpCenter = { static_cast<LONG>((vp.left + vp.right) * 0.5f), static_cast<LONG>((vp.top + vp.bottom) * 0.5f) };

    switch (cmdId) {
        case IDM_FILE_NEW:      OpenNewModal(); break;
        case IDM_FILE_NEW_CLIP: NewFromClipboard(); break;
        case IDM_FILE_OPEN:     OpenFileDialog(); break;
        case IDM_FILE_RECENT: OpenRecentModal(); break;
        case IDM_FILE_SAVE:   SaveDocument(false); break;
        case IDM_FILE_SAVEAS: OpenExportModal(); break;
        case IDM_FILE_PRINT:  OpenPrintModal(); break;
        case IDM_FILE_EXIT:   PostMessageW(m_hWnd, WM_CLOSE, 0, 0); break;

        case IDM_EDIT_UNDO:      DoUndo(); break;
        case IDM_EDIT_REDO:      DoRedo(); break;
        case IDM_EDIT_CUT:       CopySelectionOrCanvas(true); break;
        case IDM_EDIT_COPY:      CopySelectionOrCanvas(false); break;
        case IDM_EDIT_PASTE:     PasteFromClipboard(); break;
        case IDM_EDIT_SELECTALL: SelectAll(); break;
        case IDM_EDIT_DELETE:    DeleteSelection(); break;

        case IDM_VIEW_ZOOMIN:  SetZoomCentered(m_state.zoom * 1.25f, vpCenter); break;
        case IDM_VIEW_ZOOMOUT: SetZoomCentered(m_state.zoom / 1.25f, vpCenter); break;
        case IDM_VIEW_ZOOM100: SetZoomCentered(1.0f, vpCenter); m_state.panX = 0; m_state.panY = 0; Invalidate(); break;
        case IDM_VIEW_ZOOMFIT: ResetViewFit(); break;
        case IDM_VIEW_GRID:
            m_state.showGrid = !m_state.showGrid;
            m_settings.showGrid = m_state.showGrid;
            m_settings.Save();
            Invalidate();
            break;
        case IDM_VIEW_RULERS: ToggleRulers(); break;
        case IDM_VIEW_THEME_AUTO:  m_state.themeMode = ThemeMode::System; m_settings.themeMode = ThemeMode::System; m_settings.Save(); ApplyTheme(); break;
        case IDM_VIEW_THEME_LIGHT: m_state.themeMode = ThemeMode::Light;  m_settings.themeMode = ThemeMode::Light;  m_settings.Save(); ApplyTheme(); break;
        case IDM_VIEW_THEME_DARK:  m_state.themeMode = ThemeMode::Dark;   m_settings.themeMode = ThemeMode::Dark;   m_settings.Save(); ApplyTheme(); break;

        case IDM_IMG_RESIZE:      OpenResizeModal(); break;
        case IDM_IMG_CROP:        CropToSelection(); break;
        case IDM_IMG_ROT90:       PushFullAndTransform([&]() { m_canvas.Rotate90CW(); }); ResetViewFit(); break;
        case IDM_IMG_ROT270:      PushFullAndTransform([&]() { m_canvas.Rotate90CCW(); }); ResetViewFit(); break;
        case IDM_IMG_ROT180:      PushFullAndTransform([&]() { m_canvas.Rotate180(); }); break;
        case IDM_IMG_FLIPH:       PushFullAndTransform([&]() { m_canvas.FlipHorizontal(); }); break;
        case IDM_IMG_FLIPV:       PushFullAndTransform([&]() { m_canvas.FlipVertical(); }); break;
        case IDM_IMG_INVERT:      PushFullAndTransform([&]() { m_canvas.InvertColors(); }); break;
        case IDM_IMG_CLEAR_TRANS: ClearCanvas(0x00000000u); break;
        case IDM_IMG_CLEAR_WHITE: ClearCanvas(0xFFFFFFFFu); break;

        case IDM_SEL_FLIPH:  FlipSelection(true); break;
        case IDM_SEL_FLIPV:  FlipSelection(false); break;
        case IDM_SEL_ROT90:  RotateSelection90(true); break;
        case IDM_SEL_ROT270: RotateSelection90(false); break;

        case IDM_HELP_SHORTCUTS: OpenHelpModal(); break;
        case IDM_HELP_REGISTER:
            RegisterShellAssociations();
            MessageBoxW(m_hWnd, L"Registered LightPaint in Explorer 'Open with'.", L"LightPaint", MB_OK | MB_ICONINFORMATION);
            break;
        case IDM_HELP_UNREGISTER:
            UnregisterShellAssociations();
            MessageBoxW(m_hWnd, L"Removed LightPaint Explorer associations.", L"LightPaint", MB_OK | MB_ICONINFORMATION);
            break;
        case IDM_HELP_ABOUT:
            MessageBoxW(m_hWnd,
                        L"LightPaint v1.1\n\nUltra-fast, portable, zero-dependency Windows Paint alternative.\n"
                        L"Built with C++20, Direct2D 1.1, DirectWrite, and WIC.\n\nMIT License",
                        L"About LightPaint", MB_OK | MB_ICONINFORMATION);
            break;
        default: break;
    }
}

void AppWindow::HandleUiClick(const UiHitBox& hit, bool rightButton) {
    D2D1_RECT_F vp = m_renderer.GetViewportRect();
    POINT vpCenter = { static_cast<LONG>((vp.left + vp.right) * 0.5f), static_cast<LONG>((vp.top + vp.bottom) * 0.5f) };

    switch (hit.id) {
        case UiHitId::MenuFile:
        case UiHitId::MenuEdit:
        case UiHitId::MenuView:
        case UiHitId::MenuImage:
        case UiHitId::MenuHelp:
            ShowMenuPopup(hit.id, hit.rect);
            break;
        case UiHitId::QuickNew:   OpenNewModal(); break;
        case UiHitId::QuickOpen:  OpenFileDialog(); break;
        case UiHitId::QuickSave:  SaveDocument(false); break;
        case UiHitId::QuickUndo:  DoUndo(); break;
        case UiHitId::QuickRedo:  DoRedo(); break;
        case UiHitId::QuickPrint: OpenPrintModal(); break;
        case UiHitId::QuickTheme: CycleThemeMode(); break;

        case UiHitId::ToolBtn:
            SelectTool(static_cast<ToolType>(hit.itemIndex));
            break;
        case UiHitId::CtxToggle1:
            if (m_tools.activeTool == ToolType::Pencil) {
                m_tools.pencilAntiAlias = !m_tools.pencilAntiAlias;
                m_settings.pencilAntiAlias = m_tools.pencilAntiAlias;
                m_settings.Save();
            } else if (m_tools.activeTool == ToolType::Eraser) m_tools.eraserRound = (hit.itemIndex == 0);
            else if (IsShapeTool(m_tools.activeTool)) m_tools.shapeStyle = static_cast<ShapeStyle>(hit.itemIndex);
            else if (m_tools.activeTool == ToolType::Select) {
                m_tools.transparentSelection = !m_tools.transparentSelection;
                if (m_tools.selection.active) {
                    m_tools.selection.useTransparentKey = m_tools.transparentSelection;
                    m_tools.selection.keyColor = m_tools.secondaryColor;
                    m_tools.selection.BumpRevision();
                }
            } else if (m_tools.activeTool == ToolType::Text) {
                m_tools.textEditor.bold = !m_tools.textEditor.bold;
                AutoGrowTextEditor();
            } else if (m_tools.activeTool == ToolType::Eyedropper) {
                m_tools.eyedropperAutoReturn = !m_tools.eyedropperAutoReturn;
                m_settings.eyedropperAutoReturn = m_tools.eyedropperAutoReturn;
                m_settings.Save();
            }
            Invalidate();
            break;
        case UiHitId::CtxToggle2:
            if (m_tools.activeTool == ToolType::Eraser)
                m_tools.eraserMode = (hit.itemIndex == 0) ? EraserMode::Transparent : EraserMode::SecondaryColor;
            else if (IsShapeTool(m_tools.activeTool)) m_tools.shapeAntiAlias = !m_tools.shapeAntiAlias;
            else if (m_tools.activeTool == ToolType::Text) m_tools.textEditor.italic = !m_tools.textEditor.italic;
            Invalidate();
            break;
        case UiHitId::CtxToggle3:
            if (m_tools.activeTool == ToolType::Text) m_tools.textEditor.underline = !m_tools.textEditor.underline;
            Invalidate();
            break;
        case UiHitId::CtxBtn1:
            if (m_tools.activeTool == ToolType::Select) CropToSelection();
            else if (m_tools.activeTool == ToolType::Text) CommitTextEditor();
            break;
        case UiHitId::CtxBtn2:
            if (m_tools.activeTool == ToolType::Select) DeleteSelection();
            break;
        case UiHitId::CtxSelectAll:
            SelectAll();
            break;
        case UiHitId::CtxZoomPreset:
            switch (hit.itemIndex) {
                case 0: ResetViewFit(); break;
                case 1: SetZoomCentered(0.5f, vpCenter); break;
                case 2: SetZoomCentered(1.0f, vpCenter); break;
                case 3: SetZoomCentered(2.0f, vpCenter); break;
                case 4: SetZoomCentered(4.0f, vpCenter); break;
                default: break;
            }
            break;
        case UiHitId::CtxFontCycle: {
            const auto& fams = ToolState::GetFontFamilies();
            HMENU hMenu = CreatePopupMenu();
            for (size_t i = 0; i < fams.size(); ++i) {
                UINT flags = MF_STRING | (fams[i] == m_tools.textEditor.fontFamily ? MF_CHECKED : 0);
                AppendMenuW(hMenu, flags, 2000 + static_cast<UINT_PTR>(i), fams[i].c_str());
            }
            POINT pt = { static_cast<LONG>(hit.rect.left), static_cast<LONG>(hit.rect.bottom) };
            ClientToScreen(m_hWnd, &pt);
            UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, pt.x, pt.y, 0, m_hWnd, nullptr);
            DestroyMenu(hMenu);
            if (cmd >= 2000 && (cmd - 2000) < fams.size()) {
                m_tools.textEditor.fontFamily = fams[cmd - 2000];
                AutoGrowTextEditor();
                Invalidate();
            }
            break;
        }
        case UiHitId::CtxSizeMinus:
            m_tools.textEditor.fontSize = std::max(8.0f, m_tools.textEditor.fontSize - 2.0f);
            AutoGrowTextEditor();
            Invalidate();
            break;
        case UiHitId::CtxSizePlus:
            m_tools.textEditor.fontSize = std::min(200.0f, m_tools.textEditor.fontSize + 2.0f);
            AutoGrowTextEditor();
            Invalidate();
            break;
        case UiHitId::ColorSlot1: m_tools.editingColorSlot = 0; Invalidate(); break;
        case UiHitId::ColorSlot2: m_tools.editingColorSlot = 1; Invalidate(); break;
        case UiHitId::ColorSwap:
            std::swap(m_tools.primaryColor, m_tools.secondaryColor);
            if (m_tools.textEditor.active) m_tools.textEditor.color = m_tools.primaryColor;
            if (m_tools.selection.active && m_tools.selection.useTransparentKey) {
                m_tools.selection.keyColor = m_tools.secondaryColor;
                m_tools.selection.BumpRevision();
            }
            Invalidate();
            break;
        case UiHitId::PaletteSwatch:
        case UiHitId::RecentColorSwatch: {
            uint32_t c = 0;
            bool valid = false;
            if (hit.id == UiHitId::PaletteSwatch) {
                const auto& pal = ToolState::GetDefaultPalette();
                if (hit.itemIndex >= 0 && hit.itemIndex < static_cast<int>(pal.size())) { c = pal[hit.itemIndex]; valid = true; }
            } else if (hit.itemIndex >= 0 && hit.itemIndex < static_cast<int>(m_tools.recentColors.size())) {
                c = m_tools.recentColors[hit.itemIndex]; valid = true;
            }
            if (valid) {
                if (rightButton) {
                    m_tools.secondaryColor = c;
                    if (m_tools.selection.active && m_tools.selection.useTransparentKey) {
                        m_tools.selection.keyColor = c;
                        m_tools.selection.BumpRevision();
                    }
                } else if (m_tools.editingColorSlot == 1) {
                    m_tools.secondaryColor = c;
                    if (m_tools.selection.active && m_tools.selection.useTransparentKey) {
                        m_tools.selection.keyColor = c;
                        m_tools.selection.BumpRevision();
                    }
                } else {
                    m_tools.primaryColor = c;
                    if (m_tools.textEditor.active) m_tools.textEditor.color = c;
                }
                Invalidate();
            }
            break;
        }
        case UiHitId::ColorEditBtn:   OpenColorPicker(); break;
        case UiHitId::QuickImgResize: OpenResizeModal(); break;
        case UiHitId::QuickImgCrop:   CropToSelection(); break;
        case UiHitId::QuickImgRotCW:  HandleMenuCommand(IDM_IMG_ROT90); break;
        case UiHitId::QuickImgFlipH:  HandleMenuCommand(IDM_IMG_FLIPH); break;
        case UiHitId::QuickImgFlipV:  HandleMenuCommand(IDM_IMG_FLIPV); break;
        case UiHitId::StatusGrid:
            m_state.showGrid = !m_state.showGrid;
            m_settings.showGrid = m_state.showGrid;
            m_settings.Save();
            Invalidate();
            break;
        case UiHitId::StatusRulers:  ToggleRulers(); break;
        case UiHitId::StatusZoomFit: ResetViewFit(); break;
        case UiHitId::StatusZoom100: m_state.panX = 0; m_state.panY = 0; m_state.zoom = 1.0f; Invalidate(); break;
        case UiHitId::StatusZoomOut: SetZoomCentered(m_state.zoom / 1.25f, vpCenter); break;
        case UiHitId::StatusZoomIn:  SetZoomCentered(m_state.zoom * 1.25f, vpCenter); break;
        default: break;
    }
}

void AppWindow::HandleModalClick(const UiHitBox& hit, POINT pt) {
    ActiveModal m = m_state.activeModal;
    if (hit.id == UiHitId::None) {
        CloseModal();
        return;
    }

    if (m == ActiveModal::ColorPicker) {
        if (hit.id == UiHitId::PickerClose) { CloseModal(); return; }
        if (hit.id == UiHitId::PickerSv)    { m_state.colorPicker.draggingPart = 1; SetCapture(m_hWnd); UpdateColorPickerFromPoint(pt, 1); }
        else if (hit.id == UiHitId::PickerHue)   { m_state.colorPicker.draggingPart = 2; SetCapture(m_hWnd); UpdateColorPickerFromPoint(pt, 2); }
        else if (hit.id == UiHitId::PickerAlpha) { m_state.colorPicker.draggingPart = 3; SetCapture(m_hWnd); UpdateColorPickerFromPoint(pt, 3); }
        else if (hit.id == UiHitId::PickerHexBox) {
            m_state.colorPicker.editingHex = true;
            m_state.colorPicker.hexBuffer = ColorConv::BgraToHex(ColorConv::HsvaToBgra(m_state.colorPicker.hsva), true);
            Invalidate();
        } else if (hit.id == UiHitId::PickerApply) {
            uint32_t col = ColorConv::HsvaToBgra(m_state.colorPicker.hsva);
            if (m_state.colorPicker.editingHex) ColorConv::HexToBgra(m_state.colorPicker.hexBuffer, col);
            m_tools.AddRecentColor(col);
            if (m_tools.editingColorSlot == 0) {
                m_tools.primaryColor = col;
                if (m_tools.textEditor.active) m_tools.textEditor.color = col;
            } else {
                m_tools.secondaryColor = col;
                if (m_tools.selection.active && m_tools.selection.useTransparentKey) {
                    m_tools.selection.keyColor = col;
                    m_tools.selection.BumpRevision();
                }
            }
            CloseModal();
        }
    } else if (m == ActiveModal::NewCanvas) {
        auto& nm = m_state.newModal;
        auto commitField = [&]() {
            if (nm.activeField == 1 && !nm.editBuffer.empty()) nm.width = std::clamp<uint32_t>(_wtoi(nm.editBuffer.c_str()), 1, 8192);
            if (nm.activeField == 2 && !nm.editBuffer.empty()) nm.height = std::clamp<uint32_t>(_wtoi(nm.editBuffer.c_str()), 1, 8192);
            nm.activeField = 0; nm.editBuffer.clear();
        };
        if (hit.id == UiHitId::NewClose) { CloseModal(); return; }
        if (hit.id == UiHitId::NewWBox) { commitField(); nm.activeField = 1; nm.editBuffer = std::to_wstring(nm.width); Invalidate(); }
        else if (hit.id == UiHitId::NewHBox) { commitField(); nm.activeField = 2; nm.editBuffer = std::to_wstring(nm.height); Invalidate(); }
        else if (hit.id == UiHitId::NewPreset) {
            commitField();
            static const uint32_t kP[4][2] = { {800,600}, {1280,720}, {1920,1080}, {512,512} };
            if (hit.itemIndex >= 0 && hit.itemIndex < 4) { nm.width = kP[hit.itemIndex][0]; nm.height = kP[hit.itemIndex][1]; }
            Invalidate();
        } else if (hit.id == UiHitId::NewBgWhite) { nm.transparentBg = false; Invalidate(); }
        else if (hit.id == UiHitId::NewBgTrans) { nm.transparentBg = true; Invalidate(); }
        else if (hit.id == UiHitId::NewCreate) {
            commitField();
            m_settings.defaultCanvasWidth = nm.width;
            m_settings.defaultCanvasHeight = nm.height;
            m_settings.defaultTransparentBg = nm.transparentBg;
            m_settings.Save();
            NewDocument(nm.width, nm.height, nm.transparentBg);
            CloseModal();
        }
    } else if (m == ActiveModal::Resize) {
        auto& rm = m_state.resizeModal;
        auto commitField = [&]() {
            if (rm.activeField != 0 && !rm.editBuffer.empty()) {
                int pv = _wtoi(rm.editBuffer.c_str());
                if (pv > 0) ApplyResizeFieldValue(rm, rm.activeField, static_cast<uint32_t>(pv));
            }
            rm.activeField = 0;
            rm.editBuffer.clear();
            rm.selectAll = false;
        };
        int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
        if (hit.id == UiHitId::ResizeClose) { CloseModal(); return; }
        if (hit.id == UiHitId::ResizeModeImage)  { rm.resizeImage = true; Invalidate(); }
        else if (hit.id == UiHitId::ResizeModeCanvas) { rm.resizeImage = false; Invalidate(); }
        else if (hit.id == UiHitId::ResizeUnitPx && rm.unitPercent) {
            commitField();
            rm.unitPercent = false;
            rm.width = std::clamp<uint32_t>(static_cast<uint32_t>(rm.origW * (rm.width / 100.0) + 0.5), 1u, 8192u);
            rm.height = std::clamp<uint32_t>(static_cast<uint32_t>(rm.origH * (rm.height / 100.0) + 0.5), 1u, 8192u);
            rm.activeField = 1;
            rm.editBuffer = std::to_wstring(rm.width);
            rm.selectAll = true;
            Invalidate();
        } else if (hit.id == UiHitId::ResizeUnitPct && !rm.unitPercent) {
            commitField();
            rm.unitPercent = true;
            rm.width = std::clamp<uint32_t>(static_cast<uint32_t>((rm.width * 100.0) / std::max<uint32_t>(1, rm.origW) + 0.5), 1u, 1000u);
            rm.height = std::clamp<uint32_t>(static_cast<uint32_t>((rm.height * 100.0) / std::max<uint32_t>(1, rm.origH) + 0.5), 1u, 1000u);
            rm.activeField = 1;
            rm.editBuffer = std::to_wstring(rm.width);
            rm.selectAll = true;
            Invalidate();
        } else if (hit.id == UiHitId::ResizeLock) {
            rm.lockAspect = !rm.lockAspect;
            if (rm.lockAspect) {
                ApplyResizeFieldValue(rm, 1, rm.width);
                if (rm.activeField == 2) rm.editBuffer = std::to_wstring(rm.height);
            }
            Invalidate();
        } else if (hit.id == UiHitId::ResizeWUp)   { StepResizeField(rm, 1,  step); Invalidate(); }
        else if (hit.id == UiHitId::ResizeWDown)   { StepResizeField(rm, 1, -step); Invalidate(); }
        else if (hit.id == UiHitId::ResizeHUp)     { StepResizeField(rm, 2,  step); Invalidate(); }
        else if (hit.id == UiHitId::ResizeHDown)   { StepResizeField(rm, 2, -step); Invalidate(); }
        else if (hit.id == UiHitId::ResizePreset) {
            static const uint32_t kPcts[5] = { 25, 50, 75, 150, 200 };
            if (hit.itemIndex >= 0 && hit.itemIndex < 5) {
                uint32_t pct = kPcts[hit.itemIndex];
                if (rm.unitPercent) {
                    rm.width = rm.height = pct;
                } else {
                    rm.width = std::clamp<uint32_t>(static_cast<uint32_t>(rm.origW * (pct / 100.0) + 0.5), 1u, 8192u);
                    rm.height = std::clamp<uint32_t>(static_cast<uint32_t>(rm.origH * (pct / 100.0) + 0.5), 1u, 8192u);
                }
                if (rm.activeField == 1) rm.editBuffer = std::to_wstring(rm.width);
                else if (rm.activeField == 2) rm.editBuffer = std::to_wstring(rm.height);
                rm.selectAll = true;
            }
            Invalidate();
        } else if (hit.id == UiHitId::ResizeAnchor) {
            rm.anchorMode = std::clamp(hit.itemIndex, 0, 2);
            Invalidate();
        } else if (hit.id == UiHitId::ResizeReset) {
            rm.width = rm.unitPercent ? 100u : rm.origW;
            rm.height = rm.unitPercent ? 100u : rm.origH;
            if (rm.activeField == 1) rm.editBuffer = std::to_wstring(rm.width);
            else if (rm.activeField == 2) rm.editBuffer = std::to_wstring(rm.height);
            rm.selectAll = true;
            Invalidate();
        } else if (hit.id == UiHitId::ResizeBicubic) { rm.bicubic = true; Invalidate(); }
        else if (hit.id == UiHitId::ResizeNearest) { rm.bicubic = false; Invalidate(); }
        else if (hit.id == UiHitId::ResizeFillTrans)  { rm.canvasFillMode = 0; Invalidate(); }
        else if (hit.id == UiHitId::ResizeFillWhite)  { rm.canvasFillMode = 1; Invalidate(); }
        else if (hit.id == UiHitId::ResizeFillColor2) { rm.canvasFillMode = 2; Invalidate(); }
        else if (hit.id == UiHitId::ResizeWBox) {
            commitField();
            rm.activeField = 1;
            rm.editBuffer = std::to_wstring(rm.width);
            rm.selectAll = true;
            Invalidate();
        } else if (hit.id == UiHitId::ResizeHBox) {
            commitField();
            rm.activeField = 2;
            rm.editBuffer = std::to_wstring(rm.height);
            rm.selectAll = true;
            Invalidate();
        } else if (hit.id == UiHitId::ResizeApply) {
            commitField();
            uint32_t nw = rm.unitPercent ? std::max<uint32_t>(1, static_cast<uint32_t>(rm.origW * (rm.width / 100.0) + 0.5)) : rm.width;
            uint32_t nh = rm.unitPercent ? std::max<uint32_t>(1, static_cast<uint32_t>(rm.origH * (rm.height / 100.0) + 0.5)) : rm.height;
            nw = std::clamp<uint32_t>(nw, 1, 8192);
            nh = std::clamp<uint32_t>(nh, 1, 8192);
            uint32_t fillCol = (rm.canvasFillMode == 0) ? 0x00000000u
                : (rm.canvasFillMode == 1 ? 0xFFFFFFFFu : m_tools.secondaryColor);
            int offX = 0, offY = 0;
            if (!rm.resizeImage) {
                int dx = static_cast<int>(nw) - static_cast<int>(rm.origW);
                int dy = static_cast<int>(nh) - static_cast<int>(rm.origH);
                if (rm.anchorMode == 1)      { offX = dx / 2; offY = dy / 2; }
                else if (rm.anchorMode == 2) { offX = dx;     offY = dy; }
            }
            PushFullAndTransform([&]() {
                if (rm.resizeImage) m_canvas.ResizeImage(nw, nh, rm.bicubic);
                else m_canvas.ResizeCanvasAnchored(nw, nh, offX, offY, fillCol);
            });
            CloseModal();
            ResetViewFit();
        }
    } else if (m == ActiveModal::Export) {
        auto& em = m_state.exportModal;
        if (hit.id == UiHitId::ExpClose) { CloseModal(); return; }
        if (hit.id == UiHitId::ExpFmtDrop) { em.dropdownOpen = !em.dropdownOpen; Invalidate(); }
        else if (hit.id == UiHitId::ExpFmtItem) {
            em.format = static_cast<ExportFormat>(hit.itemIndex);
            em.dropdownOpen = false;
            UpdateExportEstimate();
            Invalidate();
        } else if (hit.id == UiHitId::ExpQualMinus) { em.quality = std::max(1, em.quality - 5); UpdateExportEstimate(); Invalidate(); }
        else if (hit.id == UiHitId::ExpQualPlus)  { em.quality = std::min(100, em.quality + 5); UpdateExportEstimate(); Invalidate(); }
        else if (hit.id == UiHitId::ExpQualSlider){ em.draggingQuality = true; SetCapture(m_hWnd); UpdateExportQualitySlider(pt); }
        else if (hit.id == UiHitId::ExpMatteKeep) { em.matte = ExportMatte::KeepAlpha; UpdateExportEstimate(); Invalidate(); }
        else if (hit.id == UiHitId::ExpMatteWhite){ em.matte = ExportMatte::White; UpdateExportEstimate(); Invalidate(); }
        else if (hit.id == UiHitId::ExpMatteBlack){ em.matte = ExportMatte::Black; UpdateExportEstimate(); Invalidate(); }
        else if (hit.id == UiHitId::ExpSave)      { ExecuteExportSave(); }
        else if (em.dropdownOpen)                 { em.dropdownOpen = false; Invalidate(); }
    } else if (m == ActiveModal::Print) {
        auto& ps = m_state.printSettings;
        if (hit.id == UiHitId::PrtClose) { CloseModal(); return; }
        if (hit.id == UiHitId::PrtPrinterDrop) {
            ps.openDropdown = (ps.openDropdown == PrintDropdownState::Printer) ? PrintDropdownState::None : PrintDropdownState::Printer;
        } else if (hit.id == UiHitId::PrtPaperDrop) {
            ps.openDropdown = (ps.openDropdown == PrintDropdownState::PaperSize) ? PrintDropdownState::None : PrintDropdownState::PaperSize;
        } else if (hit.id == UiHitId::PrtDropItem) {
            if (ps.openDropdown == PrintDropdownState::Printer) ps.selectedPrinterIdx = hit.itemIndex;
            else if (ps.openDropdown == PrintDropdownState::PaperSize) ps.paperPresetIdx = hit.itemIndex;
            ps.openDropdown = PrintDropdownState::None;
        } else if (hit.id == UiHitId::PrtOrientPort)  { ps.orientation = PrintOrientation::Portrait; }
        else if (hit.id == UiHitId::PrtOrientLand)    { ps.orientation = PrintOrientation::Landscape; }
        else if (hit.id == UiHitId::PrtScaleFit)      { ps.scaleMode = PrintScaleMode::FitToPage; }
        else if (hit.id == UiHitId::PrtScaleFill)     { ps.scaleMode = PrintScaleMode::FillPage; }
        else if (hit.id == UiHitId::PrtScaleActual)   { ps.scaleMode = PrintScaleMode::ActualSize; }
        else if (hit.id == UiHitId::PrtMarginNorm)    { ps.marginMode = PrintMarginMode::Normal; }
        else if (hit.id == UiHitId::PrtMarginNarr)    { ps.marginMode = PrintMarginMode::Narrow; }
        else if (hit.id == UiHitId::PrtMarginNone)    { ps.marginMode = PrintMarginMode::Borderless; }
        else if (hit.id == UiHitId::PrtCopiesMinus)   { ps.copies = std::max(1, ps.copies - 1); }
        else if (hit.id == UiHitId::PrtCopiesPlus)    { ps.copies = std::min(99, ps.copies + 1); }
        else if (hit.id == UiHitId::PrtSysDlg) {
            if (PrintController::OpenSystemPrintDialog(m_hWnd, m_canvas, ps)) CloseModal();
        } else if (hit.id == UiHitId::PrtExecute) {
            if (PrintController::ExecuteDirectPrint(m_hWnd, m_canvas, ps)) CloseModal();
        } else {
            ps.openDropdown = PrintDropdownState::None;
        }
        Invalidate();
    } else if (m == ActiveModal::Recent) {
        if (hit.id == UiHitId::RecClose) { CloseModal(); return; }
        if (hit.id == UiHitId::RecItem && hit.itemIndex >= 0 && hit.itemIndex < static_cast<int>(m_state.recentFiles.size())) {
            std::wstring p = m_state.recentFiles[hit.itemIndex];
            CloseModal();
            if (ConfirmDiscardIfModified()) LoadFile(p);
        }
    } else if (m == ActiveModal::Help) {
        if (hit.id == UiHitId::HelpClose) CloseModal();
    }
}

void AppWindow::HandleModalChar(wchar_t ch) {
    if (m_state.activeModal == ActiveModal::ColorPicker && m_state.colorPicker.editingHex) {
        auto& buf = m_state.colorPicker.hexBuffer;
        if (ch == L'\b') { if (!buf.empty()) buf.pop_back(); }
        else if (ch == L'\r') {
            uint32_t col = 0;
            if (ColorConv::HexToBgra(buf, col)) m_state.colorPicker.hsva = ColorConv::BgraToHsva(col);
            m_state.colorPicker.editingHex = false;
        } else if (buf.size() < 9 && (ch == L'#' || iswxdigit(ch))) {
            buf.push_back(static_cast<wchar_t>(towupper(ch)));
        }
        Invalidate();
    } else if (m_state.activeModal == ActiveModal::NewCanvas && m_state.newModal.activeField != 0) {
        auto& buf = m_state.newModal.editBuffer;
        if (ch == L'\b') { if (!buf.empty()) buf.pop_back(); }
        else if (ch >= L'0' && ch <= L'9' && buf.size() < 5) buf.push_back(ch);
        Invalidate();
    } else if (m_state.activeModal == ActiveModal::Resize && m_state.resizeModal.activeField != 0) {
        auto& rm = m_state.resizeModal;
        auto& buf = rm.editBuffer;
        if (ch == L'\b') {
            if (rm.selectAll) { buf.clear(); rm.selectAll = false; }
            else if (!buf.empty()) buf.pop_back();
        } else if (ch >= L'0' && ch <= L'9') {
            if (rm.selectAll) { buf.clear(); rm.selectAll = false; }
            if (buf.size() < 5) buf.push_back(ch);
        }
        if (!buf.empty()) {
            int pv = _wtoi(buf.c_str());
            if (pv > 0) ApplyResizeFieldValue(rm, rm.activeField, static_cast<uint32_t>(pv));
        }
        Invalidate();
    }
}

void AppWindow::HandleModalKeyDown(WPARAM vk) {
    if (vk == VK_ESCAPE) { CloseModal(); return; }
    if (m_state.activeModal == ActiveModal::Resize) {
        auto& rm = m_state.resizeModal;
        int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
        if (vk == VK_UP) {
            StepResizeField(rm, rm.activeField == 2 ? 2 : 1, step);
            Invalidate();
            return;
        }
        if (vk == VK_DOWN) {
            StepResizeField(rm, rm.activeField == 2 ? 2 : 1, -step);
            Invalidate();
            return;
        }
        if (vk == 'A' && (GetKeyState(VK_CONTROL) & 0x8000) && rm.activeField != 0) {
            rm.selectAll = true;
            Invalidate();
            return;
        }
    }
    if (vk == VK_TAB) {
        if (m_state.activeModal == ActiveModal::NewCanvas) {
            UiHitId target = (m_state.newModal.activeField == 1) ? UiHitId::NewHBox : UiHitId::NewWBox;
            HandleModalClick(UiHitBox{ target, -1, {} }, POINT{});
            return;
        }
        if (m_state.activeModal == ActiveModal::Resize) {
            UiHitId target = (m_state.resizeModal.activeField == 1) ? UiHitId::ResizeHBox : UiHitId::ResizeWBox;
            HandleModalClick(UiHitBox{ target, -1, {} }, POINT{});
            return;
        }
    }
    if (vk == VK_RETURN) {
        if (m_state.activeModal == ActiveModal::NewCanvas) {
            HandleModalClick(UiHitBox{ UiHitId::NewCreate, -1, {} }, POINT{});
        } else if (m_state.activeModal == ActiveModal::Resize) {
            HandleModalClick(UiHitBox{ UiHitId::ResizeApply, -1, {} }, POINT{});
        } else if (m_state.activeModal == ActiveModal::ColorPicker && !m_state.colorPicker.editingHex) {
            HandleModalClick(UiHitBox{ UiHitId::PickerApply, -1, {} }, POINT{});
        }
    }
}

void AppWindow::HandleCanvasMouseDown(POINT pt, bool rightButton) {
    float cx = 0, cy = 0;
    m_renderer.ScreenToCanvas(pt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);
    int ix = static_cast<int>(std::floor(cx));
    int iy = static_cast<int>(std::floor(cy));

    if (m_tools.activeTool == ToolType::Zoom) {
        SetZoomCentered(rightButton ? (m_state.zoom / 1.5f) : (m_state.zoom * 1.5f), pt);
        return;
    }

    uint32_t col = rightButton ? m_tools.secondaryColor : m_tools.primaryColor;
    uint32_t altCol = rightButton ? m_tools.primaryColor : m_tools.secondaryColor;

    if (m_tools.activeTool == ToolType::Eyedropper) {
        if (ix >= 0 && iy >= 0 && ix < static_cast<int>(m_canvas.GetWidth()) && iy < static_cast<int>(m_canvas.GetHeight())) {
            uint32_t sampled = m_canvas.SamplePixel(ix, iy);
            m_tools.AddRecentColor(sampled);
            if (rightButton) m_tools.secondaryColor = sampled;
            else m_tools.primaryColor = sampled;
            if (m_tools.eyedropperAutoReturn) {
                m_tools.activeTool = m_tools.previousTool;
            }
            Invalidate();
        }
        return;
    }

    if (m_tools.activeTool == ToolType::Fill) {
        RECT dr = {};
        std::vector<uint32_t> before, after;
        if (m_canvas.FloodFill(ix, iy, col, m_tools.fillTolerance, dr, before, after)) {
            m_history.PushPatch(dr, std::move(before), std::move(after));
            MarkModified(true);
            Invalidate();
        }
        return;
    }

    bool shiftDown = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

    if (m_tools.activeTool == ToolType::Pencil) {
        m_isDrawing = true;
        m_drawRightButton = rightButton;
        m_canvas.BeginStroke(false);
        if (m_tools.pencilAntiAlias) {
            float diam = static_cast<float>(m_tools.pencilSize);
            if (shiftDown && m_tools.hasLastStrokeEnd) {
                m_canvas.DrawBrushSegment(m_tools.lastStrokeEndX, m_tools.lastStrokeEndY, cx, cy, col, diam, 1.0f, 1.0f);
            } else {
                m_canvas.DrawBrushSegment(cx, cy, cx, cy, col, diam, 1.0f, 1.0f);
            }
            m_lastDrawX = m_strokeMidX = m_strokeCtrlX = cx;
            m_lastDrawY = m_strokeMidY = m_strokeCtrlY = cy;
        } else {
            if (shiftDown && m_tools.hasLastStrokeEnd) {
                m_canvas.DrawPencilSegment(static_cast<int>(std::floor(m_tools.lastStrokeEndX)),
                                           static_cast<int>(std::floor(m_tools.lastStrokeEndY)),
                                           ix, iy, col, m_tools.pencilSize);
            } else {
                m_canvas.DrawPencilSegment(ix, iy, ix, iy, col, m_tools.pencilSize);
            }
            m_lastDrawX = m_strokeMidX = m_strokeCtrlX = static_cast<float>(ix) + 0.5f;
            m_lastDrawY = m_strokeMidY = m_strokeCtrlY = static_cast<float>(iy) + 0.5f;
        }
        m_strokeMoved = false;
        SetCapture(m_hWnd);
        Invalidate();
        return;
    }

    if (m_tools.activeTool == ToolType::Brush) {
        m_isDrawing = true;
        m_drawRightButton = rightButton;
        m_canvas.BeginStroke(false);
        if (shiftDown && m_tools.hasLastStrokeEnd) {
            m_canvas.DrawBrushSegment(m_tools.lastStrokeEndX, m_tools.lastStrokeEndY, cx, cy,
                                      col, m_tools.brushSize, m_tools.brushHardness, m_tools.brushOpacity);
        } else {
            m_canvas.DrawBrushSegment(cx, cy, cx, cy, col, m_tools.brushSize, m_tools.brushHardness, m_tools.brushOpacity);
        }
        m_lastDrawX = m_strokeMidX = m_strokeCtrlX = cx;
        m_lastDrawY = m_strokeMidY = m_strokeCtrlY = cy;
        m_strokeMoved = false;
        SetCapture(m_hWnd);
        Invalidate();
        return;
    }

    if (m_tools.activeTool == ToolType::Eraser) {
        m_isDrawing = true;
        m_drawRightButton = rightButton;
        bool toTrans = (m_tools.eraserMode == EraserMode::Transparent);
        m_canvas.BeginStroke(toTrans);
        if (shiftDown && m_tools.hasLastStrokeEnd) {
            m_canvas.DrawEraserSegment(m_tools.lastStrokeEndX, m_tools.lastStrokeEndY, cx, cy,
                                       m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
        } else {
            m_canvas.DrawEraserSegment(cx, cy, cx, cy, m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
        }
        m_lastDrawX = m_strokeMidX = m_strokeCtrlX = cx;
        m_lastDrawY = m_strokeMidY = m_strokeCtrlY = cy;
        m_strokeMoved = false;
        SetCapture(m_hWnd);
        Invalidate();
        return;
    }

    if (IsShapeTool(m_tools.activeTool)) {
        m_isDrawing = true;
        m_drawRightButton = rightButton;
        auto& p = m_tools.shapePreview;
        p.active = true;
        p.tool = m_tools.activeTool;
        p.x0 = p.x1 = cx;
        p.y0 = p.y1 = cy;
        p.strokeColor = col;
        p.fillColor = altCol;
        p.strokeWidth = m_tools.shapeStrokeWidth;
        p.style = m_tools.shapeStyle;
        p.antiAlias = m_tools.shapeAntiAlias;
        SetCapture(m_hWnd);
        Invalidate();
        return;
    }

    if (m_tools.activeTool == ToolType::Select) {
        auto& sel = m_tools.selection;
        if (sel.active && ix >= sel.x && ix < sel.x + sel.w && iy >= sel.y && iy < sel.y + sel.h) {
            if (rightButton) {
                ShowSelectionContextMenu(pt);
                return;
            }
            LiftFloatingSelectionIfNeeded();
            m_draggingSelMove = true;
            m_selDragStartX = ix;
            m_selDragStartY = iy;
            m_selOrigX = sel.x;
            m_selOrigY = sel.y;
            SetCapture(m_hWnd);
            return;
        }
        if (rightButton) return;
        CommitFloatingSelection();
        m_draggingSelCreate = true;
        m_selDragStartX = std::clamp(ix, 0, static_cast<int>(m_canvas.GetWidth()));
        m_selDragStartY = std::clamp(iy, 0, static_cast<int>(m_canvas.GetHeight()));
        sel.active = true;
        sel.lifted = false;
        sel.x = m_selDragStartX;
        sel.y = m_selDragStartY;
        sel.w = 0;
        sel.h = 0;
        SetCapture(m_hWnd);
        Invalidate();
        return;
    }

    if (m_tools.activeTool == ToolType::Text) {
        if (m_tools.textEditor.active) {
            const auto& ed = m_tools.textEditor;
            bool inside = (ix >= ed.x && ix <= ed.x + ed.w && iy >= ed.y && iy <= ed.y + ed.h);
            if (inside) return;
            CommitTextEditor();
        }
        m_textDraggingBox = true;
        m_textDragStartX = std::clamp(ix, 0, static_cast<int>(m_canvas.GetWidth()));
        m_textDragStartY = std::clamp(iy, 0, static_cast<int>(m_canvas.GetHeight()));
        auto& ed = m_tools.textEditor;
        ed.active = true;
        ed.x = m_textDragStartX;
        ed.y = m_textDragStartY;
        ed.w = 240;
        ed.h = 64;
        ed.text.clear();
        ed.caretPos = 0;
        ed.color = m_tools.primaryColor;
        SetCapture(m_hWnd);
        Invalidate();
    }
}

void AppWindow::HandleCanvasMouseMove(POINT pt) {
    float cx = 0, cy = 0;
    m_renderer.ScreenToCanvas(pt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);
    int ix = static_cast<int>(std::floor(cx));
    int iy = static_cast<int>(std::floor(cy));
    m_state.cursorCanvasX = ix;
    m_state.cursorCanvasY = iy;

    if (m_canvasResizeHandle >= 0) {
        int dx = ix - m_canvasResizeStartX;
        int dy = iy - m_canvasResizeStartY;
        int cw = static_cast<int>(m_canvas.GetWidth());
        int ch = static_cast<int>(m_canvas.GetHeight());
        RECT r = { 0, 0, cw, ch };
        int h = m_canvasResizeHandle;
        if (h == 0 || h == 6 || h == 7) r.left   = std::min<LONG>(cw - 1, dx);
        if (h == 2 || h == 3 || h == 4) r.right  = std::max<LONG>(r.left + 1, cw + dx);
        if (h == 0 || h == 1 || h == 2) r.top    = std::min<LONG>(ch - 1, dy);
        if (h == 4 || h == 5 || h == 6) r.bottom = std::max<LONG>(r.top + 1, ch + dy);
        m_state.resizePreviewRect = r;
        Invalidate();
        return;
    }

    if (m_textDraggingMove && m_tools.textEditor.active) {
        m_tools.textEditor.x = m_textOrigX + (ix - m_textDragStartX);
        m_tools.textEditor.y = m_textOrigY + (iy - m_textDragStartY);
        Invalidate();
        return;
    }

    if (m_textDraggingResize && m_tools.textEditor.active) {
        m_tools.textEditor.w = std::max(60, m_textOrigW + (ix - m_textDragStartX));
        m_tools.textEditor.h = std::max(36, m_textOrigH + (iy - m_textDragStartY));
        AutoGrowTextEditor();
        Invalidate();
        return;
    }

    if (m_selResizeHandle >= 0 && m_tools.selection.active) {
        int dx = ix - m_selDragStartX;
        int dy = iy - m_selDragStartY;
        RECT r = m_selOrigRect;
        int h = m_selResizeHandle;
        if (h == 0 || h == 6 || h == 7) r.left = std::min(r.right - 1, r.left + dx);
        if (h == 2 || h == 3 || h == 4) r.right = std::max(r.left + 1, r.right + dx);
        if (h == 0 || h == 1 || h == 2) r.top = std::min(r.bottom - 1, r.top + dy);
        if (h == 4 || h == 5 || h == 6) r.bottom = std::max(r.top + 1, r.bottom + dy);

        int origW = m_selOrigRect.right - m_selOrigRect.left;
        int origH = m_selOrigRect.bottom - m_selOrigRect.top;
        bool isCorner = (h == 0 || h == 2 || h == 4 || h == 6);
        if ((GetKeyState(VK_SHIFT) & 0x8000) && isCorner && origW > 0 && origH > 0) {
            float aspect = static_cast<float>(origW) / static_cast<float>(origH);
            int curW = std::max<int>(1, r.right - r.left);
            int curH = std::max<int>(1, r.bottom - r.top);
            if (static_cast<float>(curW) / static_cast<float>(origW) >= static_cast<float>(curH) / static_cast<float>(origH)) {
                curH = std::max<int>(1, static_cast<int>(std::lround(curW / aspect)));
            } else {
                curW = std::max<int>(1, static_cast<int>(std::lround(curH * aspect)));
            }
            if (h == 0 || h == 6) r.left = r.right - curW;
            else                  r.right = r.left + curW;
            if (h == 0 || h == 2) r.top = r.bottom - curH;
            else                  r.bottom = r.top + curH;
        }

        m_tools.selection.x = r.left;
        m_tools.selection.y = r.top;
        m_tools.selection.w = r.right - r.left;
        m_tools.selection.h = r.bottom - r.top;
        Invalidate();
        return;
    }

    if (m_draggingSelMove && m_tools.selection.active) {
        m_tools.selection.x = m_selOrigX + (ix - m_selDragStartX);
        m_tools.selection.y = m_selOrigY + (iy - m_selDragStartY);
        Invalidate();
        return;
    }

    if (m_draggingSelCreate) {
        int ex = std::clamp(ix, 0, static_cast<int>(m_canvas.GetWidth()));
        int ey = std::clamp(iy, 0, static_cast<int>(m_canvas.GetHeight()));
        m_tools.selection.x = std::min(m_selDragStartX, ex);
        m_tools.selection.y = std::min(m_selDragStartY, ey);
        m_tools.selection.w = std::abs(ex - m_selDragStartX);
        m_tools.selection.h = std::abs(ey - m_selDragStartY);
        Invalidate();
        return;
    }

    if (m_textDraggingBox) {
        int ex = std::clamp(ix, 0, static_cast<int>(m_canvas.GetWidth()));
        int ey = std::clamp(iy, 0, static_cast<int>(m_canvas.GetHeight()));
        if (std::abs(ex - m_textDragStartX) > 20 || std::abs(ey - m_textDragStartY) > 16) {
            m_tools.textEditor.x = std::min(m_textDragStartX, ex);
            m_tools.textEditor.y = std::min(m_textDragStartY, ey);
            m_tools.textEditor.w = std::max(80, std::abs(ex - m_textDragStartX));
            m_tools.textEditor.h = std::max(40, std::abs(ey - m_textDragStartY));
        }
        Invalidate();
        return;
    }

    if (m_isDrawing) {
        uint32_t col = m_drawRightButton ? m_tools.secondaryColor : m_tools.primaryColor;
        if (m_tools.activeTool == ToolType::Pencil) {
            if (m_tools.pencilAntiAlias) {
                float midX = (m_strokeCtrlX + cx) * 0.5f;
                float midY = (m_strokeCtrlY + cy) * 0.5f;
                m_canvas.DrawBrushCurve(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY, midX, midY,
                                        col, static_cast<float>(m_tools.pencilSize), 1.0f, 1.0f);
                m_strokeMidX = midX; m_strokeMidY = midY;
                m_strokeCtrlX = cx; m_strokeCtrlY = cy;
                m_lastDrawX = cx; m_lastDrawY = cy;
            } else {
                float curX = static_cast<float>(ix) + 0.5f;
                float curY = static_cast<float>(iy) + 0.5f;
                float midX = (m_strokeCtrlX + curX) * 0.5f;
                float midY = (m_strokeCtrlY + curY) * 0.5f;
                m_canvas.DrawPencilCurve(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY, midX, midY, col, m_tools.pencilSize);
                m_strokeMidX = midX; m_strokeMidY = midY;
                m_strokeCtrlX = curX; m_strokeCtrlY = curY;
                m_lastDrawX = curX; m_lastDrawY = curY;
            }
            m_strokeMoved = true;
        } else if (m_tools.activeTool == ToolType::Brush) {
            float midX = (m_strokeCtrlX + cx) * 0.5f;
            float midY = (m_strokeCtrlY + cy) * 0.5f;
            m_canvas.DrawBrushCurve(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY, midX, midY,
                                    col, m_tools.brushSize, m_tools.brushHardness, m_tools.brushOpacity);
            m_strokeMidX = midX; m_strokeMidY = midY;
            m_strokeCtrlX = cx; m_strokeCtrlY = cy;
            m_lastDrawX = cx; m_lastDrawY = cy;
            m_strokeMoved = true;
        } else if (m_tools.activeTool == ToolType::Eraser) {
            bool toTrans = (m_tools.eraserMode == EraserMode::Transparent);
            float midX = (m_strokeCtrlX + cx) * 0.5f;
            float midY = (m_strokeCtrlY + cy) * 0.5f;
            m_canvas.DrawEraserCurve(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY, midX, midY,
                                     m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
            m_strokeMidX = midX; m_strokeMidY = midY;
            m_strokeCtrlX = cx; m_strokeCtrlY = cy;
            m_lastDrawX = cx; m_lastDrawY = cy;
            m_strokeMoved = true;
        } else if (IsShapeTool(m_tools.activeTool) && m_tools.shapePreview.active) {
            float x1 = cx, y1 = cy;
            if (GetKeyState(VK_SHIFT) & 0x8000) {
                ConstrainShape(m_tools.shapePreview.tool, m_tools.shapePreview.x0, m_tools.shapePreview.y0, x1, y1);
            }
            m_tools.shapePreview.x1 = x1;
            m_tools.shapePreview.y1 = y1;
        }
        Invalidate();
    }
}

void AppWindow::HandleCanvasMouseUp(POINT /*pt*/) {
    if (m_canvasResizeHandle >= 0) {
        RECT pr = m_state.resizePreviewRect;
        int origW = static_cast<int>(m_canvas.GetWidth());
        int origH = static_cast<int>(m_canvas.GetHeight());
        uint32_t nw = std::clamp<uint32_t>(static_cast<uint32_t>(std::max(1L, pr.right - pr.left)), 1, 8192);
        uint32_t nh = std::clamp<uint32_t>(static_cast<uint32_t>(std::max(1L, pr.bottom - pr.top)), 1, 8192);
        int offX = -static_cast<int>(pr.left);
        int offY = -static_cast<int>(pr.top);
        m_canvasResizeHandle = -1;
        m_state.resizingCanvas = false;
        ReleaseCapture();
        if (nw != static_cast<uint32_t>(origW) || nh != static_cast<uint32_t>(origH) || offX != 0 || offY != 0) {
            bool hasTransCorner = (Pixel::A(m_canvas.GetPixel(0, 0)) < 255) ||
                                  (Pixel::A(m_canvas.GetPixel(origW - 1, 0)) < 255) ||
                                  (Pixel::A(m_canvas.GetPixel(0, origH - 1)) < 255) ||
                                  (Pixel::A(m_canvas.GetPixel(origW - 1, origH - 1)) < 255);
            uint32_t fillCol = hasTransCorner ? 0x00000000u : m_tools.secondaryColor;
            PushFullAndTransform([&]() { m_canvas.ResizeCanvasAnchored(nw, nh, offX, offY, fillCol); });
            // Keep existing pixels visually anchored in viewport
            m_state.panX += (static_cast<float>(pr.left + pr.right - origW) * 0.5f) * m_state.zoom;
            m_state.panY += (static_cast<float>(pr.top + pr.bottom - origH) * 0.5f) * m_state.zoom;
            ClampPan();
        }
        Invalidate();
        return;
    }

    if (m_textDraggingMove || m_textDraggingResize) {
        m_textDraggingMove = false;
        m_textDraggingResize = false;
        ReleaseCapture();
        Invalidate();
        return;
    }

    if (m_selResizeHandle >= 0) {
        auto& sel = m_tools.selection;
        if (sel.lifted && !sel.pixels.empty() && sel.w > 0 && sel.h > 0 &&
            (sel.w != (m_selOrigRect.right - m_selOrigRect.left) || sel.h != (m_selOrigRect.bottom - m_selOrigRect.top))) {
            Canvas tmp;
            tmp.SetPixels(static_cast<uint32_t>(m_selOrigRect.right - m_selOrigRect.left),
                          static_cast<uint32_t>(m_selOrigRect.bottom - m_selOrigRect.top), sel.pixels);
            tmp.ResizeImage(static_cast<uint32_t>(sel.w), static_cast<uint32_t>(sel.h), true);
            sel.pixels = std::move(tmp.GetPixelsMutable());
            sel.BumpRevision();
        }
        m_selResizeHandle = -1;
        ReleaseCapture();
        Invalidate();
        return;
    }

    if (m_draggingSelMove || m_draggingSelCreate) {
        m_draggingSelMove = false;
        m_draggingSelCreate = false;
        if (m_tools.selection.w <= 0 || m_tools.selection.h <= 0) m_tools.selection.Reset();
        ReleaseCapture();
        Invalidate();
        return;
    }

    if (m_textDraggingBox) {
        m_textDraggingBox = false;
        ReleaseCapture();
        Invalidate();
        return;
    }

    if (m_isDrawing) {
        m_isDrawing = false;
        ReleaseCapture();
        if (IsShapeTool(m_tools.activeTool) && m_tools.shapePreview.active) {
            RECT dr = {};
            std::vector<uint32_t> before, after;
            if (ImageIO::RasterizeShape(m_renderer.GetD2DFactory(), m_canvas, m_tools.shapePreview, dr, before, after)) {
                m_history.PushPatch(dr, std::move(before), std::move(after));
                MarkModified(true);
            }
            m_tools.shapePreview.active = false;
        } else if (m_canvas.IsStrokeActive()) {
            // Flush final curve tail from midpoint to exact release point
            if (m_strokeMoved) {
                uint32_t col = m_drawRightButton ? m_tools.secondaryColor : m_tools.primaryColor;
                if (m_tools.activeTool == ToolType::Pencil) {
                    if (m_tools.pencilAntiAlias) {
                        m_canvas.DrawBrushSegment(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY,
                                                  col, static_cast<float>(m_tools.pencilSize), 1.0f, 1.0f);
                    } else {
                        m_canvas.DrawPencilSegment(static_cast<int>(std::floor(m_strokeMidX)),
                                                   static_cast<int>(std::floor(m_strokeMidY)),
                                                   static_cast<int>(std::floor(m_strokeCtrlX)),
                                                   static_cast<int>(std::floor(m_strokeCtrlY)),
                                                   col, m_tools.pencilSize);
                    }
                } else if (m_tools.activeTool == ToolType::Brush) {
                    m_canvas.DrawBrushSegment(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY,
                                              col, m_tools.brushSize, m_tools.brushHardness, m_tools.brushOpacity);
                } else if (m_tools.activeTool == ToolType::Eraser) {
                    bool toTrans = (m_tools.eraserMode == EraserMode::Transparent);
                    m_canvas.DrawEraserSegment(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY,
                                               m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
                }
                m_strokeMoved = false;
            }
            m_tools.hasLastStrokeEnd = true;
            m_tools.lastStrokeEndX = m_lastDrawX;
            m_tools.lastStrokeEndY = m_lastDrawY;
            RECT dr = {};
            std::vector<uint32_t> before, after;
            if (m_canvas.EndStroke(dr, before, after)) {
                m_history.PushPatch(dr, std::move(before), std::move(after));
                MarkModified(true);
            }
        }
        Invalidate();
    }
}

LRESULT CALLBACK AppWindow::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    AppWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<AppWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hWnd = hWnd;
    } else {
        self = reinterpret_cast<AppWindow*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));
    }
    return self ? self->HandleMessage(msg, wParam, lParam) : DefWindowProcW(hWnd, msg, wParam, lParam);
}

LRESULT AppWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps = {};
            BeginPaint(m_hWnd, &ps);
            m_renderer.Render(m_canvas, m_tools, m_state);
            EndPaint(m_hWnd, &ps);
            return 0;
        }

        case WM_SIZE:
            if (wParam != SIZE_MINIMIZED) {
                m_renderer.Resize(LOWORD(lParam), HIWORD(lParam));
                ClampPan();
                Invalidate();
            }
            return 0;

        case WM_DPICHANGED: {
            m_renderer.UpdateDpi(static_cast<float>(HIWORD(wParam)));
            auto* prc = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(m_hWnd, nullptr, prc->left, prc->top, prc->right - prc->left, prc->bottom - prc->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            Invalidate();
            return 0;
        }

        case WM_SETTINGCHANGE:
            if (lParam && wcscmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0) {
                ApplyTheme();
            }
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT && HandleSetCursor()) {
                return TRUE;
            }
            break;

        case WM_MOUSELEAVE:
            m_trackingMouseLeave = false;
            m_state.mouseInViewport = false;
            m_state.mousePt = { -1000, -1000 };
            m_state.cursorCanvasX = -1;
            m_state.cursorCanvasY = -1;
            Invalidate();
            return 0;

        case WM_TIMER:
            if (wParam == kTimerCaret) {
                bool needBlink = m_tools.textEditor.active ||
                                 (m_state.activeModal == ActiveModal::ColorPicker && m_state.colorPicker.editingHex) ||
                                 (m_state.activeModal == ActiveModal::NewCanvas && m_state.newModal.activeField != 0) ||
                                 (m_state.activeModal == ActiveModal::Resize && m_state.resizeModal.activeField != 0);
                if (needBlink) {
                    m_state.caretVisible = !m_state.caretVisible;
                    Invalidate();
                }
            }
            return 0;

        case WM_DROPFILES: {
            HDROP hDrop = reinterpret_cast<HDROP>(wParam);
            wchar_t path[MAX_PATH * 2] = {};
            if (DragQueryFileW(hDrop, 0, path, ARRAYSIZE(path)) > 0) {
                if (ConfirmDiscardIfModified()) LoadFile(path);
            }
            DragFinish(hDrop);
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (!m_trackingMouseLeave) {
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, m_hWnd, 0 };
                TrackMouseEvent(&tme);
                m_trackingMouseLeave = true;
            }
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            m_state.mousePt = pt;
            D2D1_RECT_F vp = m_renderer.GetViewportRect();
            m_state.mouseInViewport = (pt.x >= vp.left && pt.x < vp.right && pt.y >= vp.top && pt.y < vp.bottom);

            if (m_state.colorPicker.draggingPart > 0) { UpdateColorPickerFromPoint(pt, m_state.colorPicker.draggingPart); return 0; }
            if (m_state.exportModal.draggingQuality)  { UpdateExportQualitySlider(pt); return 0; }
            if (m_draggingScrollAxis > 0)             { UpdateScrollFromPoint(pt, m_draggingScrollAxis); return 0; }
            if (m_draggingSliderIdx == 10)            { UpdateStatusZoomSlider(pt); return 0; }
            if (m_draggingSliderIdx >= 0)             { UpdateContextSlider(pt, m_draggingSliderIdx); return 0; }
            if (m_isPanning) {
                m_state.panX += static_cast<float>(pt.x - m_lastPanPt.x);
                m_state.panY += static_cast<float>(pt.y - m_lastPanPt.y);
                ClampPan();
                m_lastPanPt = pt;
                Invalidate();
                return 0;
            }
            HandleCanvasMouseMove(pt);
            Invalidate();
            return 0;
        }

        case WM_LBUTTONDBLCLK: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (m_state.activeModal == ActiveModal::None) {
                UiHitBox hit = m_renderer.HitTest(pt);
                if (hit.id == UiHitId::ColorSlot1) { m_tools.editingColorSlot = 0; OpenColorPicker(); return 0; }
                if (hit.id == UiHitId::ColorSlot2) { m_tools.editingColorSlot = 1; OpenColorPicker(); return 0; }
            }
            [[fallthrough]];
        }
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            bool right = (msg == WM_RBUTTONDOWN);
            m_state.mousePt = pt;

            if (m_spaceHeld && !right && m_state.activeModal == ActiveModal::None) {
                m_isPanning = true;
                m_lastPanPt = pt;
                SetCapture(m_hWnd);
                return 0;
            }

            UiHitBox hit = m_renderer.HitTest(pt);
            if (m_state.activeModal != ActiveModal::None) {
                if (!right) HandleModalClick(hit, pt);
                return 0;
            }

            if (hit.id == UiHitId::CtxSlider && !right) {
                m_draggingSliderIdx = hit.itemIndex;
                SetCapture(m_hWnd);
                UpdateContextSlider(pt, hit.itemIndex);
                return 0;
            }
            if (hit.id == UiHitId::StatusZoomSlider && !right) {
                m_draggingSliderIdx = 10;
                SetCapture(m_hWnd);
                UpdateStatusZoomSlider(pt);
                return 0;
            }
            if (hit.id == UiHitId::CanvasHandle && !right) {
                float cx = 0, cy = 0;
                m_renderer.ScreenToCanvas(pt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);
                m_canvasResizeHandle = hit.itemIndex;
                m_canvasResizeStartX = static_cast<int>(std::floor(cx));
                m_canvasResizeStartY = static_cast<int>(std::floor(cy));
                m_state.resizingCanvas = true;
                m_state.resizePreviewRect = m_canvas.FullRect();
                SetCapture(m_hWnd);
                return 0;
            }
            if (hit.id == UiHitId::ScrollH && !right) {
                const auto& sb = m_renderer.GetScrollH();
                if (sb.visible) {
                    m_draggingScrollAxis = 1;
                    bool inThumb = (pt.x >= sb.thumb.left && pt.x <= sb.thumb.right);
                    m_scrollDragThumbOffset = inThumb ? (pt.x - sb.thumb.left) : ((sb.thumb.right - sb.thumb.left) * 0.5f);
                    SetCapture(m_hWnd);
                    if (!inThumb) UpdateScrollFromPoint(pt, 1);
                }
                return 0;
            }
            if (hit.id == UiHitId::ScrollV && !right) {
                const auto& sb = m_renderer.GetScrollV();
                if (sb.visible) {
                    m_draggingScrollAxis = 2;
                    bool inThumb = (pt.y >= sb.thumb.top && pt.y <= sb.thumb.bottom);
                    m_scrollDragThumbOffset = inThumb ? (pt.y - sb.thumb.top) : ((sb.thumb.bottom - sb.thumb.top) * 0.5f);
                    SetCapture(m_hWnd);
                    if (!inThumb) UpdateScrollFromPoint(pt, 2);
                }
                return 0;
            }
            if (hit.id == UiHitId::TextBoxMove && !right && m_tools.textEditor.active) {
                float cx = 0, cy = 0;
                m_renderer.ScreenToCanvas(pt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);
                m_textDraggingMove = true;
                m_textDragStartX = static_cast<int>(std::floor(cx));
                m_textDragStartY = static_cast<int>(std::floor(cy));
                m_textOrigX = m_tools.textEditor.x;
                m_textOrigY = m_tools.textEditor.y;
                SetCapture(m_hWnd);
                return 0;
            }
            if (hit.id == UiHitId::TextBoxResize && !right && m_tools.textEditor.active) {
                float cx = 0, cy = 0;
                m_renderer.ScreenToCanvas(pt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);
                m_textDraggingResize = true;
                m_textDragStartX = static_cast<int>(std::floor(cx));
                m_textDragStartY = static_cast<int>(std::floor(cy));
                m_textOrigW = m_tools.textEditor.w;
                m_textOrigH = m_tools.textEditor.h;
                SetCapture(m_hWnd);
                return 0;
            }
            if (hit.id == UiHitId::SelHandle && !right && m_tools.selection.active) {
                // Only scale pixels if already lifted; otherwise adjust marquee cleanly without tearing a hole
                float cx = 0, cy = 0;
                m_renderer.ScreenToCanvas(pt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);
                m_selResizeHandle = hit.itemIndex;
                m_selDragStartX = static_cast<int>(std::floor(cx));
                m_selDragStartY = static_cast<int>(std::floor(cy));
                m_selOrigRect = m_tools.selection.GetRect();
                SetCapture(m_hWnd);
                return 0;
            }
            if (hit.id != UiHitId::None) {
                HandleUiClick(hit, right);
                return 0;
            }

            D2D1_RECT_F vp = m_renderer.GetViewportRect();
            if (pt.x >= vp.left && pt.x < vp.right && pt.y >= vp.top && pt.y < vp.bottom) {
                HandleCanvasMouseDown(pt, right);
            }
            return 0;
        }

        case WM_MBUTTONDOWN: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            m_isPanning = true;
            m_lastPanPt = pt;
            SetCapture(m_hWnd);
            return 0;
        }

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (m_state.colorPicker.draggingPart > 0) { m_state.colorPicker.draggingPart = 0; ReleaseCapture(); return 0; }
            if (m_state.exportModal.draggingQuality)  { m_state.exportModal.draggingQuality = false; ReleaseCapture(); return 0; }
            if (m_draggingScrollAxis > 0)             { m_draggingScrollAxis = 0; ReleaseCapture(); return 0; }
            if (m_draggingSliderIdx >= 0)             { m_draggingSliderIdx = -1; ReleaseCapture(); return 0; }
            if (m_isPanning)                          { m_isPanning = false; ReleaseCapture(); return 0; }
            HandleCanvasMouseUp(pt);
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(m_hWnd, &pt);
            if (m_state.activeModal != ActiveModal::None) {
                if (m_state.activeModal == ActiveModal::Resize) {
                    UiHitBox hit = m_renderer.HitTest(pt);
                    int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
                    int dir = (delta > 0) ? step : -step;
                    if (hit.id == UiHitId::ResizeWBox || hit.id == UiHitId::ResizeWUp || hit.id == UiHitId::ResizeWDown) {
                        StepResizeField(m_state.resizeModal, 1, dir);
                        Invalidate();
                    } else if (hit.id == UiHitId::ResizeHBox || hit.id == UiHitId::ResizeHUp || hit.id == UiHitId::ResizeHDown) {
                        StepResizeField(m_state.resizeModal, 2, dir);
                        Invalidate();
                    }
                }
                return 0;
            }
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                float factor = std::pow(1.18f, static_cast<float>(delta) / WHEEL_DELTA);
                SetZoomCentered(m_state.zoom * factor, pt);
            } else if (GetKeyState(VK_SHIFT) & 0x8000) {
                float step = (static_cast<float>(delta) / WHEEL_DELTA) * 64.0f * m_renderer.GetDpiScale();
                m_state.panX += step;
                ClampPan();
                Invalidate();
            } else {
                float step = (static_cast<float>(delta) / WHEEL_DELTA) * 64.0f * m_renderer.GetDpiScale();
                m_state.panY += step;
                ClampPan();
                Invalidate();
            }
            return 0;
        }

        case WM_MOUSEHWHEEL: {
            if (m_state.activeModal != ActiveModal::None) return 0;
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            float step = (static_cast<float>(delta) / WHEEL_DELTA) * 64.0f * m_renderer.GetDpiScale();
            m_state.panX -= step;
            ClampPan();
            Invalidate();
            return 0;
        }

        case WM_CHAR: {
            wchar_t ch = static_cast<wchar_t>(wParam);
            if (m_state.activeModal != ActiveModal::None) {
                HandleModalChar(ch);
                return 0;
            }
            if (m_tools.textEditor.active) {
                auto& ed = m_tools.textEditor;
                if (ch == L'\b') {
                    if (ed.caretPos > 0) { ed.text.erase(ed.caretPos - 1, 1); --ed.caretPos; }
                } else if (ch == L'\r') {
                    if (GetKeyState(VK_CONTROL) & 0x8000) { CommitTextEditor(); return 0; }
                    ed.text.insert(ed.caretPos, L"\n"); ++ed.caretPos;
                } else if (ch >= 32) {
                    ed.text.insert(ed.caretPos, 1, ch);
                    ++ed.caretPos;
                }
                AutoGrowTextEditor();
                Invalidate();
                return 0;
            }
            return 0;
        }

        case WM_KEYDOWN: {
            bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;

            if (m_state.activeModal != ActiveModal::None) {
                HandleModalKeyDown(wParam);
                return 0;
            }

            if (wParam == VK_SPACE && !m_tools.textEditor.active) {
                m_spaceHeld = true;
                return 0;
            }
            if (wParam == VK_F1) { OpenHelpModal(); return 0; }
            if (wParam == VK_ESCAPE) {
                if (m_tools.textEditor.active) m_tools.textEditor.Reset();
                else if (m_tools.selection.active) CancelFloatingSelection();
                Invalidate();
                return 0;
            }

            if (m_tools.textEditor.active) {
                auto& ed = m_tools.textEditor;
                if (wParam == VK_LEFT && ed.caretPos > 0) { --ed.caretPos; Invalidate(); return 0; }
                if (wParam == VK_RIGHT && ed.caretPos < ed.text.size()) { ++ed.caretPos; Invalidate(); return 0; }
                if (wParam == VK_HOME) {
                    size_t nl = ed.text.rfind(L'\n', ed.caretPos > 0 ? ed.caretPos - 1 : 0);
                    ed.caretPos = (ed.caretPos == 0 || nl == std::wstring::npos) ? 0 : (nl + 1);
                    Invalidate(); return 0;
                }
                if (wParam == VK_END) {
                    size_t nl = ed.text.find(L'\n', ed.caretPos);
                    ed.caretPos = (nl == std::wstring::npos) ? ed.text.size() : nl;
                    Invalidate(); return 0;
                }
                if (wParam == VK_UP) {
                    size_t curLineStart = (ed.caretPos == 0) ? 0 : ed.text.rfind(L'\n', ed.caretPos - 1);
                    if (curLineStart != std::wstring::npos && curLineStart > 0) {
                        size_t col = ed.caretPos - (curLineStart + 1);
                        size_t prevStart = ed.text.rfind(L'\n', curLineStart - 1);
                        prevStart = (prevStart == std::wstring::npos) ? 0 : (prevStart + 1);
                        ed.caretPos = std::min(curLineStart, prevStart + col);
                        Invalidate();
                    }
                    return 0;
                }
                if (wParam == VK_DOWN) {
                    size_t curLineStart = (ed.caretPos == 0) ? 0 : ed.text.rfind(L'\n', ed.caretPos - 1);
                    curLineStart = (curLineStart == std::wstring::npos) ? 0 : (curLineStart + 1);
                    size_t col = ed.caretPos - curLineStart;
                    size_t nextNl = ed.text.find(L'\n', ed.caretPos);
                    if (nextNl != std::wstring::npos) {
                        size_t nextStart = nextNl + 1;
                        size_t nextEnd = ed.text.find(L'\n', nextStart);
                        if (nextEnd == std::wstring::npos) nextEnd = ed.text.size();
                        ed.caretPos = std::min(nextEnd, nextStart + col);
                        Invalidate();
                    }
                    return 0;
                }
                if (wParam == VK_DELETE && ed.caretPos < ed.text.size()) {
                    ed.text.erase(ed.caretPos, 1);
                    AutoGrowTextEditor();
                    Invalidate();
                    return 0;
                }
                if (ctrl && wParam == 'C') { ImageIO::CopyTextToClipboard(m_hWnd, ed.text); return 0; }
                if (ctrl && wParam == 'X') { ImageIO::CopyTextToClipboard(m_hWnd, ed.text); ed.text.clear(); ed.caretPos = 0; Invalidate(); return 0; }
                if (ctrl && wParam == 'V') { PasteFromClipboard(); AutoGrowTextEditor(); return 0; }
                if (ctrl && wParam == 'A') { ed.caretPos = ed.text.size(); Invalidate(); return 0; }
                return 0;
            }

            if (ctrl) {
                switch (wParam) {
                    case 'N': OpenNewModal(); return 0;
                    case 'O': OpenFileDialog(); return 0;
                    case 'S': SaveDocument(shift); return 0;
                    case 'P': OpenPrintModal(); return 0;
                    case 'R': if (shift) ToggleRulers(); else OpenRecentModal(); return 0;
                    case 'Z': if (shift) DoRedo(); else DoUndo(); return 0;
                    case 'Y': DoRedo(); return 0;
                    case 'C': CopySelectionOrCanvas(false); return 0;
                    case 'X': CopySelectionOrCanvas(true); return 0;
                    case 'V': if (shift) NewFromClipboard(); else PasteFromClipboard(); return 0;
                    case 'A': SelectAll(); return 0;
                    case 'E': OpenResizeModal(); return 0;
                    case 'G': HandleMenuCommand(IDM_VIEW_GRID); return 0;
                    case VK_OEM_PLUS: case VK_ADD: HandleMenuCommand(IDM_VIEW_ZOOMIN); return 0;
                    case VK_OEM_MINUS: case VK_SUBTRACT: HandleMenuCommand(IDM_VIEW_ZOOMOUT); return 0;
                    case '0': ResetViewFit(); return 0;
                    case '1': HandleMenuCommand(IDM_VIEW_ZOOM100); return 0;
                    default: break;
                }
                return 0;
            }

            // Selection keyboard controls (Enter commits, Delete clears, Arrows nudge 1px / 10px)
            if (m_tools.selection.active && !alt) {
                int step = shift ? 10 : 1;
                if (wParam == VK_RETURN) { CommitFloatingSelection(); return 0; }
                if (wParam == VK_DELETE) { DeleteSelection(); return 0; }
                if (wParam == VK_LEFT)   { NudgeSelection(-step, 0); return 0; }
                if (wParam == VK_RIGHT)  { NudgeSelection( step, 0); return 0; }
                if (wParam == VK_UP)     { NudgeSelection(0, -step); return 0; }
                if (wParam == VK_DOWN)   { NudgeSelection(0,  step); return 0; }
            }

            // Single-key power-user shortcuts & [ / ] live tool sizing
            if (!alt) {
                int sizeStep = shift ? 5 : 1;
                if (m_tools.activeTool == ToolType::Brush || m_tools.activeTool == ToolType::Eraser) {
                    sizeStep = shift ? 8 : 2;
                }
                switch (wParam) {
                    case VK_OEM_4: AdjustActiveToolSize(-sizeStep); return 0; // '['
                    case VK_OEM_6: AdjustActiveToolSize( sizeStep); return 0; // ']'
                    case 'P': SelectTool(ToolType::Pencil); return 0;
                    case 'B': SelectTool(ToolType::Brush); return 0;
                    case 'E': SelectTool(ToolType::Eraser); return 0;
                    case 'G': SelectTool(ToolType::Fill); return 0;
                    case 'I': SelectTool(ToolType::Eyedropper); return 0;
                    case 'S': case 'M': SelectTool(ToolType::Select); return 0;
                    case 'T': SelectTool(ToolType::Text); return 0;
                    case 'L': SelectTool(ToolType::Line); return 0;
                    case 'U': SelectTool(ToolType::Rect); return 0;
                    case 'R': SelectTool(ToolType::RoundedRect); return 0;
                    case 'O': SelectTool(ToolType::Ellipse); return 0;
                    case 'Y': SelectTool(ToolType::Triangle); return 0;
                    case 'A': SelectTool(ToolType::Arrow); return 0;
                    case 'Z': SelectTool(ToolType::Zoom); return 0;
                    case 'X':
                        std::swap(m_tools.primaryColor, m_tools.secondaryColor);
                        if (m_tools.selection.active && m_tools.selection.useTransparentKey) {
                            m_tools.selection.keyColor = m_tools.secondaryColor;
                            m_tools.selection.BumpRevision();
                        }
                        Invalidate();
                        return 0;
                    default: break;
                }
            }
            return 0;
        }

        case WM_KEYUP:
            if (wParam == VK_SPACE) m_spaceHeld = false;
            return 0;

        case WM_CLOSE:
            if (!ConfirmDiscardIfModified()) return 0;
            {
                WINDOWPLACEMENT wp = { sizeof(wp) };
                if (GetWindowPlacement(m_hWnd, &wp)) {
                    m_settings.maximized = (wp.showCmd == SW_SHOWMAXIMIZED);
                    m_settings.windowX = wp.rcNormalPosition.left;
                    m_settings.windowY = wp.rcNormalPosition.top;
                    m_settings.windowW = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
                    m_settings.windowH = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
                    m_settings.Save();
                }
            }
            DestroyWindow(m_hWnd);
            return 0;

        case WM_DESTROY:
            KillTimer(m_hWnd, kTimerCaret);
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(m_hWnd, msg, wParam, lParam);
}
