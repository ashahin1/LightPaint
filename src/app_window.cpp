#include "app_window.hpp"
#include "../resources/resource_ids.hpp"

namespace {
    constexpr UINT_PTR kTimerCaret = 1;
    constexpr UINT_PTR kTimerSpinRepeat = 2;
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
        IDM_FILE_NEW_TAB,
        IDM_FILE_NEW_CLIP,
        IDM_FILE_CAPTURE,
        IDM_FILE_OPEN,
        IDM_FILE_INSERT,
        IDM_FILE_RECENT,
        IDM_FILE_SAVE,
        IDM_FILE_SAVEAS,
        IDM_FILE_CLOSE_TAB,
        IDM_FILE_WALLPAPER,
        IDM_FILE_PRINT,
        IDM_FILE_EXIT,

        IDM_EDIT_UNDO = 1101,
        IDM_EDIT_REDO,
        IDM_EDIT_CUT,
        IDM_EDIT_COPY,
        IDM_EDIT_PASTE,
        IDM_EDIT_SELECTALL,
        IDM_EDIT_DELETE,
        IDM_EDIT_OPTIONS,

        IDM_VIEW_ZOOMIN = 1201,
        IDM_VIEW_ZOOMOUT,
        IDM_VIEW_ZOOM100,
        IDM_VIEW_ZOOMFIT,
        IDM_VIEW_GRID,
        IDM_VIEW_RULERS,
        IDM_VIEW_FULLSCREEN,
        IDM_VIEW_THEME_AUTO,
        IDM_VIEW_THEME_LIGHT,
        IDM_VIEW_THEME_DARK,

        IDM_IMG_RESIZE = 1301,
        IDM_IMG_CROP,
        IDM_IMG_TRIM,
        IDM_IMG_ROT90,
        IDM_IMG_ROT270,
        IDM_IMG_ROT180,
        IDM_IMG_FLIPH,
        IDM_IMG_FLIPV,
        IDM_IMG_BC,
        IDM_IMG_GRAYSCALE,
        IDM_IMG_INVERT,
        IDM_IMG_PIXELATE,
        IDM_IMG_BLUR,
        IDM_IMG_CLEAR_TRANS,
        IDM_IMG_CLEAR_WHITE,

        IDM_SEL_FLIPH = 1351,
        IDM_SEL_FLIPV,
        IDM_SEL_ROT90,
        IDM_SEL_ROT270,

        IDM_TAB_DUPLICATE = 1381,
        IDM_TAB_CLOSE,
        IDM_TAB_CLOSE_OTHERS,
        IDM_TAB_CLOSE_RIGHT,
        IDM_TAB_COPY_PATH,
        IDM_TAB_OPEN_FOLDER,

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

    void StepNewField(NewCanvasModalState& nm, int field, int delta) {
        if (nm.activeField == 1 && !nm.editBuffer.empty()) nm.width = std::clamp<uint32_t>(_wtoi(nm.editBuffer.c_str()), 1u, 8192u);
        if (nm.activeField == 2 && !nm.editBuffer.empty()) nm.height = std::clamp<uint32_t>(_wtoi(nm.editBuffer.c_str()), 1u, 8192u);
        int cur = (field == 1) ? static_cast<int>(nm.width) : static_cast<int>(nm.height);
        uint32_t next = static_cast<uint32_t>(std::clamp(cur + delta, 1, 8192));
        if (field == 1) nm.width = next;
        else nm.height = next;
        nm.activeField = field;
        nm.editBuffer = std::to_wstring(next);
        nm.selectAll = false;
    }

    uint8_t GetPickerChannel(uint32_t bgra, int field) {
        if (field == 1) return Pixel::R(bgra);
        if (field == 2) return Pixel::G(bgra);
        if (field == 3) return Pixel::B(bgra);
        return Pixel::A(bgra);
    }

    uint32_t SetPickerChannel(uint32_t bgra, int field, uint8_t v) {
        uint8_t r = Pixel::R(bgra), g = Pixel::G(bgra), b = Pixel::B(bgra), a = Pixel::A(bgra);
        if (field == 1) r = v;
        else if (field == 2) g = v;
        else if (field == 3) b = v;
        else if (field == 4) a = v;
        return Pixel::MakeBgra(r, g, b, a);
    }

    void CommitPickerInputs(ColorPickerState& cp) {
        if (cp.editingHex) {
            uint32_t col = 0;
            if (ColorConv::HexToBgra(cp.hexBuffer, col)) cp.hsva = ColorConv::BgraToHsva(col);
            cp.editingHex = false;
        } else if (cp.activeRgbaField >= 1 && cp.activeRgbaField <= 4 && !cp.rgbaBuffer.empty()) {
            uint32_t cur = ColorConv::HsvaToBgra(cp.hsva);
            uint8_t v = static_cast<uint8_t>(std::clamp(_wtoi(cp.rgbaBuffer.c_str()), 0, 255));
            cur = SetPickerChannel(cur, cp.activeRgbaField, v);
            cp.hsva = ColorConv::BgraToHsva(cur);
        }
        cp.activeRgbaField = 0;
        cp.rgbaBuffer.clear();
        cp.selectAll = false;
        cp.hexBuffer = ColorConv::BgraToHex(ColorConv::HsvaToBgra(cp.hsva), true);
    }

    void StepPickerChannel(ColorPickerState& cp, int field, int delta) {
        if (cp.editingHex || (cp.activeRgbaField != 0 && cp.activeRgbaField != field)) {
            CommitPickerInputs(cp);
        } else if (cp.activeRgbaField == field && !cp.rgbaBuffer.empty()) {
            uint32_t cur = ColorConv::HsvaToBgra(cp.hsva);
            uint8_t v = static_cast<uint8_t>(std::clamp(_wtoi(cp.rgbaBuffer.c_str()), 0, 255));
            cp.hsva = ColorConv::BgraToHsva(SetPickerChannel(cur, field, v));
        }
        uint32_t cur = ColorConv::HsvaToBgra(cp.hsva);
        int next = std::clamp(static_cast<int>(GetPickerChannel(cur, field)) + delta, 0, 255);
        cur = SetPickerChannel(cur, field, static_cast<uint8_t>(next));
        cp.hsva = ColorConv::BgraToHsva(cur);
        cp.editingHex = false;
        cp.activeRgbaField = field;
        cp.rgbaBuffer = std::to_wstring(next);
        cp.selectAll = false;
        cp.hexBuffer = ColorConv::BgraToHex(cur, true);
    }

    void TranslateShape(ShapePreview& p, const ShapePreview& src, float dx, float dy) {
        p.x0 = src.x0 + dx; p.y0 = src.y0 + dy;
        p.x1 = src.x1 + dx; p.y1 = src.y1 + dy;
        p.cx1 = src.cx1 + dx; p.cy1 = src.cy1 + dy;
        p.cx2 = src.cx2 + dx; p.cy2 = src.cy2 + dy;
        p.polyPoints = src.polyPoints;
        for (auto& v : p.polyPoints) { v.x += dx; v.y += dy; }
    }

    bool IsRepeatableHit(UiHitId id) {
        switch (id) {
            case UiHitId::ResizeWUp: case UiHitId::ResizeWDown:
            case UiHitId::ResizeHUp: case UiHitId::ResizeHDown:
            case UiHitId::NewWUp:    case UiHitId::NewWDown:
            case UiHitId::NewHUp:    case UiHitId::NewHDown:
            case UiHitId::CtxSizeMinus:  case UiHitId::CtxSizePlus:
            case UiHitId::ExpQualMinus:  case UiHitId::ExpQualPlus:
            case UiHitId::PrtCopiesMinus: case UiHitId::PrtCopiesPlus:
            case UiHitId::BcBriMinus:    case UiHitId::BcBriPlus:
            case UiHitId::BcConMinus:    case UiHitId::BcConPlus:
                return true;
            default:
                return false;
        }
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
    m_tools.recentColors = m_settings.recentColors;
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
    m_cursors.Initialize(m_renderer.GetD2DFactory(), m_renderer.GetDpiScale());
    m_renderer.SetRulersVisible(m_state.showRulers);

    // Apply loaded tool & history defaults
    m_tools.eraserMode = (m_settings.defaultEraserMode == 0) ? EraserMode::Transparent : EraserMode::SecondaryColor;
    m_tools.fillTolerance = std::clamp(m_settings.defaultFillTolerance, 0, 100);
    ApplyUndoLimitToAllTabs();

    // Compute standalone binary footprint label once for About diagnostics
    {
        wchar_t exePath[MAX_PATH * 2] = {};
        DWORD len = GetModuleFileNameW(nullptr, exePath, ARRAYSIZE(exePath));
        WIN32_FILE_ATTRIBUTE_DATA fad = {};
        if (len > 0 && len < ARRAYSIZE(exePath) && GetFileAttributesExW(exePath, GetFileExInfoStandard, &fad)) {
            ULONGLONG bytes = (static_cast<ULONGLONG>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
            wchar_t szBuf[64] = {};
            wsprintfW(szBuf, L"~%u KB Standalone", static_cast<unsigned>((bytes + 512) / 1024));
            m_state.binarySizeLabel = szBuf;
        }
    }
    SyncOptionsRenderState();

    ApplyTheme();

    // Seed the initial tab
    CreateNewTab(m_settings.defaultCanvasWidth, m_settings.defaultCanvasHeight, m_settings.defaultTransparentBg, true);

    if (!initialFile.empty() && PathUtils::FileExists(initialFile)) {
        LoadFile(initialFile);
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
    std::wstring name = m_currentPath.empty() ? m_activeUntitledName : PathUtils::GetFileName(m_currentPath);
    std::wstring title = name + (m_state.isModified ? L"*" : L"") + L" - LightPaint";
    SetWindowTextW(m_hWnd, title.c_str());
}

void AppWindow::SyncActiveTabMetadata() {
    CanvasTab* tab = m_tabs.GetActive();
    if (!tab) return;
    tab->filePath = m_currentPath;
    tab->untitledName = m_activeUntitledName;
    tab->canSaveDirectly = m_canSaveDirectly;
    tab->saveFormat = m_currentSaveFormat;
    tab->sourceFormatIsWebp = m_state.sourceFormatIsWebp;
    tab->isModified = m_state.isModified;
    tab->untouchedBlank = m_activeUntouchedBlank;
    tab->zoom = m_state.zoom;
    tab->panX = m_state.panX;
    tab->panY = m_state.panY;
    tab->viewInitialized = true;
}

void AppWindow::SyncActiveTabToStorage() {
    CanvasTab* tab = m_tabs.GetActive();
    if (!tab) return;
    SyncActiveTabMetadata();
    std::swap(tab->canvas, m_canvas);
    std::swap(tab->history, m_history);
}

void AppWindow::LoadActiveTabFromStorage() {
    CanvasTab* tab = m_tabs.GetActive();
    if (!tab) return;
    std::swap(m_canvas, tab->canvas);
    std::swap(m_history, tab->history);
    m_currentPath = tab->filePath;
    m_activeUntitledName = tab->untitledName;
    m_canSaveDirectly = tab->canSaveDirectly;
    m_currentSaveFormat = tab->saveFormat;
    m_state.sourceFormatIsWebp = tab->sourceFormatIsWebp;
    m_state.isModified = tab->isModified;
    m_activeUntouchedBlank = tab->untouchedBlank;
    m_state.canUndo = m_history.CanUndo();
    m_state.canRedo = m_history.CanRedo();
    m_renderer.SetTabBarVisible(m_settings.alwaysShowTabBar || m_tabs.ShouldShowTabBar());
    m_renderer.InvalidateCanvasBitmap();
    if (!tab->viewInitialized) {
        ResetViewFit();
        tab->viewInitialized = true;
        tab->zoom = m_state.zoom;
        tab->panX = m_state.panX;
        tab->panY = m_state.panY;
    } else {
        m_state.zoom = tab->zoom;
        m_state.panX = tab->panX;
        m_state.panY = tab->panY;
        ClampPan();
    }
    SyncTabRenderList();
    UpdateTitle();
    Invalidate();
}

void AppWindow::SyncTabRenderList() {
    m_state.tabs.clear();
    m_state.tabs.reserve(m_tabs.Count());
    int act = m_tabs.ActiveIndex();
    m_state.activeTabIdx = act;
    for (int i = 0; i < static_cast<int>(m_tabs.Count()); ++i) {
        const CanvasTab* t = m_tabs.GetTab(i);
        if (!t) continue;
        TabRenderItem item;
        if (i == act) {
            item.fullPath = m_currentPath;
            item.title = m_currentPath.empty() ? m_activeUntitledName : PathUtils::GetFileName(m_currentPath);
            item.isModified = m_state.isModified;
            item.isActive = true;
        } else {
            item.fullPath = t->filePath;
            item.title = t->GetDisplayTitle();
            item.isModified = t->isModified;
            item.isActive = false;
        }
        m_state.tabs.push_back(std::move(item));
    }
    m_renderer.SetTabBarVisible(m_settings.alwaysShowTabBar || m_tabs.ShouldShowTabBar());
}

void AppWindow::CreateNewTab(uint32_t w, uint32_t h, bool transparentBg, bool markUntouched) {
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();
    if (m_tabs.GetActive()) {
        SyncActiveTabToStorage();
    }

    auto tab = std::make_unique<CanvasTab>();
    tab->history.SetMaxBytes(static_cast<size_t>(std::clamp(m_settings.undoLimitMb, 32, 512)) * 1024ull * 1024ull);
    tab->untitledName = m_tabs.NextUntitledName();
    tab->canvas.Create(w, h, transparentBg ? 0x00000000u : 0xFFFFFFFFu);
    tab->untouchedBlank = markUntouched;
    tab->viewInitialized = false;
    int idx = m_tabs.AddTab(std::move(tab));
    m_tabs.SetActiveIndex(idx);
    m_tools.selection.Reset();
    m_tools.lassoPath.clear();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.Reset();
    m_tools.hasLastStrokeEnd = false;
    LoadActiveTabFromStorage();
}

void AppWindow::SwitchToTab(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_tabs.Count())) return;
    if (idx == m_tabs.ActiveIndex()) return;
    m_state.fontDropdownOpen = false;
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();
    m_tools.hasLastStrokeEnd = false;
    SyncActiveTabToStorage();
    m_tabs.SetActiveIndex(idx);
    LoadActiveTabFromStorage();
}

bool AppWindow::CloseTab(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_tabs.Count())) return false;
    if (idx != m_tabs.ActiveIndex()) {
        CanvasTab* target = m_tabs.GetTab(idx);
        if (target && target->isModified) {
            SwitchToTab(idx);
            if (!ConfirmDiscardIfModified()) return false;
        }
    } else {
        if (!ConfirmDiscardIfModified()) return false;
    }

    if (m_tabs.Count() <= 1) {
        NewDocument(m_settings.defaultCanvasWidth, m_settings.defaultCanvasHeight, m_settings.defaultTransparentBg, true);
        return true;
    }

    if (idx == m_tabs.ActiveIndex()) {
        m_tools.selection.Reset();
        m_tools.lassoPath.clear();
        m_tools.textEditor.Reset();
        m_tools.shapePreview.Reset();
        m_tools.hasLastStrokeEnd = false;
        SyncActiveTabToStorage();
        m_tabs.RemoveTab(idx);
        LoadActiveTabFromStorage();
    } else {
        m_tabs.RemoveTab(idx);
        SyncTabRenderList();
        Invalidate();
    }
    return true;
}

void AppWindow::CloseOtherTabs(int keepIdx) {
    if (keepIdx < 0 || keepIdx >= static_cast<int>(m_tabs.Count())) return;
    SwitchToTab(keepIdx);
    for (int i = static_cast<int>(m_tabs.Count()) - 1; i >= 0; --i) {
        if (i == m_tabs.ActiveIndex()) continue;
        if (!CloseTab(i)) break;
    }
}

