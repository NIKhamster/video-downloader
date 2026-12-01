#include "tooltips.h"
#include "visual.h"
#include <algorithm>
#include <cmath>

namespace {
constexpr wchar_t kTipClassName[] = L"VideoDownloaderHoverTipWnd";
bool g_tipClassRegistered = false;
}

void HoverTooltips::init(HWND owner) {
    m_owner = owner;
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    if (!g_tipClassRegistered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = PopupProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kTipClassName;
        RegisterClassExW(&wc);
        g_tipClassRegistered = true;
    }

    if (!m_popup) {
        m_popup = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            kTipClassName,
            nullptr,
            WS_POPUP,
            0, 0, 10, 10,
            owner, nullptr, hInst, this
        );
    }
}

void HoverTooltips::destroy() {
    hide();
    if (m_popup && IsWindow(m_popup)) {
        DestroyWindow(m_popup);
    }
    m_popup = nullptr;
    m_owner = nullptr;
}

void HoverTooltips::reset_zones() {
    m_zoneCount = 0;
}

void HoverTooltips::register_zone(int id, const RECT& rc, const std::wstring& fullText, bool clipped) {
    if (!clipped || fullText.empty() || m_zoneCount >= 16) return;
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    m_zones[m_zoneCount++] = Zone{id, rc, fullText, true};
}

void HoverTooltips::reset_tracking() {
    m_tracking = false;
}

void HoverTooltips::hide() {
    m_activeId = 0;
    m_activeText.clear();
    if (m_popup && IsWindow(m_popup)) {
        ShowWindow(m_popup, SW_HIDE);
    }
}

LRESULT CALLBACK HoverTooltips::PopupProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    HoverTooltips* self = reinterpret_cast<HoverTooltips*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_CREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<HoverTooltips*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        return 0;
    }
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (msg == WM_PAINT && self) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        self->paint_popup(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void HoverTooltips::paint_popup(HWND hwnd, HDC hdc) {
    (void)hwnd;
    RECT rc{};
    GetClientRect(m_popup, &rc);
    int w = std::max(1, static_cast<int>(rc.right - rc.left));
    int h = std::max(1, static_cast<int>(rc.bottom - rc.top));

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    Gdiplus::Graphics g(memDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::SolidBrush tipBg(UiColor::Card());
    g.FillRectangle(&tipBg, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

    float bw = sf(1.2f);
    Gdiplus::Pen borderPen(UiColor::Accent(), bw);
    borderPen.SetAlignment(Gdiplus::PenAlignmentInset);
    g.DrawRectangle(&borderPen, bw * 0.5f, bw * 0.5f,
                    std::max(1.0f, static_cast<float>(w) - bw),
                    std::max(1.0f, static_cast<float>(h) - bw));

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fTip(&ff, UiMetrics::GdiFontTipPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::SolidBrush brText(UiColor::TextMain());

    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    float padX = sf(9.0f);
    float padY = sf(6.0f);
    Gdiplus::RectF txtR(padX, padY,
                        std::max(10.0f, static_cast<float>(w) - padX * 2.0f),
                        std::max(10.0f, static_cast<float>(h) - padY * 2.0f));
    g.DrawString(m_activeText.c_str(), -1, &fTip, txtR, &fmt, &brText);

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void HoverTooltips::show_at(POINT clientPt, const std::wstring& text) {
    if (!m_popup || !m_owner || text.empty()) return;

    HDC screenDC = GetDC(nullptr);
    Gdiplus::Graphics g(screenDC);
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fTip(&ff, UiMetrics::GdiFontTipPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);

    float maxTextW = sf(340.0f);
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentNear);

    Gdiplus::RectF measured;
    g.MeasureString(text.c_str(), -1, &fTip,
                    Gdiplus::RectF(0.0f, 0.0f, maxTextW, sf(260.0f)),
                    &fmt, &measured);
    ReleaseDC(nullptr, screenDC);

    int padX = s(9);
    int padY = s(6);
    int popW = std::clamp(static_cast<int>(std::ceil(measured.Width)) + padX * 2 + 4, s(60), s(360));
    int popH = std::clamp(static_cast<int>(std::ceil(measured.Height)) + padY * 2 + 4, s(24), s(280));

    POINT scr = clientPt;
    ClientToScreen(m_owner, &scr);
    int x = scr.x + s(16);
    int y = scr.y + s(20);

    HMONITOR mon = MonitorFromPoint(scr, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi)) {
        if (x + popW > mi.rcWork.right - 8) x = std::max(mi.rcWork.left + 8, scr.x - popW - s(12));
        if (x < mi.rcWork.left + 8) x = mi.rcWork.left + 8;
        if (y + popH > mi.rcWork.bottom - 8) y = std::max(mi.rcWork.top + 8, scr.y - popH - s(12));
        if (y < mi.rcWork.top + 8) y = mi.rcWork.top + 8;
    }

    SetWindowPos(m_popup, HWND_TOPMOST, x, y, popW, popH, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(m_popup, nullptr, FALSE);
}

void HoverTooltips::update_hover(POINT clientPt) {
    if (!m_popup || !m_owner) return;

    if (!m_tracking) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = m_owner;
        if (TrackMouseEvent(&tme)) m_tracking = true;
    }

    const Zone* hit = nullptr;
    for (int i = 0; i < m_zoneCount; ++i) {
        if (PtInRect(&m_zones[i].rc, clientPt)) {
            hit = &m_zones[i];
            break;
        }
    }

    if (!hit) {
        if (m_activeId != 0) hide();
        return;
    }

    m_activeId = hit->id;
    m_activeText = hit->text;
    show_at(clientPt, m_activeText);
}
