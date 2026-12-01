#pragma once

#include <windows.h>
#include <gdiplus.h>
#include <objidl.h>
#include <string>
#include <vector>

extern UINT g_dpi;

int s(int px);
float sf(float px);
void enable_high_dpi();
UINT get_hwnd_dpi(HWND hwnd);
HFONT create_ui_font(int heightPx, int weight);

namespace UiColor {
inline Gdiplus::Color Bg() { return Gdiplus::Color(255, 25, 25, 25); }
inline Gdiplus::Color Panel() { return Gdiplus::Color(255, 41, 41, 41); }
inline Gdiplus::Color Card() { return Gdiplus::Color(255, 41, 41, 41); }
inline Gdiplus::Color SlotBg() { return Gdiplus::Color(255, 28, 28, 28); }
inline Gdiplus::Color MenuBg() { return Gdiplus::Color(255, 41, 41, 41); }
inline Gdiplus::Color MenuHover() { return Gdiplus::Color(255, 58, 58, 58); }
inline Gdiplus::Color Border() { return Gdiplus::Color(255, 68, 68, 68); }

inline Gdiplus::Color Accent() { return Gdiplus::Color(255, 102, 160, 0); }
inline Gdiplus::Color AccentLight() { return Gdiplus::Color(255, 124, 188, 12); }
inline Gdiplus::Color AccentDark() { return Gdiplus::Color(255, 76, 120, 0); }

inline Gdiplus::Color BtnIdle() { return Gdiplus::Color(255, 34, 34, 34); }
inline Gdiplus::Color BtnPressed() { return Gdiplus::Color(255, 58, 58, 58); }
inline Gdiplus::Color BtnDisabled() { return Gdiplus::Color(255, 31, 31, 31); }

inline Gdiplus::Color TextMain() { return Gdiplus::Color(255, 218, 220, 218); }
inline Gdiplus::Color TextMuted() { return Gdiplus::Color(255, 148, 152, 148); }
inline Gdiplus::Color TextDim() { return Gdiplus::Color(255, 104, 108, 104); }
inline Gdiplus::Color DarkInk() { return Gdiplus::Color(255, 16, 18, 14); }

inline Gdiplus::Color ErrorRed() { return Gdiplus::Color(255, 192, 58, 58); }

inline COLORREF WinStaticBg() { return RGB(41, 41, 41); }
inline COLORREF WinStaticText() { return RGB(218, 220, 218); }
inline COLORREF WinEditBg() { return RGB(28, 28, 28); }
inline COLORREF WinEditText() { return RGB(218, 220, 218); }
inline COLORREF WinMenuBg() { return RGB(41, 41, 41); }
}

namespace UiMetrics {
constexpr int MainWinW = 920;
constexpr int MainWinH = 520;

constexpr int OuterPad = 12;
constexpr int ColGap = 12;
constexpr int SecGap = 10;

constexpr int Block1H = 166;
constexpr int Block2H = 112;
constexpr int Block3MinH = 106;

constexpr int FetchBtnW = 112;
constexpr int TracksBtnW = 94;
constexpr int BrowseDirBtnW = 76;
constexpr int OpenDirBtnW = 74;
constexpr int DirBtnGap = 8;

constexpr int TrackPickerW = 470;
constexpr int TrackPickerH = 560;
constexpr int DetailsPopupW = 420;
constexpr int DetailsPopupH = 470;

constexpr int WinFontRegularHeight = -15;
constexpr int WinFontBoldHeight = -15;

constexpr float GdiFontHeaderPt = 8.8f;
constexpr float GdiFontBadgePt = 8.2f;
constexpr float GdiFontTitlePt = 10.0f;
constexpr float GdiFontSubPt = 8.6f;
constexpr float GdiFontRadioPt = 8.8f;
constexpr float GdiFontItemTitlePt = 9.0f;
constexpr float GdiFontItemMetaPt = 8.2f;
constexpr float GdiFontPctPt = 8.8f;
constexpr float GdiFontClosePt = 8.5f;
constexpr float GdiFontBtnPrimaryPt = 9.2f;
constexpr float GdiFontBtnSecondaryPt = 8.8f;
constexpr float GdiFontTipPt = 8.2f;
}

void draw_flat_box(Gdiplus::Graphics& g, Gdiplus::RectF r, Gdiplus::Color fill, Gdiplus::Color border, bool drawBorder = true);
void draw_round_rect(Gdiplus::Graphics& g, Gdiplus::RectF r, float radius,
                     Gdiplus::Color fill, Gdiplus::Color border, float borderW = 1.0f, bool drawBorder = true);
void draw_image_aspect_fit(Gdiplus::Graphics& g, Gdiplus::Image* img, const Gdiplus::RectF& slot);