void AppWindow::CloseTabsToRight(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_tabs.Count())) return;
    for (int i = static_cast<int>(m_tabs.Count()) - 1; i > idx; --i) {
        if (!CloseTab(i)) break;
    }
}

void AppWindow::DuplicateTab(int idx) {
    if (idx < 0 || idx >= static_cast<int>(m_tabs.Count())) return;
    if (idx != m_tabs.ActiveIndex()) SwitchToTab(idx);
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();

    std::vector<uint32_t> pixCopy = m_canvas.GetPixels();
    uint32_t cw = m_canvas.GetWidth();
    uint32_t ch = m_canvas.GetHeight();
    std::wstring baseTitle = m_currentPath.empty() ? m_activeUntitledName : PathUtils::GetStem(m_currentPath);

    SyncActiveTabToStorage();
    auto dup = std::make_unique<CanvasTab>();
    dup->canvas.SetPixels(cw, ch, pixCopy);
    dup->history.MarkUnsaved();
    dup->untitledName = baseTitle + L" (Copy)";
    dup->isModified = true;
    dup->untouchedBlank = false;
    dup->zoom = m_state.zoom;
    dup->panX = m_state.panX;
    dup->panY = m_state.panY;
    dup->viewInitialized = true;
    int newIdx = m_tabs.AddTab(std::move(dup));
    m_tabs.SetActiveIndex(newIdx);
    m_tools.selection.Reset();
    m_tools.lassoPath.clear();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.Reset();
    m_tools.hasLastStrokeEnd = false;
    LoadActiveTabFromStorage();
}

void AppWindow::ShowTabContextMenu(int tabIdx, POINT clientPt) {
    if (tabIdx < 0 || tabIdx >= static_cast<int>(m_tabs.Count())) return;
    const CanvasTab* t = m_tabs.GetTab(tabIdx);
    bool hasPath = (tabIdx == m_tabs.ActiveIndex()) ? !m_currentPath.empty() : (t && !t->filePath.empty());
    bool hasOthers = m_tabs.Count() > 1;
    bool hasRight = tabIdx < static_cast<int>(m_tabs.Count()) - 1;

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;
    AppendMenuW(hMenu, MF_STRING, IDM_TAB_DUPLICATE, L"&Duplicate Tab");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_TAB_CLOSE, L"&Close Tab\tCtrl+W");
    AppendMenuW(hMenu, MF_STRING | (hasOthers ? 0 : MF_GRAYED), IDM_TAB_CLOSE_OTHERS, L"Close &Other Tabs");
    AppendMenuW(hMenu, MF_STRING | (hasRight ? 0 : MF_GRAYED), IDM_TAB_CLOSE_RIGHT, L"Close Tabs to the &Right");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (hasPath ? 0 : MF_GRAYED), IDM_TAB_COPY_PATH, L"Copy File &Path");
    AppendMenuW(hMenu, MF_STRING | (hasPath ? 0 : MF_GRAYED), IDM_TAB_OPEN_FOLDER, L"Open Containing &Folder");

    POINT screenPt = clientPt;
    ClientToScreen(m_hWnd, &screenPt);
    UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, screenPt.x, screenPt.y, 0, m_hWnd, nullptr);
    DestroyMenu(hMenu);

    if (cmd == IDM_TAB_DUPLICATE)         DuplicateTab(tabIdx);
    else if (cmd == IDM_TAB_CLOSE)        CloseTab(tabIdx);
    else if (cmd == IDM_TAB_CLOSE_OTHERS) CloseOtherTabs(tabIdx);
    else if (cmd == IDM_TAB_CLOSE_RIGHT)  CloseTabsToRight(tabIdx);
    else if (cmd == IDM_TAB_COPY_PATH || cmd == IDM_TAB_OPEN_FOLDER) {
        std::wstring p = (tabIdx == m_tabs.ActiveIndex()) ? m_currentPath : (t ? t->filePath : L"");
        if (!p.empty()) {
            if (cmd == IDM_TAB_COPY_PATH) {
                ImageIO::CopyTextToClipboard(m_hWnd, p);
            } else {
                std::wstring arg = L"/select,\"" + p + L"\"";
                ShellExecuteW(m_hWnd, L"open", L"explorer.exe", arg.c_str(), nullptr, SW_SHOWNORMAL);
            }
        }
    }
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
    if (mod) m_activeUntouchedBlank = false;
    m_state.canUndo = m_history.CanUndo();
    m_state.canRedo = m_history.CanRedo();
    SyncActiveTabMetadata();
    SyncTabRenderList();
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
    CommitPendingShape();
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

void AppWindow::SaveRecentColors() {
    m_settings.recentColors = m_tools.recentColors;
    m_settings.Save();
}

void AppWindow::NewDocument(uint32_t w, uint32_t h, bool transparentBg, bool markUntouched) {
    uint32_t fill = transparentBg ? 0x00000000u : 0xFFFFFFFFu;
    m_canvas.Create(w, h, fill);
    m_history.Clear();
    m_tools.selection.Reset();
    m_tools.lassoPath.clear();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.Reset();
    m_tools.hasLastStrokeEnd = false;
    m_currentPath.clear();
    m_activeUntitledName = m_tabs.NextUntitledName();
    m_canSaveDirectly = false;
    m_activeUntouchedBlank = markUntouched;
    m_state.sourceFormatIsWebp = false;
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
    if (!m_activeUntouchedBlank) {
        CreateNewTab(pw, ph, true, false);
    }
    m_canvas.SetPixels(pw, ph, pix);
    m_history.Clear();
    m_history.MarkUnsaved();
    m_tools.selection.Reset();
    m_tools.lassoPath.clear();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.Reset();
    m_tools.hasLastStrokeEnd = false;
    m_currentPath.clear();
    m_canSaveDirectly = false;
    m_activeUntouchedBlank = false;
    m_state.sourceFormatIsWebp = false;
    m_currentSaveFormat = ExportFormat::Png;
    m_renderer.InvalidateCanvasBitmap();
    ResetViewFit();
    MarkModified(true);
}

void AppWindow::CaptureScreen() {
    bool wasVisible = IsWindowVisible(m_hWnd) != FALSE;
    if (wasVisible) {
        ShowWindow(m_hWnd, SW_HIDE);
        DwmFlush();
        Sleep(180);
    }

    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = std::max(1, GetSystemMetrics(SM_CXVIRTUALSCREEN));
    int vh = std::max(1, GetSystemMetrics(SM_CYVIRTUALSCREEN));

    HDC hScreen = GetDC(nullptr);
    HDC hMem = CreateCompatibleDC(hScreen);
    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = vw;
    bmi.bmiHeader.biHeight = -vh; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hScreen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    std::vector<uint32_t> pix;
    if (hBmp && bits) {
        HGDIOBJ old = SelectObject(hMem, hBmp);
        if (BitBlt(hMem, 0, 0, vw, vh, hScreen, vx, vy, SRCCOPY | CAPTUREBLT)) {
            pix.resize(static_cast<size_t>(vw) * static_cast<size_t>(vh));
            const uint32_t* src = static_cast<const uint32_t*>(bits);
            for (size_t i = 0; i < pix.size(); ++i) {
                pix[i] = src[i] | 0xFF000000u;
            }
            ok = true;
        }
        SelectObject(hMem, old);
    }
    if (hBmp) DeleteObject(hBmp);
    if (hMem) DeleteDC(hMem);
    if (hScreen) ReleaseDC(nullptr, hScreen);

    if (wasVisible) {
        ShowWindow(m_hWnd, SW_SHOW);
        SetForegroundWindow(m_hWnd);
    }

    if (!ok) {
        MessageBoxW(m_hWnd, L"Failed to capture the desktop screen.", L"LightPaint", MB_OK | MB_ICONERROR);
        return;
    }

    if (!m_activeUntouchedBlank) {
        CreateNewTab(static_cast<uint32_t>(vw), static_cast<uint32_t>(vh), false, false);
    }
    m_canvas.SetPixels(static_cast<uint32_t>(vw), static_cast<uint32_t>(vh), pix);
    m_history.Clear();
    m_history.MarkUnsaved();
    m_tools.selection.Reset();
    m_tools.lassoPath.clear();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.Reset();
    m_tools.hasLastStrokeEnd = false;
    m_currentPath.clear();
    m_canSaveDirectly = false;
    m_activeUntouchedBlank = false;
    m_state.sourceFormatIsWebp = false;
    m_currentSaveFormat = ExportFormat::Png;
    m_renderer.InvalidateCanvasBitmap();
    ResetViewFit();
    MarkModified(true);
}

void AppWindow::OpenFileDialog() {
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

void AppWindow::InsertImageDialog() {
    wchar_t fileBuf[MAX_PATH * 2] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = m_hWnd;
    ofn.lpstrTitle = L"Insert Image onto Canvas";
    ofn.lpstrFilter =
        L"All Supported Images\0*.png;*.jpg;*.jpeg;*.jpe;*.jfif;*.bmp;*.dib;*.gif;*.tif;*.tiff;*.ico;*.webp;*.jxr\0"
        L"PNG (*.png)\0*.png\0JPEG (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0WebP (*.webp)\0*.webp\0"
        L"BMP (*.bmp)\0*.bmp\0GIF (*.gif)\0*.gif\0TIFF (*.tif;*.tiff)\0*.tif;*.tiff\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = ARRAYSIZE(fileBuf);
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) {
        InsertImageFromFile(fileBuf);
    }
}

bool AppWindow::InsertImageFromFile(const std::wstring& path) {
    LoadedImage img;
    if (!ImageIO::LoadFromFile(path, img)) {
        MessageBoxW(m_hWnd, (L"Could not insert image:\n" + path).c_str(), L"LightPaint", MB_OK | MB_ICONERROR);
        return false;
    }
    PlaceFloatingImage(img.width, img.height, std::move(img.straightBgra));
    return true;
}

bool AppWindow::LoadFile(const std::wstring& path) {
    int existing = m_tabs.FindTabByPath(path);
    if (existing >= 0) {
        SwitchToTab(existing);
        return true;
    }

    LoadedImage img;
    if (!ImageIO::LoadFromFile(path, img)) {
        MessageBoxW(m_hWnd, (L"Could not open image:\n" + path + L"\n\nMake sure the file is a valid image format (for WebP, Windows' WebP Image Extension is required).").c_str(),
                    L"LightPaint", MB_OK | MB_ICONERROR);
        return false;
    }

    if (!m_activeUntouchedBlank) {
        CreateNewTab(img.width, img.height, true, false);
    }

    m_canvas.SetPixels(img.width, img.height, img.straightBgra);
    m_history.Clear();
    m_tools.selection.Reset();
    m_tools.lassoPath.clear();
    m_tools.textEditor.Reset();
    m_tools.shapePreview.Reset();
    m_tools.hasLastStrokeEnd = false;
    m_currentPath = path;
    m_canSaveDirectly = img.canSaveDirectly;
    m_activeUntouchedBlank = false;
    m_state.sourceFormatIsWebp = (img.formatName == L"WebP");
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
    CommitPendingShape();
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

void AppWindow::SetAsDesktopWallpaper() {
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();

    std::wstring dir = AppSettings::GetActiveSettingsDir();
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring wpPath = dir + L"\\wallpaper.png";

    std::vector<uint8_t> bytes;
    if (!ImageIO::EncodeToMemory(m_canvas.GetPixels(), m_canvas.GetWidth(), m_canvas.GetHeight(),
                                 ExportFormat::Png, 95, ExportMatte::White, bytes) ||
        !ImageIO::WriteBytesToFileAtomic(wpPath, bytes)) {
        MessageBoxW(m_hWnd, L"Failed to write temporary wallpaper image.", L"LightPaint", MB_OK | MB_ICONERROR);
        return;
    }

    if (!SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, const_cast<LPWSTR>(wpPath.c_str()),
                               SPIF_UPDATEINIFILE | SPIF_SENDWININICHANGE)) {
        MessageBoxW(m_hWnd, L"Windows could not update the desktop wallpaper.", L"LightPaint", MB_OK | MB_ICONERROR);
        return;
    }
    MessageBoxW(m_hWnd, L"Canvas has been set as your Windows desktop wallpaper.", L"LightPaint", MB_OK | MB_ICONINFORMATION);
}

void AppWindow::OpenExportModal() {
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();
    m_state.fontDropdownOpen = false;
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
    m_state.sourceFormatIsWebp = false;
    m_currentSaveFormat = em.format;
    m_settings.AddRecentFile(m_currentPath);
    m_settings.Save();
    m_state.recentFiles = m_settings.recentFiles;
    CloseModal();
    m_history.MarkSaved();
    MarkModified(false);
}

void AppWindow::CommitPendingShape() {
    auto& p = m_tools.shapePreview;
    if (!p.active) return;
    bool canCommit = true;
    if (p.tool == ToolType::Polygon) {
        p.buildingPolygon = false;
        canCommit = (p.polyPoints.size() >= 2);
    }
    if (canCommit) {
        RECT dr = {};
        std::vector<uint32_t> before, after;
        if (ImageIO::RasterizeShape(m_renderer.GetD2DFactory(), m_canvas, p, dr, before, after)) {
            m_history.PushPatch(dr, std::move(before), std::move(after));
            MarkModified(true);
        }
    }
    p.Reset();
    m_shapeDragHandle = -1;
    Invalidate();
}

void AppWindow::SyncPendingShapeStyle() {
    auto& p = m_tools.shapePreview;
    if (!p.active) return;
    p.strokeColor = m_drawRightButton ? m_tools.secondaryColor : m_tools.primaryColor;
    p.fillColor = m_drawRightButton ? m_tools.primaryColor : m_tools.secondaryColor;
    p.strokeWidth = m_tools.shapeStrokeWidth;
    p.style = m_tools.shapeStyle;
    p.antiAlias = m_tools.shapeAntiAlias;
}

void AppWindow::DoUndo() {
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();
    if (m_history.Undo(m_canvas)) {
        MarkModified(!m_history.IsAtSavedState());
        Invalidate();
    }
}

