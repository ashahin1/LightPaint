#pragma once

#include "pch.hpp"

enum class ThemeMode : int {
    System = 0,
    Light  = 1,
    Dark   = 2
};

struct AppSettings {
    ThemeMode themeMode = ThemeMode::System;
    uint32_t defaultCanvasWidth = 1280;
    uint32_t defaultCanvasHeight = 720;
    bool defaultTransparentBg = false;
    bool showGrid = false;
    bool showRulers = false;
    bool pencilAntiAlias = false;
    bool eyedropperAutoReturn = true;
    std::vector<std::wstring> recentFiles;

    int windowX = CW_USEDEFAULT;
    int windowY = CW_USEDEFAULT;
    int windowW = 1280;
    int windowH = 820;
    bool maximized = false;

    static constexpr size_t kMaxRecentFiles = 10;

    void AddRecentFile(const std::wstring& path);
    void Load();
    void Save() const;

    static std::wstring GetSettingsFilePath();
};
