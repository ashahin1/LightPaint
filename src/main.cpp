#include "pch.hpp"
#include "app_window.hpp"
#include "image_io.hpp"

namespace {
    struct ComScope {
        HRESULT hr = E_FAIL;
        explicit ComScope(DWORD coInit) : hr(CoInitializeEx(nullptr, coInit)) {}
        ~ComScope() {
            if (SUCCEEDED(hr)) {
                ImageIO::ShutdownWic();
                CoUninitialize();
            }
        }
        bool Ok() const { return SUCCEEDED(hr); }
        ComScope(const ComScope&) = delete;
        ComScope& operator=(const ComScope&) = delete;
    };
}

int APIENTRY wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPWSTR /*lpCmdLine*/, int nCmdShow) {
    UNREFERENCED_PARAMETER(hInstance);

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    ComScope com(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (!com.Ok()) {
        return 1;
    }

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    bool doRegister = false;
    bool doUnregister = false;
    bool silent = false;
    std::wstring initialFile;

    if (argv) {
        for (int i = 1; i < argc; ++i) {
            std::wstring arg = argv[i];
            if (_wcsicmp(arg.c_str(), L"/register") == 0 || _wcsicmp(arg.c_str(), L"--register") == 0) {
                doRegister = true;
            } else if (_wcsicmp(arg.c_str(), L"/unregister") == 0 || _wcsicmp(arg.c_str(), L"--unregister") == 0) {
                doUnregister = true;
            } else if (_wcsicmp(arg.c_str(), L"/silent") == 0 || _wcsicmp(arg.c_str(), L"--silent") == 0) {
                silent = true;
            } else if (initialFile.empty()) {
                initialFile = arg;
            }
        }
        LocalFree(argv);
    }

    if (doRegister) {
        AppWindow::RegisterShellAssociations();
        if (!silent) {
            MessageBoxW(nullptr,
                L"LightPaint file associations have been registered for the current user.\n\n"
                L"You can now right-click any image and choose 'Open with > LightPaint'.",
                L"LightPaint", MB_OK | MB_ICONINFORMATION);
        }
        return 0;
    }

    if (doUnregister) {
        AppWindow::UnregisterShellAssociations();
        if (!silent) {
            MessageBoxW(nullptr,
                L"LightPaint file associations have been removed cleanly.",
                L"LightPaint", MB_OK | MB_ICONINFORMATION);
        }
        return 0;
    }

    AppWindow::InitializeDarkMode();

    int exitCode = 0;
    {
        AppWindow app;
        if (!app.Create(nCmdShow, initialFile)) {
            return 1;
        }

        MSG msg = {};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        exitCode = static_cast<int>(msg.wParam);
    }

    return exitCode;
}
