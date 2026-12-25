#pragma once

#include "pch.hpp"
#include "canvas.hpp"
#include "tools.hpp"

enum class ExportFormat : int {
    Png  = 0,
    Jpeg = 1,
    Bmp  = 2,
    Tiff = 3,
    Gif  = 4,
    Jxr  = 5
};

enum class ExportMatte : int {
    KeepAlpha = 0,
    White     = 1,
    Black     = 2
};

struct ExportFormatInfo {
    ExportFormat format;
    const wchar_t* displayName;
    const wchar_t* shortName;
    const wchar_t* defaultExt;
    const wchar_t* filterSpec;
    GUID containerGuid;
    bool supportsQuality;
    bool supportsAlpha;
};

struct LoadedImage {
    uint32_t width = 0;
    uint32_t height = 0;
    std::vector<uint32_t> straightBgra;
    std::wstring formatName;
    bool canSaveDirectly = false;
    ExportFormat saveFormat = ExportFormat::Png;
};

namespace ImageIO {
    bool EnsureWicInitialized();
    void ShutdownWic();
    IWICImagingFactory* GetWicFactory();

    const std::vector<ExportFormatInfo>& GetExportFormats();
    bool FormatFromExtension(const std::wstring& extLower, ExportFormat& outFmt);
    bool IsSupportedOpenExtension(const std::wstring& extLower);

    // Open image file (including WebP via OS WIC decoder)
    bool LoadFromFile(const std::wstring& path, LoadedImage& outImg);

    // Decode from raw bytes in memory (used for PNG clipboard format & unit tests)
    bool DecodeFromMemory(const uint8_t* data, size_t sizeBytes, LoadedImage& outImg);

    // Encode straight BGRA pixels to memory buffer
    bool EncodeToMemory(const std::vector<uint32_t>& straightBgra, uint32_t width, uint32_t height,
                        ExportFormat format, int quality, ExportMatte matte,
                        std::vector<uint8_t>& outBytes);

    // Atomic disk write
    bool WriteBytesToFileAtomic(const std::wstring& destPath, const std::vector<uint8_t>& bytes);

    // Clipboard (reads/writes both PNG with alpha and CF_DIBV5/CF_DIB)
    bool CopyPixelsToClipboard(HWND hWnd, const std::vector<uint32_t>& straightBgra, uint32_t width, uint32_t height);
    bool PastePixelsFromClipboard(HWND hWnd, uint32_t& outW, uint32_t& outH, std::vector<uint32_t>& outStraightBgra);
    bool CopyTextToClipboard(HWND hWnd, const std::wstring& text);
    bool PasteTextFromClipboard(HWND hWnd, std::wstring& outText);

    // Offscreen D2D/WIC rasterization helpers for crisp alpha shapes & DirectWrite text
    bool RasterizeShape(ID2D1Factory* d2dFactory, Canvas& canvas, const ShapePreview& preview,
                        RECT& outDirtyRect, std::vector<uint32_t>& outBefore, std::vector<uint32_t>& outAfter);
    bool RasterizeText(ID2D1Factory* d2dFactory, IDWriteFactory* dwriteFactory, Canvas& canvas,
                       const TextEditorState& editor,
                       RECT& outDirtyRect, std::vector<uint32_t>& outBefore, std::vector<uint32_t>& outAfter);
}
