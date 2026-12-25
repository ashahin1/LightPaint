#include "print_controller.hpp"

const std::vector<PaperPreset>& PrintSettings::GetPaperPresets() {
    static const std::vector<PaperPreset> kPresets = {
        { DMPAPER_A4,      L"A4 (210 x 297 mm)",      210.0f, 297.0f },
        { DMPAPER_LETTER,  L"Letter (8.5 x 11 in)",   215.9f, 279.4f },
        { DMPAPER_LEGAL,   L"Legal (8.5 x 14 in)",    215.9f, 355.6f },
        { DMPAPER_A3,      L"A3 (297 x 420 mm)",      297.0f, 420.0f },
        { DMPAPER_A5,      L"A5 (148 x 210 mm)",      148.0f, 210.0f },
        { DMPAPER_USER,    L"4 x 6 in Photo",         101.6f, 152.4f },
        { DMPAPER_USER,    L"5 x 7 in Photo",         127.0f, 177.8f },
        { DMPAPER_USER,    L"8 x 10 in Photo",        203.2f, 254.0f },
    };
    return kPresets;
}

void PrintSettings::RefreshPrinters() {
    printers.clear();
    selectedPrinterIdx = 0;

    DWORD defaultSize = 0;
    GetDefaultPrinterW(nullptr, &defaultSize);
    std::wstring defaultName;
    if (defaultSize > 0) {
        defaultName.resize(defaultSize);
        if (GetDefaultPrinterW(defaultName.data(), &defaultSize)) {
            while (!defaultName.empty() && defaultName.back() == L'\0') defaultName.pop_back();
        } else {
            defaultName.clear();
        }
    }

    DWORD needed = 0, returned = 0;
    EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 2, nullptr, 0, &needed, &returned);
    if (needed > 0) {
        std::vector<BYTE> buffer(needed);
        if (EnumPrintersW(PRINTER_ENUM_LOCAL | PRINTER_ENUM_CONNECTIONS, nullptr, 2,
                          buffer.data(), needed, &needed, &returned)) {
            auto* info = reinterpret_cast<const PRINTER_INFO_2W*>(buffer.data());
            for (DWORD i = 0; i < returned; ++i) {
                if (info[i].pPrinterName && *info[i].pPrinterName) {
                    if (!defaultName.empty() && _wcsicmp(info[i].pPrinterName, defaultName.c_str()) == 0) {
                        selectedPrinterIdx = static_cast<int>(printers.size());
                    }
                    printers.emplace_back(info[i].pPrinterName);
                }
            }
        }
    }
    if (printers.empty()) {
        printers.push_back(L"No printers found");
    }
}

