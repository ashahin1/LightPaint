#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <winspool.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <wincodec.h>
#include <wrl/client.h>

// DirectX / Direct2D / DirectWrite
#include <d3d11_1.h>
#include <d2d1_1.h>
#include <d2d1_1helper.h>
#include <d2d1_3.h>
#include <dwrite.h>
#include <dxgi1_2.h>

// Standard C++ Library
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwctype>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace PathUtils {
    inline bool FileExists(const std::wstring& path) {
        if (path.empty()) return false;
        DWORD attr = GetFileAttributesW(path.c_str());
        return (attr != INVALID_FILE_ATTRIBUTES) && !(attr & FILE_ATTRIBUTE_DIRECTORY);
    }

    inline std::wstring GetFileName(const std::wstring& path) {
        size_t pos = path.find_last_of(L"\\/");
        return (pos == std::wstring::npos) ? path : path.substr(pos + 1);
    }

    inline std::wstring GetParentDir(const std::wstring& path) {
        size_t pos = path.find_last_of(L"\\/");
        if (pos == std::wstring::npos) return L"";
        if (pos == 2 && path.size() >= 3 && path[1] == L':') return path.substr(0, 3);
        return path.substr(0, pos);
    }

    inline std::wstring GetExtensionLower(const std::wstring& path) {
        std::wstring fn = GetFileName(path);
        size_t dot = fn.rfind(L'.');
        if (dot == std::wstring::npos || dot == 0) return L"";
        std::wstring ext = fn.substr(dot);
        for (auto& ch : ext) ch = static_cast<wchar_t>(std::towlower(ch));
        return ext;
    }

    inline std::wstring GetStem(const std::wstring& path) {
        std::wstring fn = GetFileName(path);
        size_t dot = fn.rfind(L'.');
        return (dot == std::wstring::npos || dot == 0) ? fn : fn.substr(0, dot);
    }
}