void AppWindow::DoRedo() {
    CommitTextEditor();
    CommitPendingShape();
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
    CommitPendingShape();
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

void AppWindow::PlaceFloatingImage(uint32_t pw, uint32_t ph, std::vector<uint32_t>&& pix) {
    if (pw == 0 || ph == 0 || pix.empty()) return;
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();

    // Expand canvas if inserted/pasted image exceeds canvas size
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

void AppWindow::PasteFromClipboard() {
    if (m_tools.textEditor.active) {
        std::wstring txt;
        if (ImageIO::PasteTextFromClipboard(m_hWnd, txt)) {
            m_tools.textEditor.text.insert(m_tools.textEditor.caretPos, txt);
            m_tools.textEditor.caretPos += txt.size();
            AutoGrowTextEditor();
            Invalidate();
        }
        return;
    }

    uint32_t pw = 0, ph = 0;
    std::vector<uint32_t> pix;
    if (!ImageIO::PastePixelsFromClipboard(m_hWnd, pw, ph, pix)) return;
    PlaceFloatingImage(pw, ph, std::move(pix));
}

void AppWindow::AutoGrowTextEditor() {
    auto& ed = m_tools.textEditor;
    if (!ed.active) return;
    int needed = m_renderer.MeasureTextHeight(ed);
    if (needed > ed.h) ed.h = needed;
}

void AppWindow::SelectTool(ToolType next) {
    m_state.fontDropdownOpen = false;
    if (m_tools.activeTool == ToolType::Text && next != ToolType::Text) CommitTextEditor();
    if (m_tools.activeTool == ToolType::Select && next != ToolType::Select) CommitFloatingSelection();
    if (m_tools.shapePreview.active && next != m_tools.activeTool) CommitPendingShape();
    if (next != ToolType::Eyedropper) m_tools.previousTool = next;
    m_tools.activeTool = next;
    RefreshCursorNow();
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
        SyncPendingShapeStyle();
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

void AppWindow::ToggleFullScreen() {
    m_state.fontDropdownOpen = false;
    m_state.fullScreen = !m_state.fullScreen;
    m_renderer.SetFullScreen(m_state.fullScreen);

    if (m_state.fullScreen) {
        m_prevPlacement.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(m_hWnd, &m_prevPlacement);
        m_prevStyle = GetWindowLongPtrW(m_hWnd, GWL_STYLE);
        m_prevExStyle = GetWindowLongPtrW(m_hWnd, GWL_EXSTYLE);

        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            SetWindowLongPtrW(m_hWnd, GWL_STYLE, m_prevStyle & ~WS_OVERLAPPEDWINDOW);
            SetWindowPos(m_hWnd, HWND_TOP,
                         mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        }
    } else {
        SetWindowLongPtrW(m_hWnd, GWL_STYLE, m_prevStyle);
        SetWindowLongPtrW(m_hWnd, GWL_EXSTYLE, m_prevExStyle);
        SetWindowPlacement(m_hWnd, &m_prevPlacement);
        SetWindowPos(m_hWnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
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
    CommitPendingShape();
    CommitFloatingSelection();
    uint32_t bw = m_canvas.GetWidth(), bh = m_canvas.GetHeight();
    std::vector<uint32_t> before = m_canvas.GetPixels();
    fn();
    std::vector<uint32_t> after = m_canvas.GetPixels();
    m_history.PushFull(bw, bh, std::move(before), m_canvas.GetWidth(), m_canvas.GetHeight(), std::move(after));
    MarkModified(true);
    Invalidate();
}

void AppWindow::ApplyFilterToSelectionOrCanvas(const std::function<void(std::vector<uint32_t>&, int, int)>& selFn,
                                               const std::function<void()>& canvasFn) {
    CommitTextEditor();
    CommitPendingShape();
    auto& sel = m_tools.selection;
    if (sel.active && sel.w > 0 && sel.h > 0) {
        LiftFloatingSelectionIfNeeded();
        selFn(sel.pixels, sel.w, sel.h);
        sel.BumpRevision();
        MarkModified(true);
        Invalidate();
    } else {
        PushFullAndTransform(canvasFn);
    }
}

void AppWindow::TrimTransparentBorders() {
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();
    uint32_t bw = m_canvas.GetWidth(), bh = m_canvas.GetHeight();
    std::vector<uint32_t> before = m_canvas.GetPixels();
    if (m_canvas.TrimTransparent()) {
        std::vector<uint32_t> after = m_canvas.GetPixels();
        m_history.PushFull(bw, bh, std::move(before), m_canvas.GetWidth(), m_canvas.GetHeight(), std::move(after));
        ResetViewFit();
        MarkModified(true);
    } else {
        MessageBoxW(m_hWnd, L"No transparent outer borders to trim.", L"LightPaint", MB_OK | MB_ICONINFORMATION);
    }
}

void AppWindow::ClearCanvas(uint32_t fillBgra) {
    PushFullAndTransform([&]() {
        m_canvas.ClearRegion(m_canvas.FullRect(), fillBgra);
    });
}

void AppWindow::OpenColorPicker() {
    m_state.fontDropdownOpen = false;
    uint32_t col = (m_tools.editingColorSlot == 0) ? m_tools.primaryColor : m_tools.secondaryColor;
    m_state.colorPicker.hsva = ColorConv::BgraToHsva(col);
    m_state.colorPicker.hexBuffer = ColorConv::BgraToHex(col, true);
    m_state.colorPicker.editingHex = false;
    m_state.colorPicker.activeRgbaField = 0;
    m_state.colorPicker.selectAll = false;
    m_state.colorPicker.rgbaBuffer.clear();
    m_state.activeModal = ActiveModal::ColorPicker;
    Invalidate();
}

void AppWindow::OpenNewModal() {
    m_state.fontDropdownOpen = false;
    m_state.newModal.width = m_settings.defaultCanvasWidth;
    m_state.newModal.height = m_settings.defaultCanvasHeight;
    m_state.newModal.transparentBg = m_settings.defaultTransparentBg;
    m_state.newModal.activeField = 1;
    m_state.newModal.editBuffer = std::to_wstring(m_state.newModal.width);
    m_state.newModal.selectAll = true;
    m_state.activeModal = ActiveModal::NewCanvas;
    Invalidate();
}

void AppWindow::OpenResizeModal() {
    m_state.fontDropdownOpen = false;
    CommitTextEditor();
    CommitPendingShape();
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
    m_state.fontDropdownOpen = false;
    CommitTextEditor();
    CommitPendingShape();
    CommitFloatingSelection();
    m_state.printSettings.RefreshPrinters();
    m_state.printSettings.openDropdown = PrintDropdownState::None;
    m_state.printSettings.printerScroll = 0;
    m_state.activeModal = ActiveModal::Print;
    Invalidate();
}

void AppWindow::OpenRecentModal() {
    m_state.fontDropdownOpen = false;
    m_state.recentFiles = m_settings.recentFiles;
    m_state.activeModal = ActiveModal::Recent;
    Invalidate();
}

void AppWindow::OpenAdjustBCModal() {
    m_state.fontDropdownOpen = false;
    CommitTextEditor();
    CommitPendingShape();
    m_state.bcBrightness = 0;
    m_state.bcContrast = 0;
    m_state.bcDraggingBri = false;
    m_state.bcDraggingCon = false;
    if (m_tools.selection.active && m_tools.selection.w > 0 && m_tools.selection.h > 0) {
        LiftFloatingSelectionIfNeeded();
        m_bcOnSelection = true;
        m_bcBackupPixels = m_tools.selection.pixels;
    } else {
        m_bcOnSelection = false;
        m_bcBackupPixels = m_canvas.GetPixels();
    }
    m_state.activeModal = ActiveModal::AdjustBC;
    Invalidate();
}

void AppWindow::OpenHelpModal() {
    m_state.fontDropdownOpen = false;
    m_state.activeModal = ActiveModal::Help;
    Invalidate();
}

void AppWindow::SyncOptionsRenderState() {
    m_state.alwaysShowTabBar = m_settings.alwaysShowTabBar;
    m_state.defaultCanvasW = m_settings.defaultCanvasWidth;
    m_state.defaultCanvasH = m_settings.defaultCanvasHeight;
    m_state.defaultTransparentBg = m_settings.defaultTransparentBg;
    m_state.undoLimitMb = m_settings.undoLimitMb;
    m_state.pencilAntiAlias = m_settings.pencilAntiAlias;
    m_state.eyedropperAutoReturn = m_settings.eyedropperAutoReturn;
    m_state.defaultEraserMode = m_settings.defaultEraserMode;
    m_state.defaultFillTolerance = m_settings.defaultFillTolerance;
    m_state.keepRecentHistory = m_settings.keepRecentHistory;
    m_state.recentFiles = m_settings.recentFiles;
    m_state.recentColorsCount = m_settings.recentColors.size();
    m_state.isPortableMode = AppSettings::IsPortableMode();
    m_state.settingsDir = AppSettings::GetActiveSettingsDir();
}

void AppWindow::ApplyUndoLimitToAllTabs() {
    size_t maxBytes = static_cast<size_t>(std::clamp(m_settings.undoLimitMb, 32, 512)) * 1024ull * 1024ull;
    m_history.SetMaxBytes(maxBytes);
    for (int i = 0; i < static_cast<int>(m_tabs.Count()); ++i) {
        if (i == m_tabs.ActiveIndex()) continue;
        if (CanvasTab* tab = m_tabs.GetTab(i)) {
            tab->history.SetMaxBytes(maxBytes);
        }
    }
}

void AppWindow::OpenOptionsModal() {
    m_state.fontDropdownOpen = false;
    m_state.shellFeedback.clear();
    SyncOptionsRenderState();
    m_state.activeModal = ActiveModal::Options;
    Invalidate();
}

void AppWindow::OpenAboutModal() {
    m_state.fontDropdownOpen = false;
    m_state.aboutCopiedTick = 0;
    SyncOptionsRenderState();
    m_state.activeModal = ActiveModal::About;
    Invalidate();
}

void AppWindow::CopyAboutDiagnostics() {
    float scale = m_renderer.GetDpiScale();
    int pct = static_cast<int>(std::round(scale * 100.0f));
    int dpi = static_cast<int>(std::round(scale * 96.0f));
    std::wstring text;
    text += L"LightPaint v1.3.0 (x64, C++20 Static /MT)\r\n";
    text += L"Rendering: Direct2D 1.1 / DirectWrite / D3D11\r\n";
    text += L"GPU Adapter: " + m_renderer.GetGpuAdapterName() + L"\r\n";
    text += L"Display Scaling: " + std::to_wstring(pct) + L"% (" + std::to_wstring(dpi) + L" DPI)\r\n";
    text += L"Binary Footprint: " + (m_state.binarySizeLabel.empty() ? L"Standalone" : m_state.binarySizeLabel) + L"\r\n";
    text += L"Storage Mode: " + std::wstring(AppSettings::IsPortableMode() ? L"Portable" : L"Local AppData") + L"\r\n";
    text += L"Settings Dir: " + AppSettings::GetActiveSettingsDir() + L"\r\n";
    text += L"Open Tabs: " + std::to_wstring(m_tabs.Count()) + L" | Undo Limit: " + std::to_wstring(m_settings.undoLimitMb) + L" MB/tab\r\n";
    if (ImageIO::CopyTextToClipboard(m_hWnd, text)) {
        m_state.aboutCopiedTick = GetTickCount64();
        Invalidate();
    }
}

void AppWindow::CloseModal() {
    if (m_heldSpinId != UiHitId::None) {
        KillTimer(m_hWnd, kTimerSpinRepeat);
        m_heldSpinId = UiHitId::None;
    }
    if (m_state.activeModal == ActiveModal::AdjustBC && !m_bcBackupPixels.empty()) {
        if (m_bcOnSelection && m_tools.selection.active) {
            m_tools.selection.pixels = std::move(m_bcBackupPixels);
            m_tools.selection.BumpRevision();
        } else {
            m_canvas.SetPixels(m_canvas.GetWidth(), m_canvas.GetHeight(), m_bcBackupPixels);
        }
        m_bcBackupPixels.clear();
    }
    m_state.activeModal = ActiveModal::None;
    m_state.colorPicker.draggingPart = 0;
    m_state.exportModal.draggingQuality = false;
    m_state.exportModal.dropdownOpen = false;
    m_state.bcDraggingBri = false;
    m_state.bcDraggingCon = false;
    m_state.printSettings.openDropdown = PrintDropdownState::None;
    m_state.shellFeedback.clear();
    m_state.aboutCopiedTick = 0;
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
    cp.activeRgbaField = 0;
    cp.rgbaBuffer.clear();
    cp.selectAll = false;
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
        SyncPendingShapeStyle();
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

void AppWindow::UpdateAdjustBCPreview() {
    if (m_bcBackupPixels.empty()) return;
    std::vector<uint32_t> tmp = m_bcBackupPixels;
    if (m_state.bcBrightness != 0 || m_state.bcContrast != 0) {
        Canvas::BrightnessContrastBuffer(tmp, m_state.bcBrightness, m_state.bcContrast);
    }
    if (m_bcOnSelection && m_tools.selection.active) {
        m_tools.selection.pixels = std::move(tmp);
        m_tools.selection.BumpRevision();
    } else {
        m_canvas.SetPixels(m_canvas.GetWidth(), m_canvas.GetHeight(), tmp);
    }
    Invalidate();
}

void AppWindow::UpdateAdjustBCSlider(POINT pt, bool isContrast) {
    D2D1_RECT_F r = m_renderer.GetHitRect(isContrast ? UiHitId::BcConSlider : UiHitId::BcBriSlider);
    if (r.right <= r.left) return;
    float t = std::clamp((pt.x - r.left) / (r.right - r.left), 0.0f, 1.0f);
    int v = std::clamp(static_cast<int>(std::lround(-100.0f + t * 200.0f)), -100, 100);
    if (isContrast) m_state.bcContrast = v;
    else m_state.bcBrightness = v;
    UpdateAdjustBCPreview();
}

bool AppWindow::TriggerRepeatableButton(UiHitId id) {
    int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
    switch (id) {
        case UiHitId::ResizeWUp:   StepResizeField(m_state.resizeModal, 1,  step); break;
        case UiHitId::ResizeWDown: StepResizeField(m_state.resizeModal, 1, -step); break;
        case UiHitId::ResizeHUp:   StepResizeField(m_state.resizeModal, 2,  step); break;
        case UiHitId::ResizeHDown: StepResizeField(m_state.resizeModal, 2, -step); break;
        case UiHitId::NewWUp:      StepNewField(m_state.newModal, 1,  step); break;
        case UiHitId::NewWDown:    StepNewField(m_state.newModal, 1, -step); break;
        case UiHitId::NewHUp:      StepNewField(m_state.newModal, 2,  step); break;
        case UiHitId::NewHDown:    StepNewField(m_state.newModal, 2, -step); break;
        case UiHitId::CtxSizeMinus:
            m_tools.textEditor.fontSize = std::max(8.0f, m_tools.textEditor.fontSize - 2.0f);
            AutoGrowTextEditor();
            break;
        case UiHitId::CtxSizePlus:
            m_tools.textEditor.fontSize = std::min(200.0f, m_tools.textEditor.fontSize + 2.0f);
            AutoGrowTextEditor();
            break;
        case UiHitId::ExpQualMinus:
            m_state.exportModal.quality = std::max(1, m_state.exportModal.quality - 5);
            UpdateExportEstimate();
            break;
        case UiHitId::ExpQualPlus:
            m_state.exportModal.quality = std::min(100, m_state.exportModal.quality + 5);
            UpdateExportEstimate();
            break;
        case UiHitId::PrtCopiesMinus:
            m_state.printSettings.copies = std::max(1, m_state.printSettings.copies - 1);
            break;
        case UiHitId::PrtCopiesPlus:
            m_state.printSettings.copies = std::min(99, m_state.printSettings.copies + 1);
            break;
        case UiHitId::BcBriMinus:
            m_state.bcBrightness = std::max(-100, m_state.bcBrightness - (step > 1 ? 10 : 5));
            UpdateAdjustBCPreview();
            return true;
        case UiHitId::BcBriPlus:
            m_state.bcBrightness = std::min(100, m_state.bcBrightness + (step > 1 ? 10 : 5));
            UpdateAdjustBCPreview();
            return true;
        case UiHitId::BcConMinus:
            m_state.bcContrast = std::max(-100, m_state.bcContrast - (step > 1 ? 10 : 5));
            UpdateAdjustBCPreview();
            return true;
        case UiHitId::BcConPlus:
            m_state.bcContrast = std::min(100, m_state.bcContrast + (step > 1 ? 10 : 5));
            UpdateAdjustBCPreview();
            return true;
        default:
            return false;
    }
    Invalidate();
    return true;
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

void AppWindow::UpdateFontDropdownScrollFromPoint(POINT pt) {
    D2D1_RECT_F tr = m_renderer.GetFontScrollTrack();
    if (tr.bottom <= tr.top) return;
    const auto& entries = ToolState::GetSystemFontEntries(m_renderer.GetDWriteFactory());
    int maxSc = std::max(0, static_cast<int>(entries.size()) - 10);
    if (maxSc <= 0) return;
    float t = std::clamp((static_cast<float>(pt.y) - tr.top) / (tr.bottom - tr.top), 0.0f, 1.0f);
    m_state.fontDropdownScroll = std::clamp(static_cast<int>(std::lround(t * maxSc)), 0, maxSc);
    Invalidate();
}

void AppWindow::RefreshCursorNow() {
    if (!m_hWnd) return;
    SendMessageW(m_hWnd, WM_SETCURSOR, reinterpret_cast<WPARAM>(m_hWnd), MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
}

bool AppWindow::HandleSetCursor() {
    auto handleCursor = [](int h) -> LPCWSTR {
        if (h == 0 || h == 4) return IDC_SIZENWSE;
        if (h == 2 || h == 6) return IDC_SIZENESW;
        if (h == 1 || h == 5) return IDC_SIZENS;
        return IDC_SIZEWE;
    };

    if (m_isPanning) {
        SetCursor(m_cursors.Get(ToolCursorKind::HandGrab));
        return true;
    }
    if (m_spaceHeld) {
        SetCursor(m_cursors.Get(ToolCursorKind::HandOpen));
        return true;
    }
    if (m_draggingSelMove || m_textDraggingMove || m_shapeDragHandle == 8) {
        SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
        return true;
    }
    if (m_shapeDragHandle >= 0 && m_shapeDragHandle <= 7) {
        SetCursor(LoadCursorW(nullptr, handleCursor(m_shapeDragHandle)));
        return true;
    }
    if (m_shapeDragHandle >= 10) {
        SetCursor(m_cursors.Get(ToolCursorKind::PrecisionCross));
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
    if (hit.id == UiHitId::ShapeHandle) {
        if (hit.itemIndex == 8) {
            bool curveBending = (m_tools.shapePreview.tool == ToolType::Curve && m_tools.shapePreview.curveStage < 3);
            SetCursor(curveBending ? m_cursors.Get(ToolCursorKind::PrecisionCross) : LoadCursorW(nullptr, IDC_SIZEALL));
        } else if (hit.itemIndex >= 0 && hit.itemIndex <= 7) {
            SetCursor(LoadCursorW(nullptr, handleCursor(hit.itemIndex)));
        } else {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
        }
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
    if (hit.id == UiHitId::PickerHexBox || hit.id == UiHitId::PickerRBox || hit.id == UiHitId::PickerGBox ||
        hit.id == UiHitId::PickerBBox || hit.id == UiHitId::PickerABox ||
        hit.id == UiHitId::NewWBox || hit.id == UiHitId::NewHBox ||
        hit.id == UiHitId::ResizeWBox || hit.id == UiHitId::ResizeHBox) {
        SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
        return true;
    }
    if (hit.id == UiHitId::PickerCard || hit.id == UiHitId::NewCard || hit.id == UiHitId::ResizeCard ||
        hit.id == UiHitId::ExpCard || hit.id == UiHitId::PrtCard || hit.id == UiHitId::RecCard ||
        hit.id == UiHitId::BcCard || hit.id == UiHitId::HelpCard ||
        hit.id == UiHitId::OptCard || hit.id == UiHitId::AboutCard ||
        hit.id == UiHitId::FontDropList) {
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
        switch (m_tools.activeTool) {
            case ToolType::Pencil:
                SetCursor(m_cursors.Get(ToolCursorKind::Pencil));
                return true;
            case ToolType::Brush:
                SetCursor(m_cursors.Get((m_tools.brushSize * m_state.zoom < 10.0f)
                                        ? ToolCursorKind::BrushIcon : ToolCursorKind::BrushDot));
                return true;
            case ToolType::Eraser:
                SetCursor(m_cursors.Get((m_tools.eraserSize * m_state.zoom < 10.0f)
                                        ? ToolCursorKind::EraserIcon : ToolCursorKind::EraserDot));
                return true;
            case ToolType::Fill:
                SetCursor(m_cursors.Get(ToolCursorKind::FillBucket));
                return true;
            case ToolType::Eyedropper:
                SetCursor(m_cursors.Get(ToolCursorKind::Eyedropper));
                return true;
            case ToolType::Zoom:
                SetCursor(m_cursors.Get(ToolCursorKind::ZoomIn));
                return true;
            case ToolType::Text:
                SetCursor(LoadCursorW(nullptr, IDC_IBEAM));
                return true;
            case ToolType::Select:
                if (m_tools.selection.active) {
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
                SetCursor(m_cursors.Get(m_tools.freeformSelect ? ToolCursorKind::LassoCross : ToolCursorKind::PrecisionCross));
                return true;
            default:
                SetCursor(m_cursors.Get(ToolCursorKind::PrecisionCross));
                return true;
        }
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
    AppendMenuW(hMenu, MF_STRING, IDM_IMG_BC,         L"&Brightness / Contrast...\tCtrl+B");
    AppendMenuW(hMenu, MF_STRING, IDM_IMG_GRAYSCALE,  L"Convert Selection to &Grayscale");
    AppendMenuW(hMenu, MF_STRING, IDM_IMG_INVERT,     L"&Invert Selection Colors\tCtrl+I");
    AppendMenuW(hMenu, MF_STRING, IDM_IMG_PIXELATE,   L"Pi&xelate / Censor Selection");
    AppendMenuW(hMenu, MF_STRING, IDM_IMG_BLUR,       L"Soft &Blur Selection");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_EDIT_SELECTALL, L"Select &All\tCtrl+A");

    POINT screenPt = clientPt;
    ClientToScreen(m_hWnd, &screenPt);
    UINT cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, screenPt.x, screenPt.y, 0, m_hWnd, nullptr);
    DestroyMenu(hMenu);
    if (cmd) HandleMenuCommand(cmd);
}

void AppWindow::ShowMenuPopup(UiHitId menuId, const D2D1_RECT_F& btnRect) {
    m_state.fontDropdownOpen = false;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    if (menuId == UiHitId::MenuFile) {
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_NEW,       L"&New Canvas...\tCtrl+N");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_NEW_TAB,   L"New &Tab\tCtrl+T");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_NEW_CLIP,  L"New from Clip&board\tCtrl+Shift+V");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_CAPTURE,   L"Capture &Screen\tF12");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_OPEN,      L"&Open...\tCtrl+O");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_INSERT,    L"&Insert Image onto Canvas...\tCtrl+Shift+O");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_RECENT,    L"&Recent Files...\tCtrl+R");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_SAVE,      L"&Save\tCtrl+S");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_SAVEAS,    L"Save &As / Export...\tCtrl+Shift+S");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_CLOSE_TAB, L"&Close Tab\tCtrl+W");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_WALLPAPER, L"Set as Desktop &Wallpaper");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_PRINT,     L"&Print...\tCtrl+P");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_EXIT,      L"E&xit\tAlt+F4");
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
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_EDIT_OPTIONS,   L"&Options...\tCtrl+,");
    } else if (menuId == UiHitId::MenuView) {
        AppendMenuW(hMenu, MF_STRING, IDM_VIEW_ZOOMIN,  L"Zoom &In\tCtrl++");
        AppendMenuW(hMenu, MF_STRING, IDM_VIEW_ZOOMOUT, L"Zoom &Out\tCtrl+-");
        AppendMenuW(hMenu, MF_STRING, IDM_VIEW_ZOOM100, L"&100% Actual Size\tCtrl+1");
        AppendMenuW(hMenu, MF_STRING, IDM_VIEW_ZOOMFIT, L"&Fit to Window\tCtrl+0");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | (m_state.showGrid ? MF_CHECKED : 0), IDM_VIEW_GRID, L"Pixel &Grid\tCtrl+G");
        AppendMenuW(hMenu, MF_STRING | (m_state.showRulers ? MF_CHECKED : 0), IDM_VIEW_RULERS, L"&Rulers\tCtrl+Shift+R");
        AppendMenuW(hMenu, MF_STRING | (m_state.fullScreen ? MF_CHECKED : 0), IDM_VIEW_FULLSCREEN, L"F&ull Screen\tF11");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING | (m_state.themeMode == ThemeMode::System ? MF_CHECKED : 0), IDM_VIEW_THEME_AUTO, L"Theme: Follow System");
        AppendMenuW(hMenu, MF_STRING | (m_state.themeMode == ThemeMode::Light  ? MF_CHECKED : 0), IDM_VIEW_THEME_LIGHT, L"Theme: Light");
        AppendMenuW(hMenu, MF_STRING | (m_state.themeMode == ThemeMode::Dark   ? MF_CHECKED : 0), IDM_VIEW_THEME_DARK, L"Theme: Dark");
    } else if (menuId == UiHitId::MenuImage) {
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_RESIZE, L"&Resize Image / Canvas...\tCtrl+E");
        AppendMenuW(hMenu, MF_STRING | (m_tools.selection.active ? 0 : MF_GRAYED), IDM_IMG_CROP, L"&Crop to Selection");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_TRIM,   L"&Trim Transparent Borders\tCtrl+Shift+T");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_ROT90,  L"Rotate 90° Clockwise");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_ROT270, L"Rotate 90° Counter-Clockwise");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_ROT180, L"Rotate 180°");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_FLIPH,  L"Flip &Horizontal");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_FLIPV,  L"Flip &Vertical");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_BC,        L"&Brightness / Contrast...\tCtrl+B");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_GRAYSCALE, L"Convert to &Grayscale");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_INVERT,    L"&Invert Colors\tCtrl+I");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_PIXELATE,  L"&Pixelate / Censor");
        AppendMenuW(hMenu, MF_STRING, IDM_IMG_BLUR,      L"Soft &Blur");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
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
        case IDM_FILE_NEW:       OpenNewModal(); break;
        case IDM_FILE_NEW_TAB:   CreateNewTab(m_settings.defaultCanvasWidth, m_settings.defaultCanvasHeight, m_settings.defaultTransparentBg, false); break;
        case IDM_FILE_NEW_CLIP:  NewFromClipboard(); break;
        case IDM_FILE_CAPTURE:   CaptureScreen(); break;
        case IDM_FILE_OPEN:      OpenFileDialog(); break;
        case IDM_FILE_INSERT:    InsertImageDialog(); break;
        case IDM_FILE_RECENT:    OpenRecentModal(); break;
        case IDM_FILE_SAVE:      SaveDocument(false); break;
        case IDM_FILE_SAVEAS:    OpenExportModal(); break;
        case IDM_FILE_CLOSE_TAB: CloseTab(m_tabs.ActiveIndex()); break;
        case IDM_FILE_WALLPAPER: SetAsDesktopWallpaper(); break;
        case IDM_FILE_PRINT:     OpenPrintModal(); break;
        case IDM_FILE_EXIT:      PostMessageW(m_hWnd, WM_CLOSE, 0, 0); break;

        case IDM_EDIT_UNDO:      DoUndo(); break;
        case IDM_EDIT_REDO:      DoRedo(); break;
        case IDM_EDIT_CUT:       CopySelectionOrCanvas(true); break;
        case IDM_EDIT_COPY:      CopySelectionOrCanvas(false); break;
        case IDM_EDIT_PASTE:     PasteFromClipboard(); break;
        case IDM_EDIT_SELECTALL: SelectAll(); break;
        case IDM_EDIT_DELETE:    DeleteSelection(); break;
        case IDM_EDIT_OPTIONS:   OpenOptionsModal(); break;

        case IDM_VIEW_ZOOMIN:     SetZoomCentered(m_state.zoom * 1.25f, vpCenter); break;
        case IDM_VIEW_ZOOMOUT:    SetZoomCentered(m_state.zoom / 1.25f, vpCenter); break;
        case IDM_VIEW_ZOOM100:    SetZoomCentered(1.0f, vpCenter); m_state.panX = 0; m_state.panY = 0; Invalidate(); break;
        case IDM_VIEW_ZOOMFIT:    ResetViewFit(); break;
        case IDM_VIEW_GRID:
            m_state.showGrid = !m_state.showGrid;
            m_settings.showGrid = m_state.showGrid;
            m_settings.Save();
            Invalidate();
            break;
        case IDM_VIEW_RULERS:     ToggleRulers(); break;
        case IDM_VIEW_FULLSCREEN: ToggleFullScreen(); break;
        case IDM_VIEW_THEME_AUTO:  m_state.themeMode = ThemeMode::System; m_settings.themeMode = ThemeMode::System; m_settings.Save(); ApplyTheme(); break;
        case IDM_VIEW_THEME_LIGHT: m_state.themeMode = ThemeMode::Light;  m_settings.themeMode = ThemeMode::Light;  m_settings.Save(); ApplyTheme(); break;
        case IDM_VIEW_THEME_DARK:  m_state.themeMode = ThemeMode::Dark;   m_settings.themeMode = ThemeMode::Dark;   m_settings.Save(); ApplyTheme(); break;

        case IDM_IMG_RESIZE:      OpenResizeModal(); break;
        case IDM_IMG_CROP:        CropToSelection(); break;
        case IDM_IMG_TRIM:        TrimTransparentBorders(); break;
        case IDM_IMG_ROT90:       PushFullAndTransform([&]() { m_canvas.Rotate90CW(); }); ResetViewFit(); break;
        case IDM_IMG_ROT270:      PushFullAndTransform([&]() { m_canvas.Rotate90CCW(); }); ResetViewFit(); break;
        case IDM_IMG_ROT180:      PushFullAndTransform([&]() { m_canvas.Rotate180(); }); break;
        case IDM_IMG_FLIPH:       PushFullAndTransform([&]() { m_canvas.FlipHorizontal(); }); break;
        case IDM_IMG_FLIPV:       PushFullAndTransform([&]() { m_canvas.FlipVertical(); }); break;
        case IDM_IMG_BC:          OpenAdjustBCModal(); break;
        case IDM_IMG_GRAYSCALE:
            ApplyFilterToSelectionOrCanvas(
                [](std::vector<uint32_t>& buf, int, int) { Canvas::GrayscaleBuffer(buf); },
                [&]() { m_canvas.ConvertToGrayscale(); });
            break;
        case IDM_IMG_INVERT:
            ApplyFilterToSelectionOrCanvas(
                [](std::vector<uint32_t>& buf, int, int) {
                    for (uint32_t& c : buf) {
                        uint8_t a = Pixel::A(c);
                        if (a > 0) c = Pixel::MakeBgra(255 - Pixel::R(c), 255 - Pixel::G(c), 255 - Pixel::B(c), a);
                    }
                },
                [&]() { m_canvas.InvertColors(); });
            break;
        case IDM_IMG_PIXELATE:
            ApplyFilterToSelectionOrCanvas(
                [](std::vector<uint32_t>& buf, int w, int h) { Canvas::PixelateBuffer(buf, w, h, 10); },
                [&]() { m_canvas.PixelateRect(m_canvas.FullRect(), 10); });
            break;
        case IDM_IMG_BLUR:
            ApplyFilterToSelectionOrCanvas(
                [](std::vector<uint32_t>& buf, int w, int h) { Canvas::BlurBuffer(buf, w, h, 5); },
                [&]() { m_canvas.BoxBlurRect(m_canvas.FullRect(), 5); });
            break;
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
            OpenAboutModal();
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
        case UiHitId::QuickPrint:   OpenPrintModal(); break;
        case UiHitId::QuickTheme:   CycleThemeMode(); break;
        case UiHitId::QuickOptions: OpenOptionsModal(); break;
        case UiHitId::TabItem:
            if (rightButton) ShowTabContextMenu(hit.itemIndex, m_state.mousePt);
            else SwitchToTab(hit.itemIndex);
            break;
        case UiHitId::TabClose:
            if (!rightButton) CloseTab(hit.itemIndex);
            break;
        case UiHitId::TabAdd:
            if (!rightButton) CreateNewTab(m_settings.defaultCanvasWidth, m_settings.defaultCanvasHeight, m_settings.defaultTransparentBg, false);
            break;

        case UiHitId::ToolBtn:
            SelectTool(static_cast<ToolType>(hit.itemIndex));
            break;
        case UiHitId::CtxToggle1:
            if (m_tools.activeTool == ToolType::Pencil) {
                m_tools.pencilAntiAlias = !m_tools.pencilAntiAlias;
                m_settings.pencilAntiAlias = m_tools.pencilAntiAlias;
                m_settings.Save();
            } else if (m_tools.activeTool == ToolType::Eraser) m_tools.eraserRound = (hit.itemIndex == 0);
            else if (IsShapeTool(m_tools.activeTool)) {
                m_tools.shapeStyle = static_cast<ShapeStyle>(hit.itemIndex);
                SyncPendingShapeStyle();
            } else if (m_tools.activeTool == ToolType::Select) {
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
            else if (m_tools.activeTool == ToolType::Select) {
                m_tools.freeformSelect = (hit.itemIndex == 1);
                m_tools.lassoPath.clear();
                RefreshCursorNow();
            } else if (IsShapeTool(m_tools.activeTool)) {
                m_tools.shapeAntiAlias = !m_tools.shapeAntiAlias;
                SyncPendingShapeStyle();
            } else if (m_tools.activeTool == ToolType::Text) m_tools.textEditor.italic = !m_tools.textEditor.italic;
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
            m_state.fontDropdownOpen = !m_state.fontDropdownOpen;
            if (m_state.fontDropdownOpen) {
                const auto& fams = ToolState::GetSystemFontFamilies(m_renderer.GetDWriteFactory());
                int found = 0;
                for (int i = 0; i < static_cast<int>(fams.size()); ++i) {
                    if (_wcsicmp(fams[i].c_str(), m_tools.textEditor.fontFamily.c_str()) == 0) { found = i; break; }
                }
                m_state.fontDropdownScroll = std::clamp(found - 4, 0, std::max(0, static_cast<int>(fams.size()) - 10));
            }
            Invalidate();
            break;
        }
        case UiHitId::FontDropItem: {
            const auto& fams = ToolState::GetSystemFontFamilies(m_renderer.GetDWriteFactory());
            if (hit.itemIndex >= 0 && hit.itemIndex < static_cast<int>(fams.size())) {
                m_tools.textEditor.fontFamily = fams[hit.itemIndex];
                AutoGrowTextEditor();
            }
            m_state.fontDropdownOpen = false;
            Invalidate();
            break;
        }
        case UiHitId::FontDropList:
            break;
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
            SyncPendingShapeStyle();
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
                SyncPendingShapeStyle();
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
        auto& cp = m_state.colorPicker;
        if (hit.id == UiHitId::PickerClose) { CloseModal(); return; }
        if (hit.id == UiHitId::PickerSv)    { CommitPickerInputs(cp); cp.draggingPart = 1; SetCapture(m_hWnd); UpdateColorPickerFromPoint(pt, 1); }
        else if (hit.id == UiHitId::PickerHue)   { CommitPickerInputs(cp); cp.draggingPart = 2; SetCapture(m_hWnd); UpdateColorPickerFromPoint(pt, 2); }
        else if (hit.id == UiHitId::PickerAlpha) { CommitPickerInputs(cp); cp.draggingPart = 3; SetCapture(m_hWnd); UpdateColorPickerFromPoint(pt, 3); }
        else if (hit.id == UiHitId::PickerHexBox) {
            CommitPickerInputs(cp);
            cp.editingHex = true;
            cp.hexBuffer = ColorConv::BgraToHex(ColorConv::HsvaToBgra(cp.hsva), true);
            cp.selectAll = true;
            Invalidate();
        } else if (hit.id == UiHitId::PickerRBox || hit.id == UiHitId::PickerGBox ||
                   hit.id == UiHitId::PickerBBox || hit.id == UiHitId::PickerABox) {
            CommitPickerInputs(cp);
            int f = (hit.id == UiHitId::PickerRBox) ? 1 : (hit.id == UiHitId::PickerGBox ? 2 : (hit.id == UiHitId::PickerBBox ? 3 : 4));
            uint32_t cur = ColorConv::HsvaToBgra(cp.hsva);
            cp.activeRgbaField = f;
            cp.rgbaBuffer = std::to_wstring(GetPickerChannel(cur, f));
            cp.selectAll = true;
            Invalidate();
        } else if (hit.id == UiHitId::PickerApply) {
            CommitPickerInputs(cp);
            uint32_t col = ColorConv::HsvaToBgra(cp.hsva);
            m_tools.AddRecentColor(col);
            SaveRecentColors();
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
            SyncPendingShapeStyle();
            CloseModal();
        } else if (cp.editingHex || cp.activeRgbaField != 0) {
            CommitPickerInputs(cp);
            Invalidate();
        }
    } else if (m == ActiveModal::NewCanvas) {
        auto& nm = m_state.newModal;
        auto commitField = [&]() {
            if (nm.activeField == 1 && !nm.editBuffer.empty()) nm.width = std::clamp<uint32_t>(_wtoi(nm.editBuffer.c_str()), 1, 8192);
            if (nm.activeField == 2 && !nm.editBuffer.empty()) nm.height = std::clamp<uint32_t>(_wtoi(nm.editBuffer.c_str()), 1, 8192);
            nm.activeField = 0; nm.editBuffer.clear(); nm.selectAll = false;
        };
        int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
        if (hit.id == UiHitId::NewClose) { CloseModal(); return; }
        if (hit.id == UiHitId::NewWBox) { commitField(); nm.activeField = 1; nm.editBuffer = std::to_wstring(nm.width); nm.selectAll = true; Invalidate(); }
        else if (hit.id == UiHitId::NewHBox) { commitField(); nm.activeField = 2; nm.editBuffer = std::to_wstring(nm.height); nm.selectAll = true; Invalidate(); }
        else if (hit.id == UiHitId::NewWUp)   { StepNewField(nm, 1,  step); Invalidate(); }
        else if (hit.id == UiHitId::NewWDown) { StepNewField(nm, 1, -step); Invalidate(); }
        else if (hit.id == UiHitId::NewHUp)   { StepNewField(nm, 2,  step); Invalidate(); }
        else if (hit.id == UiHitId::NewHDown) { StepNewField(nm, 2, -step); Invalidate(); }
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
            if (m_activeUntouchedBlank) {
                NewDocument(nm.width, nm.height, nm.transparentBg, false);
            } else {
                CreateNewTab(nm.width, nm.height, nm.transparentBg, false);
            }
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
        if (hit.id == UiHitId::RecClear) {
            m_settings.recentFiles.clear();
            m_settings.Save();
            m_state.recentFiles.clear();
            Invalidate();
            return;
        }
        if (hit.id == UiHitId::RecPrune) {
            auto& rf = m_settings.recentFiles;
            rf.erase(std::remove_if(rf.begin(), rf.end(), [](const std::wstring& p) { return !PathUtils::FileExists(p); }), rf.end());
            m_settings.Save();
            m_state.recentFiles = rf;
            Invalidate();
            return;
        }
        if (hit.id == UiHitId::RecItem && hit.itemIndex >= 0 && hit.itemIndex < static_cast<int>(m_state.recentFiles.size())) {
            std::wstring p = m_state.recentFiles[hit.itemIndex];
            if (!PathUtils::FileExists(p)) {
                int r = MessageBoxW(m_hWnd, (L"File no longer exists:\n" + p + L"\n\nRemove it from Recent Files?").c_str(),
                                    L"LightPaint", MB_YESNO | MB_ICONWARNING);
                if (r == IDYES) {
                    m_settings.recentFiles.erase(m_settings.recentFiles.begin() + hit.itemIndex);
                    m_settings.Save();
                    m_state.recentFiles = m_settings.recentFiles;
                    Invalidate();
                }
                return;
            }
            CloseModal();
            LoadFile(p);
        }
    } else if (m == ActiveModal::AdjustBC) {
        if (hit.id == UiHitId::BcClose) { CloseModal(); return; }
        if (hit.id == UiHitId::BcBriSlider) {
            m_state.bcDraggingBri = true;
            SetCapture(m_hWnd);
            UpdateAdjustBCSlider(pt, false);
        } else if (hit.id == UiHitId::BcConSlider) {
            m_state.bcDraggingCon = true;
            SetCapture(m_hWnd);
            UpdateAdjustBCSlider(pt, true);
        } else if (hit.id == UiHitId::BcBriMinus || hit.id == UiHitId::BcBriPlus ||
                   hit.id == UiHitId::BcConMinus || hit.id == UiHitId::BcConPlus) {
            TriggerRepeatableButton(hit.id);
        } else if (hit.id == UiHitId::BcReset) {
            m_state.bcBrightness = 0;
            m_state.bcContrast = 0;
            UpdateAdjustBCPreview();
        } else if (hit.id == UiHitId::BcApply) {
            if (m_state.bcBrightness != 0 || m_state.bcContrast != 0) {
                if (m_bcOnSelection && m_tools.selection.active) {
                    m_bcBackupPixels.clear();
                    MarkModified(true);
                } else if (!m_bcBackupPixels.empty()) {
                    uint32_t w = m_canvas.GetWidth(), h = m_canvas.GetHeight();
                    std::vector<uint32_t> after = m_canvas.GetPixels();
                    m_history.PushFull(w, h, std::move(m_bcBackupPixels), w, h, std::move(after));
                    m_bcBackupPixels.clear();
                    MarkModified(true);
                }
            }
            CloseModal();
        }
    } else if (m == ActiveModal::Help) {
        if (hit.id == UiHitId::HelpClose) {
            CloseModal();
        } else if (hit.id == UiHitId::HelpTab) {
            m_state.helpCategory = std::clamp(hit.itemIndex, 0, 4);
            Invalidate();
        }
    } else if (m == ActiveModal::Options) {
        bool changed = false;
        switch (hit.id) {
            case UiHitId::OptClose:
            case UiHitId::OptDone:
                CloseModal();
                return;
            case UiHitId::OptTab:
                m_state.optionsCategory = std::clamp(hit.itemIndex, 0, 3);
                break;
            case UiHitId::OptTheme:
                m_settings.themeMode = static_cast<ThemeMode>(std::clamp(hit.itemIndex, 0, 2));
                m_state.themeMode = m_settings.themeMode;
                ApplyTheme();
                changed = true;
                break;
            case UiHitId::OptTabBar:
                m_settings.alwaysShowTabBar = (hit.itemIndex == 1);
                SyncTabRenderList();
                ClampPan();
                changed = true;
                break;
            case UiHitId::OptGrid:
                m_settings.showGrid = !m_settings.showGrid;
                m_state.showGrid = m_settings.showGrid;
                changed = true;
                break;
            case UiHitId::OptRulers:
                m_settings.showRulers = !m_settings.showRulers;
                m_state.showRulers = m_settings.showRulers;
                m_renderer.SetRulersVisible(m_state.showRulers);
                ClampPan();
                changed = true;
                break;
            case UiHitId::OptCanvasPreset: {
                static const uint32_t kPresets[4][2] = {
                    { 800, 600 }, { 1280, 720 }, { 1920, 1080 }, { 512, 512 }
                };
                int idx = std::clamp(hit.itemIndex, 0, 3);
                m_settings.defaultCanvasWidth = kPresets[idx][0];
                m_settings.defaultCanvasHeight = kPresets[idx][1];
                changed = true;
                break;
            }
            case UiHitId::OptCanvasBg:
                m_settings.defaultTransparentBg = (hit.itemIndex == 1);
                changed = true;
                break;
            case UiHitId::OptUndoCap: {
                static const int kCaps[3] = { 64, 128, 256 };
                m_settings.undoLimitMb = kCaps[std::clamp(hit.itemIndex, 0, 2)];
                ApplyUndoLimitToAllTabs();
                changed = true;
                break;
            }
            case UiHitId::OptPencilAA:
                m_settings.pencilAntiAlias = !m_settings.pencilAntiAlias;
                m_tools.pencilAntiAlias = m_settings.pencilAntiAlias;
                changed = true;
                break;
            case UiHitId::OptEyeAuto:
                m_settings.eyedropperAutoReturn = !m_settings.eyedropperAutoReturn;
                m_tools.eyedropperAutoReturn = m_settings.eyedropperAutoReturn;
                changed = true;
                break;
            case UiHitId::OptEraserMode:
                m_settings.defaultEraserMode = std::clamp(hit.itemIndex, 0, 1);
                m_tools.eraserMode = (m_settings.defaultEraserMode == 0) ? EraserMode::Transparent : EraserMode::SecondaryColor;
                changed = true;
                break;
            case UiHitId::OptFillTol: {
                static const int kTols[4] = { 0, 12, 25, 40 };
                m_settings.defaultFillTolerance = kTols[std::clamp(hit.itemIndex, 0, 3)];
                m_tools.fillTolerance = m_settings.defaultFillTolerance;
                changed = true;
                break;
            }
            case UiHitId::OptRegShell:
                RegisterShellAssociations();
                m_state.shellFeedback = L"Registered ✓";
                break;
            case UiHitId::OptUnregShell:
                UnregisterShellAssociations();
                m_state.shellFeedback = L"Removed";
                break;
            case UiHitId::OptKeepRecent:
                m_settings.keepRecentHistory = !m_settings.keepRecentHistory;
                changed = true;
                break;
            case UiHitId::OptClearRecent:
                m_settings.recentFiles.clear();
                changed = true;
                break;
            case UiHitId::OptClearColors:
                m_settings.recentColors.clear();
                m_tools.recentColors.clear();
                changed = true;
                break;
            case UiHitId::OptOpenSettingsDir: {
                std::wstring dir = AppSettings::GetActiveSettingsDir();
                if (!dir.empty()) {
                    CreateDirectoryW(dir.c_str(), nullptr);
                    ShellExecuteW(m_hWnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                }
                break;
            }
            case UiHitId::OptReset:
                m_settings.ResetToDefaults();
                m_state.themeMode = m_settings.themeMode;
                ApplyTheme();
                m_state.showGrid = m_settings.showGrid;
                m_state.showRulers = m_settings.showRulers;
                m_renderer.SetRulersVisible(m_state.showRulers);
                m_tools.pencilAntiAlias = m_settings.pencilAntiAlias;
                m_tools.eyedropperAutoReturn = m_settings.eyedropperAutoReturn;
                m_tools.eraserMode = (m_settings.defaultEraserMode == 0) ? EraserMode::Transparent : EraserMode::SecondaryColor;
                m_tools.fillTolerance = m_settings.defaultFillTolerance;
                ApplyUndoLimitToAllTabs();
                SyncTabRenderList();
                ClampPan();
                m_state.shellFeedback.clear();
                changed = true;
                break;
            default:
                break;
        }
        if (changed) m_settings.Save();
        SyncOptionsRenderState();
        Invalidate();
    } else if (m == ActiveModal::About) {
        if (hit.id == UiHitId::AboutClose || hit.id == UiHitId::AboutOk) {
            CloseModal();
        } else if (hit.id == UiHitId::AboutCopyDiag) {
            CopyAboutDiagnostics();
        }
    }
}

