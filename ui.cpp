#include "ui.h"
#include "theme.h"
#include "tooltips.h"
#include <shellapi.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

enum ControlID {
    ID_EDIT_URL = 101,
    ID_BTN_FETCH = 102,
    ID_RADIO_AUDIO = 103,
    ID_RADIO_VIDEO = 104,
    ID_BTN_FORMAT = 105,
    ID_BTN_QUALITY = 106,
    ID_EDIT_DIR = 107,
    ID_BTN_BROWSE = 108,
    ID_BTN_OPEN_DIR = 109,
    ID_BTN_ADD = 110,
    ID_BTN_TRACKS = 111
};

constexpr UINT_PTR IDT_URL_ERROR_FADE = 77;

struct TrackPickerState {
    std::wstring title;
    std::vector<TrackVariant> variants;
    std::set<std::wstring> checkedCodes;
    int focusIdx = 0;
    float scrollOffset = 0.0f;
    float maxOffset = 0.0f;
    bool confirmed = false;
    bool draggingSlider = false;
    float dragGrabOffsetY = 0.0f;
    RECT itemRects[64]{};
    int itemIndices[64]{};
    int itemCount = 0;
    RECT trackRect{};
    RECT thumbRect{};
    bool hasSlider = false;
    RECT okBtnRect{};
};

HWND s_editUrl = nullptr;
HWND s_btnFetch = nullptr;
HWND s_radioAudio = nullptr;
HWND s_radioVideo = nullptr;
HWND s_lblFormat = nullptr;
HWND s_btnFormat = nullptr;
HWND s_lblQuality = nullptr;
HWND s_btnQuality = nullptr;
HWND s_btnTracks = nullptr;
HWND s_editDir = nullptr;
HWND s_btnBrowse = nullptr;
HWND s_btnOpenDir = nullptr;
HWND s_btnAdd = nullptr;

HoverTooltips s_tips;

bool s_isAudioMode = false;
bool s_metaLoaded = false;
std::wstring s_loadedUrl;
std::wstring s_selectedLangCode;
std::vector<std::wstring> s_selectedLangs;
std::vector<TrackVariant> s_trackVariants;

std::wstring s_urlErrorText;
float s_urlErrorAlpha = 0.0f;
int s_urlErrorHoldTicks = 0;

int s_selectedFormatIdx = 0;
int s_selectedQualityIdx = 0;
std::vector<std::wstring> s_activeMenuItems;
int s_activeMenuWidth = 140;

HFONT s_fontRegular = nullptr;
HFONT s_fontBold = nullptr;
HBRUSH s_brushCard = nullptr;
HBRUSH s_brushInput = nullptr;
HBRUSH s_brushMenu = nullptr;

Gdiplus::Image* s_previewImg = nullptr;
IStream* s_previewStream = nullptr;

const wchar_t* kDefaultPlatform = TR(L"SOURCE: -", L"ИСТОЧНИК: -");
const wchar_t* kDefaultTitle = TR(L"Paste a link and click Fetch Info", L"Вставь ссылку и нажми Получить инфо");

std::wstring s_metaPlatform = kDefaultPlatform;
std::wstring s_metaTitle = kDefaultTitle;
std::wstring s_metaAuthor = TR(L"Author: -", L"Автор: -");
std::wstring s_metaDuration = L"-";

std::wstring s_lastFetchedTitle;
std::wstring s_lastFetchedUploader;
std::wstring s_lastFetchedDuration;
std::vector<BYTE> s_lastFetchedThumb;

std::vector<std::wstring> s_videoFormats;
std::vector<std::wstring> s_audioFormats;
std::vector<QualityOption> s_videoQualities;
std::vector<QualityOption> s_audioQualities;

const wchar_t* kUrlAuthorGitHub = L"https://github.com/NIKhamster";
const wchar_t* kUrlYtDlp = L"https://github.com/yt-dlp/yt-dlp/releases/latest";
const wchar_t* kUrlFfmpeg = L"https://www.gyan.dev/ffmpeg/builds/";

struct RightLayoutMetrics {
    int rightX = 0;
    int rightW = 0;
    int innerX = 0;
    int innerW = 0;
    int b1Top = 0;
    int b1H = 0;
    int b2Top = 0;
    int b2H = 0;
    int b3Top = 0;
    int b3H = 0;
};

RightLayoutMetrics calc_right_layout(HWND hwnd) {
    RightLayoutMetrics m{};
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    int pad = s(12);
    int colGap = s(12);
    int secGap = s(10);

    int leftW = MulDiv(cw - pad * 2 - colGap, 50, 100);
    m.rightX = pad + leftW + colGap;
    m.rightW = std::max(s(220), cw - pad - m.rightX);
    m.innerX = m.rightX + s(12);
    m.innerW = std::max(s(180), m.rightW - s(24));

    int panelBottom = ch - pad;
    m.b1Top = pad;
    m.b1H = s(172);
    m.b2Top = m.b1Top + m.b1H + secGap;
    m.b2H = s(106);
    m.b3Top = m.b2Top + m.b2H + secGap;
    m.b3H = std::max(s(96), panelBottom - m.b3Top);
    return m;
}

std::wstring strip_emoji_for_gdi(const std::wstring& raw) {
    std::wstring tmp;
    tmp.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        wchar_t c = raw[i];
        if (c >= 0xD800 && c <= 0xDBFF) {
            if (i + 1 < raw.size() && raw[i + 1] >= 0xDC00 && raw[i + 1] <= 0xDFFF) {
                ++i;
            }
            tmp.push_back(L' ');
            continue;
        }
        if ((c >= 0xDC00 && c <= 0xDFFF) || c == 0xFE0E || c == 0xFE0F || c == 0x200D) {
            tmp.push_back(L' ');
            continue;
        }
        tmp.push_back(c);
    }

    std::wstring out;
    out.reserve(tmp.size());
    bool prevSpace = true;
    for (wchar_t c : tmp) {
        if (c == L' ') {
            if (!prevSpace) {
                out.push_back(L' ');
                prevSpace = true;
            }
        } else {
            out.push_back(c);
            prevSpace = false;
        }
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

std::wstring flatten_single_line(const std::wstring& raw) {
    std::wstring clean = strip_emoji_for_gdi(raw);
    std::wstring out;
    out.reserve(clean.size());
    bool prevSpace = false;
    for (wchar_t c : clean) {
        if (c == L'\r' || c == L'\n' || c == L'\t' || c == L' ') {
            if (!prevSpace && !out.empty()) {
                out.push_back(L' ');
                prevSpace = true;
            }
        } else {
            out.push_back(c);
            prevSpace = false;
        }
    }
    while (!out.empty() && out.back() == L' ') out.pop_back();
    return out;
}

BYTE lerp_byte(BYTE a, BYTE b, float t) {
    float v = static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * t;
    return static_cast<BYTE>(std::clamp(std::lround(v), 0L, 255L));
}

Gdiplus::Color lerp_color(const Gdiplus::Color& a, const Gdiplus::Color& b, float t) {
    float ct = std::clamp(t, 0.0f, 1.0f);
    return Gdiplus::Color(
        lerp_byte(a.GetA(), b.GetA(), ct),
        lerp_byte(a.GetR(), b.GetR(), ct),
        lerp_byte(a.GetG(), b.GetG(), ct),
        lerp_byte(a.GetB(), b.GetB(), ct)
    );
}

void invalidate_url_error_area() {
    if (!g_hwnd || !IsWindow(g_hwnd) || !s_editUrl || !IsWindow(s_editUrl)) return;
    RECT er{};
    if (!GetWindowRect(s_editUrl, &er)) return;
    POINT tl{er.left, er.top};
    POINT br{er.right, er.bottom};
    ScreenToClient(g_hwnd, &tl);
    ScreenToClient(g_hwnd, &br);
    RECT zone{
        tl.x - s(4),
        tl.y - s(4),
        br.x + s(4),
        br.y + s(20)
    };
    InvalidateRect(g_hwnd, &zone, FALSE);
}

void clear_url_inline_error() {
    if (g_hwnd && IsWindow(g_hwnd)) {
        KillTimer(g_hwnd, IDT_URL_ERROR_FADE);
    }
    s_urlErrorText.clear();
    s_urlErrorAlpha = 0.0f;
    s_urlErrorHoldTicks = 0;
    invalidate_url_error_area();
}

void show_url_inline_error(const wchar_t* msg) {
    s_urlErrorText = msg ? msg : L"";
    s_urlErrorAlpha = 1.0f;
    s_urlErrorHoldTicks = 35;
    if (g_hwnd && IsWindow(g_hwnd)) {
        SetTimer(g_hwnd, IDT_URL_ERROR_FADE, 30, nullptr);
    }
    if (s_editUrl && IsWindow(s_editUrl)) {
        SetFocus(s_editUrl);
    }
    invalidate_url_error_area();
}

bool is_multi_track_locked_to_mkv() {
    return (!s_isAudioMode && s_selectedLangs.size() > 1);
}

int find_mkv_format_index() {
    for (size_t i = 0; i < s_videoFormats.size(); ++i) {
        std::wstring low = s_videoFormats[i];
        for (wchar_t& c : low) c = static_cast<wchar_t>(std::towlower(c));
        if (low == L"mkv") return static_cast<int>(i);
    }
    return -1;
}

std::wstring build_selected_tracks_tooltip() {
    if (s_selectedLangs.empty()) {
        if (!s_selectedLangCode.empty()) {
            return TR(L"Selected track: ", L"Выбранная дорожка: ") + s_selectedLangCode;
        }
        return TR(L"Selected tracks: Default / Auto", L"Выбранные дорожки: По умолчанию / Авто");
    }
    std::wstring joined;
    for (size_t i = 0; i < s_selectedLangs.size(); ++i) {
        if (i > 0) joined += L", ";
        joined += s_selectedLangs[i];
    }
    return TR(L"Selected tracks: ", L"Выбранные дорожки: ") + joined;
}

void register_tracks_tooltip_zone(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd) || !s_btnTracks || !IsWindow(s_btnTracks)) return;
    if (!s_metaLoaded || s_trackVariants.size() <= 1 || !IsWindowVisible(s_btnTracks)) return;
    RECT wr{};
    if (!GetWindowRect(s_btnTracks, &wr)) return;
    POINT tl{wr.left, wr.top};
    POINT br{wr.right, wr.bottom};
    ScreenToClient(hwnd, &tl);
    ScreenToClient(hwnd, &br);
    RECT rcClient{tl.x, tl.y, br.x, br.y};
    s_tips.register_zone(ID_BTN_TRACKS, rcClient, build_selected_tracks_tooltip(), true);
}

