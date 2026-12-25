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
    bool alwaysShowTabBar = false;
    int defaultEraserMode = 0; // 0 = Alpha=0 Transparent, 1 = Color 2
    int defaultFillTolerance = 12; // 0..100
    int undoLimitMb = 128; // 32..512
    bool keepRecentHistory = true;
    std::vector<std::wstring> recentFiles;
    std::vector<uint32_t> recentColors;

    int windowX = CW_USEDEFAULT;
    int windowY = CW_USEDEFAULT;
    int windowW = 1280;
    int windowH = 820;
    bool maximized = false;

    static constexpr size_t kMaxRecentFiles = 10;
    static constexpr size_t kMaxRecentColors = 6;

    void AddRecentFile(const std::wstring& path);
    void ResetToDefaults();
    void Load();
    void Save() const;
    bool LoadFromFile(const std::wstring& filePath);
    bool SaveToFile(const std::wstring& filePath) const;

    static bool IsPortableMode();
    static std::wstring GetActiveSettingsDir();
    static std::wstring GetSettingsFilePath();
};
