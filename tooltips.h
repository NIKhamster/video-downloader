#pragma once

#include <windows.h>
#include <string>

class HoverTooltips {
public:
    void init(HWND owner);
    void destroy();

    void reset_zones();
    void register_zone(int id, const RECT& rc, const std::wstring& fullText, bool clipped);
    void update_hover(POINT clientPt);
    void reset_tracking();
    void hide();

private:
    struct Zone {
        int id = 0;
        RECT rc{};
        std::wstring text;
        bool clipped = false;
    };

    static LRESULT CALLBACK PopupProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void paint_popup(HWND hwnd, HDC hdc);
    void show_at(POINT clientPt, const std::wstring& text);

    HWND m_owner = nullptr;
    HWND m_popup = nullptr;
    int m_activeId = 0;
    std::wstring m_activeText;
    bool m_tracking = false;
    Zone m_zones[16]{};
    int m_zoneCount = 0;
};