void AppWindow::HandleModalChar(wchar_t ch) {
    if (m_state.activeModal == ActiveModal::ColorPicker) {
        auto& cp = m_state.colorPicker;
        if (cp.editingHex) {
            auto& buf = cp.hexBuffer;
            if (ch == L'\b') {
                if (cp.selectAll) { buf.clear(); cp.selectAll = false; }
                else if (!buf.empty()) buf.pop_back();
            } else if (ch == L'\r') {
                CommitPickerInputs(cp);
            } else if (ch == L'#' || iswxdigit(ch)) {
                if (cp.selectAll) { buf.clear(); cp.selectAll = false; }
                if (buf.size() < 9) buf.push_back(static_cast<wchar_t>(towupper(ch)));
                uint32_t col = 0;
                if (ColorConv::HexToBgra(buf, col)) cp.hsva = ColorConv::BgraToHsva(col);
            }
            Invalidate();
        } else if (cp.activeRgbaField >= 1 && cp.activeRgbaField <= 4) {
            auto& buf = cp.rgbaBuffer;
            if (ch == L'\b') {
                if (cp.selectAll) { buf.clear(); cp.selectAll = false; }
                else if (!buf.empty()) buf.pop_back();
            } else if (ch == L'\r') {
                CommitPickerInputs(cp);
            } else if (ch >= L'0' && ch <= L'9') {
                if (cp.selectAll) { buf.clear(); cp.selectAll = false; }
                if (buf.size() < 3) buf.push_back(ch);
            }
            if (!buf.empty() && cp.activeRgbaField != 0) {
                uint8_t v = static_cast<uint8_t>(std::clamp(_wtoi(buf.c_str()), 0, 255));
                uint32_t cur = SetPickerChannel(ColorConv::HsvaToBgra(cp.hsva), cp.activeRgbaField, v);
                cp.hsva = ColorConv::BgraToHsva(cur);
                cp.hexBuffer = ColorConv::BgraToHex(cur, true);
            }
            Invalidate();
        }
    } else if (m_state.activeModal == ActiveModal::NewCanvas && m_state.newModal.activeField != 0) {
        auto& nm = m_state.newModal;
        auto& buf = nm.editBuffer;
        if (ch == L'\b') {
            if (nm.selectAll) { buf.clear(); nm.selectAll = false; }
            else if (!buf.empty()) buf.pop_back();
        } else if (ch >= L'0' && ch <= L'9') {
            if (nm.selectAll) { buf.clear(); nm.selectAll = false; }
            if (buf.size() < 5) buf.push_back(ch);
        }
        if (!buf.empty()) {
            uint32_t pv = std::clamp<uint32_t>(_wtoi(buf.c_str()), 1u, 8192u);
            if (nm.activeField == 1) nm.width = pv;
            else if (nm.activeField == 2) nm.height = pv;
        }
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
    bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    int step = shift ? 10 : 1;

    if (m_state.activeModal == ActiveModal::Help) {
        if (vk == VK_F1) { CloseModal(); return; }
        if (vk >= '1' && vk <= '5') {
            m_state.helpCategory = static_cast<int>(vk - '1');
            Invalidate();
            return;
        }
        if (vk == VK_LEFT || (vk == VK_TAB && shift)) {
            m_state.helpCategory = (m_state.helpCategory + 4) % 5;
            Invalidate();
            return;
        }
        if (vk == VK_RIGHT || vk == VK_TAB) {
            m_state.helpCategory = (m_state.helpCategory + 1) % 5;
            Invalidate();
            return;
        }
        return;
    }
    if (m_state.activeModal == ActiveModal::Options) {
        if (vk == VK_RETURN) { CloseModal(); return; }
        if (vk >= '1' && vk <= '4') {
            m_state.optionsCategory = static_cast<int>(vk - '1');
            Invalidate();
            return;
        }
        if (vk == VK_LEFT || (vk == VK_TAB && shift)) {
            m_state.optionsCategory = (m_state.optionsCategory + 3) % 4;
            Invalidate();
            return;
        }
        if (vk == VK_RIGHT || vk == VK_TAB) {
            m_state.optionsCategory = (m_state.optionsCategory + 1) % 4;
            Invalidate();
            return;
        }
        return;
    }
    if (m_state.activeModal == ActiveModal::About) {
        if (ctrl && vk == 'C') { CopyAboutDiagnostics(); return; }
        if (vk == VK_RETURN) { CloseModal(); return; }
        return;
    }

    if (m_state.activeModal == ActiveModal::ColorPicker) {
        auto& cp = m_state.colorPicker;
        if (ctrl && vk == 'C') {
            uint32_t cur = ColorConv::HsvaToBgra(cp.hsva);
            ImageIO::CopyTextToClipboard(m_hWnd, ColorConv::BgraToHex(cur, true));
            return;
        }
        if (ctrl && vk == 'V') {
            std::wstring txt;
            uint32_t col = 0;
            if (ImageIO::PasteTextFromClipboard(m_hWnd, txt) && ColorConv::HexToBgra(txt, col)) {
                cp.hsva = ColorConv::BgraToHsva(col);
                cp.hexBuffer = ColorConv::BgraToHex(col, true);
                if (cp.activeRgbaField >= 1 && cp.activeRgbaField <= 4) {
                    cp.rgbaBuffer = std::to_wstring(GetPickerChannel(col, cp.activeRgbaField));
                    cp.selectAll = true;
                } else if (cp.editingHex) {
                    cp.selectAll = true;
                }
                Invalidate();
            }
            return;
        }
        if (ctrl && vk == 'A' && (cp.editingHex || cp.activeRgbaField != 0)) {
            cp.selectAll = true;
            Invalidate();
            return;
        }
        if ((vk == VK_UP || vk == VK_DOWN) && cp.activeRgbaField >= 1 && cp.activeRgbaField <= 4) {
            StepPickerChannel(cp, cp.activeRgbaField, (vk == VK_UP) ? step : -step);
            Invalidate();
            return;
        }
        if (vk == VK_TAB) {
            static const UiHitId kOrder[5] = { UiHitId::PickerHexBox, UiHitId::PickerRBox, UiHitId::PickerGBox, UiHitId::PickerBBox, UiHitId::PickerABox };
            int curIdx = cp.editingHex ? 0 : (cp.activeRgbaField >= 1 && cp.activeRgbaField <= 4 ? cp.activeRgbaField : -1);
            int nextIdx = (curIdx < 0) ? 0 : ((curIdx + (shift ? 4 : 1)) % 5);
            HandleModalClick(UiHitBox{ kOrder[nextIdx], -1, {} }, POINT{});
            return;
        }
    } else if (m_state.activeModal == ActiveModal::NewCanvas) {
        auto& nm = m_state.newModal;
        if (vk == VK_UP)   { StepNewField(nm, nm.activeField == 2 ? 2 : 1,  step); Invalidate(); return; }
        if (vk == VK_DOWN) { StepNewField(nm, nm.activeField == 2 ? 2 : 1, -step); Invalidate(); return; }
        if (ctrl && vk == 'A' && nm.activeField != 0) { nm.selectAll = true; Invalidate(); return; }
    } else if (m_state.activeModal == ActiveModal::Resize) {
        auto& rm = m_state.resizeModal;
        if (vk == VK_UP)   { StepResizeField(rm, rm.activeField == 2 ? 2 : 1,  step); Invalidate(); return; }
        if (vk == VK_DOWN) { StepResizeField(rm, rm.activeField == 2 ? 2 : 1, -step); Invalidate(); return; }
        if (ctrl && vk == 'A' && rm.activeField != 0) { rm.selectAll = true; Invalidate(); return; }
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
        } else if (m_state.activeModal == ActiveModal::ColorPicker) {
            HandleModalClick(UiHitBox{ UiHitId::PickerApply, -1, {} }, POINT{});
        } else if (m_state.activeModal == ActiveModal::AdjustBC) {
            HandleModalClick(UiHitBox{ UiHitId::BcApply, -1, {} }, POINT{});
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
            SaveRecentColors();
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
        float effSize = m_penActive ? std::max(1.0f, m_tools.brushSize * (0.25f + 0.75f * m_penPressure)) : m_tools.brushSize;
        m_canvas.BeginStroke(false);
        if (shiftDown && m_tools.hasLastStrokeEnd) {
            m_canvas.DrawBrushSegment(m_tools.lastStrokeEndX, m_tools.lastStrokeEndY, cx, cy,
                                      col, effSize, m_tools.brushHardness, m_tools.brushOpacity);
        } else {
            m_canvas.DrawBrushSegment(cx, cy, cx, cy, col, effSize, m_tools.brushHardness, m_tools.brushOpacity);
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
        if (rightButton) {
            // Right-click Color-Replacer Eraser: replaces Color 1 with Color 2 within tolerance
            m_canvas.BeginStroke(false);
            int tol = std::max(5, m_tools.fillTolerance);
            if (shiftDown && m_tools.hasLastStrokeEnd) {
                m_canvas.DrawColorReplaceSegment(m_tools.lastStrokeEndX, m_tools.lastStrokeEndY, cx, cy,
                                                 m_tools.eraserSize, m_tools.eraserRound,
                                                 m_tools.primaryColor, m_tools.secondaryColor, tol);
            } else {
                m_canvas.DrawColorReplaceSegment(cx, cy, cx, cy, m_tools.eraserSize, m_tools.eraserRound,
                                                 m_tools.primaryColor, m_tools.secondaryColor, tol);
            }
        } else {
            bool toTrans = (m_tools.eraserMode == EraserMode::Transparent);
            m_canvas.BeginStroke(toTrans);
            if (shiftDown && m_tools.hasLastStrokeEnd) {
                m_canvas.DrawEraserSegment(m_tools.lastStrokeEndX, m_tools.lastStrokeEndY, cx, cy,
                                           m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
            } else {
                m_canvas.DrawEraserSegment(cx, cy, cx, cy, m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
            }
        }
        m_lastDrawX = m_strokeMidX = m_strokeCtrlX = cx;
        m_lastDrawY = m_strokeMidY = m_strokeCtrlY = cy;
        m_strokeMoved = false;
        SetCapture(m_hWnd);
        Invalidate();
        return;
    }

    if (IsShapeTool(m_tools.activeTool)) {
        auto& p = m_tools.shapePreview;

        if (m_tools.activeTool == ToolType::Polygon) {
            if (p.active && p.tool == ToolType::Polygon && p.buildingPolygon) {
                if (rightButton && p.polyPoints.size() >= 2) {
                    p.buildingPolygon = false;
                    p.interactive = true;
                    Invalidate();
                    return;
                }
                float snapDist = 8.0f / std::max(0.25f, m_state.zoom);
                if (p.polyPoints.size() >= 3 &&
                    std::hypot(cx - p.polyPoints[0].x, cy - p.polyPoints[0].y) <= snapDist) {
                    p.buildingPolygon = false;
                    p.interactive = true;
                    Invalidate();
                    return;
                }
                D2D1_POINT_2F v = D2D1::Point2F(cx, cy);
                if (shiftDown && !p.polyPoints.empty()) {
                    ConstrainShape(ToolType::Line, p.polyPoints.back().x, p.polyPoints.back().y, v.x, v.y);
                }
                p.polyPoints.push_back(v);
                p.hoverPt = v;
                m_isDrawing = true;
                SetCapture(m_hWnd);
                Invalidate();
                return;
            }
            if (p.active) CommitPendingShape();
            m_isDrawing = true;
            m_drawRightButton = rightButton;
            p.Reset();
            p.active = true;
            p.tool = ToolType::Polygon;
            p.buildingPolygon = true;
            p.polyPoints.push_back(D2D1::Point2F(cx, cy));
            p.hoverPt = D2D1::Point2F(cx, cy);
            p.strokeColor = col;
            p.fillColor = altCol;
            p.strokeWidth = m_tools.shapeStrokeWidth;
            p.style = m_tools.shapeStyle;
            p.antiAlias = m_tools.shapeAntiAlias;
            SetCapture(m_hWnd);
            Invalidate();
            return;
        }

        if (m_tools.activeTool == ToolType::Curve) {
            if (p.active && p.tool == ToolType::Curve && (p.curveStage == 1 || p.curveStage == 2)) {
                m_isDrawing = true;
                if (p.curveStage == 1) {
                    p.cx1 = cx; p.cy1 = cy;
                    float b1x = p.x0 + (p.x1 - p.x0) / 3.0f;
                    float b1y = p.y0 + (p.y1 - p.y0) / 3.0f;
                    p.cx2 = p.x0 + (p.x1 - p.x0) * (2.0f / 3.0f) + (cx - b1x) * 0.5f;
                    p.cy2 = p.y0 + (p.y1 - p.y0) * (2.0f / 3.0f) + (cy - b1y) * 0.5f;
                } else {
                    p.cx2 = cx; p.cy2 = cy;
                }
                SetCapture(m_hWnd);
                Invalidate();
                return;
            }
            if (p.active) CommitPendingShape();
            m_isDrawing = true;
            m_drawRightButton = rightButton;
            p.Reset();
            p.active = true;
            p.tool = ToolType::Curve;
            p.curveStage = 0;
            p.x0 = p.x1 = p.cx1 = p.cx2 = cx;
            p.y0 = p.y1 = p.cy1 = p.cy2 = cy;
            p.strokeColor = col;
            p.fillColor = altCol;
            p.strokeWidth = m_tools.shapeStrokeWidth;
            p.style = m_tools.shapeStyle;
            p.antiAlias = m_tools.shapeAntiAlias;
            SetCapture(m_hWnd);
            Invalidate();
            return;
        }

        if (p.active) CommitPendingShape();
        m_isDrawing = true;
        m_drawRightButton = rightButton;
        p.Reset();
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
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                // Ctrl+Drag clones the active selection while leaving the underlying pixels intact
                if (!sel.lifted) {
                    m_canvas.CopyRegion(sel.GetRect(), sel.pixels);
                    sel.lifted = true;
                    sel.liftedFromCanvas = false;
                    sel.useTransparentKey = m_tools.transparentSelection;
                    sel.keyColor = m_tools.secondaryColor;
                    sel.BumpRevision();
                } else {
                    int sx = sel.x, sy = sel.y, sw = sel.w, sh = sel.h;
                    std::vector<uint32_t> clonePix = sel.pixels;
                    CommitFloatingSelection();
                    sel.active = true;
                    sel.lifted = true;
                    sel.liftedFromCanvas = false;
                    sel.x = sx; sel.y = sy; sel.w = sw; sel.h = sh;
                    sel.pixels = std::move(clonePix);
                    sel.useTransparentKey = m_tools.transparentSelection;
                    sel.keyColor = m_tools.secondaryColor;
                    sel.BumpRevision();
                }
            } else {
                LiftFloatingSelectionIfNeeded();
            }
            m_draggingSelMove = true;
            m_selDragStartX = ix;
            m_selDragStartY = iy;
            m_selOrigX = sel.x;
            m_selOrigY = sel.y;
            SetCapture(m_hWnd);
            Invalidate();
            return;
        }
        if (rightButton) return;
        CommitFloatingSelection();
        if (m_tools.freeformSelect) {
            int clampX = std::clamp(ix, 0, std::max(0, static_cast<int>(m_canvas.GetWidth()) - 1));
            int clampY = std::clamp(iy, 0, std::max(0, static_cast<int>(m_canvas.GetHeight()) - 1));
            m_draggingLasso = true;
            m_tools.lassoPath.clear();
            m_tools.lassoPath.push_back(POINT{ clampX, clampY });
            SetCapture(m_hWnd);
            Invalidate();
            return;
        }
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
            auto& ed = m_tools.textEditor;
            bool inside = (ix >= ed.x && ix <= ed.x + ed.w && iy >= ed.y && iy <= ed.y + ed.h);
            if (inside) {
                ed.caretPos = m_renderer.HitTestTextCaret(ed, cx - static_cast<float>(ed.x), cy - static_cast<float>(ed.y));
                m_state.caretVisible = true;
                Invalidate();
                return;
            }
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

    if (m_shapeDragHandle >= 0 && m_tools.shapePreview.active) {
        auto& p = m_tools.shapePreview;
        float dx = cx - m_shapeDragStartX;
        float dy = cy - m_shapeDragStartY;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (m_shapeDragHandle == 8) {
            TranslateShape(p, m_shapeOrig, dx, dy);
        } else if (m_shapeDragHandle == 10) {
            p.x0 = cx; p.y0 = cy;
            if (shift) ConstrainShape(ToolType::Line, p.x1, p.y1, p.x0, p.y0);
        } else if (m_shapeDragHandle == 11) {
            p.x1 = cx; p.y1 = cy;
            if (shift) ConstrainShape(ToolType::Line, p.x0, p.y0, p.x1, p.y1);
        } else if (m_shapeDragHandle == 12) {
            p.cx1 = cx; p.cy1 = cy;
            if (p.curveStage < 3) p.curveStage = 3;
        } else if (m_shapeDragHandle == 13) {
            p.cx2 = cx; p.cy2 = cy;
            if (p.curveStage < 3) p.curveStage = 3;
        } else if (m_shapeDragHandle >= 0 && m_shapeDragHandle <= 7) {
            D2D1_RECT_F ob = m_shapeOrig.GetBounds();
            D2D1_RECT_F nb = ob;
            int h = m_shapeDragHandle;
            if (h == 0 || h == 6 || h == 7) nb.left   = std::min(nb.right - 1.0f,  nb.left + dx);
            if (h == 2 || h == 3 || h == 4) nb.right  = std::max(nb.left + 1.0f,   nb.right + dx);
            if (h == 0 || h == 1 || h == 2) nb.top    = std::min(nb.bottom - 1.0f, nb.top + dy);
            if (h == 4 || h == 5 || h == 6) nb.bottom = std::max(nb.top + 1.0f,    nb.bottom + dy);

            float ow = std::max(1.0f, ob.right - ob.left);
            float oh = std::max(1.0f, ob.bottom - ob.top);
            bool isCorner = (h == 0 || h == 2 || h == 4 || h == 6);
            if (shift && isCorner) {
                float aspect = ow / oh;
                float curW = std::max(1.0f, nb.right - nb.left);
                float curH = std::max(1.0f, nb.bottom - nb.top);
                if (curW / ow >= curH / oh) curH = std::max(1.0f, curW / aspect);
                else                        curW = std::max(1.0f, curH * aspect);
                if (h == 0 || h == 6) nb.left = nb.right - curW;
                else                  nb.right = nb.left + curW;
                if (h == 0 || h == 2) nb.top = nb.bottom - curH;
                else                  nb.bottom = nb.top + curH;
            }
            if (p.tool == ToolType::Polygon && p.polyPoints.size() == m_shapeOrig.polyPoints.size()) {
                for (size_t i = 0; i < p.polyPoints.size(); ++i) {
                    p.polyPoints[i].x = nb.left + ((m_shapeOrig.polyPoints[i].x - ob.left) / ow) * (nb.right - nb.left);
                    p.polyPoints[i].y = nb.top  + ((m_shapeOrig.polyPoints[i].y - ob.top)  / oh) * (nb.bottom - nb.top);
                }
            } else {
                p.x0 = nb.left; p.y0 = nb.top;
                p.x1 = nb.right; p.y1 = nb.bottom;
            }
        }
        Invalidate();
        return;
    }

    if (m_draggingLasso) {
        int clampX = std::clamp(ix, 0, std::max(0, static_cast<int>(m_canvas.GetWidth()) - 1));
        int clampY = std::clamp(iy, 0, std::max(0, static_cast<int>(m_canvas.GetHeight()) - 1));
        if (m_tools.lassoPath.empty() || m_tools.lassoPath.back().x != clampX || m_tools.lassoPath.back().y != clampY) {
            m_tools.lassoPath.push_back(POINT{ clampX, clampY });
            Invalidate();
        }
        return;
    }

    if (m_tools.activeTool == ToolType::Polygon && m_tools.shapePreview.active &&
        m_tools.shapePreview.buildingPolygon && !m_isDrawing) {
        D2D1_POINT_2F hp = D2D1::Point2F(cx, cy);
        if ((GetKeyState(VK_SHIFT) & 0x8000) && !m_tools.shapePreview.polyPoints.empty()) {
            ConstrainShape(ToolType::Line, m_tools.shapePreview.polyPoints.back().x, m_tools.shapePreview.polyPoints.back().y, hp.x, hp.y);
        }
        m_tools.shapePreview.hoverPt = hp;
        Invalidate();
        return;
    }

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
            float effSize = m_penActive ? std::max(1.0f, m_tools.brushSize * (0.25f + 0.75f * m_penPressure)) : m_tools.brushSize;
            float midX = (m_strokeCtrlX + cx) * 0.5f;
            float midY = (m_strokeCtrlY + cy) * 0.5f;
            m_canvas.DrawBrushCurve(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY, midX, midY,
                                    col, effSize, m_tools.brushHardness, m_tools.brushOpacity);
            m_strokeMidX = midX; m_strokeMidY = midY;
            m_strokeCtrlX = cx; m_strokeCtrlY = cy;
            m_lastDrawX = cx; m_lastDrawY = cy;
            m_strokeMoved = true;
        } else if (m_tools.activeTool == ToolType::Eraser) {
            float midX = (m_strokeCtrlX + cx) * 0.5f;
            float midY = (m_strokeCtrlY + cy) * 0.5f;
            if (m_drawRightButton) {
                int tol = std::max(5, m_tools.fillTolerance);
                m_canvas.DrawColorReplaceCurve(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY, midX, midY,
                                               m_tools.eraserSize, m_tools.eraserRound,
                                               m_tools.primaryColor, m_tools.secondaryColor, tol);
            } else {
                bool toTrans = (m_tools.eraserMode == EraserMode::Transparent);
                m_canvas.DrawEraserCurve(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY, midX, midY,
                                         m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
            }
            m_strokeMidX = midX; m_strokeMidY = midY;
            m_strokeCtrlX = cx; m_strokeCtrlY = cy;
            m_lastDrawX = cx; m_lastDrawY = cy;
            m_strokeMoved = true;
        } else if (IsShapeTool(m_tools.activeTool) && m_tools.shapePreview.active) {
            auto& p = m_tools.shapePreview;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (p.tool == ToolType::Polygon && p.buildingPolygon) {
                D2D1_POINT_2F hp = D2D1::Point2F(cx, cy);
                if (p.polyPoints.size() == 1) {
                    if (shift) ConstrainShape(ToolType::Line, p.polyPoints[0].x, p.polyPoints[0].y, hp.x, hp.y);
                    p.hoverPt = hp;
                } else if (p.polyPoints.size() >= 2) {
                    if (shift) ConstrainShape(ToolType::Line, p.polyPoints[p.polyPoints.size() - 2].x,
                                              p.polyPoints[p.polyPoints.size() - 2].y, hp.x, hp.y);
                    p.polyPoints.back() = hp;
                    p.hoverPt = hp;
                }
            } else if (p.tool == ToolType::Curve) {
                if (p.curveStage == 0) {
                    float x1 = cx, y1 = cy;
                    if (shift) ConstrainShape(ToolType::Line, p.x0, p.y0, x1, y1);
                    p.x1 = x1; p.y1 = y1;
                    p.cx1 = p.x0 + (x1 - p.x0) / 3.0f;
                    p.cy1 = p.y0 + (y1 - p.y0) / 3.0f;
                    p.cx2 = p.x0 + (x1 - p.x0) * (2.0f / 3.0f);
                    p.cy2 = p.y0 + (y1 - p.y0) * (2.0f / 3.0f);
                } else if (p.curveStage == 1) {
                    p.cx1 = cx; p.cy1 = cy;
                    float b1x = p.x0 + (p.x1 - p.x0) / 3.0f;
                    float b1y = p.y0 + (p.y1 - p.y0) / 3.0f;
                    p.cx2 = p.x0 + (p.x1 - p.x0) * (2.0f / 3.0f) + (cx - b1x) * 0.5f;
                    p.cy2 = p.y0 + (p.y1 - p.y0) * (2.0f / 3.0f) + (cy - b1y) * 0.5f;
                } else if (p.curveStage == 2) {
                    p.cx2 = cx; p.cy2 = cy;
                }
            } else {
                float x1 = cx, y1 = cy;
                if (shift) ConstrainShape(p.tool, p.x0, p.y0, x1, y1);
                p.x1 = x1;
                p.y1 = y1;
            }
        }
        Invalidate();
    }
}

void AppWindow::HandleCanvasMouseUp(POINT /*pt*/) {
    if (m_shapeDragHandle >= 0) {
        m_shapeDragHandle = -1;
        ReleaseCapture();
        Invalidate();
        return;
    }

    if (m_draggingLasso) {
        m_draggingLasso = false;
        ReleaseCapture();
        const auto& poly = m_tools.lassoPath;
        if (poly.size() >= 3 && !m_canvas.IsEmpty()) {
            int cw = static_cast<int>(m_canvas.GetWidth());
            int ch = static_cast<int>(m_canvas.GetHeight());
            int minX = cw, minY = ch, maxX = 0, maxY = 0;
            for (const auto& p : poly) {
                minX = std::min<int>(minX, p.x); maxX = std::max<int>(maxX, p.x);
                minY = std::min<int>(minY, p.y); maxY = std::max<int>(maxY, p.y);
            }
            RECT box = {
                std::clamp(minX, 0, cw),
                std::clamp(minY, 0, ch),
                std::clamp(maxX + 1, 0, cw),
                std::clamp(maxY + 1, 0, ch)
            };
            int bw = box.right - box.left;
            int bh = box.bottom - box.top;
            if (bw >= 2 && bh >= 2) {
                std::vector<uint8_t> mask;
                Canvas::BuildPolygonMask(box.left, box.top, bw, bh, poly, mask);
                bool any = false;
                for (uint8_t m : mask) { if (m) { any = true; break; } }
                if (any) {
                    std::vector<uint32_t> origPatch;
                    m_canvas.CopyRegion(box, origPatch);
                    std::vector<uint32_t> liftedPix(origPatch.size(), 0u);
                    std::vector<uint32_t> clearedCanvas = origPatch;
                    uint32_t clearCol = (m_tools.eraserMode == EraserMode::Transparent) ? 0x00000000u : m_tools.secondaryColor;
                    for (size_t i = 0; i < mask.size() && i < origPatch.size(); ++i) {
                        if (mask[i]) {
                            liftedPix[i] = origPatch[i];
                            clearedCanvas[i] = clearCol;
                        }
                    }
                    m_canvas.WriteRegionRaw(box, clearedCanvas);
                    auto& sel = m_tools.selection;
                    sel.Reset();
                    sel.active = true;
                    sel.lifted = true;
                    sel.liftedFromCanvas = true;
                    sel.liftOrigRect = box;
                    sel.liftOrigCanvasPixels = std::move(origPatch);
                    sel.x = box.left;
                    sel.y = box.top;
                    sel.w = bw;
                    sel.h = bh;
                    sel.pixels = std::move(liftedPix);
                    sel.useTransparentKey = m_tools.transparentSelection;
                    sel.keyColor = m_tools.secondaryColor;
                    sel.BumpRevision();
                }
            }
        }
        m_tools.lassoPath.clear();
        Invalidate();
        return;
    }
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
            auto& p = m_tools.shapePreview;
            if (p.tool == ToolType::Polygon && p.buildingPolygon) {
                if (p.polyPoints.size() == 1 &&
                    std::hypot(p.hoverPt.x - p.polyPoints[0].x, p.hoverPt.y - p.polyPoints[0].y) >= 3.0f / std::max(0.25f, m_state.zoom)) {
                    p.polyPoints.push_back(p.hoverPt);
                }
            } else if (p.tool == ToolType::Curve) {
                if (p.curveStage == 0) {
                    if (std::hypot(p.x1 - p.x0, p.y1 - p.y0) < 1.5f) p.Reset();
                    else { p.curveStage = 1; p.interactive = true; }
                } else if (p.curveStage == 1) {
                    p.curveStage = 2;
                    p.interactive = true;
                } else if (p.curveStage == 2) {
                    p.curveStage = 3;
                    p.interactive = true;
                }
            } else {
                if (std::hypot(p.x1 - p.x0, p.y1 - p.y0) < 1.5f) {
                    p.Reset();
                } else {
                    p.interactive = true;
                }
            }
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
                    float effSize = m_penActive ? std::max(1.0f, m_tools.brushSize * (0.25f + 0.75f * m_penPressure)) : m_tools.brushSize;
                    m_canvas.DrawBrushSegment(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY,
                                              col, effSize, m_tools.brushHardness, m_tools.brushOpacity);
                } else if (m_tools.activeTool == ToolType::Eraser) {
                    if (m_drawRightButton) {
                        int tol = std::max(5, m_tools.fillTolerance);
                        m_canvas.DrawColorReplaceSegment(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY,
                                                         m_tools.eraserSize, m_tools.eraserRound,
                                                         m_tools.primaryColor, m_tools.secondaryColor, tol);
                    } else {
                        bool toTrans = (m_tools.eraserMode == EraserMode::Transparent);
                        m_canvas.DrawEraserSegment(m_strokeMidX, m_strokeMidY, m_strokeCtrlX, m_strokeCtrlY,
                                                   m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
                    }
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
            m_cursors.UpdateDpi(m_renderer.GetDpiScale());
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

        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP: {
            UINT32 pid = GET_POINTERID_WPARAM(wParam);
            POINTER_INPUT_TYPE ptType = PT_POINTER;
            if (msg == WM_POINTERUP) {
                m_penActive = false;
                m_penPressure = 1.0f;
            } else if (GetPointerType(pid, &ptType) && ptType == PT_PEN) {
                POINTER_PEN_INFO pi = {};
                if (GetPointerPenInfo(pid, &pi) && pi.pressure > 0) {
                    m_penActive = true;
                    m_penPressure = std::clamp(pi.pressure / 1024.0f, 0.08f, 1.0f);
                } else {
                    m_penActive = false;
                    m_penPressure = 1.0f;
                }
            } else {
                m_penActive = false;
                m_penPressure = 1.0f;
            }
            break; // Let DefWindowProcW synthesize standard mouse input
        }

        case WM_TIMER:
            if (wParam == kTimerCaret) {
                if (m_state.activeModal == ActiveModal::About && m_state.aboutCopiedTick != 0 &&
                    (GetTickCount64() - m_state.aboutCopiedTick) >= 2200) {
                    m_state.aboutCopiedTick = 0;
                    Invalidate();
                }
                bool needBlink = m_tools.textEditor.active ||
                                 (m_state.activeModal == ActiveModal::ColorPicker &&
                                  (m_state.colorPicker.editingHex || m_state.colorPicker.activeRgbaField != 0)) ||
                                 (m_state.activeModal == ActiveModal::NewCanvas && m_state.newModal.activeField != 0) ||
                                 (m_state.activeModal == ActiveModal::Resize && m_state.resizeModal.activeField != 0);
                if (needBlink) {
                    m_state.caretVisible = !m_state.caretVisible;
                    Invalidate();
                }
            } else if (wParam == kTimerSpinRepeat) {
                if (m_heldSpinId == UiHitId::None || !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
                    KillTimer(m_hWnd, kTimerSpinRepeat);
                    m_heldSpinId = UiHitId::None;
                } else if (m_spinRepeatDelayTicks > 0) {
                    --m_spinRepeatDelayTicks;
                } else {
                    UiHitBox curHit = m_renderer.HitTest(m_state.mousePt);
                    if (curHit.id == m_heldSpinId) {
                        TriggerRepeatableButton(m_heldSpinId);
                    }
                }
            }
            return 0;

        case WM_DROPFILES: {
            HDROP hDrop = reinterpret_cast<HDROP>(wParam);
            wchar_t path[MAX_PATH * 2] = {};
            if (DragQueryFileW(hDrop, 0, path, ARRAYSIZE(path)) > 0) {
                if (GetKeyState(VK_SHIFT) & 0x8000) {
                    InsertImageFromFile(path);
                } else {
                    LoadFile(path);
                }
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
            if (m_state.bcDraggingBri)                { UpdateAdjustBCSlider(pt, false); return 0; }
            if (m_state.bcDraggingCon)                { UpdateAdjustBCSlider(pt, true); return 0; }
            if (m_draggingFontScroll)                 { UpdateFontDropdownScrollFromPoint(pt); return 0; }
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
                if (hit.id == UiHitId::None && m_tools.activeTool == ToolType::Polygon &&
                    m_tools.shapePreview.active && m_tools.shapePreview.buildingPolygon) {
                    auto& pp = m_tools.shapePreview.polyPoints;
                    if (pp.size() >= 3 &&
                        std::hypot(pp.back().x - pp[pp.size() - 2].x, pp.back().y - pp[pp.size() - 2].y) < 3.0f) {
                        pp.pop_back();
                    }
                    if (pp.size() >= 2) {
                        m_tools.shapePreview.buildingPolygon = false;
                        m_tools.shapePreview.interactive = true;
                        m_isDrawing = false;
                        ReleaseCapture();
                        Invalidate();
                        return 0;
                    }
                }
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
                if (!right) {
                    HandleModalClick(hit, pt);
                    if (m_state.activeModal != ActiveModal::None && IsRepeatableHit(hit.id)) {
                        m_heldSpinId = hit.id;
                        m_spinRepeatDelayTicks = 5;
                        SetTimer(m_hWnd, kTimerSpinRepeat, 60, nullptr);
                    }
                }
                return 0;
            }

            if (m_state.fontDropdownOpen) {
                if (hit.id == UiHitId::FontDropScroll && !right) {
                    m_draggingFontScroll = true;
                    SetCapture(m_hWnd);
                    UpdateFontDropdownScrollFromPoint(pt);
                    return 0;
                }
                if (hit.id != UiHitId::CtxFontCycle && hit.id != UiHitId::FontDropList &&
                    hit.id != UiHitId::FontDropItem && hit.id != UiHitId::FontDropScroll) {
                    m_state.fontDropdownOpen = false;
                    Invalidate();
                    if (hit.id == UiHitId::None) return 0;
                }
            }

            if (hit.id == UiHitId::ShapeHandle && !right && m_tools.shapePreview.active) {
                bool curveBending = (hit.itemIndex == 8 && m_tools.shapePreview.tool == ToolType::Curve &&
                                     m_tools.shapePreview.curveStage < 3);
                if (!curveBending) {
                    float cx = 0, cy = 0;
                    m_renderer.ScreenToCanvas(pt, m_canvas, m_state.zoom, m_state.panX, m_state.panY, cx, cy);
                    m_shapeDragHandle = hit.itemIndex;
                    m_shapeDragStartX = cx;
                    m_shapeDragStartY = cy;
                    m_shapeOrig = m_tools.shapePreview;
                    SetCapture(m_hWnd);
                    return 0;
                }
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
                CommitPendingShape();
                CommitFloatingSelection();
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
            if (hit.id != UiHitId::None && hit.id != UiHitId::ShapeHandle) {
                HandleUiClick(hit, right);
                if (!right && IsRepeatableHit(hit.id)) {
                    m_heldSpinId = hit.id;
                    m_spinRepeatDelayTicks = 5;
                    SetTimer(m_hWnd, kTimerSpinRepeat, 60, nullptr);
                }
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
            if (m_state.activeModal == ActiveModal::None) {
                UiHitBox hit = m_renderer.HitTest(pt);
                if (hit.id == UiHitId::TabItem || hit.id == UiHitId::TabClose) {
                    CloseTab(hit.itemIndex);
                    return 0;
                }
            }
            m_isPanning = true;
            m_lastPanPt = pt;
            SetCapture(m_hWnd);
            RefreshCursorNow();
            return 0;
        }

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP: {
            if (msg == WM_LBUTTONUP && m_heldSpinId != UiHitId::None) {
                KillTimer(m_hWnd, kTimerSpinRepeat);
                m_heldSpinId = UiHitId::None;
            }
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            if (m_state.colorPicker.draggingPart > 0) { m_state.colorPicker.draggingPart = 0; ReleaseCapture(); return 0; }
            if (m_state.exportModal.draggingQuality)  { m_state.exportModal.draggingQuality = false; ReleaseCapture(); return 0; }
            if (m_state.bcDraggingBri)                { m_state.bcDraggingBri = false; ReleaseCapture(); return 0; }
            if (m_state.bcDraggingCon)                { m_state.bcDraggingCon = false; ReleaseCapture(); return 0; }
            if (m_draggingFontScroll)                 { m_draggingFontScroll = false; ReleaseCapture(); return 0; }
            if (m_draggingScrollAxis > 0)             { m_draggingScrollAxis = 0; ReleaseCapture(); return 0; }
            if (m_draggingSliderIdx >= 0)             { m_draggingSliderIdx = -1; ReleaseCapture(); return 0; }
            if (m_isPanning)                          { m_isPanning = false; ReleaseCapture(); RefreshCursorNow(); return 0; }
            HandleCanvasMouseUp(pt);
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(m_hWnd, &pt);
            if (m_state.activeModal != ActiveModal::None) {
                UiHitBox hit = m_renderer.HitTest(pt);
                int step = (GetKeyState(VK_SHIFT) & 0x8000) ? 10 : 1;
                int dir = (delta > 0) ? step : -step;
                if (m_state.activeModal == ActiveModal::Resize) {
                    if (hit.id == UiHitId::ResizeWBox || hit.id == UiHitId::ResizeWUp || hit.id == UiHitId::ResizeWDown) {
                        StepResizeField(m_state.resizeModal, 1, dir);
                        Invalidate();
                    } else if (hit.id == UiHitId::ResizeHBox || hit.id == UiHitId::ResizeHUp || hit.id == UiHitId::ResizeHDown) {
                        StepResizeField(m_state.resizeModal, 2, dir);
                        Invalidate();
                    }
                } else if (m_state.activeModal == ActiveModal::NewCanvas) {
                    if (hit.id == UiHitId::NewWBox || hit.id == UiHitId::NewWUp || hit.id == UiHitId::NewWDown) {
                        StepNewField(m_state.newModal, 1, dir);
                        Invalidate();
                    } else if (hit.id == UiHitId::NewHBox || hit.id == UiHitId::NewHUp || hit.id == UiHitId::NewHDown) {
                        StepNewField(m_state.newModal, 2, dir);
                        Invalidate();
                    }
                } else if (m_state.activeModal == ActiveModal::ColorPicker) {
                    if (hit.id == UiHitId::PickerRBox)      { StepPickerChannel(m_state.colorPicker, 1, dir); Invalidate(); }
                    else if (hit.id == UiHitId::PickerGBox) { StepPickerChannel(m_state.colorPicker, 2, dir); Invalidate(); }
                    else if (hit.id == UiHitId::PickerBBox) { StepPickerChannel(m_state.colorPicker, 3, dir); Invalidate(); }
                    else if (hit.id == UiHitId::PickerABox) { StepPickerChannel(m_state.colorPicker, 4, dir); Invalidate(); }
                } else if (m_state.activeModal == ActiveModal::Print &&
                           m_state.printSettings.openDropdown == PrintDropdownState::Printer) {
                    int total = static_cast<int>(m_state.printSettings.printers.size());
                    int maxSc = std::max(0, total - 8);
                    m_state.printSettings.printerScroll = std::clamp(m_state.printSettings.printerScroll - (delta / WHEEL_DELTA) * 2, 0, maxSc);
                    Invalidate();
                }
                return 0;
            }
            if (m_state.fontDropdownOpen) {
                const auto& fams = ToolState::GetSystemFontFamilies(m_renderer.GetDWriteFactory());
                int maxSc = std::max(0, static_cast<int>(fams.size()) - 10);
                m_state.fontDropdownScroll = std::clamp(m_state.fontDropdownScroll - (delta / WHEEL_DELTA) * 3, 0, maxSc);
                Invalidate();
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
            if (m_state.fontDropdownOpen && iswalpha(ch)) {
                const auto& entries = ToolState::GetSystemFontEntries(m_renderer.GetDWriteFactory());
                wchar_t target = static_cast<wchar_t>(towupper(ch));
                for (int i = 0; i < static_cast<int>(entries.size()); ++i) {
                    if (!entries[i].name.empty() && static_cast<wchar_t>(towupper(entries[i].name[0])) >= target) {
                        m_state.fontDropdownScroll = std::clamp(i, 0, std::max(0, static_cast<int>(entries.size()) - 10));
                        Invalidate();
                        break;
                    }
                }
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

        case WM_SYSKEYDOWN: {
            if (m_state.activeModal == ActiveModal::None && !m_state.fullScreen) {
                UiHitId mid = UiHitId::None;
                if (wParam == 'F')      mid = UiHitId::MenuFile;
                else if (wParam == 'E') mid = UiHitId::MenuEdit;
                else if (wParam == 'V') mid = UiHitId::MenuView;
                else if (wParam == 'I') mid = UiHitId::MenuImage;
                else if (wParam == 'H') mid = UiHitId::MenuHelp;
                if (mid != UiHitId::None) {
                    D2D1_RECT_F rc = m_renderer.GetHitRect(mid);
                    ShowMenuPopup(mid, rc);
                    return 0;
                }
            }
            break;
        }

        case WM_SYSCHAR: {
            wchar_t ch = static_cast<wchar_t>(towupper(static_cast<wchar_t>(wParam)));
            if (ch == L'F' || ch == L'E' || ch == L'V' || ch == L'I' || ch == L'H') {
                return 0; // Suppress Windows menu beep for handled Alt mnemonics
            }
            break;
        }

        case WM_KEYDOWN: {
            bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            bool alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;

            if (m_state.activeModal != ActiveModal::None) {
                HandleModalKeyDown(wParam);
                return 0;
            }

            if (wParam == VK_F11) { ToggleFullScreen(); return 0; }
            if (wParam == VK_F12) { CaptureScreen(); return 0; }
            if (wParam == VK_SPACE && !m_tools.textEditor.active) {
                if (!m_spaceHeld) { m_spaceHeld = true; RefreshCursorNow(); }
                return 0;
            }
            if (wParam == VK_F1) { OpenHelpModal(); return 0; }
            if (wParam == VK_ESCAPE) {
                if (m_state.fontDropdownOpen) { m_state.fontDropdownOpen = false; }
                else if (m_tools.textEditor.active) { m_tools.textEditor.Reset(); }
                else if (m_tools.shapePreview.active) { m_tools.shapePreview.Reset(); m_isDrawing = false; m_shapeDragHandle = -1; }
                else if (m_tools.selection.active) { CancelFloatingSelection(); }
                else if (m_state.fullScreen) { ToggleFullScreen(); }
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
                    case 'O': if (shift) InsertImageDialog(); else OpenFileDialog(); return 0;
                    case 'S': SaveDocument(shift); return 0;
                    case 'P': OpenPrintModal(); return 0;
                    case 'R': if (shift) ToggleRulers(); else OpenRecentModal(); return 0;
                    case 'T':
                        if (shift) TrimTransparentBorders();
                        else CreateNewTab(m_settings.defaultCanvasWidth, m_settings.defaultCanvasHeight, m_settings.defaultTransparentBg, false);
                        return 0;
                    case 'W': CloseTab(m_tabs.ActiveIndex()); return 0;
                    case VK_TAB:
                        if (m_tabs.Count() > 1) SwitchToTab(shift ? m_tabs.PrevIndex() : m_tabs.NextIndex());
                        return 0;
                    case VK_PRIOR:
                        if (m_tabs.Count() > 1) SwitchToTab(m_tabs.PrevIndex());
                        return 0;
                    case VK_NEXT:
                        if (m_tabs.Count() > 1) SwitchToTab(m_tabs.NextIndex());
                        return 0;
                    case 'B': OpenAdjustBCModal(); return 0;
                    case 'I': HandleMenuCommand(IDM_IMG_INVERT); return 0;
                    case 'Z': if (shift) DoRedo(); else DoUndo(); return 0;
                    case 'Y': DoRedo(); return 0;
                    case 'C': CopySelectionOrCanvas(false); return 0;
                    case 'X': CopySelectionOrCanvas(true); return 0;
                    case 'V': if (shift) NewFromClipboard(); else PasteFromClipboard(); return 0;
                    case 'A': SelectAll(); return 0;
                    case 'E': OpenResizeModal(); return 0;
                    case 'G': HandleMenuCommand(IDM_VIEW_GRID); return 0;
                    case VK_OEM_COMMA: if (!shift) { OpenOptionsModal(); return 0; } break;
                    case VK_OEM_PLUS: case VK_ADD: HandleMenuCommand(IDM_VIEW_ZOOMIN); return 0;
                    case VK_OEM_MINUS: case VK_SUBTRACT: HandleMenuCommand(IDM_VIEW_ZOOMOUT); return 0;
                    case '0': ResetViewFit(); return 0;
                    case '1': HandleMenuCommand(IDM_VIEW_ZOOM100); return 0;
                    default: break;
                }
                return 0;
            }

            // Interactive shape keyboard controls (Enter commits, Delete cancels, Arrows nudge)
            if (m_tools.shapePreview.active && !alt) {
                float step = shift ? 10.0f : 1.0f;
                if (wParam == VK_RETURN) { CommitPendingShape(); return 0; }
                if (wParam == VK_DELETE) { m_tools.shapePreview.Reset(); m_isDrawing = false; m_shapeDragHandle = -1; Invalidate(); return 0; }
                if (m_tools.shapePreview.interactive) {
                    ShapePreview orig = m_tools.shapePreview;
                    if (wParam == VK_LEFT)  { TranslateShape(m_tools.shapePreview, orig, -step, 0.0f); Invalidate(); return 0; }
                    if (wParam == VK_RIGHT) { TranslateShape(m_tools.shapePreview, orig,  step, 0.0f); Invalidate(); return 0; }
                    if (wParam == VK_UP)    { TranslateShape(m_tools.shapePreview, orig, 0.0f, -step); Invalidate(); return 0; }
                    if (wParam == VK_DOWN)  { TranslateShape(m_tools.shapePreview, orig, 0.0f,  step); Invalidate(); return 0; }
                }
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
                    case 'C': SelectTool(ToolType::Curve); return 0;
                    case 'N': SelectTool(ToolType::Polygon); return 0;
                    case 'Z': SelectTool(ToolType::Zoom); return 0;
                    case 'X':
                        std::swap(m_tools.primaryColor, m_tools.secondaryColor);
                        if (m_tools.selection.active && m_tools.selection.useTransparentKey) {
                            m_tools.selection.keyColor = m_tools.secondaryColor;
                            m_tools.selection.BumpRevision();
                        }
                        SyncPendingShapeStyle();
                        Invalidate();
                        return 0;
                    default: break;
                }
            }
            return 0;
        }

        case WM_KEYUP:
            if (wParam == VK_SPACE) { m_spaceHeld = false; RefreshCursorNow(); }
            return 0;

        case WM_CLOSE:
            SyncActiveTabMetadata();
            for (int i = 0; i < static_cast<int>(m_tabs.Count()); ++i) {
                CanvasTab* t = m_tabs.GetTab(i);
                bool mod = (i == m_tabs.ActiveIndex()) ? m_state.isModified : (t && t->isModified);
                if (!mod) continue;
                if (i != m_tabs.ActiveIndex()) SwitchToTab(i);
                if (!ConfirmDiscardIfModified()) return 0;
            }
            if (m_state.fullScreen) ToggleFullScreen();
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
            KillTimer(m_hWnd, kTimerSpinRepeat);
            PostQuitMessage(0);
            return 0;

        default:
            break;
    }
    return DefWindowProcW(m_hWnd, msg, wParam, lParam);
}
