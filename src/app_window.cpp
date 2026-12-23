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
    m_currentPath.clear();
    m_canSaveDirectly = false;
    m_currentSaveFormat = ExportFormat::Png;
    m_renderer.InvalidateCanvasBitmap();
    ResetViewFit();
    MarkModified(false);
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
    MarkModified(false);
}

void AppWindow::DoUndo() {
    CommitTextEditor();
    CommitFloatingSelection();
    if (m_history.Undo(m_canvas)) {
        MarkModified(true);
        Invalidate();
    }
}

void AppWindow::DoRedo() {
    CommitTextEditor();
    CommitFloatingSelection();
    if (m_history.Redo(m_canvas)) {
        MarkModified(true);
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
    std::vector<uint32_t> before = sel.pixels;
    m_canvas.ClearRegion(rc, clearCol);
    std::vector<uint32_t> after;
    m_canvas.CopyRegion(rc, after);
    m_history.PushPatch(rc, std::move(before), std::move(after));
    sel.lifted = true;
    MarkModified(true);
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
        if (dstRc.left < dstRc.right && dstRc.top < dstRc.bottom) {
            std::vector<uint32_t> before, after;
            m_canvas.CopyRegion(dstRc, before);
            m_canvas.CompositeRegion(sel.x, sel.y, sel.w, sel.h, sel.pixels,
                                     sel.useTransparentKey, sel.keyColor);
            m_canvas.CopyRegion(dstRc, after);
            m_history.PushPatch(dstRc, std::move(before), std::move(after));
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

    m_tools.activeTool = ToolType::Select;
    auto& sel = m_tools.selection;
    sel.active = true;
    sel.lifted = true;
    sel.x = 0;
    sel.y = 0;
    sel.w = static_cast<int>(pw);
    sel.h = static_cast<int>(ph);
    sel.pixels = std::move(pix);
    sel.useTransparentKey = m_tools.transparentSelection;
    sel.keyColor = m_tools.secondaryColor;
    MarkModified(true);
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
    rm.activeField = 0;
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
        if (idx == 0) m_tools.brushSize = 1.0f + t * 159.0f;
        else if (idx == 1) m_tools.brushOpacity = t;
        else if (idx == 2) m_tools.brushHardness = t;
    } else if (at == ToolType::Eraser) {
        m_tools.eraserSize = 1.0f + t * 159.0f;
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

void AppWindow::ShowMenuPopup(UiHitId menuId, const D2D1_RECT_F& btnRect) {
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    if (menuId == UiHitId::MenuFile) {
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_NEW,    L"&New Canvas...\tCtrl+N");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_OPEN,   L"&Open...\tCtrl+O");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_RECENT, L"&Recent Files...\tCtrl+R");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_SAVE,   L"&Save\tCtrl+S");
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_SAVEAS, L"Save &As / Export...\tCtrl+Shift+S");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_PRINT,  L"&Print...\tCtrl+P");
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, IDM_FILE_EXIT,   L"E&xit\tAlt+F4");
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
        case IDM_FILE_NEW:    OpenNewModal(); break;
        case IDM_FILE_OPEN:   OpenFileDialog(); break;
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
                        L"LightPaint v1.0\n\nUltra-fast, portable, zero-dependency Windows Paint alternative.\n"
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

        case UiHitId::ToolBtn: {
            ToolType next = static_cast<ToolType>(hit.itemIndex);
            if (m_tools.activeTool == ToolType::Text && next != ToolType::Text) CommitTextEditor();
            if (m_tools.activeTool == ToolType::Select && next != ToolType::Select) CommitFloatingSelection();
            if (next != ToolType::Eyedropper) m_tools.previousTool = next;
            m_tools.activeTool = next;
            Invalidate();
            break;
        }
        case UiHitId::CtxToggle1:
            if (m_tools.activeTool == ToolType::Eraser) m_tools.eraserRound = !m_tools.eraserRound;
            else if (IsShapeTool(m_tools.activeTool)) m_tools.shapeStyle = static_cast<ShapeStyle>(hit.itemIndex);
            else if (m_tools.activeTool == ToolType::Select) m_tools.transparentSelection = !m_tools.transparentSelection;
            else if (m_tools.activeTool == ToolType::Text) m_tools.textEditor.bold = !m_tools.textEditor.bold;
            Invalidate();
            break;
        case UiHitId::CtxToggle2:
            if (m_tools.activeTool == ToolType::Eraser)
                m_tools.eraserMode = (m_tools.eraserMode == EraserMode::Transparent) ? EraserMode::SecondaryColor : EraserMode::Transparent;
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
        case UiHitId::CtxFontCycle: {
            const auto& fams = ToolState::GetFontFamilies();
            size_t idx = 0;
            for (size_t i = 0; i < fams.size(); ++i) if (fams[i] == m_tools.textEditor.fontFamily) idx = (i + 1) % fams.size();
            m_tools.textEditor.fontFamily = fams[idx];
            Invalidate();
            break;
        }
        case UiHitId::CtxSizeMinus:
            m_tools.textEditor.fontSize = std::max(8.0f, m_tools.textEditor.fontSize - 2.0f);
            Invalidate();
            break;
        case UiHitId::CtxSizePlus:
            m_tools.textEditor.fontSize = std::min(200.0f, m_tools.textEditor.fontSize + 2.0f);
            Invalidate();
            break;
        case UiHitId::ColorSlot1: m_tools.editingColorSlot = 0; Invalidate(); break;
        case UiHitId::ColorSlot2: m_tools.editingColorSlot = 1; Invalidate(); break;
        case UiHitId::ColorSwap:
            std::swap(m_tools.primaryColor, m_tools.secondaryColor);
            if (m_tools.textEditor.active) m_tools.textEditor.color = m_tools.primaryColor;
            Invalidate();
            break;
        case UiHitId::PaletteSwatch: {
            const auto& pal = ToolState::GetDefaultPalette();
            if (hit.itemIndex >= 0 && hit.itemIndex < static_cast<int>(pal.size())) {
                uint32_t c = pal[hit.itemIndex];
                if (rightButton || m_tools.editingColorSlot == 1) m_tools.secondaryColor = c;
                else m_tools.primaryColor = c;
                if (m_tools.textEditor.active && !rightButton && m_tools.editingColorSlot == 0) {
                    m_tools.textEditor.color = c;
                }
                Invalidate();
            }
            break;
        }
        case UiHitId::ColorEditBtn:   OpenColorPicker(); break;
        case UiHitId::StatusGrid:
            m_state.showGrid = !m_state.showGrid;
            m_settings.showGrid = m_state.showGrid;
            m_settings.Save();
            Invalidate();
            break;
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
            if (m_tools.editingColorSlot == 0) {
                m_tools.primaryColor = col;
                if (m_tools.textEditor.active) m_tools.textEditor.color = col;
            } else {
                m_tools.secondaryColor = col;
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
            if (rm.activeField == 1 && !rm.editBuffer.empty()) {
                uint32_t v = std::clamp<uint32_t>(_wtoi(rm.editBuffer.c_str()), 1, rm.unitPercent ? 1000 : 16384);
                rm.width = v;
                if (rm.lockAspect) {
                    if (rm.unitPercent) rm.height = v;
                    else rm.height = std::max<uint32_t>(1, static_cast<uint32_t>(static_cast<double>(v) * rm.origH / rm.origW + 0.5));
                }
            } else if (rm.activeField == 2 && !rm.editBuffer.empty()) {
                uint32_t v = std::clamp<uint32_t>(_wtoi(rm.editBuffer.c_str()), 1, rm.unitPercent ? 1000 : 16384);
                rm.height = v;
                if (rm.lockAspect) {
                    if (rm.unitPercent) rm.width = v;
                    else rm.width = std::max<uint32_t>(1, static_cast<uint32_t>(static_cast<double>(v) * rm.origW / rm.origH + 0.5));
                }
            }
            rm.activeField = 0; rm.editBuffer.clear();
        };
        if (hit.id == UiHitId::ResizeClose) { CloseModal(); return; }
        if (hit.id == UiHitId::ResizeModeImage)  { rm.resizeImage = true; Invalidate(); }
        else if (hit.id == UiHitId::ResizeModeCanvas) { rm.resizeImage = false; Invalidate(); }
        else if (hit.id == UiHitId::ResizeUnitPx && rm.unitPercent) {
            commitField();
            rm.unitPercent = false;
            rm.width = std::max<uint32_t>(1, static_cast<uint32_t>(rm.origW * (rm.width / 100.0) + 0.5));
            rm.height = std::max<uint32_t>(1, static_cast<uint32_t>(rm.origH * (rm.height / 100.0) + 0.5));
            Invalidate();
        } else if (hit.id == UiHitId::ResizeUnitPct && !rm.unitPercent) {
            commitField();
            rm.unitPercent = true;
            rm.width = std::max<uint32_t>(1, static_cast<uint32_t>((rm.width * 100.0) / rm.origW + 0.5));
            rm.height = std::max<uint32_t>(1, static_cast<uint32_t>((rm.height * 100.0) / rm.origH + 0.5));
            Invalidate();
        } else if (hit.id == UiHitId::ResizeLock) { rm.lockAspect = !rm.lockAspect; Invalidate(); }
        else if (hit.id == UiHitId::ResizeBicubic) { rm.bicubic = true; Invalidate(); }
        else if (hit.id == UiHitId::ResizeNearest) { rm.bicubic = false; Invalidate(); }
        else if (hit.id == UiHitId::ResizeWBox) { commitField(); rm.activeField = 1; rm.editBuffer = std::to_wstring(rm.width); Invalidate(); }
        else if (hit.id == UiHitId::ResizeHBox) { commitField(); rm.activeField = 2; rm.editBuffer = std::to_wstring(rm.height); Invalidate(); }
        else if (hit.id == UiHitId::ResizeApply) {
            commitField();
            uint32_t nw = rm.unitPercent ? std::max<uint32_t>(1, static_cast<uint32_t>(rm.origW * (rm.width / 100.0) + 0.5)) : rm.width;
            uint32_t nh = rm.unitPercent ? std::max<uint32_t>(1, static_cast<uint32_t>(rm.origH * (rm.height / 100.0) + 0.5)) : rm.height;
            nw = std::clamp<uint32_t>(nw, 1, 8192);
            nh = std::clamp<uint32_t>(nh, 1, 8192);
            PushFullAndTransform([&]() {
                if (rm.resizeImage) m_canvas.ResizeImage(nw, nh, rm.bicubic);
                else m_canvas.ResizeCanvas(nw, nh, 0x00000000u);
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
        auto& buf = m_state.resizeModal.editBuffer;
        if (ch == L'\b') { if (!buf.empty()) buf.pop_back(); }
        else if (ch >= L'0' && ch <= L'9' && buf.size() < 5) buf.push_back(ch);
        Invalidate();
    }
}

void AppWindow::HandleModalKeyDown(WPARAM vk) {
    if (vk == VK_ESCAPE) { CloseModal(); return; }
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
            if (rightButton) m_tools.secondaryColor = sampled;
            else m_tools.primaryColor = sampled;
            m_tools.activeTool = m_tools.previousTool;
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

    if (m_tools.activeTool == ToolType::Pencil) {
        m_isDrawing = true;
        m_drawRightButton = rightButton;
        m_lastDrawX = static_cast<float>(ix);
        m_lastDrawY = static_cast<float>(iy);
        m_canvas.BeginStroke(false);
        m_canvas.DrawPencilSegment(ix, iy, ix, iy, col, m_tools.pencilSize);
        SetCapture(m_hWnd);
        Invalidate();
        return;
    }

    if (m_tools.activeTool == ToolType::Brush) {
        m_isDrawing = true;
        m_drawRightButton = rightButton;
        m_lastDrawX = cx;
        m_lastDrawY = cy;
        m_canvas.BeginStroke(false);
        m_canvas.DrawBrushSegment(cx, cy, cx, cy, col, m_tools.brushSize, m_tools.brushHardness, m_tools.brushOpacity);
        SetCapture(m_hWnd);
        Invalidate();
        return;
    }

    if (m_tools.activeTool == ToolType::Eraser) {
        m_isDrawing = true;
        m_drawRightButton = rightButton;
        m_lastDrawX = cx;
        m_lastDrawY = cy;
        bool toTrans = (m_tools.eraserMode == EraserMode::Transparent);
        m_canvas.BeginStroke(toTrans);
        m_canvas.DrawEraserSegment(cx, cy, cx, cy, m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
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
            LiftFloatingSelectionIfNeeded();
            m_draggingSelMove = true;
            m_selDragStartX = ix;
            m_selDragStartY = iy;
            m_selOrigX = sel.x;
            m_selOrigY = sel.y;
            SetCapture(m_hWnd);
            return;
        }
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
        if (h == 2 || h == 3 || h == 4) r.right = std::max(1, cw + dx);
        if (h == 4 || h == 5 || h == 6) r.bottom = std::max(1, ch + dy);
        m_state.resizePreviewRect = r;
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
            m_canvas.DrawPencilSegment(static_cast<int>(m_lastDrawX), static_cast<int>(m_lastDrawY), ix, iy, col, m_tools.pencilSize);
            m_lastDrawX = static_cast<float>(ix);
            m_lastDrawY = static_cast<float>(iy);
        } else if (m_tools.activeTool == ToolType::Brush) {
            m_canvas.DrawBrushSegment(m_lastDrawX, m_lastDrawY, cx, cy, col, m_tools.brushSize, m_tools.brushHardness, m_tools.brushOpacity);
            m_lastDrawX = cx;
            m_lastDrawY = cy;
        } else if (m_tools.activeTool == ToolType::Eraser) {
            bool toTrans = (m_tools.eraserMode == EraserMode::Transparent);
            m_canvas.DrawEraserSegment(m_lastDrawX, m_lastDrawY, cx, cy, m_tools.eraserSize, m_tools.eraserRound, toTrans, m_tools.secondaryColor);
            m_lastDrawX = cx;
            m_lastDrawY = cy;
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
        uint32_t nw = std::clamp<uint32_t>(static_cast<uint32_t>(m_state.resizePreviewRect.right), 1, 8192);
        uint32_t nh = std::clamp<uint32_t>(static_cast<uint32_t>(m_state.resizePreviewRect.bottom), 1, 8192);
        m_canvasResizeHandle = -1;
        m_state.resizingCanvas = false;
        ReleaseCapture();
        if (nw != m_canvas.GetWidth() || nh != m_canvas.GetHeight()) {
            PushFullAndTransform([&]() { m_canvas.ResizeCanvas(nw, nh, 0x00000000u); });
        }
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

        case WM_TIMER:
            if (wParam == kTimerCaret) {
                if (m_tools.textEditor.active || m_state.colorPicker.editingHex) {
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
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            m_state.mousePt = pt;
            D2D1_RECT_F vp = m_renderer.GetViewportRect();
            m_state.mouseInViewport = (pt.y >= vp.top && pt.y < vp.bottom);

            if (m_state.colorPicker.draggingPart > 0) { UpdateColorPickerFromPoint(pt, m_state.colorPicker.draggingPart); return 0; }
            if (m_state.exportModal.draggingQuality)  { UpdateExportQualitySlider(pt); return 0; }
            if (m_draggingSliderIdx == 10)            { UpdateStatusZoomSlider(pt); return 0; }
            if (m_draggingSliderIdx >= 0)             { UpdateContextSlider(pt, m_draggingSliderIdx); return 0; }
            if (m_isPanning) {
                m_state.panX += static_cast<float>(pt.x - m_lastPanPt.x);
                m_state.panY += static_cast<float>(pt.y - m_lastPanPt.y);
                m_lastPanPt = pt;
                Invalidate();
                return 0;
            }
            HandleCanvasMouseMove(pt);
            Invalidate();
            return 0;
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
            if (hit.id == UiHitId::SelHandle && !right && m_tools.selection.active) {
                LiftFloatingSelectionIfNeeded();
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
            if (pt.y >= vp.top && pt.y < vp.bottom) {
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
            if (m_draggingSliderIdx >= 0)             { m_draggingSliderIdx = -1; ReleaseCapture(); return 0; }
            if (m_isPanning)                          { m_isPanning = false; ReleaseCapture(); return 0; }
            HandleCanvasMouseUp(pt);
            return 0;
        }

        case WM_MOUSEWHEEL: {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(m_hWnd, &pt);
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                SetZoomCentered(delta > 0 ? m_state.zoom * 1.18f : m_state.zoom / 1.18f, pt);
            } else if (GetKeyState(VK_SHIFT) & 0x8000) {
                m_state.panX += (delta > 0) ? 48.0f : -48.0f;
                Invalidate();
            } else {
                m_state.panY += (delta > 0) ? 48.0f : -48.0f;
                Invalidate();
            }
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
                    if (GetKeyState(VK_CONTROL) & 0x8000) CommitTextEditor();
                    else { ed.text.insert(ed.caretPos, L"\n"); ++ed.caretPos; }
                } else if (ch >= 32) {
                    ed.text.insert(ed.caretPos, 1, ch);
                    ++ed.caretPos;
                }
                Invalidate();
                return 0;
            }
            return 0;
        }

        case WM_KEYDOWN: {
            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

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
                else if (m_tools.selection.active) CommitFloatingSelection();
                Invalidate();
                return 0;
            }

            if (m_tools.textEditor.active) {
                auto& ed = m_tools.textEditor;
                if (wParam == VK_LEFT && ed.caretPos > 0) { --ed.caretPos; Invalidate(); return 0; }
                if (wParam == VK_RIGHT && ed.caretPos < ed.text.size()) { ++ed.caretPos; Invalidate(); return 0; }
                if (wParam == VK_DELETE && ed.caretPos < ed.text.size()) { ed.text.erase(ed.caretPos, 1); Invalidate(); return 0; }
                if (ctrl && wParam == 'V') { PasteFromClipboard(); return 0; }
                return 0;
            }

            if (ctrl) {
                switch (wParam) {
                    case 'N': OpenNewModal(); return 0;
                    case 'O': OpenFileDialog(); return 0;
                    case 'S': SaveDocument(shift); return 0;
                    case 'P': OpenPrintModal(); return 0;
                    case 'R': OpenRecentModal(); return 0;
                    case 'Z': DoUndo(); return 0;
                    case 'Y': DoRedo(); return 0;
                    case 'C': CopySelectionOrCanvas(false); return 0;
                    case 'X': CopySelectionOrCanvas(true); return 0;
                    case 'V': PasteFromClipboard(); return 0;
                    case 'A': SelectAll(); return 0;
                    case 'E': OpenResizeModal(); return 0;
                    case 'G': HandleMenuCommand(IDM_VIEW_GRID); return 0;
                    case VK_OEM_PLUS: case VK_ADD: HandleMenuCommand(IDM_VIEW_ZOOMIN); return 0;
                    case VK_OEM_MINUS: case VK_SUBTRACT: HandleMenuCommand(IDM_VIEW_ZOOMOUT); return 0;
                    case '0': ResetViewFit(); return 0;
                    case '1': HandleMenuCommand(IDM_VIEW_ZOOM100); return 0;
                    default: break;
                }
            } else if (wParam == VK_DELETE && m_tools.selection.active) {
                DeleteSelection();
                return 0;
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
