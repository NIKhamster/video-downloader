#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include "downloader.h"

#define IDI_APP_ICON 1

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

struct TaskDetailsPopupData {
    int taskId = 0;
    QueueTask task;
    Gdiplus::Image* img = nullptr;
    IStream* stream = nullptr;
    RECT authorLinkRect{};
    RECT ytdlpLinkRect{};
    RECT ffmpegLinkRect{};
};

extern HWND g_hwnd;
extern HWND g_popupHwnd;
extern HICON g_appIcon;
extern HICON g_appIconSm;

void load_app_icons(HINSTANCE hInst);
void update_add_button_label();
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
