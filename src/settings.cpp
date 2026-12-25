#include "settings.hpp"

namespace {
    std::wstring GetExeDir() {
        wchar_t exeBuf[MAX_PATH * 2] = {};
        DWORD len = GetModuleFileNameW(nullptr, exeBuf, ARRAYSIZE(exeBuf));
        if (len > 0 && len < ARRAYSIZE(exeBuf)) {
            return PathUtils::GetParentDir(exeBuf);
        }
        return L"";
    }

    std::wstring GetLocalAppDataSettingsDir() {
        wchar_t localAppData[MAX_PATH] = {};
        DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            return std::wstring(localAppData) + L"\\LightPaint";
        }
        return L"";
    }

    std::string WideToUtf8(const std::wstring& s) {
        if (s.empty()) return {};
        int bytes = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
        if (bytes <= 0) return {};
        std::string out(static_cast<size_t>(bytes), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), bytes, nullptr, nullptr);
        return out;
    }

    std::wstring Utf8ToWide(const std::string& s) {
        if (s.empty()) return {};
        int chars = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (chars <= 0) return {};
        std::wstring out(static_cast<size_t>(chars), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), chars);
        return out;
    }

    std::string Trim(std::string s) {
        while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
        size_t start = 0;
        while (start < s.size() && (s[start] == ' ' || s[start] == '\t')) ++start;
        return s.substr(start);
    }
}

bool AppSettings::IsPortableMode() {
    std::wstring exeDir = GetExeDir();
    if (exeDir.empty()) return false;
    return PathUtils::FileExists(exeDir + L"\\settings.ini") ||
           PathUtils::FileExists(exeDir + L"\\portable.txt");
}

std::wstring AppSettings::GetActiveSettingsDir() {
    if (IsPortableMode()) {
        return GetExeDir();
    }
    return GetLocalAppDataSettingsDir();
}

std::wstring AppSettings::GetSettingsFilePath() {
    std::wstring dir = GetActiveSettingsDir();
    if (dir.empty()) return L"";
    return dir + L"\\settings.ini";
}

void AppSettings::AddRecentFile(const std::wstring& path) {
    if (!keepRecentHistory || path.empty()) return;
    recentFiles.erase(std::remove_if(recentFiles.begin(), recentFiles.end(),
        [&](const std::wstring& existing) { return _wcsicmp(existing.c_str(), path.c_str()) == 0; }),
        recentFiles.end());
    recentFiles.insert(recentFiles.begin(), path);
    if (recentFiles.size() > kMaxRecentFiles) {
        recentFiles.resize(kMaxRecentFiles);
    }
}

void AppSettings::ResetToDefaults() {
    themeMode = ThemeMode::System;
    defaultCanvasWidth = 1280;
    defaultCanvasHeight = 720;
    defaultTransparentBg = false;
    showGrid = false;
    showRulers = false;
    pencilAntiAlias = false;
    eyedropperAutoReturn = true;
    alwaysShowTabBar = false;
    defaultEraserMode = 0;
    defaultFillTolerance = 12;
    undoLimitMb = 128;
    keepRecentHistory = true;
}

void AppSettings::Load() {
    LoadFromFile(GetSettingsFilePath());
}

bool AppSettings::LoadFromFile(const std::wstring& path) {
    if (path.empty()) return false;

    HANDLE hFile = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER size = {};
    if (!GetFileSizeEx(hFile, &size) || size.QuadPart <= 0 || size.QuadPart > 1024 * 1024) {
        CloseHandle(hFile);
        return false;
    }

    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD readBytes = 0;
    BOOL ok = ReadFile(hFile, data.data(), static_cast<DWORD>(data.size()), &readBytes, nullptr);
    CloseHandle(hFile);
    if (!ok) return false;

    recentFiles.clear();
    recentColors.clear();
    size_t pos = 0;
    while (pos < data.size()) {
        size_t nl = data.find('\n', pos);
        std::string line = (nl == std::string::npos) ? data.substr(pos) : data.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? data.size() : nl + 1;

        line = Trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = Trim(line.substr(0, eq));
        std::string val = Trim(line.substr(eq + 1));

        if (key == "theme") {
            int t = atoi(val.c_str());
            if (t >= 0 && t <= 2) themeMode = static_cast<ThemeMode>(t);
        } else if (key == "default_width") {
            int w = atoi(val.c_str());
            if (w >= 1 && w <= 16384) defaultCanvasWidth = static_cast<uint32_t>(w);
        } else if (key == "default_height") {
            int h = atoi(val.c_str());
            if (h >= 1 && h <= 16384) defaultCanvasHeight = static_cast<uint32_t>(h);
        } else if (key == "default_transparent") {
            defaultTransparentBg = (val == "1" || val == "true");
        } else if (key == "show_grid") {
            showGrid = (val == "1" || val == "true");
        } else if (key == "show_rulers") {
            showRulers = (val == "1" || val == "true");
        } else if (key == "pencil_aa") {
            pencilAntiAlias = (val == "1" || val == "true");
        } else if (key == "eyedropper_auto_return") {
            eyedropperAutoReturn = (val == "1" || val == "true");
        } else if (key == "always_show_tab_bar") {
            alwaysShowTabBar = (val == "1" || val == "true");
        } else if (key == "default_eraser_mode") {
            defaultEraserMode = std::clamp(atoi(val.c_str()), 0, 1);
        } else if (key == "default_fill_tolerance") {
            defaultFillTolerance = std::clamp(atoi(val.c_str()), 0, 100);
        } else if (key == "undo_limit_mb") {
            undoLimitMb = std::clamp(atoi(val.c_str()), 32, 512);
        } else if (key == "keep_recent_history") {
            keepRecentHistory = (val == "1" || val == "true");
        } else if (key == "win_x") {
            windowX = atoi(val.c_str());
        } else if (key == "win_y") {
            windowY = atoi(val.c_str());
        } else if (key == "win_w") {
            int w = atoi(val.c_str());
            if (w >= 400) windowW = w;
        } else if (key == "win_h") {
            int h = atoi(val.c_str());
            if (h >= 300) windowH = h;
        } else if (key == "maximized") {
            maximized = (val == "1" || val == "true");
        } else if (key == "recent") {
            std::wstring wp = Utf8ToWide(val);
            if (!wp.empty() && recentFiles.size() < kMaxRecentFiles) {
                recentFiles.push_back(std::move(wp));
            }
        } else if (key == "recent_color") {
            if (!val.empty() && recentColors.size() < kMaxRecentColors) {
                char* endPtr = nullptr;
                unsigned long parsed = strtoul(val.c_str(), &endPtr, 16);
                if (endPtr && endPtr != val.c_str()) {
                    recentColors.push_back(static_cast<uint32_t>(parsed));
                }
            }
        }
    }
    return true;
}

