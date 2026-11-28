#include "theme.h"
#include <algorithm>

UINT g_dpi = 96;

int s(int px96) {
    return MulDiv(px96, static_cast<int>(g_dpi), 96);
}

float sf(float px96) {
    return px96 * (static_cast<float>(g_dpi) / 96.0f);
}

UINT get_hwnd_dpi(HWND hwnd) {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser && hwnd) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(hUser, "GetDpiForWindow"));
        if (fn) {
            UINT d = fn(hwnd);
            if (d > 0) return d;
        }
    }
    HDC hdc = GetDC(hwnd);
    UINT d = 96;
    if (hdc) {
        d = static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSY));
        ReleaseDC(hwnd, hdc);
    }
    return d > 0 ? d : 96;
}

void enable_high_dpi() {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        using SetCtxFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
        auto fn = reinterpret_cast<SetCtxFn>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext"));
        if (fn && fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
            return;
        }
    }
    SetProcessDPIAware();
}

void draw_flat_box(Gdiplus::Graphics& g, Gdiplus::RectF r, Gdiplus::Color fill, Gdiplus::Color border) {
    Gdiplus::SolidBrush b(fill);
    g.FillRectangle(&b, r);
    Gdiplus::Pen p(border, 1.0f);
    g.DrawRectangle(&p, r.X, r.Y, r.Width, r.Height);
}

void draw_image_aspect_fit(Gdiplus::Graphics& g, Gdiplus::Image* img, Gdiplus::RectF box) {
    if (!img) return;
    float iw = static_cast<float>(img->GetWidth());
    float ih = static_cast<float>(img->GetHeight());
    if (iw <= 0.0f || ih <= 0.0f) return;

    float scale = std::min(box.Width / iw, box.Height / ih);
    float dw = iw * scale;
    float dh = ih * scale;
    float dx = box.X + (box.Width - dw) * 0.5f;
    float dy = box.Y + (box.Height - dh) * 0.5f;

    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.DrawImage(img, Gdiplus::RectF(dx, dy, dw, dh));
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeNone);
}