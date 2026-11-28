#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

extern UINT g_dpi;

int s(int px96);
float sf(float px96);
UINT get_hwnd_dpi(HWND hwnd);
void enable_high_dpi();

namespace UiColor {
    inline Gdiplus::Color Bg()          { return Gdiplus::Color(255, 14, 16, 18); }
    inline Gdiplus::Color Panel()       { return Gdiplus::Color(255, 24, 27, 31); }
    inline Gdiplus::Color Card()        { return Gdiplus::Color(255, 18, 20, 24); }
    inline Gdiplus::Color SlotBg()      { return Gdiplus::Color(255, 12, 14, 16); }
    inline Gdiplus::Color Border()      { return Gdiplus::Color(255, 44, 49, 56); }
    inline Gdiplus::Color BtnIdle()     { return Gdiplus::Color(255, 34, 38, 44); }
    inline Gdiplus::Color BtnPressed()  { return Gdiplus::Color(255, 24, 27, 31); }
    inline Gdiplus::Color BtnDisabled() { return Gdiplus::Color(255, 22, 25, 29); }
    inline Gdiplus::Color Accent()      { return Gdiplus::Color(255, 118, 185, 0); }
    inline Gdiplus::Color AccentLight() { return Gdiplus::Color(255, 142, 214, 12); }
    inline Gdiplus::Color AccentDark()  { return Gdiplus::Color(255, 88, 140, 0); }
    inline Gdiplus::Color TextMain()    { return Gdiplus::Color(255, 236, 240, 244); }
    inline Gdiplus::Color TextMuted()   { return Gdiplus::Color(255, 148, 156, 166); }
    inline Gdiplus::Color TextDim()     { return Gdiplus::Color(255, 96, 104, 114); }
    inline Gdiplus::Color ErrorRed()    { return Gdiplus::Color(255, 224, 72, 72); }

    inline COLORREF WinStaticText()     { return RGB(205, 212, 220); }
    inline COLORREF WinStaticBg()       { return RGB(24, 27, 31); }
    inline COLORREF WinEditText()       { return RGB(240, 244, 248); }
    inline COLORREF WinEditBg()         { return RGB(32, 36, 42); }
    inline COLORREF WinMenuBg()         { return RGB(20, 23, 27); }
}

void draw_flat_box(Gdiplus::Graphics& g, Gdiplus::RectF r, Gdiplus::Color fill, Gdiplus::Color border);
void draw_image_aspect_fit(Gdiplus::Graphics& g, Gdiplus::Image* img, Gdiplus::RectF box);