void AppSettings::Save() const {
    std::wstring path = GetSettingsFilePath();
    if (path.empty()) return;
    std::wstring dir = PathUtils::GetParentDir(path);
    if (!dir.empty()) CreateDirectoryW(dir.c_str(), nullptr);
    SaveToFile(path);
}

bool AppSettings::SaveToFile(const std::wstring& path) const {
    if (path.empty()) return false;
    std::wstring dir = PathUtils::GetParentDir(path);
    if (!dir.empty()) CreateDirectoryW(dir.c_str(), nullptr);

    std::string out;
    out += "[LightPaint]\r\n";
    out += "theme=" + std::to_string(static_cast<int>(themeMode)) + "\r\n";
    out += "default_width=" + std::to_string(defaultCanvasWidth) + "\r\n";
    out += "default_height=" + std::to_string(defaultCanvasHeight) + "\r\n";
    out += "default_transparent=" + std::string(defaultTransparentBg ? "1" : "0") + "\r\n";
    out += "show_grid=" + std::string(showGrid ? "1" : "0") + "\r\n";
    out += "show_rulers=" + std::string(showRulers ? "1" : "0") + "\r\n";
    out += "pencil_aa=" + std::string(pencilAntiAlias ? "1" : "0") + "\r\n";
    out += "eyedropper_auto_return=" + std::string(eyedropperAutoReturn ? "1" : "0") + "\r\n";
    out += "always_show_tab_bar=" + std::string(alwaysShowTabBar ? "1" : "0") + "\r\n";
    out += "default_eraser_mode=" + std::to_string(std::clamp(defaultEraserMode, 0, 1)) + "\r\n";
    out += "default_fill_tolerance=" + std::to_string(std::clamp(defaultFillTolerance, 0, 100)) + "\r\n";
    out += "undo_limit_mb=" + std::to_string(std::clamp(undoLimitMb, 32, 512)) + "\r\n";
    out += "keep_recent_history=" + std::string(keepRecentHistory ? "1" : "0") + "\r\n";
    if (windowX != CW_USEDEFAULT) out += "win_x=" + std::to_string(windowX) + "\r\n";
    if (windowY != CW_USEDEFAULT) out += "win_y=" + std::to_string(windowY) + "\r\n";
    out += "win_w=" + std::to_string(windowW) + "\r\n";
    out += "win_h=" + std::to_string(windowH) + "\r\n";
    out += "maximized=" + std::string(maximized ? "1" : "0") + "\r\n";
    for (const auto& rf : recentFiles) {
        out += "recent=" + WideToUtf8(rf) + "\r\n";
    }
    for (size_t i = 0; i < recentColors.size() && i < kMaxRecentColors; ++i) {
        char hexBuf[16] = {};
        snprintf(hexBuf, sizeof(hexBuf), "%08X", recentColors[i]);
        out += "recent_color=" + std::string(hexBuf) + "\r\n";
    }

    std::wstring tmpPath = path + L".tmp";
    HANDLE hFile = CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    DWORD written = 0;
    BOOL ok = WriteFile(hFile, out.data(), static_cast<DWORD>(out.size()), &written, nullptr);
    FlushFileBuffers(hFile);
    CloseHandle(hFile);
    if (ok && written == out.size()) {
        return MoveFileExW(tmpPath.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    }
    DeleteFileW(tmpPath.c_str());
    return false;
}