namespace PrintController {

bool SpoolCanvasToHdc(HDC hdc, const Canvas& canvas, const PrintSettings& settings) {
    if (!hdc || canvas.IsEmpty()) return false;

    int pageW = GetDeviceCaps(hdc, HORZRES);
    int pageH = GetDeviceCaps(hdc, VERTRES);
    int dpiX = std::max(1, GetDeviceCaps(hdc, LOGPIXELSX));
    int dpiY = std::max(1, GetDeviceCaps(hdc, LOGPIXELSY));
    if (pageW <= 0 || pageH <= 0) return false;

    float marginInch = 0.5f;
    if (settings.marginMode == PrintMarginMode::Narrow) marginInch = 0.25f;
    else if (settings.marginMode == PrintMarginMode::Borderless) marginInch = 0.0f;

    int mx = static_cast<int>(marginInch * dpiX);
    int my = static_cast<int>(marginInch * dpiY);
    int availW = std::max(1, pageW - mx * 2);
    int availH = std::max(1, pageH - my * 2);

    float imgW = static_cast<float>(canvas.GetWidth());
    float imgH = static_cast<float>(canvas.GetHeight());
    float dstW = availW * 1.0f;
    float dstH = availH * 1.0f;

    if (settings.scaleMode == PrintScaleMode::FitToPage) {
        float scale = std::min(availW / imgW, availH / imgH);
        dstW = imgW * scale;
        dstH = imgH * scale;
    } else if (settings.scaleMode == PrintScaleMode::FillPage) {
        float scale = std::max(availW / imgW, availH / imgH);
        dstW = imgW * scale;
        dstH = imgH * scale;
    } else {
        // Actual Size assuming 96 DPI screen image
        dstW = imgW * (dpiX / 96.0f);
        dstH = imgH * (dpiY / 96.0f);
    }

    int dx = mx + static_cast<int>((availW - dstW) * 0.5f);
    int dy = my + static_cast<int>((availH - dstH) * 0.5f);
    int dw = std::max(1, static_cast<int>(dstW + 0.5f));
    int dh = std::max(1, static_cast<int>(dstH + 0.5f));

    // Flatten transparency over pure white paper
    const auto& src = canvas.GetPixels();
    std::vector<uint32_t> flat(src.size());
    for (size_t i = 0; i < src.size(); ++i) {
        flat[i] = Pixel::FlattenOver(src[i], Pixel::MakeBgra(255, 255, 255, 255));
    }

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(canvas.GetWidth());
    bmi.bmiHeader.biHeight = -static_cast<LONG>(canvas.GetHeight()); // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    SetStretchBltMode(hdc, HALFTONE);
    SetBrushOrgEx(hdc, 0, 0, nullptr);

    int saved = SaveDC(hdc);
    IntersectClipRect(hdc, mx, my, mx + availW, my + availH);
    int res = StretchDIBits(hdc, dx, dy, dw, dh,
                            0, 0, static_cast<int>(canvas.GetWidth()), static_cast<int>(canvas.GetHeight()),
                            flat.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
    RestoreDC(hdc, saved);
    return res != GDI_ERROR;
}

bool ExecuteDirectPrint(HWND hWnd, const Canvas& canvas, const PrintSettings& settings) {
    if (canvas.IsEmpty() || settings.printers.empty()) return false;
    int idx = std::clamp(settings.selectedPrinterIdx, 0, static_cast<int>(settings.printers.size()) - 1);
    const std::wstring& printerName = settings.printers[idx];
    if (printerName == L"No printers found") {
        MessageBoxW(hWnd, L"No printers are installed on this system.", L"LightPaint - Print", MB_OK | MB_ICONWARNING);
        return false;
    }

    HANDLE hPrinter = nullptr;
    if (!OpenPrinterW(const_cast<LPWSTR>(printerName.c_str()), &hPrinter, nullptr)) {
        MessageBoxW(hWnd, L"Failed to open the selected printer.", L"LightPaint - Print", MB_OK | MB_ICONERROR);
        return false;
    }

    LONG dmSize = DocumentPropertiesW(hWnd, hPrinter, const_cast<LPWSTR>(printerName.c_str()), nullptr, nullptr, 0);
    std::vector<BYTE> dmBuf;
    DEVMODEW* dm = nullptr;
    if (dmSize > 0) {
        dmBuf.resize(static_cast<size_t>(dmSize));
        dm = reinterpret_cast<DEVMODEW*>(dmBuf.data());
        DocumentPropertiesW(hWnd, hPrinter, const_cast<LPWSTR>(printerName.c_str()), dm, nullptr, DM_OUT_BUFFER);
        dm->dmFields |= DM_ORIENTATION | DM_COPIES;
        dm->dmOrientation = (settings.orientation == PrintOrientation::Landscape) ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
        dm->dmCopies = static_cast<short>(std::clamp(settings.copies, 1, 99));

        const auto& presets = PrintSettings::GetPaperPresets();
        int pIdx = std::clamp(settings.paperPresetIdx, 0, static_cast<int>(presets.size()) - 1);
        if (presets[pIdx].dmPaperCode != DMPAPER_USER) {
            dm->dmFields |= DM_PAPERSIZE;
            dm->dmPaperSize = presets[pIdx].dmPaperCode;
        } else {
            dm->dmFields |= DM_PAPERSIZE | DM_PAPERWIDTH | DM_PAPERLENGTH;
            dm->dmPaperSize = DMPAPER_USER;
            dm->dmPaperWidth  = static_cast<short>(presets[pIdx].widthMm * 10.0f + 0.5f);
            dm->dmPaperLength = static_cast<short>(presets[pIdx].heightMm * 10.0f + 0.5f);
        }
        DocumentPropertiesW(hWnd, hPrinter, const_cast<LPWSTR>(printerName.c_str()), dm, dm, DM_IN_BUFFER | DM_OUT_BUFFER);
    }
    ClosePrinter(hPrinter);

    HDC hdc = CreateDCW(L"WINSPOOL", printerName.c_str(), nullptr, dm);
    if (!hdc) {
        MessageBoxW(hWnd, L"Failed to create printer device context.", L"LightPaint - Print", MB_OK | MB_ICONERROR);
        return false;
    }

    DOCINFOW di = {};
    di.cbSize = sizeof(di);
    di.lpszDocName = L"LightPaint Image";
    bool ok = false;
    if (StartDocW(hdc, &di) > 0) {
        if (StartPage(hdc) > 0) {
            ok = SpoolCanvasToHdc(hdc, canvas, settings);
            EndPage(hdc);
        }
        EndDoc(hdc);
    }
    DeleteDC(hdc);
    return ok;
}

bool OpenSystemPrintDialog(HWND hWnd, const Canvas& canvas, const PrintSettings& settings) {
    PRINTDLGW pd = {};
    pd.lStructSize = sizeof(pd);
    pd.hwndOwner = hWnd;
    pd.Flags = PD_RETURNDC | PD_USEDEVMODECOPIESANDCOLLATE | PD_NOSELECTION | PD_NOPAGENUMS;
    pd.nCopies = static_cast<WORD>(std::clamp(settings.copies, 1, 99));

    if (!PrintDlgW(&pd) || !pd.hDC) return false;

    DOCINFOW di = {};
    di.cbSize = sizeof(di);
    di.lpszDocName = L"LightPaint Image";
    bool ok = false;
    if (StartDocW(pd.hDC, &di) > 0) {
        if (StartPage(pd.hDC) > 0) {
            ok = SpoolCanvasToHdc(pd.hDC, canvas, settings);
            EndPage(pd.hDC);
        }
        EndDoc(pd.hDC);
    }

    DeleteDC(pd.hDC);
    if (pd.hDevMode) GlobalFree(pd.hDevMode);
    if (pd.hDevNames) GlobalFree(pd.hDevNames);
    return ok;
}

} // namespace PrintController
