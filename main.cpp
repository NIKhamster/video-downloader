#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include "downloader.h"
#include "localization.h"
#include "ui.h"
#include "visual.h"

namespace {
constexpr wchar_t kMainWindowClass[] = L"VideoDownloaderMainWnd";
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    enable_high_dpi();
    g_dpi = get_hwnd_dpi(nullptr);

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gdipInput;
    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartup(&gdipToken, &gdipInput, nullptr);

    load_app_icons(hInstance);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = g_appIcon;
    wc.hIconSm = g_appIconSm;
    wc.lpszClassName = kMainWindowClass;

    if (!RegisterClassExW(&wc)) {
        Gdiplus::GdiplusShutdown(gdipToken);
        return 1;
    }

    int winW = s(UiMetrics::MainWinW);
    int winH = s(UiMetrics::MainWinH);

    g_hwnd = CreateWindowExW(
        0,
        kMainWindowClass,
        AppText::MainWindowTitle,
        WS_OVERLAPPEDWINDOW & ~(WS_MAXIMIZEBOX | WS_THICKFRAME),
        CW_USEDEFAULT, CW_USEDEFAULT, winW, winH,
        nullptr, nullptr, hInstance, nullptr
    );

    if (!g_hwnd) {
        Gdiplus::GdiplusShutdown(gdipToken);
        return 1;
    }

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &darkMode, sizeof(darkMode));

    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    shutdown_downloader_workers();
    Gdiplus::GdiplusShutdown(gdipToken);
    return static_cast<int>(msg.wParam);
}