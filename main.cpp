#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <objidl.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <dwmapi.h>
#include <algorithm>
#include "theme.h"
#include "downloader.h"
#include "ui.h"

namespace {
#if defined(APP_LANG_RU)
constexpr wchar_t kMainWndTitle[] = L"Video Downloader - Версия v1.2";
#else
constexpr wchar_t kMainWndTitle[] = L"Video Downloader - Version v1.2";
#endif
} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    enable_high_dpi();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    ULONG_PTR gdiplusToken = 0;
    Gdiplus::GdiplusStartupInput gdipInput{};
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdipInput, nullptr);

    load_app_icons(hInst);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = g_appIcon;
    wc.hIconSm = g_appIconSm;
    wc.lpszClassName = L"VideoDownloaderGuiClass";
    RegisterClassExW(&wc);

    UINT initDpi = get_hwnd_dpi(nullptr);
    int winW = MulDiv(880, static_cast<int>(initDpi), 96);
    int winH = MulDiv(480, static_cast<int>(initDpi), 96);

    RECT wr{0, 0, winW, winH};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&wr, style, FALSE, 0);

    int fullW = wr.right - wr.left;
    int fullH = wr.bottom - wr.top;
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    int posX = std::max(0, (screenW - fullW) / 2);
    int posY = std::max(0, (screenH - fullH) / 2);

    g_hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        kMainWndTitle,
        style,
        posX, posY,
        fullW, fullH,
        nullptr, nullptr, hInst, nullptr
    );

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &darkMode, sizeof(darkMode));

    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Gdiplus::GdiplusShutdown(gdiplusToken);
    CoUninitialize();
    return static_cast<int>(msg.wParam);
}