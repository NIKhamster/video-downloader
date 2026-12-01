#include "visual.h"
#include <algorithm>
#include <cmath>

UINT g_dpi = 96;

int s(int px) {
    return MulDiv(px, static_cast<int>(g_dpi), 96);
}

float sf(float px) {
    return px * (static_cast<float>(g_dpi) / 96.0f);
}

void enable_high_dpi() {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        using SetDpiCtxFn = BOOL(WINAPI*)(HANDLE);
        auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext"));
        if (fn && fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
            return;
        }
    }
    SetProcessDPIAware();
}

UINT get_hwnd_dpi(HWND hwnd) {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiForWindowFn>(GetProcAddress(hUser, "GetDpiForWindow"));
        if (fn && hwnd) {
            UINT d = fn(hwnd);
            if (d > 0) return d;
        }
    }
    HDC hdc = GetDC(hwnd);
    UINT dpi = 96;
    if (hdc) {
        dpi = static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX));
        ReleaseDC(hwnd, hdc);
    }
    return dpi > 0 ? dpi : 96;
}

HFONT create_ui_font(int heightPx, int weight) {
    int scaledH = (heightPx < 0)
        ? -MulDiv(-heightPx, static_cast<int>(g_dpi), 96)
        : MulDiv(heightPx, static_cast<int>(g_dpi), 96);
    return CreateFontW(
        scaledH, 0, 0, 0, weight,
        FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI"
    );
}

void draw_flat_box(Gdiplus::Graphics& g, Gdiplus::RectF r, Gdiplus::Color fill, Gdiplus::Color border, bool drawBorder) {
    if (r.Width <= 0.0f || r.Height <= 0.0f) return;
    Gdiplus::SolidBrush bFill(fill);
    g.FillRectangle(&bFill, r);
    if (drawBorder) {
        Gdiplus::Pen pBorder(border, sf(1.0f));
        pBorder.SetAlignment(Gdiplus::PenAlignmentInset);
        g.DrawRectangle(&pBorder, r);
    }
}

void draw_round_rect(Gdiplus::Graphics& g, Gdiplus::RectF r, float radius,
                     Gdiplus::Color fill, Gdiplus::Color border, float borderW, bool drawBorder) {
    if (r.Width <= 0.0f || r.Height <= 0.0f) return;
    float rad = std::max(0.0f, std::min(radius, std::min(r.Width, r.Height) * 0.45f));
    if (rad <= 0.25f) {
        draw_flat_box(g, r, fill, border, drawBorder);
        return;
    }

    auto prevSmooth = g.GetSmoothingMode();
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

    float d = rad * 2.0f;
    Gdiplus::GraphicsPath path;
    path.AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
    path.AddArc(r.GetRight() - d, r.Y, d, d, 270.0f, 90.0f);
    path.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0.0f, 90.0f);
    path.AddArc(r.X, r.GetBottom() - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();

    Gdiplus::SolidBrush bFill(fill);
    g.FillPath(&bFill, &path);
    if (drawBorder) {
        Gdiplus::Pen pBorder(border, borderW);
        g.DrawPath(&pBorder, &path);
    }

    g.SetSmoothingMode(prevSmooth);
}

void draw_image_aspect_fit(Gdiplus::Graphics& g, Gdiplus::Image* img, const Gdiplus::RectF& slot) {
    if (!img || img->GetLastStatus() != Gdiplus::Ok) return;
    UINT iw = img->GetWidth();
    UINT ih = img->GetHeight();
    if (iw == 0 || ih == 0 || slot.Width <= 1.0f || slot.Height <= 1.0f) return;

    float scale = std::min(slot.Width / static_cast<float>(iw), slot.Height / static_cast<float>(ih));
    float dw = static_cast<float>(iw) * scale;
    float dh = static_cast<float>(ih) * scale;
    float dx = slot.X + (slot.Width - dw) * 0.5f;
    float dy = slot.Y + (slot.Height - dh) * 0.5f;

    auto prevInterp = g.GetInterpolationMode();
    auto prevPixel = g.GetPixelOffsetMode();
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.DrawImage(img, Gdiplus::RectF(dx, dy, dw, dh), 0.0f, 0.0f, static_cast<float>(iw), static_cast<float>(ih), Gdiplus::UnitPixel);
    g.SetInterpolationMode(prevInterp);
    g.SetPixelOffsetMode(prevPixel);
}