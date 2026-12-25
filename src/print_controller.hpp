#pragma once

#include "pch.hpp"
#include "canvas.hpp"

enum class PrintOrientation { Portrait, Landscape };
enum class PrintScaleMode   { FitToPage, FillPage, ActualSize };
enum class PrintMarginMode  { Normal, Narrow, Borderless };

enum class PrintDropdownState {
    None,
    Printer,
    PaperSize
};

struct PaperPreset {
    short dmPaperCode;
    const wchar_t* name;
    float widthMm;
    float heightMm;
};

struct PrintSettings {
    bool isActive = false;
    std::vector<std::wstring> printers;
    int selectedPrinterIdx = 0;
    int paperPresetIdx = 0;
    PrintOrientation orientation = PrintOrientation::Portrait;
    PrintScaleMode scaleMode = PrintScaleMode::FitToPage;
    PrintMarginMode marginMode = PrintMarginMode::Normal;
    int copies = 1;
    int printerScroll = 0;
    PrintDropdownState openDropdown = PrintDropdownState::None;

    static const std::vector<PaperPreset>& GetPaperPresets();
    void RefreshPrinters();
};

namespace PrintController {
    bool SpoolCanvasToHdc(HDC hdc, const Canvas& canvas, const PrintSettings& settings);
    bool ExecuteDirectPrint(HWND hWnd, const Canvas& canvas, const PrintSettings& settings);
    bool OpenSystemPrintDialog(HWND hWnd, const Canvas& canvas, const PrintSettings& settings);
}