void center_window(HWND hwnd, HWND owner) {
    if (!hwnd || !IsWindow(hwnd)) return;
    RECT wr{};
    GetWindowRect(hwnd, &wr);
    int ww = wr.right - wr.left;
    int wh = wr.bottom - wr.top;

    RECT area{};
    if (owner && IsWindow(owner) && IsWindowVisible(owner) && !IsIconic(owner)) {
        GetWindowRect(owner, &area);
    } else {
        HMONITOR mon = MonitorFromWindow(owner ? owner : hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(mon, &mi)) {
            area = mi.rcWork;
        } else {
            area.left = 0;
            area.top = 0;
            area.right = GetSystemMetrics(SM_CXSCREEN);
            area.bottom = GetSystemMetrics(SM_CYSCREEN);
        }
    }

    int x = area.left + ((area.right - area.left) - ww) / 2;
    int y = area.top + ((area.bottom - area.top) - wh) / 2;
    SetWindowPos(hwnd, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

std::wstring get_window_wstr(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return L"";
    std::wstring buf(len + 1, L'\0');
    GetWindowTextW(h, buf.data(), len + 1);
    buf.resize(len);
    return buf;
}

bool is_text_clipped(Gdiplus::Graphics& g, const std::wstring& text,
                     const Gdiplus::Font& font, const Gdiplus::RectF& box,
                     const Gdiplus::StringFormat& fmt) {
    if (text.empty() || box.Width <= 2.0f || box.Height <= 2.0f) return false;
    Gdiplus::StringFormat* mFmt = fmt.Clone();
    if (!mFmt) return false;
    mFmt->SetTrimming(Gdiplus::StringTrimmingNone);
    mFmt->SetFormatFlags(mFmt->GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);

    bool noWrap = (fmt.GetFormatFlags() & Gdiplus::StringFormatFlagsNoWrap) != 0;
    float measureW = noWrap ? (box.Width * 8.0f) : box.Width;
    float measureH = noWrap ? box.Height : (box.Height * 4.0f);

    Gdiplus::RectF measured;
    Gdiplus::Status st = g.MeasureString(text.c_str(), -1, &font,
                                         Gdiplus::RectF(0.0f, 0.0f, measureW, measureH),
                                         mFmt, &measured);
    delete mFmt;
    if (st != Gdiplus::Ok) return false;

    if (noWrap) {
        return measured.Width > box.Width - 2.0f;
    }
    return measured.Height > box.Height + 1.0f;
}

void clear_preview_image() {
    if (s_previewImg) {
        delete s_previewImg;
        s_previewImg = nullptr;
    }
    if (s_previewStream) {
        s_previewStream->Release();
        s_previewStream = nullptr;
    }
}

void update_selector_labels() {
    if (is_multi_track_locked_to_mkv()) {
        int mkvIdx = find_mkv_format_index();
        if (mkvIdx >= 0) s_selectedFormatIdx = mkvIdx;
        SetWindowTextW(s_btnFormat, L"mkv");
    } else {
        const auto& fmtList = s_isAudioMode ? s_audioFormats : s_videoFormats;
        if (fmtList.empty()) {
            s_selectedFormatIdx = 0;
            SetWindowTextW(s_btnFormat, s_isAudioMode ? L"mp3" : L"mp4");
        } else {
            s_selectedFormatIdx = std::clamp(s_selectedFormatIdx, 0, static_cast<int>(fmtList.size()) - 1);
            SetWindowTextW(s_btnFormat, fmtList[s_selectedFormatIdx].c_str());
        }
    }

    const auto& list = s_isAudioMode ? s_audioQualities : s_videoQualities;
    if (list.empty()) {
        s_selectedQualityIdx = 0;
        SetWindowTextW(s_btnQuality, s_isAudioMode
            ? TR(L"Best Quality", L"Лучшее качество")
            : TR(L"Best with Audio", L"Лучшее со звуком"));
    } else {
        s_selectedQualityIdx = std::clamp(s_selectedQualityIdx, 0, static_cast<int>(list.size()) - 1);
        SetWindowTextW(s_btnQuality, list[s_selectedQualityIdx].label.c_str());
    }

    if (s_btnTracks) {
        if (s_selectedLangs.size() > 1) {
            SetWindowTextW(s_btnTracks, TR(L"Tracks", L"Дорожки"));
        } else {
            SetWindowTextW(s_btnTracks, TR(L"Track", L"Трек"));
        }
        InvalidateRect(s_btnTracks, nullptr, FALSE);
    }

    if (g_hwnd && IsWindow(g_hwnd)) {
        InvalidateRect(g_hwnd, nullptr, FALSE);
    }
    InvalidateRect(s_btnFormat, nullptr, FALSE);
    InvalidateRect(s_btnQuality, nullptr, FALSE);
}

void layout_mode_row(HWND hwnd, BOOL showTracks) {
    if (!hwnd || !IsWindow(hwnd)) return;
    RightLayoutMetrics m = calc_right_layout(hwnd);

    int optTop = m.b2Top + s(11);
    int rowH = s(24);
    int gap = s(10);

    if (showTracks) {
        int tracksW = s(92);
        int radAvail = std::max(s(120), m.innerW - tracksW - gap);
        int halfRad = (radAvail - gap) / 2;
        SetWindowPos(s_radioAudio, nullptr, m.innerX, optTop, halfRad, rowH, SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(s_radioVideo, nullptr, m.innerX + halfRad + gap, optTop, halfRad, rowH, SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(s_btnTracks, nullptr, m.innerX + m.innerW - tracksW, optTop, tracksW, rowH,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else {
        int halfRad = (m.innerW - gap) / 2;
        SetWindowPos(s_radioAudio, nullptr, m.innerX, optTop, halfRad, rowH, SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(s_radioVideo, nullptr, m.innerX + halfRad + gap, optTop, halfRad, rowH, SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(s_btnTracks, nullptr, m.innerX + m.innerW - s(92), optTop, s(92), rowH,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW);
    }
}

void sync_options_enabled_state() {
    BOOL allowOptions = (s_metaLoaded && !g_fetchingMeta.load()) ? TRUE : FALSE;
    BOOL allowFormat = (allowOptions && !is_multi_track_locked_to_mkv()) ? TRUE : FALSE;
    BOOL showTracks = (allowOptions && s_trackVariants.size() > 1) ? TRUE : FALSE;

    EnableWindow(s_radioAudio, allowOptions);
    EnableWindow(s_radioVideo, allowOptions);
    EnableWindow(s_btnFormat, allowFormat);
    EnableWindow(s_btnQuality, allowOptions);
    EnableWindow(s_btnAdd, allowOptions);
    EnableWindow(s_btnTracks, showTracks);

    layout_mode_row(g_hwnd, showTracks);

    InvalidateRect(s_radioAudio, nullptr, FALSE);
    InvalidateRect(s_radioVideo, nullptr, FALSE);
    InvalidateRect(s_btnFormat, nullptr, FALSE);
    InvalidateRect(s_btnQuality, nullptr, FALSE);
    InvalidateRect(s_btnTracks, nullptr, FALSE);
    InvalidateRect(s_btnAdd, nullptr, FALSE);
}

void populate_mode_options(bool isAudio) {
    s_isAudioMode = isAudio;
    s_selectedFormatIdx = 0;
    s_selectedQualityIdx = 0;

    if (isAudio) {
        SetWindowTextW(s_lblFormat, TR(L"Audio Format", L"Формат звука"));
        SetWindowTextW(s_lblQuality, TR(L"Audio Quality", L"Качество звука"));
    } else {
        SetWindowTextW(s_lblFormat, TR(L"Video Format", L"Формат видео"));
        SetWindowTextW(s_lblQuality, TR(L"Resolution", L"Разрешение"));
    }

    update_selector_labels();
    sync_options_enabled_state();
}

void reset_right_panel_to_start() {
    SetWindowTextW(s_editUrl, L"");
    clear_url_inline_error();
    clear_preview_image();
    s_lastFetchedThumb.clear();
    s_lastFetchedTitle.clear();
    s_lastFetchedUploader.clear();
    s_lastFetchedDuration.clear();
    s_videoFormats.clear();
    s_audioFormats.clear();
    s_videoQualities.clear();
    s_audioQualities.clear();
    s_selectedLangCode.clear();
    s_selectedLangs.clear();
    s_trackVariants.clear();
    s_metaLoaded = false;
    s_loadedUrl.clear();
    s_metaPlatform = kDefaultPlatform;
    s_metaTitle = kDefaultTitle;
    s_metaAuthor = TR(L"Author: -", L"Автор: -");
    s_metaDuration = L"-";
    populate_mode_options(false);
    sync_options_enabled_state();
    if (g_hwnd && IsWindow(g_hwnd)) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void apply_tracks_selection_to_ui(const std::vector<std::wstring>& chosenCodes) {
    s_selectedLangs = chosenCodes;
    s_selectedLangCode = chosenCodes.empty() ? L"" : chosenCodes.front();
    if (is_multi_track_locked_to_mkv()) {
        int mkvIdx = find_mkv_format_index();
        if (mkvIdx >= 0) s_selectedFormatIdx = mkvIdx;
    }
    update_selector_labels();
    sync_options_enabled_state();
}

std::vector<std::wstring> show_track_picker_dialog(HWND owner,
                                                   const std::wstring& title,
                                                   const std::vector<TrackVariant>& variants,
                                                   const std::vector<std::wstring>& initialCodes) {
    if (variants.size() <= 1) return initialCodes;

    static bool s_pickerReg = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!s_pickerReg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = [](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
            auto* st = reinterpret_cast<TrackPickerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
            switch (msg) {
                case WM_ERASEBKGND:
                    return 1;
                case WM_CREATE: {
                    auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
                    auto* d = reinterpret_cast<TrackPickerState*>(cs->lpCreateParams);
                    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(d));
                    if (g_appIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_appIcon));
                    if (g_appIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g_appIconSm));
                    center_window(hwnd, cs->hwndParent);
                    return 0;
                }
                case WM_MOUSEWHEEL: {
                    if (st && st->maxOffset > 0.0f) {
                        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                        float step = (delta > 0) ? -1.5f : 1.5f;
                        float nextOff = std::clamp(st->scrollOffset + step, 0.0f, st->maxOffset);
                        if (std::fabs(nextOff - st->scrollOffset) > 0.001f) {
                            st->scrollOffset = nextOff;
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return 0;
                    }
                    break;
                }
                case WM_LBUTTONDOWN: {
                    if (!st) break;
                    POINT pt{LOWORD(lParam), HIWORD(lParam)};
                    if (PtInRect(&st->okBtnRect, pt)) {
                        st->confirmed = true;
                        DestroyWindow(hwnd);
                        return 0;
                    }
                    if (st->hasSlider && PtInRect(&st->thumbRect, pt)) {
                        st->draggingSlider = true;
                        st->dragGrabOffsetY = static_cast<float>(pt.y - st->thumbRect.top);
                        SetCapture(hwnd);
                        return 0;
                    }
                    if (st->hasSlider && PtInRect(&st->trackRect, pt)) {
                        float top = static_cast<float>(st->trackRect.top);
                        float bot = static_cast<float>(st->trackRect.bottom);
                        float thumbH = std::max(16.0f, static_cast<float>(st->thumbRect.bottom - st->thumbRect.top));
                        float travel = std::max(1.0f, (bot - top) - thumbH);
                        st->dragGrabOffsetY = thumbH * 0.5f;
                        float targetThumbTop = static_cast<float>(pt.y) - st->dragGrabOffsetY;
                        float ratio = std::clamp((targetThumbTop - top) / travel, 0.0f, 1.0f);
                        st->scrollOffset = std::clamp(ratio * st->maxOffset, 0.0f, st->maxOffset);
                        st->draggingSlider = true;
                        SetCapture(hwnd);
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                    for (int i = 0; i < st->itemCount; ++i) {
                        if (PtInRect(&st->itemRects[i], pt)) {
                            int idx = st->itemIndices[i];
                            st->focusIdx = idx;
                            const std::wstring& code = st->variants[idx].code;
                            if (code.empty()) {
                                st->checkedCodes.clear();
                            } else {
                                if (st->checkedCodes.count(code)) st->checkedCodes.erase(code);
                                else st->checkedCodes.insert(code);
                            }
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return 0;
                        }
                    }
                    break;
                }
                case WM_MOUSEMOVE: {
                    if (st && st->draggingSlider && st->hasSlider && st->maxOffset > 0.0f) {
                        int my = static_cast<short>(HIWORD(lParam));
                        float top = static_cast<float>(st->trackRect.top);
                        float bot = static_cast<float>(st->trackRect.bottom);
                        float thumbH = std::max(16.0f, static_cast<float>(st->thumbRect.bottom - st->thumbRect.top));
                        float travel = std::max(1.0f, (bot - top) - thumbH);
                        float targetThumbTop = static_cast<float>(my) - st->dragGrabOffsetY;
                        float ratio = std::clamp((targetThumbTop - top) / travel, 0.0f, 1.0f);
                        float nextOff = std::clamp(ratio * st->maxOffset, 0.0f, st->maxOffset);
                        if (std::fabs(nextOff - st->scrollOffset) > 0.001f) {
                            st->scrollOffset = nextOff;
                            InvalidateRect(hwnd, nullptr, FALSE);
                        }
                        return 0;
                    }
                    break;
                }
                case WM_LBUTTONUP: {
                    if (st && st->draggingSlider) {
                        st->draggingSlider = false;
                        ReleaseCapture();
                        return 0;
                    }
                    break;
                }
                case WM_PAINT: {
                    PAINTSTRUCT ps;
                    HDC hdc = BeginPaint(hwnd, &ps);
                    RECT rc{};
                    GetClientRect(hwnd, &rc);
                    int w = std::max(1, static_cast<int>(rc.right - rc.left));
                    int h = std::max(1, static_cast<int>(rc.bottom - rc.top));

                    HDC memDC = CreateCompatibleDC(hdc);
                    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
                    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

                    Gdiplus::Graphics g(memDC);
                    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

                    Gdiplus::SolidBrush bg(UiColor::Bg());
                    g.FillRectangle(&bg, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

                    float pad = sf(12.0f);
                    Gdiplus::RectF panelR(pad, pad, static_cast<float>(w) - pad * 2.0f, static_cast<float>(h) - pad * 2.0f);
                    draw_flat_box(g, panelR, UiColor::Panel(), UiColor::Border());

                    Gdiplus::FontFamily ff(L"Segoe UI");
                    Gdiplus::Font fHdr(&ff, 9.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
                    Gdiplus::Font fMeta(&ff, 8.2f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
                    Gdiplus::Font fItem(&ff, 8.6f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
                    Gdiplus::Font fItemBold(&ff, 8.6f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
                    Gdiplus::Font fBtn(&ff, 9.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);

                    Gdiplus::SolidBrush brText(UiColor::TextMain());
                    Gdiplus::SolidBrush brAccent(UiColor::Accent());

                    Gdiplus::StringFormat singleLine;
                    singleLine.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                    singleLine.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                    float ix = panelR.X + sf(12.0f);
                    float iw = panelR.Width - sf(24.0f);
                    float y = panelR.Y + sf(10.0f);

                    g.DrawString(TR(L"Choose Audio Tracks (Multi = MKV)", L"Выбери дорожки (2+ = MKV)"),
                                 -1, &fHdr, Gdiplus::RectF(ix, y, iw, sf(20.0f)), &singleLine, &brAccent);
                    y += sf(22.0f);

                    if (st) {
                        std::wstring uiTitle = flatten_single_line(st->title);
                        g.DrawString(uiTitle.c_str(), -1, &fItemBold,
                                     Gdiplus::RectF(ix, y, iw, sf(20.0f)), &singleLine, &brText);
                        y += sf(20.0f);

                        std::wstring infoLine;
                        if (st->checkedCodes.size() > 1) {
                            infoLine = TR(L"Selected: ", L"Выбрано: ") + std::to_wstring(st->checkedCodes.size()) +
                                       TR(L" tracks -> MKV only", L" дор -> только MKV");
                        } else if (st->checkedCodes.size() == 1) {
                            infoLine = TR(L"Selected: ", L"Выбрано: ") + *st->checkedCodes.begin();
                        } else {
                            infoLine = TR(L"Selected: Default / Auto", L"Выбрано: По умолчанию / Авто");
                        }
                        g.DrawString(infoLine.c_str(), -1, &fMeta,
                                     Gdiplus::RectF(ix, y, iw, sf(18.0f)), &singleLine, &brAccent);
                        y += sf(24.0f);

                        int total = static_cast<int>(st->variants.size());
                        float btnH = sf(34.0f);
                        float listTop = y;
                        float listBottom = panelR.GetBottom() - btnH - sf(20.0f);
                        float availH = std::max(sf(24.0f), listBottom - listTop);
                        float rowH = sf(24.0f);
                        float rowGap = sf(4.0f);
                        float stride = rowH + rowGap;

                        int visibleRows = std::max(1, static_cast<int>(std::floor((availH + rowGap) / stride)));
                        st->maxOffset = static_cast<float>(std::max(0, total - visibleRows));
                        st->hasSlider = (total > visibleRows);
                        st->scrollOffset = std::clamp(st->scrollOffset, 0.0f, st->maxOffset);

                        int firstIdx = std::clamp(static_cast<int>(std::floor(st->scrollOffset)), 0, std::max(0, total - 1));
                        float subShift = (st->scrollOffset - static_cast<float>(firstIdx)) * stride;

                        float sliderW = st->hasSlider ? sf(10.0f) : 0.0f;
                        float sliderGap = st->hasSlider ? sf(8.0f) : 0.0f;
                        float rowsW = std::max(sf(40.0f), iw - sliderW - sliderGap);

                        Gdiplus::RectF listClipR(ix, listTop, rowsW, availH);
                        g.SetClip(listClipR);

                        st->itemCount = 0;
                        int maxDraw = std::min(total, firstIdx + visibleRows + 2);
                        for (int idx = firstIdx; idx < maxDraw && st->itemCount < 64; ++idx) {
                            float ry = listTop + static_cast<float>(idx - firstIdx) * stride - subShift;
                            if (ry + rowH < listTop || ry > listBottom) continue;

                            const std::wstring& code = st->variants[idx].code;
                            bool isChecked = code.empty() ? st->checkedCodes.empty() : (st->checkedCodes.count(code) > 0);
                            bool isFocused = (idx == st->focusIdx);

                            Gdiplus::RectF rRow(ix, ry, rowsW, rowH);
                            draw_flat_box(g, rRow,
                                          isChecked ? UiColor::Card() : UiColor::SlotBg(),
                                          isChecked ? UiColor::Accent() : (isFocused ? UiColor::AccentLight() : UiColor::Border()));

                            float boxSize = sf(13.0f);
                            float boxX = rRow.X + sf(8.0f);
                            float boxY = rRow.Y + (rRow.Height - boxSize) * 0.5f;
                            Gdiplus::RectF chkR(boxX, boxY, boxSize, boxSize);

                            Gdiplus::Color chkBorder = isChecked ? UiColor::Accent() : UiColor::Border();
                            Gdiplus::Color chkFill = isChecked ? UiColor::Accent() : UiColor::SlotBg();
                            draw_flat_box(g, chkR, chkFill, chkBorder);

                            if (isChecked) {
                                Gdiplus::Pen tickPen(Gdiplus::Color(255, 12, 14, 16), sf(1.8f));
                                tickPen.SetStartCap(Gdiplus::LineCapRound);
                                tickPen.SetEndCap(Gdiplus::LineCapRound);
                                g.DrawLine(&tickPen,
                                           boxX + boxSize * 0.22f, boxY + boxSize * 0.52f,
                                           boxX + boxSize * 0.44f, boxY + boxSize * 0.74f);
                                g.DrawLine(&tickPen,
                                           boxX + boxSize * 0.44f, boxY + boxSize * 0.74f,
                                           boxX + boxSize * 0.80f, boxY + boxSize * 0.28f);
                            }

                            std::wstring uiLbl = flatten_single_line(st->variants[idx].label);
                            float textX = chkR.GetRight() + sf(8.0f);
                            g.DrawString(uiLbl.c_str(), -1,
                                         isChecked ? &fItemBold : &fItem,
                                         Gdiplus::RectF(textX, rRow.Y, std::max(sf(10.0f), rRow.GetRight() - textX - sf(8.0f)), rRow.Height),
                                         &singleLine, isChecked ? &brAccent : &brText);

                            st->itemRects[st->itemCount] = RECT{
                                static_cast<LONG>(rRow.X),
                                static_cast<LONG>(std::max(listTop, rRow.Y)),
                                static_cast<LONG>(rRow.GetRight()),
                                static_cast<LONG>(std::min(listBottom, rRow.GetBottom()))
                            };
                            st->itemIndices[st->itemCount] = idx;
                            ++st->itemCount;
                        }
                        g.ResetClip();

                        if (st->hasSlider) {
                            float trackX = ix + rowsW + sliderGap;
                            float trackH = std::max(sf(30.0f), availH);
                            Gdiplus::RectF rTrack(trackX, listTop, sliderW, trackH);
                            draw_flat_box(g, rTrack, UiColor::SlotBg(), UiColor::Border());

                            float thumbH = std::max(sf(22.0f), trackH * (static_cast<float>(visibleRows) / static_cast<float>(total)));
                            thumbH = std::min(thumbH, trackH);
                            float ratio = (st->maxOffset > 0.0f) ? (st->scrollOffset / st->maxOffset) : 0.0f;
                            float thumbY = listTop + ratio * (trackH - thumbH);
                            Gdiplus::RectF rThumb(trackX, thumbY, sliderW, thumbH);
                            draw_flat_box(g, rThumb, UiColor::Accent(), UiColor::AccentLight());

                            st->trackRect = RECT{
                                static_cast<LONG>(rTrack.X),
                                static_cast<LONG>(rTrack.Y),
                                static_cast<LONG>(rTrack.GetRight()),
                                static_cast<LONG>(rTrack.GetBottom())
                            };
                            st->thumbRect = RECT{
                                static_cast<LONG>(rThumb.X),
                                static_cast<LONG>(rThumb.Y),
                                static_cast<LONG>(rThumb.GetRight()),
                                static_cast<LONG>(rThumb.GetBottom())
                            };
                        } else {
                            st->trackRect = RECT{0, 0, 0, 0};
                            st->thumbRect = RECT{0, 0, 0, 0};
                        }

                        Gdiplus::RectF rOk(ix, panelR.GetBottom() - btnH - sf(10.0f), iw, btnH);
                        draw_flat_box(g, rOk, UiColor::Accent(), UiColor::AccentLight());
                        Gdiplus::StringFormat okFmt;
                        okFmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                        okFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                        Gdiplus::SolidBrush brOkTxt(Gdiplus::Color(255, 12, 14, 16));
                        g.DrawString(TR(L"Apply Selection", L"Применить выбор"), -1, &fBtn, rOk, &okFmt, &brOkTxt);
                        st->okBtnRect = RECT{
                            static_cast<LONG>(rOk.X),
                            static_cast<LONG>(rOk.Y),
                            static_cast<LONG>(rOk.GetRight()),
                            static_cast<LONG>(rOk.GetBottom())
                        };
                    }

                    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
                    SelectObject(memDC, oldBmp);
                    DeleteObject(memBmp);
                    DeleteDC(memDC);
                    EndPaint(hwnd, &ps);
                    return 0;
                }
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        };
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = g_appIcon;
        wc.hIconSm = g_appIconSm;
        wc.lpszClassName = L"VideoDownloaderTrackPicker";
        RegisterClassExW(&wc);
        s_pickerReg = true;
    }

    TrackPickerState state{};
    state.title = title;
    state.variants = variants;
    for (const auto& c : initialCodes) {
        if (!c.empty()) state.checkedCodes.insert(c);
    }

    int pw = MulDiv(440, static_cast<int>(g_dpi), 96);
    int ph = MulDiv(540, static_cast<int>(g_dpi), 96);

    EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        L"VideoDownloaderTrackPicker",
        TR(L"Select Tracks / Language", L"Выбор дорожек и языка"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, pw, ph,
        owner, nullptr, hInst, &state
    );
    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(dlg, 20, &darkMode, sizeof(darkMode));
    center_window(dlg, owner);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG m{};
    while (IsWindow(dlg) && GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);

    std::vector<std::wstring> out;
    for (const auto& tv : variants) {
        if (!tv.code.empty() && state.checkedCodes.count(tv.code) > 0) {
            out.push_back(tv.code);
        }
    }
    return out;
}

void apply_fetched_metadata_to_ui(MetaResult* res) {
    if (!res->video_formats.empty()) s_videoFormats = res->video_formats;
    if (!res->audio_formats.empty()) s_audioFormats = res->audio_formats;
    if (!res->video_qualities.empty()) s_videoQualities = res->video_qualities;
    if (!res->audio_qualities.empty()) s_audioQualities = res->audio_qualities;
    s_trackVariants = res->track_variants;
    s_selectedFormatIdx = 0;
    s_selectedQualityIdx = 0;

    if (res->ok) {
        clear_url_inline_error();
        s_metaLoaded = true;
        s_loadedUrl = res->source_url;
        s_metaPlatform = flatten_single_line(res->platform);
        std::wstring cleanTitle = flatten_single_line(res->title);
        s_metaTitle = cleanTitle.empty() ? TR(L"Untitled", L"Без названия") : cleanTitle;
        s_lastFetchedTitle = res->title;
        s_lastFetchedUploader = res->uploader;
        s_lastFetchedDuration = res->duration;
        s_lastFetchedThumb = res->thumb_bytes;
        std::wstring cleanAuthor = flatten_single_line(res->uploader);
        s_metaAuthor = TR(L"Author: ", L"Автор: ") + (cleanAuthor.empty() ? L"-" : cleanAuthor);
        s_metaDuration = res->duration.empty() ? L"-" : res->duration;
    } else {
        s_metaLoaded = false;
        s_loadedUrl.clear();
        s_selectedLangCode.clear();
        s_selectedLangs.clear();
        s_trackVariants.clear();
        s_metaTitle = TR(L"Failed to fetch info", L"Не удалось получить данные");
        s_lastFetchedTitle.clear();
        s_lastFetchedUploader.clear();
        s_lastFetchedDuration.clear();
        s_lastFetchedThumb.clear();
        std::wstring cleanErr = flatten_single_line(res->error_msg);
        s_metaAuthor = cleanErr.empty()
            ? TR(L"Unsupported link or network error", L"Ссылка не поддерживается или нет сети")
            : cleanErr;
        s_metaDuration = L"-";
    }

    update_selector_labels();
    sync_options_enabled_state();

    clear_preview_image();
    if (!res->thumb_bytes.empty()) {
        s_previewImg = load_image_from_bytes(res->thumb_bytes, &s_previewStream);
    }

    if (g_hwnd && IsWindow(g_hwnd)) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void maybe_show_track_picker_and_apply(MetaResult* res) {
    if (!res->ok || res->track_variants.size() <= 1) {
        s_selectedLangs.clear();
        s_selectedLangCode.clear();
        apply_fetched_metadata_to_ui(res);
        delete res;
        return;
    }

    std::wstring title = res->title.empty() ? TR(L"Untitled", L"Без названия") : res->title;
    std::vector<std::wstring> chosen = show_track_picker_dialog(g_hwnd, title, res->track_variants, {});
    apply_fetched_metadata_to_ui(res);
    apply_tracks_selection_to_ui(chosen);
    delete res;
}

LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                  UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000)) {
        if (wParam == 'A') {
            SendMessageW(hwnd, EM_SETSEL, 0, -1);
            return 0;
        }
    }
    LRESULT res = DefSubclassProc(hwnd, msg, wParam, lParam);
    if (hwnd == s_editUrl && (msg == WM_CHAR || msg == WM_PASTE || msg == WM_CUT || msg == WM_CLEAR || msg == WM_KEYDOWN)) {
        std::wstring curUrl = trim_w(get_window_wstr(s_editUrl));
        if (!curUrl.empty() && s_urlErrorAlpha > 0.0f) {
            clear_url_inline_error();
        }
        if (curUrl != s_loadedUrl) {
            s_metaLoaded = false;
            s_lastFetchedTitle.clear();
            s_selectedLangCode.clear();
            s_selectedLangs.clear();
            s_trackVariants.clear();
            sync_options_enabled_state();
        }
    }
    return res;
}

LRESULT CALLBACK TracksBtnSubclassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                       UINT_PTR, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd;
        TrackMouseEvent(&tme);

        if (g_hwnd && IsWindow(g_hwnd)) {
            POINT pt{LOWORD(lParam), HIWORD(lParam)};
            MapWindowPoints(hwnd, g_hwnd, &pt, 1);
            register_tracks_tooltip_zone(g_hwnd);
            s_tips.update_hover(pt);
        }
    } else if (msg == WM_MOUSELEAVE) {
        s_tips.reset_tracking();
        s_tips.hide();
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void open_selector_popup(HWND anchorBtn, const std::vector<std::wstring>& items, int& targetIdx) {
    if (items.empty() || !IsWindowEnabled(anchorBtn)) return;

    RECT r{};
    GetWindowRect(anchorBtn, &r);
    s_activeMenuItems = items;
    s_activeMenuWidth = std::max(110, static_cast<int>(r.right - r.left));

    HMENU hMenu = CreatePopupMenu();
    for (size_t i = 0; i < items.size(); ++i) {
        UINT flags = MF_OWNERDRAW;
        if (static_cast<int>(i) == targetIdx) flags |= MF_CHECKED;
        AppendMenuW(hMenu, flags, 1000 + static_cast<UINT>(i), items[i].c_str());
    }

    MENUINFO mi{};
    mi.cbSize = sizeof(mi);
    mi.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    mi.hbrBack = s_brushMenu;
    SetMenuInfo(hMenu, &mi);

    int chosen = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
                                r.left, r.bottom, 0, g_hwnd, nullptr);
    DestroyMenu(hMenu);

    if (chosen >= 1000 && chosen < 1000 + static_cast<int>(items.size())) {
        targetIdx = chosen - 1000;
        update_selector_labels();
    }
}

void recreate_fonts_and_layout(HWND hwnd) {
    if (s_fontRegular) DeleteObject(s_fontRegular);
    if (s_fontBold) DeleteObject(s_fontBold);

    s_fontRegular = CreateFontW(-s(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    s_fontBold = CreateFontW(-s(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    RightLayoutMetrics m = calc_right_layout(hwnd);
    int gap = s(10);

    int fetchW = s(112);
    SetWindowPos(s_editUrl, nullptr, m.innerX, m.b1Top + s(10), std::max(s(80), m.innerW - fetchW - gap), s(28),
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(s_btnFetch, nullptr, m.innerX + m.innerW - fetchW, m.b1Top + s(10), fetchW, s(28),
                 SWP_NOZORDER | SWP_NOACTIVATE);

    BOOL showTracks = (s_metaLoaded && !g_fetchingMeta.load() && s_trackVariants.size() > 1) ? TRUE : FALSE;
    layout_mode_row(hwnd, showTracks);

    int comboTop = m.b2Top + s(43);
    int halfW = (m.innerW - gap) / 2;
    SetWindowPos(s_lblFormat, nullptr, m.innerX, comboTop, halfW, s(16), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(s_btnFormat, nullptr, m.innerX, comboTop + s(18), halfW, s(26), SWP_NOZORDER | SWP_NOACTIVATE);

    SetWindowPos(s_lblQuality, nullptr, m.innerX + halfW + gap, comboTop, halfW, s(16), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(s_btnQuality, nullptr, m.innerX + halfW + gap, comboTop + s(18), halfW, s(26), SWP_NOZORDER | SWP_NOACTIVATE);

    int dirY = m.b3Top + s(12);
    int openW = s(72);
    int browseW = s(74);
    int dGap = s(8);
    int editDirW = std::max(s(70), m.innerW - browseW - openW - dGap * 2);
    SetWindowPos(s_editDir, nullptr, m.innerX, dirY, editDirW, s(28), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(s_btnBrowse, nullptr, m.innerX + editDirW + dGap, dirY, browseW, s(28), SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(s_btnOpenDir, nullptr, m.innerX + editDirW + dGap + browseW + dGap, dirY, openW, s(28), SWP_NOZORDER | SWP_NOACTIVATE);

    int addY = dirY + s(38);
    SetWindowPos(s_btnAdd, nullptr, m.innerX, addY, m.innerW, s(34), SWP_NOZORDER | SWP_NOACTIVATE);

    HWND controls[] = {
        s_editUrl, s_btnFetch, s_radioAudio, s_radioVideo, s_btnTracks,
        s_lblFormat, s_btnFormat, s_lblQuality, s_btnQuality,
        s_editDir, s_btnBrowse, s_btnOpenDir
    };
    for (HWND c : controls) {
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(s_fontRegular), TRUE);
    }
    SendMessageW(s_btnAdd, WM_SETFONT, reinterpret_cast<WPARAM>(s_fontBold), TRUE);
    sync_options_enabled_state();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void trigger_fetch_metadata() {
    if (g_fetchingMeta.load()) return;
    std::wstring url = trim_w(get_window_wstr(s_editUrl));
    if (url.empty()) {
        show_url_inline_error(TR(L"Paste a link first", L"Сначала вставь ссылку"));
        return;
    }

    clear_url_inline_error();
    clear_preview_image();
    s_lastFetchedThumb.clear();
    s_metaLoaded = false;
    s_selectedLangCode.clear();
    s_selectedLangs.clear();
    s_trackVariants.clear();
    EnableWindow(s_btnFetch, FALSE);
    sync_options_enabled_state();

    s_metaPlatform = TR(L"SOURCE: ...", L"ИСТОЧНИК: ...");
    s_metaTitle = TR(L"Fetching video info", L"Подгрузка данных о видео");
    s_metaAuthor = TR(L"Please wait", L"Подожди пару секунд");
    s_metaDuration = L"-";
    InvalidateRect(g_hwnd, nullptr, FALSE);

    start_fetch_metadata(url);
}

void trigger_enqueue_download() {
    std::wstring url = trim_w(get_window_wstr(s_editUrl));
    if (url.empty()) {
        show_url_inline_error(TR(L"Paste a link first", L"Сначала вставь ссылку"));
        return;
    }

    if (!s_metaLoaded || g_fetchingMeta.load()) {
        return;
    }

    int fmtIdx = s_selectedFormatIdx;
    if (is_multi_track_locked_to_mkv()) {
        int mkvIdx = find_mkv_format_index();
        if (mkvIdx >= 0) fmtIdx = mkvIdx;
    }

    std::wstring saveDir = trim_w(get_window_wstr(s_editDir));
    enqueue_download_task(url, saveDir, s_isAudioMode, fmtIdx, s_selectedQualityIdx,
                          s_selectedLangCode, s_selectedLangs, s_trackVariants,
                          s_lastFetchedTitle, s_lastFetchedUploader,
                          s_lastFetchedDuration, s_lastFetchedThumb, s_videoFormats, s_audioFormats,
                          s_videoQualities, s_audioQualities);
    reset_right_panel_to_start();
    update_add_button_label();
}

void browse_folder() {
    IFileOpenDialog* pfd = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&pfd));
    if (SUCCEEDED(hr) && pfd) {
        DWORD opts = 0;
        if (SUCCEEDED(pfd->GetOptions(&opts))) {
            pfd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        }
        pfd->SetTitle(TR(L"Select Output Folder", L"Выбери папку для сохранения"));

        std::wstring curDir = trim_w(get_window_wstr(s_editDir));
        if (!curDir.empty()) {
            IShellItem* pCur = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(curDir.c_str(), nullptr, IID_PPV_ARGS(&pCur))) && pCur) {
                pfd->SetFolder(pCur);
                pCur->Release();
            }
        }

        if (SUCCEEDED(pfd->Show(g_hwnd))) {
            IShellItem* pItem = nullptr;
            if (SUCCEEDED(pfd->GetResult(&pItem)) && pItem) {
                PWSTR pszPath = nullptr;
                if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                    SetWindowTextW(s_editDir, pszPath);
                    CoTaskMemFree(pszPath);
                }
                pItem->Release();
            }
        }
        pfd->Release();
    }
}

void sync_popup_task_state(HWND popup, TaskDetailsPopupData* data) {
    if (!popup || !data) return;
    std::lock_guard<std::mutex> lk(g_queueMutex);
    for (const auto& t : g_tasks) {
        if (t.id == data->taskId) {
            data->task.percent = t.percent;
            data->task.status = t.status;
            data->task.state = t.state;
            break;
        }
    }
    InvalidateRect(popup, nullptr, FALSE);
}

std::wstring format_task_tracks_summary(const QueueTask& t) {
    if (!t.selectedLangs.empty()) {
        std::wstring out;
        for (size_t i = 0; i < t.selectedLangs.size(); ++i) {
            if (i > 0) out += L", ";
            out += t.selectedLangs[i];
        }
        return out;
    }
    if (!t.langCode.empty()) return t.langCode;
    return TR(L"Default / Auto", L"По умолчанию / Авто");
}

std::wstring format_task_format_name(const QueueTask& t) {
    bool multiTrack = (!t.isAudio && t.selectedLangs.size() > 1);
    if (t.isAudio) {
        if (t.formatIdx >= 0 && t.formatIdx < static_cast<int>(t.audioFormats.size())) {
            return t.audioFormats[t.formatIdx];
        }
        return L"mp3";
    }
    if (multiTrack) return L"mkv";
    if (t.formatIdx >= 0 && t.formatIdx < static_cast<int>(t.videoFormats.size())) {
        return t.videoFormats[t.formatIdx];
    }
    return L"mp4";
}

LRESULT CALLBACK TaskDetailsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* data = reinterpret_cast<TaskDetailsPopupData*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            auto* d = reinterpret_cast<TaskDetailsPopupData*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(d));
            if (d) d->img = load_image_from_bytes(d->task.thumbBytes, &d->stream);
            if (g_appIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_appIcon));
            if (g_appIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g_appIconSm));
            center_window(hwnd, cs->hwndParent);
            return 0;
        }
        case WM_SETCURSOR: {
            if (reinterpret_cast<HWND>(wParam) == hwnd && LOWORD(lParam) == HTCLIENT && data) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                if (PtInRect(&data->authorLinkRect, pt) ||
                    PtInRect(&data->ytdlpLinkRect, pt) ||
                    PtInRect(&data->ffmpegLinkRect, pt)) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            if (data) {
                POINT pt{LOWORD(lParam), HIWORD(lParam)};
                if (PtInRect(&data->authorLinkRect, pt)) {
                    ShellExecuteW(hwnd, L"open", kUrlAuthorGitHub, nullptr, nullptr, SW_SHOWNORMAL);
                    return 0;
                }
                if (PtInRect(&data->ytdlpLinkRect, pt)) {
                    ShellExecuteW(hwnd, L"open", kUrlYtDlp, nullptr, nullptr, SW_SHOWNORMAL);
                    return 0;
                }
                if (PtInRect(&data->ffmpegLinkRect, pt)) {
                    ShellExecuteW(hwnd, L"open", kUrlFfmpeg, nullptr, nullptr, SW_SHOWNORMAL);
                    return 0;
                }
            }
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;

            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

            Gdiplus::Graphics g(memDC);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            Gdiplus::SolidBrush bg(UiColor::Bg());
            g.FillRectangle(&bg, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

            float pad = sf(12.0f);
            float innerX = pad + sf(14.0f);
            float innerW = static_cast<float>(w) - innerX * 2.0f;

            Gdiplus::RectF boxR(pad, pad, static_cast<float>(w) - pad * 2.0f, static_cast<float>(h) - pad * 2.0f);
            draw_flat_box(g, boxR, UiColor::Panel(), UiColor::Border());
            g.SetClip(boxR);

            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font fTitle(&ff, 10.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
            Gdiplus::Font fAuthor(&ff, 9.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
            Gdiplus::Font fMeta(&ff, 8.8f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
            Gdiplus::Font fLink(&ff, 8.4f, Gdiplus::FontStyleUnderline, Gdiplus::UnitPoint);
            Gdiplus::SolidBrush brWhite(UiColor::TextMain());
            Gdiplus::SolidBrush brSub(UiColor::TextMuted());
            Gdiplus::SolidBrush brAccent(UiColor::Accent());

            Gdiplus::StringFormat singleLine;
            singleLine.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            singleLine.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

            Gdiplus::StringFormat wrapLine;
            wrapLine.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

            if (data) {
                float y = pad + sf(14.0f);

                std::wstring uiDetailTitle = strip_emoji_for_gdi(data->task.title);
                g.DrawString(uiDetailTitle.c_str(), -1, &fTitle,
                             Gdiplus::RectF(innerX, y, innerW, sf(38.0f)), &wrapLine, &brWhite);
                y += sf(40.0f);

                std::wstring uiUploader = flatten_single_line(data->task.uploader);
                std::wstring authLine = TR(L"Author: ", L"Автор: ") + (uiUploader.empty() ? L"-" : uiUploader);
                g.DrawString(authLine.c_str(), -1, &fAuthor,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brAccent);
                y += sf(26.0f);

                float thumbH = sf(144.0f);
                Gdiplus::RectF thumbSlot(innerX, y, innerW, thumbH);
                draw_flat_box(g, thumbSlot, UiColor::SlotBg(), UiColor::Border());
                if (data->img && data->img->GetLastStatus() == Gdiplus::Ok) {
                    draw_image_aspect_fit(g, data->img, thumbSlot);
                } else {
                    Gdiplus::StringFormat cFmt;
                    cFmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                    cFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    g.DrawString(TR(L"No Thumbnail", L"Нет превью"), -1, &fMeta, thumbSlot, &cFmt, &brSub);
                }

                y = thumbSlot.GetBottom() + sf(12.0f);
                g.DrawString((TR(L"Save to: ", L"Куда сохранять: ") + data->task.saveDir).c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(21.0f);
                g.DrawString((TR(L"Tracks: ", L"Дорожки: ") + format_task_tracks_summary(data->task)).c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(21.0f);
                g.DrawString((TR(L"Format: ", L"Формат: ") + format_task_format_name(data->task)).c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(21.0f);
                std::wstring uiStatus = flatten_single_line(data->task.status);
                std::wstring stLine = uiStatus + L" (" + std::to_wstring(data->task.percent) + L"%)";
                g.DrawString(stLine.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(24.0f);
                Gdiplus::Pen sepPen(UiColor::Border(), sf(1.0f));
                g.DrawLine(&sepPen, innerX, y, innerX + innerW, y);
                y += sf(8.0f);

                std::wstring prefix = TR(L"By ", L"Автор: ");
                std::wstring authorName = L"NIKhamster";
                Gdiplus::RectF prefBox(innerX, y, innerW, sf(18.0f));
                Gdiplus::RectF prefMeas{};
                g.MeasureString(prefix.c_str(), -1, &fMeta, prefBox, &singleLine, &prefMeas);
                g.DrawString(prefix.c_str(), -1, &fMeta, prefBox, &singleLine, &brSub);

                float linkX = innerX + std::max(0.0f, prefMeas.Width - sf(2.0f));
                Gdiplus::RectF linkBox(linkX, y, std::max(sf(40.0f), innerW - (linkX - innerX)), sf(18.0f));
                Gdiplus::RectF linkMeas{};
                g.MeasureString(authorName.c_str(), -1, &fLink, linkBox, &singleLine, &linkMeas);
                g.DrawString(authorName.c_str(), -1, &fLink, linkBox, &singleLine, &brAccent);
                data->authorLinkRect = RECT{
                    static_cast<LONG>(linkBox.X),
                    static_cast<LONG>(linkBox.Y),
                    static_cast<LONG>(linkBox.X + std::max(sf(30.0f), linkMeas.Width)),
                    static_cast<LONG>(linkBox.GetBottom())
                };

                y += sf(20.0f);
                std::wstring ytPrefix = L"Engine: ";
                Gdiplus::RectF ytPrefBox(innerX, y, innerW, sf(18.0f));
                Gdiplus::RectF ytPrefMeas{};
                g.MeasureString(ytPrefix.c_str(), -1, &fMeta, ytPrefBox, &singleLine, &ytPrefMeas);
                g.DrawString(ytPrefix.c_str(), -1, &fMeta, ytPrefBox, &singleLine, &brSub);

                float ytLinkX = innerX + std::max(0.0f, ytPrefMeas.Width - sf(2.0f));
                Gdiplus::RectF rYt(ytLinkX, y, std::max(sf(40.0f), innerW - (ytLinkX - innerX)), sf(18.0f));
                g.DrawString(L"yt-dlp (Unlicense)", -1, &fLink, rYt, &singleLine, &brAccent);
                Gdiplus::RectF ytMeas{};
                g.MeasureString(L"yt-dlp (Unlicense)", -1, &fLink, rYt, &singleLine, &ytMeas);
                data->ytdlpLinkRect = RECT{
                    static_cast<LONG>(rYt.X),
                    static_cast<LONG>(rYt.Y),
                    static_cast<LONG>(rYt.X + std::max(sf(30.0f), ytMeas.Width)),
                    static_cast<LONG>(rYt.GetBottom())
                };

                y += sf(20.0f);
                std::wstring ffPrefix = L"Muxer: ";
                Gdiplus::RectF ffPrefBox(innerX, y, innerW, sf(18.0f));
                Gdiplus::RectF ffPrefMeas{};
                g.MeasureString(ffPrefix.c_str(), -1, &fMeta, ffPrefBox, &singleLine, &ffPrefMeas);
                g.DrawString(ffPrefix.c_str(), -1, &fMeta, ffPrefBox, &singleLine, &brSub);

                float ffLinkX = innerX + std::max(0.0f, ffPrefMeas.Width - sf(2.0f));
                Gdiplus::RectF rFf(ffLinkX, y, std::max(sf(40.0f), innerW - (ffLinkX - innerX)), sf(18.0f));
                g.DrawString(L"ffmpeg (LGPL/GPL)", -1, &fLink, rFf, &singleLine, &brAccent);
                Gdiplus::RectF ffMeas{};
                g.MeasureString(L"ffmpeg (LGPL/GPL)", -1, &fLink, rFf, &singleLine, &ffMeas);
                data->ffmpegLinkRect = RECT{
                    static_cast<LONG>(rFf.X),
                    static_cast<LONG>(rFf.Y),
                    static_cast<LONG>(rFf.X + std::max(sf(30.0f), ffMeas.Width)),
                    static_cast<LONG>(rFf.GetBottom())
                };
            }

            g.ResetClip();
            BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, oldBmp);
            DeleteObject(memBmp);
            DeleteDC(memDC);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY: {
            if (hwnd == g_popupHwnd) g_popupHwnd = nullptr;
            if (data) {
                if (data->img) delete data->img;
                if (data->stream) data->stream->Release();
                delete data;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void open_task_details_window(const QueueTask& task) {
    static bool s_registered = false;
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!s_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = TaskDetailsProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = g_appIcon;
        wc.hIconSm = g_appIconSm;
        wc.lpszClassName = L"VideoDownloaderTaskPopup";
        RegisterClassExW(&wc);
        s_registered = true;
    }

    if (g_popupHwnd && IsWindow(g_popupHwnd)) {
        DestroyWindow(g_popupHwnd);
        g_popupHwnd = nullptr;
    }

    auto* payload = new TaskDetailsPopupData();
    payload->taskId = task.id;
    payload->task = task;

    int pw = MulDiv(460, static_cast<int>(g_dpi), 96);
    int ph = MulDiv(526, static_cast<int>(g_dpi), 96);

    g_popupHwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        L"VideoDownloaderTaskPopup",
        TR(L"Download Details", L"Информация о загрузке"),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, pw, ph,
        g_hwnd, nullptr, hInst, payload
    );
    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(g_popupHwnd, 20, &darkMode, sizeof(darkMode));
    center_window(g_popupHwnd, g_hwnd);
    ShowWindow(g_popupHwnd, SW_SHOW);
    UpdateWindow(g_popupHwnd);
}

void draw_menu_item(const DRAWITEMSTRUCT* dis) {
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    int idx = static_cast<int>(dis->itemID) - 1000;
    bool selected = (dis->itemState & ODS_SELECTED) != 0;
    bool checked = (dis->itemState & ODS_CHECKED) != 0;

    HDC memDC = CreateCompatibleDC(dis->hDC);
    HBITMAP memBmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    Gdiplus::Graphics g(memDC);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::SolidBrush bg(selected ? UiColor::Accent() : UiColor::Card());
    g.FillRectangle(&bg, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

    if (checked && !selected) {
        Gdiplus::SolidBrush bar(UiColor::Accent());
        g.FillRectangle(&bar, 0.0f, 0.0f, sf(3.0f), static_cast<float>(h));
    }

    std::wstring label = (idx >= 0 && idx < static_cast<int>(s_activeMenuItems.size()))
        ? flatten_single_line(s_activeMenuItems[idx])
        : L"";

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fItem(&ff, 8.8f, (selected || checked) ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::SolidBrush brText(selected ? Gdiplus::Color(255, 12, 14, 16) : UiColor::TextMain());

    Gdiplus::StringFormat sfFmt;
    sfFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    g.DrawString(label.c_str(), -1, &fItem,
                 Gdiplus::RectF(sf(10.0f), 0.0f, std::max(sf(10.0f), static_cast<float>(w) - sf(18.0f)), static_cast<float>(h)),
                 &sfFmt, &brText);

    BitBlt(dis->hDC, rc.left, rc.top, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void draw_custom_button(const DRAWITEMSTRUCT* dis) {
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC memDC = CreateCompatibleDC(dis->hDC);
    HBITMAP memBmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    Gdiplus::Graphics g(memDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::SolidBrush parentBg(UiColor::Panel());
    g.FillRectangle(&parentBg, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool isPrimary = (dis->CtlID == ID_BTN_ADD);
    bool isSelector = (dis->CtlID == ID_BTN_FORMAT || dis->CtlID == ID_BTN_QUALITY);

    Gdiplus::Color fillCol = isPrimary ? UiColor::Accent() : UiColor::BtnIdle();
    Gdiplus::Color borderCol = isPrimary ? UiColor::AccentLight() : UiColor::Border();

    if (pressed) {
        fillCol = isPrimary ? UiColor::AccentDark() : UiColor::BtnPressed();
    } else if (disabled) {
        fillCol = UiColor::BtnDisabled();
        borderCol = UiColor::Border();
    }

    draw_flat_box(g, Gdiplus::RectF(0.5f, 0.5f, static_cast<float>(w - 1), static_cast<float>(h - 1)), fillCol, borderCol);

    wchar_t text[128]{};
    GetWindowTextW(dis->hwndItem, text, 127);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fBtn(&ff, isPrimary ? 9.5f : 8.6f,
                     isPrimary ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
                     Gdiplus::UnitPoint);

    Gdiplus::Color txtCol = disabled
        ? UiColor::TextDim()
        : (isPrimary ? Gdiplus::Color(255, 12, 14, 16) : UiColor::TextMain());
    Gdiplus::SolidBrush brText(txtCol);

    Gdiplus::StringFormat sfFmt;
    sfFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    if (isSelector) {
        sfFmt.SetAlignment(Gdiplus::StringAlignmentNear);
        float arrowBoxW = sf(22.0f);
        g.DrawString(text, -1, &fBtn,
                     Gdiplus::RectF(sf(9.0f), 0.0f, std::max(sf(10.0f), static_cast<float>(w) - sf(9.0f) - arrowBoxW), static_cast<float>(h)),
                     &sfFmt, &brText);

        float ax = static_cast<float>(w) - arrowBoxW * 0.5f;
        float ay = static_cast<float>(h) * 0.5f;
        float d = sf(3.5f);
        Gdiplus::PointF pts[3] = {
            Gdiplus::PointF(ax - d, ay - d * 0.55f),
            Gdiplus::PointF(ax + d, ay - d * 0.55f),
            Gdiplus::PointF(ax, ay + d * 0.75f)
        };
        Gdiplus::SolidBrush arrowBrush(disabled ? UiColor::TextDim() : UiColor::Accent());
        g.FillPolygon(&arrowBrush, pts, 3);
    } else {
        sfFmt.SetAlignment(Gdiplus::StringAlignmentCenter);
        g.DrawString(text, -1, &fBtn, Gdiplus::RectF(sf(2.0f), 0.0f, static_cast<float>(w) - sf(4.0f), static_cast<float>(h)),
                     &sfFmt, &brText);
    }

    BitBlt(dis->hDC, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void draw_custom_radio(const DRAWITEMSTRUCT* dis) {
    RECT rc = dis->rcItem;
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;

    HDC memDC = CreateCompatibleDC(dis->hDC);
    HBITMAP memBmp = CreateCompatibleBitmap(dis->hDC, w, h);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    Gdiplus::Graphics g(memDC);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    Gdiplus::SolidBrush panelBg(UiColor::Panel());
    g.FillRectangle(&panelBg, -4.0f, -4.0f, static_cast<float>(w) + 8.0f, static_cast<float>(h) + 8.0f);

    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool checked = !disabled && ((dis->CtlID == ID_RADIO_AUDIO) ? s_isAudioMode : !s_isAudioMode);

    float cy = static_cast<float>(h) * 0.5f;
    float r = sf(6.0f);
    float leftPad = sf(2.0f);
    Gdiplus::RectF circleRect(leftPad, cy - r, r * 2.0f, r * 2.0f);

    Gdiplus::Pen ringPen(disabled
        ? UiColor::TextDim()
        : (checked ? UiColor::Accent() : UiColor::TextMuted()), sf(1.6f));
    Gdiplus::SolidBrush circleFill(UiColor::SlotBg());
    g.FillEllipse(&circleFill, circleRect);
    g.DrawEllipse(&ringPen, circleRect);

    if (checked) {
        float ir = sf(3.0f);
        Gdiplus::SolidBrush dotBrush(UiColor::Accent());
        g.FillEllipse(&dotBrush, Gdiplus::RectF(leftPad + r - ir, cy - ir, ir * 2.0f, ir * 2.0f));
    }

    wchar_t text[128]{};
    GetWindowTextW(dis->hwndItem, text, 127);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fLbl(&ff, 8.8f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::SolidBrush brText(disabled
        ? UiColor::TextDim()
        : (checked ? UiColor::TextMain() : UiColor::TextMuted()));

    Gdiplus::StringFormat sfFmt;
    sfFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    float txtX = leftPad + r * 2.0f + sf(6.0f);
    g.DrawString(text, -1, &fLbl, Gdiplus::RectF(txtX, 0.0f, static_cast<float>(w) - txtX, static_cast<float>(h)),
                 &sfFmt, &brText);

    BitBlt(dis->hDC, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void paint_window(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);

    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    Gdiplus::Graphics g(memDC);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    RightLayoutMetrics m = calc_right_layout(hwnd);
    float pad = sf(12.0f);
    float colGap = sf(12.0f);
    float panelH = static_cast<float>(h) - pad * 2.0f;
    float leftW = std::floor((static_cast<float>(w) - pad * 2.0f - colGap) * 0.50f);

    Gdiplus::SolidBrush bgBrush(UiColor::Bg());
    g.FillRectangle(&bgBrush, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

    Gdiplus::Color panelFill = UiColor::Panel();
    Gdiplus::Color borderCol = UiColor::Border();

    Gdiplus::RectF leftPanelR(pad, pad, leftW, panelH);
    draw_flat_box(g, leftPanelR, panelFill, borderCol);

    Gdiplus::RectF b1R(static_cast<float>(m.rightX), static_cast<float>(m.b1Top),
                       static_cast<float>(m.rightW), static_cast<float>(m.b1H));
    Gdiplus::RectF b2R(static_cast<float>(m.rightX), static_cast<float>(m.b2Top),
                       static_cast<float>(m.rightW), static_cast<float>(m.b2H));
    Gdiplus::RectF b3R(static_cast<float>(m.rightX), static_cast<float>(m.b3Top),
                       static_cast<float>(m.rightW), static_cast<float>(m.b3H));

    draw_flat_box(g, b1R, panelFill, borderCol);
    draw_flat_box(g, b2R, panelFill, borderCol);
    draw_flat_box(g, b3R, panelFill, borderCol);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fHeader(&ff, 8.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fBadge(&ff, 8.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fTitle(&ff, 9.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fSub(&ff, 8.2f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::Font fItemTitle(&ff, 8.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fItemMeta(&ff, 8.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::Font fPct(&ff, 9.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fClose(&ff, 9.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);

    Gdiplus::SolidBrush brHeader(UiColor::TextMuted());
    Gdiplus::SolidBrush brAccent(UiColor::Accent());
    Gdiplus::SolidBrush brWhite(UiColor::TextMain());
    Gdiplus::SolidBrush brSub(UiColor::TextMuted());
    Gdiplus::SolidBrush brOk(UiColor::Accent());
    Gdiplus::SolidBrush brErr(UiColor::ErrorRed());

    Gdiplus::StringFormat singleLine;
    singleLine.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    singleLine.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat titleWrap;
    titleWrap.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

    s_tips.reset_zones();
    register_tracks_tooltip_zone(hwnd);

    std::vector<QueueTask> snapshot;
    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        snapshot = g_tasks;
    }

    g.SetClip(leftPanelR);
    std::wstring qHdr = TR(L"DOWNLOADS & QUEUE (", L"ЗАГРУЗКИ И ОЧЕРЕДЬ (") + std::to_wstring(snapshot.size()) + L")";
    g.DrawString(qHdr.c_str(), -1, &fHeader, Gdiplus::RectF(pad + sf(12.0f), pad + sf(10.0f), leftW - sf(24.0f), sf(20.0f)),
                 &singleLine, &brHeader);

    if (snapshot.empty()) {
        Gdiplus::RectF emptyRect(pad + sf(12.0f), pad + sf(36.0f), leftW - sf(24.0f), sf(22.0f));
        g.DrawString(TR(L"Empty - paste a link on the right, click Fetch Info and add a task",
                        L"Пусто - вставь ссылку справа, нажми Получить инфо и добавь задачу"),
                     -1, &fItemMeta, emptyRect, &singleLine, &brSub);
    } else {
        float rowTop = pad + sf(34.0f);
        float rowH = sf(66.0f);
        float rowGap = sf(7.0f);
        std::lock_guard<std::mutex> lk(g_queueMutex);

        for (size_t i = 0; i < g_tasks.size(); ++i) {
            float y = rowTop + static_cast<float>(i) * (rowH + rowGap);
            if (y + rowH > pad + panelH - sf(10.0f)) {
                g_tasks[i].cardRect = RECT{0, 0, 0, 0};
                g_tasks[i].closeRect = RECT{0, 0, 0, 0};
                continue;
            }

            auto& t = g_tasks[i];
            Gdiplus::RectF rCard(pad + sf(10.0f), y, leftW - sf(20.0f), rowH);
            t.cardRect = RECT{
                static_cast<LONG>(rCard.X),
                static_cast<LONG>(rCard.Y),
                static_cast<LONG>(rCard.GetRight()),
                static_cast<LONG>(rCard.GetBottom())
            };

            draw_flat_box(g, rCard, UiColor::Card(), UiColor::Border());
            g.SetClip(rCard);

            float lx = rCard.X + sf(10.0f);
            float rx = rCard.GetRight() - sf(10.0f);
            float closeSize = sf(18.0f);
            Gdiplus::RectF rClose(rx - closeSize, y + sf(5.0f), closeSize, closeSize);
            t.closeRect = RECT{
                static_cast<LONG>(rClose.X),
                static_cast<LONG>(rClose.Y),
                static_cast<LONG>(rClose.GetRight()),
                static_cast<LONG>(rClose.GetBottom())
            };

            draw_flat_box(g, rClose, UiColor::BtnIdle(), UiColor::Border());
            Gdiplus::StringFormat cFmt;
            cFmt.SetAlignment(Gdiplus::StringAlignmentCenter);
            cFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            cFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            g.DrawString(L"x", -1, &fClose, rClose, &cFmt, &brWhite);

            float pctW = sf(48.0f);
            float pctRight = rClose.X - sf(6.0f);

            std::wstring uiTitle = flatten_single_line(t.title);
            std::wstring headLine = L"[" + t.kindLabel + L"]  " + uiTitle;
            float titleW = std::max(sf(20.0f), pctRight - pctW - lx - sf(4.0f));
            Gdiplus::RectF tRect(lx, y + sf(5.0f), titleW, sf(18.0f));
            bool qTitleClipped = is_text_clipped(g, headLine, fItemTitle, tRect, singleLine);
            g.DrawString(headLine.c_str(), -1, &fItemTitle, tRect, &singleLine, &brWhite);
            RECT qTitleHit{
                static_cast<LONG>(tRect.X),
                static_cast<LONG>(tRect.Y),
                static_cast<LONG>(tRect.GetRight()),
                static_cast<LONG>(tRect.GetBottom())
            };
            s_tips.register_zone(1000 + t.id, qTitleHit, uiTitle, qTitleClipped);

            std::wstring pctStr = std::to_wstring(t.percent) + L"%";
            Gdiplus::StringFormat rightFmt;
            rightFmt.SetAlignment(Gdiplus::StringAlignmentFar);
            rightFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            Gdiplus::SolidBrush* pctBrush = (t.state == TaskState::Error) ? &brErr : &brOk;
            g.DrawString(pctStr.c_str(), -1, &fPct, Gdiplus::RectF(pctRight - pctW, y + sf(4.0f), pctW, sf(18.0f)), &rightFmt, pctBrush);

            std::wstring uiStatus = flatten_single_line(t.status);
            Gdiplus::RectF sRect(lx, y + sf(25.0f), std::max(sf(20.0f), rx - lx), sf(16.0f));
            bool qStatusClipped = is_text_clipped(g, uiStatus, fItemMeta, sRect, singleLine);
            g.DrawString(uiStatus.c_str(), -1, &fItemMeta, sRect, &singleLine, &brSub);
            RECT qStatusHit{
                static_cast<LONG>(sRect.X),
                static_cast<LONG>(sRect.Y),
                static_cast<LONG>(sRect.GetRight()),
                static_cast<LONG>(sRect.GetBottom())
            };
            s_tips.register_zone(2000 + t.id, qStatusHit, uiStatus, qStatusClipped);

            float bX = lx;
            float bY = y + sf(48.0f);
            float bW = std::max(sf(20.0f), rx - lx);
            float bH = sf(6.0f);

            Gdiplus::SolidBrush barBg(UiColor::SlotBg());
            g.FillRectangle(&barBg, bX, bY, bW, bH);

            if (t.percent > 0) {
                float fW = std::max(sf(4.0f), bW * (static_cast<float>(t.percent) / 100.0f));
                fW = std::min(fW, bW);
                Gdiplus::Color barCol = (t.state == TaskState::Error) ? UiColor::ErrorRed() : UiColor::Accent();
                Gdiplus::SolidBrush fillBrush(barCol);
                g.FillRectangle(&fillBrush, bX, bY, fW, bH);
            }

            g.SetClip(leftPanelR);
        }
    }
    g.ResetClip();

    g.SetClip(b1R);

    if (s_urlErrorAlpha > 0.005f && s_editUrl && IsWindow(s_editUrl)) {
        RECT er{};
        if (GetWindowRect(s_editUrl, &er)) {
            POINT tl{er.left, er.top};
            POINT br{er.right, er.bottom};
            ScreenToClient(hwnd, &tl);
            ScreenToClient(hwnd, &br);

            Gdiplus::Color animBorder = lerp_color(UiColor::Border(), UiColor::ErrorRed(), s_urlErrorAlpha);
            Gdiplus::Pen errPen(animBorder, sf(1.6f));
            Gdiplus::RectF editFrame(
                static_cast<float>(tl.x) - sf(1.0f),
                static_cast<float>(tl.y) - sf(1.0f),
                static_cast<float>(br.x - tl.x) + sf(2.0f),
                static_cast<float>(br.y - tl.y) + sf(2.0f)
            );
            g.DrawRectangle(&errPen, editFrame);

            if (!s_urlErrorText.empty()) {
                BYTE alphaByte = static_cast<BYTE>(std::clamp(std::lround(s_urlErrorAlpha * 255.0f), 0L, 255L));
                Gdiplus::Color baseErr = UiColor::ErrorRed();
                Gdiplus::SolidBrush animTxtBrush(Gdiplus::Color(alphaByte, baseErr.GetR(), baseErr.GetG(), baseErr.GetB()));
                Gdiplus::RectF errTxtR(
                    static_cast<float>(tl.x),
                    static_cast<float>(br.y) + sf(1.0f),
                    static_cast<float>(br.x - tl.x),
                    sf(14.0f)
                );
                g.DrawString(s_urlErrorText.c_str(), -1, &fItemMeta, errTxtR, &singleLine, &animTxtBrush);
            }
        }
    }

    float infoY = static_cast<float>(m.b1Top) + sf(60.0f);
    float thumbW = sf(122.0f);
    float thumbH = sf(94.0f);
    Gdiplus::RectF thumbRect(static_cast<float>(m.innerX), infoY, thumbW, thumbH);
    draw_flat_box(g, thumbRect, UiColor::SlotBg(), UiColor::Border());

    if (s_previewImg && s_previewImg->GetLastStatus() == Gdiplus::Ok) {
        draw_image_aspect_fit(g, s_previewImg, thumbRect);
    } else {
        Gdiplus::StringFormat sfCenter;
        sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        g.DrawString(TR(L"THUMBNAIL", L"ОБЛОЖКА"), -1, &fBadge, thumbRect, &sfCenter, &brSub);
    }

    float metaX = thumbRect.GetRight() + sf(10.0f);
    float metaW = std::max(sf(30.0f), static_cast<float>(m.innerX + m.innerW) - metaX);

    Gdiplus::RectF platRectF(metaX, infoY + sf(2.0f), metaW, sf(16.0f));
    bool platClipped = is_text_clipped(g, s_metaPlatform, fBadge, platRectF, singleLine);
    g.DrawString(s_metaPlatform.c_str(), -1, &fBadge, platRectF, &singleLine, &brAccent);
    RECT platRc{
        static_cast<LONG>(platRectF.X),
        static_cast<LONG>(platRectF.Y),
        static_cast<LONG>(platRectF.GetRight()),
        static_cast<LONG>(platRectF.GetBottom())
    };
    std::wstring shortSource = s_metaPlatform;
    if (shortSource.find(L"://") != std::wstring::npos) {
        size_t p = shortSource.rfind(L": ");
        if (p != std::wstring::npos) {
            shortSource = shortSource.substr(0, p + 2) + TR(L"Link", L"Ссылка");
        }
    }
    s_tips.register_zone(1, platRc, shortSource, platClipped);

    Gdiplus::RectF titleRectF(metaX, infoY + sf(20.0f), metaW, sf(36.0f));
    bool titleClipped = is_text_clipped(g, s_metaTitle, fTitle, titleRectF, titleWrap);
    g.DrawString(s_metaTitle.c_str(), -1, &fTitle, titleRectF, &titleWrap, &brWhite);
    RECT titleRc{
        static_cast<LONG>(titleRectF.X),
        static_cast<LONG>(titleRectF.Y),
        static_cast<LONG>(titleRectF.GetRight()),
        static_cast<LONG>(titleRectF.GetBottom())
    };
    s_tips.register_zone(2, titleRc, s_metaTitle, titleClipped);

    float durW = sf(136.0f);
    float gapDur = sf(8.0f);
    float authW = std::max(sf(30.0f), metaW - durW - gapDur);

    Gdiplus::RectF authRectF(metaX, infoY + sf(62.0f), authW, sf(20.0f));
    bool authorClipped = is_text_clipped(g, s_metaAuthor, fSub, authRectF, singleLine);
    g.DrawString(s_metaAuthor.c_str(), -1, &fSub, authRectF, &singleLine, &brSub);
    RECT authRc{
        static_cast<LONG>(authRectF.X),
        static_cast<LONG>(authRectF.Y),
        static_cast<LONG>(authRectF.GetRight()),
        static_cast<LONG>(authRectF.GetBottom())
    };
    s_tips.register_zone(3, authRc, s_metaAuthor, authorClipped);

    std::wstring durLabeled = TR(L"Duration: ", L"Длительность: ") + s_metaDuration;

    Gdiplus::StringFormat durFmt;
    durFmt.SetAlignment(Gdiplus::StringAlignmentFar);
    durFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    durFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    g.DrawString(durLabeled.c_str(), -1, &fSub,
                 Gdiplus::RectF(metaX + authW + gapDur, infoY + sf(62.0f), durW, sf(20.0f)), &durFmt, &brSub);
    g.ResetClip();

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);

    EndPaint(hwnd, &ps);
}

} // namespace

HWND g_hwnd = nullptr;
HWND g_popupHwnd = nullptr;
HICON g_appIcon = nullptr;
HICON g_appIconSm = nullptr;

void load_app_icons(HINSTANCE hInst) {
    if (!g_appIcon) {
        g_appIcon = static_cast<HICON>(LoadImageW(
            hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
        if (!g_appIcon) g_appIcon = LoadIconW(nullptr, IDI_APPLICATION);
    }
    if (!g_appIconSm) {
        g_appIconSm = static_cast<HICON>(LoadImageW(
            hInst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
        if (!g_appIconSm) g_appIconSm = LoadIconW(nullptr, IDI_APPLICATION);
    }
}

void update_add_button_label() {
    if (!s_btnAdd) return;
    bool hasAny = false;
    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        hasAny = !g_tasks.empty();
    }
    SetWindowTextW(s_btnAdd, hasAny
        ? TR(L"Add Another", L"Добавить ещё")
        : TR(L"Add to Queue", L"Добавить в очередь"));
    InvalidateRect(s_btnAdd, nullptr, FALSE);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_TIMER: {
            if (wParam == IDT_URL_ERROR_FADE) {
                if (s_urlErrorHoldTicks > 0) {
                    --s_urlErrorHoldTicks;
                } else {
                    s_urlErrorAlpha = std::max(0.0f, s_urlErrorAlpha - 0.045f);
                    if (s_urlErrorAlpha <= 0.005f) {
                        s_urlErrorAlpha = 0.0f;
                        s_urlErrorText.clear();
                        KillTimer(hwnd, IDT_URL_ERROR_FADE);
                    }
                    invalidate_url_error_area();
                }
                return 0;
            }
            break;
        }

        case WM_CREATE: {
            SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | WS_CLIPCHILDREN);
            g_dpi = get_hwnd_dpi(hwnd);
            s_brushCard = CreateSolidBrush(UiColor::WinStaticBg());
            s_brushInput = CreateSolidBrush(UiColor::WinEditBg());
            s_brushMenu = CreateSolidBrush(UiColor::WinMenuBg());

            if (g_appIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_appIcon));
            if (g_appIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g_appIconSm));

            s_editUrl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                        0, 0, 100, 28, hwnd,
                                        reinterpret_cast<HMENU>(ID_EDIT_URL), nullptr, nullptr);
            SendMessageW(s_editUrl, EM_SETCUEBANNER, TRUE,
                         reinterpret_cast<LPARAM>(TR(L"Paste link", L"Вставь ссылку")));

            s_btnFetch = CreateWindowExW(0, L"BUTTON", TR(L"Fetch Info", L"Получить инфо"),
                                         WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                         0, 0, 110, 28, hwnd,
                                         reinterpret_cast<HMENU>(ID_BTN_FETCH), nullptr, nullptr);

            s_radioAudio = CreateWindowExW(0, L"BUTTON", TR(L"Audio Only", L"Только звук"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_GROUP,
                                           0, 0, 120, 24, hwnd,
                                           reinterpret_cast<HMENU>(ID_RADIO_AUDIO), nullptr, nullptr);

            s_radioVideo = CreateWindowExW(0, L"BUTTON", TR(L"Video + Audio", L"Видео со звуком"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 140, 24, hwnd,
                                           reinterpret_cast<HMENU>(ID_RADIO_VIDEO), nullptr, nullptr);

            s_btnTracks = CreateWindowExW(0, L"BUTTON", TR(L"Track", L"Трек"),
                                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                          0, 0, 92, 24, hwnd,
                                          reinterpret_cast<HMENU>(ID_BTN_TRACKS), nullptr, nullptr);

            s_lblFormat = CreateWindowExW(0, L"STATIC", TR(L"Video Format", L"Формат видео"),
                                          WS_CHILD | WS_VISIBLE,
                                          0, 0, 120, 16, hwnd, nullptr, nullptr, nullptr);

            s_btnFormat = CreateWindowExW(0, L"BUTTON", L"mp4",
                                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                          0, 0, 120, 26, hwnd,
                                          reinterpret_cast<HMENU>(ID_BTN_FORMAT), nullptr, nullptr);

            s_lblQuality = CreateWindowExW(0, L"STATIC", TR(L"Resolution", L"Разрешение"),
                                           WS_CHILD | WS_VISIBLE,
                                           0, 0, 120, 16, hwnd, nullptr, nullptr, nullptr);

            s_btnQuality = CreateWindowExW(0, L"BUTTON", TR(L"Best with Audio", L"Лучшее со звуком"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 140, 26, hwnd,
                                           reinterpret_cast<HMENU>(ID_BTN_QUALITY), nullptr, nullptr);

            s_editDir = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", default_save_dir().c_str(),
                                        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                        0, 0, 200, 28, hwnd,
                                        reinterpret_cast<HMENU>(ID_EDIT_DIR), nullptr, nullptr);

            s_btnBrowse = CreateWindowExW(0, L"BUTTON", TR(L"Browse", L"Папка"),
                                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                          0, 0, 74, 28, hwnd,
                                          reinterpret_cast<HMENU>(ID_BTN_BROWSE), nullptr, nullptr);

            s_btnOpenDir = CreateWindowExW(0, L"BUTTON", TR(L"Open", L"Открыть"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 72, 28, hwnd,
                                           reinterpret_cast<HMENU>(ID_BTN_OPEN_DIR), nullptr, nullptr);

            s_btnAdd = CreateWindowExW(0, L"BUTTON", TR(L"Add to Queue", L"Добавить в очередь"),
                                       WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                       0, 0, 240, 34, hwnd,
                                       reinterpret_cast<HMENU>(ID_BTN_ADD), nullptr, nullptr);

            SetWindowSubclass(s_editUrl, EditSubclassProc, 1, 0);
            SetWindowSubclass(s_editDir, EditSubclassProc, 2, 0);
            SetWindowSubclass(s_btnTracks, TracksBtnSubclassProc, 3, 0);
            s_tips.init(hwnd);

            populate_mode_options(false);
            update_add_button_label();
            recreate_fonts_and_layout(hwnd);
            center_window(hwnd, nullptr);
            return 0;
        }

        case WM_MOUSEMOVE: {
            POINT pt{LOWORD(lParam), HIWORD(lParam)};
            s_tips.update_hover(pt);
            break;
        }

        case WM_MOUSELEAVE: {
            s_tips.reset_tracking();
            POINT cur{};
            GetCursorPos(&cur);
            HWND under = WindowFromPoint(cur);
            if (under != s_btnTracks) {
                s_tips.hide();
            }
            break;
        }

        case WM_MEASUREITEM: {
            auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
            if (mis && mis->CtlType == ODT_MENU) {
                mis->itemWidth = static_cast<UINT>(s_activeMenuWidth);
                mis->itemHeight = static_cast<UINT>(std::max(24, s(26)));
                return TRUE;
            }
            break;
        }

        case WM_LBUTTONDOWN: {
            s_tips.hide();
            POINT pt{LOWORD(lParam), HIWORD(lParam)};
            int closeId = 0;
            {
                std::lock_guard<std::mutex> lk(g_queueMutex);
                for (const auto& t : g_tasks) {
                    if (PtInRect(&t.closeRect, pt)) {
                        closeId = t.id;
                        break;
                    }
                }
            }
            if (closeId > 0) {
                remove_single_task(closeId);
                return 0;
            }
            break;
        }

        case WM_RBUTTONDOWN: {
            s_tips.hide();
            POINT pt{LOWORD(lParam), HIWORD(lParam)};
            QueueTask target{};
            bool found = false;
            {
                std::lock_guard<std::mutex> lk(g_queueMutex);
                for (const auto& t : g_tasks) {
                    if (PtInRect(&t.cardRect, pt)) {
                        target = t;
                        found = true;
                        break;
                    }
                }
            }
            if (found && target.state == TaskState::Queued && target.trackVariants.size() > 1) {
                std::vector<std::wstring> updated = show_track_picker_dialog(
                    hwnd, target.title, target.trackVariants, target.selectedLangs);
                update_queued_task_tracks(target.id, updated);
                return 0;
            }
            break;
        }

        case WM_LBUTTONDBLCLK: {
            s_tips.hide();
            POINT pt{LOWORD(lParam), HIWORD(lParam)};
            QueueTask clicked{};
            bool found = false;
            {
                std::lock_guard<std::mutex> lk(g_queueMutex);
                for (const auto& t : g_tasks) {
                    if (PtInRect(&t.closeRect, pt)) return 0;
                    if (PtInRect(&t.cardRect, pt)) {
                        clicked = t;
                        found = true;
                        break;
                    }
                }
            }
            if (found) open_task_details_window(clicked);
            return 0;
        }

        case WM_DPICHANGED: {
            g_dpi = HIWORD(wParam);
            auto* prc = reinterpret_cast<RECT*>(lParam);
            if (prc) {
                SetWindowPos(hwnd, nullptr, prc->left, prc->top,
                             prc->right - prc->left, prc->bottom - prc->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            recreate_fonts_and_layout(hwnd);
            return 0;
        }

        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (!dis) break;
            if (dis->CtlType == ODT_MENU) {
                draw_menu_item(dis);
                return TRUE;
            }
            if (dis->CtlID == ID_RADIO_AUDIO || dis->CtlID == ID_RADIO_VIDEO) {
                draw_custom_radio(dis);
                return TRUE;
            }
            if (dis->CtlType == ODT_BUTTON) {
                draw_custom_button(dis);
                return TRUE;
            }
            break;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, UiColor::WinStaticText());
            SetBkColor(hdc, UiColor::WinStaticBg());
            return reinterpret_cast<INT_PTR>(s_brushCard);
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, UiColor::WinEditText());
            SetBkColor(hdc, UiColor::WinEditBg());
            return reinterpret_cast<INT_PTR>(s_brushInput);
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == ID_EDIT_URL && code == EN_CHANGE) {
                std::wstring curUrl = trim_w(get_window_wstr(s_editUrl));
                if (!curUrl.empty() && s_urlErrorAlpha > 0.0f) {
                    clear_url_inline_error();
                }
                if (curUrl != s_loadedUrl) {
                    s_metaLoaded = false;
                    s_lastFetchedTitle.clear();
                    s_selectedLangCode.clear();
                    s_selectedLangs.clear();
                    s_trackVariants.clear();
                    sync_options_enabled_state();
                }
            } else if (id == ID_BTN_FETCH && code == BN_CLICKED) {
                trigger_fetch_metadata();
            } else if (id == ID_RADIO_AUDIO && code == BN_CLICKED && s_metaLoaded) {
                populate_mode_options(true);
                SetFocus(hwnd);
            } else if (id == ID_RADIO_VIDEO && code == BN_CLICKED && s_metaLoaded) {
                populate_mode_options(false);
                SetFocus(hwnd);
            } else if (id == ID_BTN_TRACKS && code == BN_CLICKED && s_metaLoaded && s_trackVariants.size() > 1) {
                std::vector<std::wstring> updated = show_track_picker_dialog(
                    hwnd, s_lastFetchedTitle, s_trackVariants, s_selectedLangs);
                apply_tracks_selection_to_ui(updated);
            } else if (id == ID_BTN_FORMAT && code == BN_CLICKED && s_metaLoaded && !is_multi_track_locked_to_mkv()) {
                const auto& fmtList = s_isAudioMode ? s_audioFormats : s_videoFormats;
                std::vector<std::wstring> items = fmtList.empty()
                    ? (s_isAudioMode ? std::vector<std::wstring>{L"mp3"} : std::vector<std::wstring>{L"mp4"})
                    : fmtList;
                open_selector_popup(s_btnFormat, items, s_selectedFormatIdx);
            } else if (id == ID_BTN_QUALITY && code == BN_CLICKED && s_metaLoaded) {
                const auto& qList = s_isAudioMode ? s_audioQualities : s_videoQualities;
                std::vector<std::wstring> items;
                for (const auto& q : qList) items.push_back(q.label);
                if (items.empty()) {
                    items.push_back(s_isAudioMode
                        ? TR(L"Best Quality", L"Лучшее качество")
                        : TR(L"Best with Audio", L"Лучшее со звуком"));
                }
                open_selector_popup(s_btnQuality, items, s_selectedQualityIdx);
            } else if (id == ID_BTN_BROWSE && code == BN_CLICKED) {
                browse_folder();
            } else if (id == ID_BTN_OPEN_DIR && code == BN_CLICKED) {
                std::wstring dir = trim_w(get_window_wstr(s_editDir));
                if (!dir.empty()) {
                    std::error_code ec;
                    fs::create_directories(dir, ec);
                    ShellExecuteW(hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWDEFAULT);
                }
            } else if (id == ID_BTN_ADD && code == BN_CLICKED) {
                trigger_enqueue_download();
            }
            return 0;
        }

        case WM_APP_META_DONE: {
            auto* res = reinterpret_cast<MetaResult*>(lParam);
            g_fetchingMeta = false;
            EnableWindow(s_btnFetch, TRUE);
            maybe_show_track_picker_and_apply(res);
            return 0;
        }

        case WM_APP_QUEUE_UPDATE: {
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int leftW = MulDiv((rc.right - rc.left) - s(12) * 3, 50, 100) + s(16);
            RECT leftRc{0, 0, leftW, rc.bottom};
            InvalidateRect(hwnd, &leftRc, FALSE);
            if (g_popupHwnd && IsWindow(g_popupHwnd)) {
                auto* pData = reinterpret_cast<TaskDetailsPopupData*>(GetWindowLongPtrW(g_popupHwnd, GWLP_USERDATA));
                sync_popup_task_state(g_popupHwnd, pData);
            }
            return 0;
        }

        case WM_PAINT:
            paint_window(hwnd);
            return 0;

        case WM_DESTROY: {
            KillTimer(hwnd, IDT_URL_ERROR_FADE);
            DWORD pidToKill = 0;
            HANDLE hProcToKill = nullptr;
            {
                std::lock_guard<std::mutex> lk(g_procMutex);
                pidToKill = g_activeChildPid;
                hProcToKill = g_activeChildProcess;
            }
            if (pidToKill != 0) terminate_process_tree_by_pid(pidToKill);
            if (hProcToKill) TerminateProcess(hProcToKill, 1);

            if (g_popupHwnd && IsWindow(g_popupHwnd)) DestroyWindow(g_popupHwnd);
            s_tips.destroy();
            clear_preview_image();
            if (s_fontRegular) DeleteObject(s_fontRegular);
            if (s_fontBold) DeleteObject(s_fontBold);
            if (s_brushCard) DeleteObject(s_brushCard);
            if (s_brushInput) DeleteObject(s_brushInput);
            if (s_brushMenu) DeleteObject(s_brushMenu);
            if (g_appIcon && g_appIcon != LoadIconW(nullptr, IDI_APPLICATION)) DestroyIcon(g_appIcon);
            if (g_appIconSm && g_appIconSm != LoadIconW(nullptr, IDI_APPLICATION)) DestroyIcon(g_appIconSm);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}