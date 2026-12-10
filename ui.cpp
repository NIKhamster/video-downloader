#include "ui.h"
#include "localization.h"
#include "tooltips.h"
#include "visual.h"
#include <shellapi.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

extern std::atomic<int> g_fetchMetaProgress;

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
constexpr UINT_PTR IDT_FETCH_PULSE = 78;
constexpr UINT_PTR IDT_CARET_BLINK = 79;

constexpr size_t kMaxUrlChars = 4096;
constexpr size_t kMaxDirChars = 1024;

struct TrackPickerState {
    std::wstring title;
    std::wstring fullTitle;
    bool audioMode = false;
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
    RECT titleRect{};
    bool titleClipped = false;
    HoverTooltips pickerTips;
};

struct GdiTextBox {
    RECT rect{};
    std::wstring text;
    std::wstring placeholder;
    size_t caretPos = 0;
    size_t selAnchor = 0;
    float scrollX = 0.0f;
    bool focused = false;
    bool dragging = false;
    bool isUrl = false;
};

HWND s_btnFetch = nullptr;
HWND s_radioAudio = nullptr;
HWND s_radioVideo = nullptr;
HWND s_btnFormat = nullptr;
HWND s_btnQuality = nullptr;
HWND s_btnTracks = nullptr;
HWND s_btnBrowse = nullptr;
HWND s_btnOpenDir = nullptr;
HWND s_btnAdd = nullptr;

GdiTextBox s_boxUrl{};
GdiTextBox s_boxDir{};
bool s_caretVisible = true;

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
float s_smoothFetchPct = 0.0f;
float s_previewFadeAlpha = 0.0f;
bool s_finishingFetchAnim = false;
MetaResult* s_pendingMetaResult = nullptr;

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

std::wstring s_metaPlatform = AppText::DefaultSource;
std::wstring s_metaTitle = AppText::DefaultTitle;
std::wstring s_metaAuthor = std::wstring(AppText::AuthorPrefix) + L"-";
std::wstring s_metaDuration = L"-";

std::wstring s_lastFetchedTitle;
std::wstring s_lastFetchedUploader;
std::wstring s_lastFetchedDuration;
std::vector<BYTE> s_lastFetchedThumb;

std::vector<std::wstring> s_videoFormats = {L"mp4", L"mkv", L"webm"};
std::vector<std::wstring> s_audioFormats = {L"mp3", L"wav", L"ogg", L"m4a"};
std::vector<QualityOption> s_videoQualities;
std::vector<QualityOption> s_audioQualities;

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

void maybe_show_track_picker_and_apply(MetaResult* res);
void sync_options_enabled_state(bool invalidate = true);
void recreate_fonts_and_layout(HWND hwnd);

void reset_caret_blink(HWND hwnd) {
    s_caretVisible = true;
    if (hwnd && IsWindow(hwnd)) {
        SetTimer(hwnd, IDT_CARET_BLINK, 530, nullptr);
    }
}

void focus_url_box(HWND hwnd) {
    s_boxUrl.focused = true;
    s_boxDir.focused = false;
    s_boxUrl.caretPos = std::min(s_boxUrl.caretPos, s_boxUrl.text.size());
    s_boxUrl.selAnchor = s_boxUrl.caretPos;
    reset_caret_blink(hwnd);
    if (hwnd && IsWindow(hwnd)) {
        SetFocus(hwnd);
    }
}

RightLayoutMetrics calc_right_layout(HWND hwnd) {
    RightLayoutMetrics m{};
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    int pad = s(UiMetrics::OuterPad);
    int colGap = s(UiMetrics::ColGap);
    int secGap = s(UiMetrics::SecGap);

    int leftW = MulDiv(cw - pad * 2 - colGap, 50, 100);
    m.rightX = pad + leftW + colGap;
    m.rightW = std::max(s(220), cw - pad - m.rightX);
    m.innerX = m.rightX + s(12);
    m.innerW = std::max(s(180), m.rightW - s(24));

    int panelBottom = ch - pad;
    m.b1Top = pad;
    m.b1H = s(UiMetrics::Block1H);
    m.b2Top = m.b1Top + m.b1H + secGap;
    m.b2H = s(UiMetrics::Block2H);
    m.b3Top = m.b2Top + m.b2H + secGap;
    m.b3H = std::max(s(UiMetrics::Block3MinH), panelBottom - m.b3Top);
    return m;
}

Gdiplus::RectF child_window_rect_f(HWND parent, HWND child) {
    RECT wr{};
    if (!parent || !child || !IsWindow(parent) || !IsWindow(child) || !GetWindowRect(child, &wr)) {
        return Gdiplus::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    }
    POINT tl{wr.left, wr.top};
    POINT br{wr.right, wr.bottom};
    ScreenToClient(parent, &tl);
    ScreenToClient(parent, &br);
    return Gdiplus::RectF(
        static_cast<float>(tl.x),
        static_cast<float>(tl.y),
        static_cast<float>(br.x - tl.x),
        static_cast<float>(br.y - tl.y)
    );
}

void configure_textbox_format(Gdiplus::StringFormat& fmt) {
    fmt.SetAlignment(Gdiplus::StringAlignmentNear);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetTrimming(Gdiplus::StringTrimmingNone);
    fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap);
}

void clamp_box_text(GdiTextBox& tb) {
    size_t lim = tb.isUrl ? kMaxUrlChars : kMaxDirChars;
    if (tb.text.size() > lim) {
        tb.text.resize(lim);
    }
    tb.caretPos = std::min(tb.caretPos, tb.text.size());
    tb.selAnchor = std::min(tb.selAnchor, tb.text.size());
}

float measure_text_width(Gdiplus::Graphics& g, const Gdiplus::Font& font, const std::wstring& sub) {
    if (sub.empty()) return 0.0f;
    Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
    configure_textbox_format(fmt);
    Gdiplus::RectF box(0.0f, 0.0f, 100000.0f, 100.0f);
    Gdiplus::RectF meas{};
    if (g.MeasureString(sub.c_str(), static_cast<INT>(sub.size()), &font, box, &fmt, &meas) == Gdiplus::Ok) {
        return meas.Width;
    }
    return 0.0f;
}

float caret_offset_in_box(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                          const Gdiplus::RectF& layoutBox, const std::wstring& text, size_t pos) {
    size_t clampedPos = std::min(pos, text.size());
    if (text.empty() || clampedPos == 0) return 0.0f;

    if (clampedPos <= 512) {
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        configure_textbox_format(fmt);
        Gdiplus::CharacterRange range(0, static_cast<INT>(clampedPos));
        fmt.SetMeasurableCharacterRanges(1, &range);

        Gdiplus::Region region;
        if (g.MeasureCharacterRanges(text.c_str(), static_cast<INT>(text.size()), &font, layoutBox, &fmt, 1, &region) == Gdiplus::Ok) {
            Gdiplus::RectF rBound{};
            if (region.GetBounds(&rBound, &g) == Gdiplus::Ok && rBound.Width > 0.0f) {
                return rBound.GetRight() - layoutBox.X;
            }
        }
    }
    return measure_text_width(g, font, text.substr(0, clampedPos));
}

size_t hit_test_textbox_index(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                              const Gdiplus::RectF& box, const GdiTextBox& tb, float clientX) {
    float padX = sf(8.0f);
    float targetRelX = (clientX - (box.X + padX)) + tb.scrollX;
    if (targetRelX <= 0.0f || tb.text.empty()) return 0;

    Gdiplus::RectF layoutBox(box.X + padX, box.Y, 100000.0f, box.Height);
    size_t lo = 0;
    size_t hi = tb.text.size();
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        float wMid = caret_offset_in_box(g, font, layoutBox, tb.text, mid + 1);
        if (wMid < targetRelX) lo = mid + 1;
        else hi = mid;
    }
    return std::min(lo, tb.text.size());
}

void ensure_caret_visible(Gdiplus::Graphics& g, const Gdiplus::Font& font,
                          const Gdiplus::RectF& box, GdiTextBox& tb) {
    float padX = sf(8.0f);
    float innerW = std::max(8.0f, box.Width - padX * 2.0f);
    Gdiplus::RectF layoutBox(box.X + padX, box.Y, 100000.0f, box.Height);
    float caretRelX = caret_offset_in_box(g, font, layoutBox, tb.text, tb.caretPos);

    if (caretRelX - tb.scrollX > innerW) {
        tb.scrollX = caretRelX - innerW;
    } else if (caretRelX - tb.scrollX < 0.0f) {
        tb.scrollX = caretRelX;
    }
    float totalW = tb.text.empty() ? 0.0f : caret_offset_in_box(g, font, layoutBox, tb.text, tb.text.size());
    float maxScroll = std::max(0.0f, totalW - innerW);
    tb.scrollX = std::clamp(tb.scrollX, 0.0f, maxScroll);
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
    if (!g_hwnd || !IsWindow(g_hwnd)) return;
    RECT zone{
        s_boxUrl.rect.left - s(4),
        s_boxUrl.rect.top - s(4),
        s_boxUrl.rect.right + s(4),
        s_boxUrl.rect.bottom + s(18)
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

void show_empty_url_error() {
    s_urlErrorText = AppText::EmptyUrlError;
    s_urlErrorAlpha = 1.0f;
    s_urlErrorHoldTicks = 50;
    focus_url_box(g_hwnd);
    if (g_hwnd && IsWindow(g_hwnd)) {
        SetTimer(g_hwnd, IDT_URL_ERROR_FADE, 30, nullptr);
    }
    invalidate_url_error_area();
}

void show_invalid_url_error(const wchar_t* msg) {
    clear_url_inline_error();
    s_metaLoaded = false;
    s_loadedUrl.clear();
    s_metaPlatform = L"-";
    s_metaTitle = AppText::FetchFailedTitle;
    s_metaAuthor = msg ? msg : AppText::InvalidUrlError;
    s_metaDuration = L"-";
    focus_url_box(g_hwnd);
    sync_options_enabled_state(true);
}

void on_url_text_changed() {
    std::wstring curUrl = trim_w(s_boxUrl.text);
    if (!curUrl.empty() && s_urlErrorAlpha > 0.0f) {
        clear_url_inline_error();
    }
    if (curUrl != s_loadedUrl) {
        s_metaLoaded = false;
        s_lastFetchedTitle.clear();
        s_selectedLangCode.clear();
        s_selectedLangs.clear();
        s_trackVariants.clear();
        sync_options_enabled_state(false);
    }
}

void insert_text_into_box(HWND hwnd, GdiTextBox& tb, const std::wstring& ins) {
    size_t a = std::min(tb.caretPos, tb.selAnchor);
    size_t b = std::max(tb.caretPos, tb.selAnchor);
    tb.text.erase(a, b - a);
    size_t lim = tb.isUrl ? kMaxUrlChars : kMaxDirChars;
    if (tb.text.size() < lim) {
        std::wstring part = ins.substr(0, std::min(ins.size(), lim - tb.text.size()));
        tb.text.insert(a, part);
        tb.caretPos = a + part.size();
    } else {
        tb.caretPos = a;
    }
    tb.selAnchor = tb.caretPos;
    clamp_box_text(tb);
    reset_caret_blink(hwnd);
    if (tb.isUrl) on_url_text_changed();
    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
}

void copy_selection_to_clipboard(HWND hwnd, const GdiTextBox& tb) {
    size_t a = std::min(tb.caretPos, tb.selAnchor);
    size_t b = std::max(tb.caretPos, tb.selAnchor);
    if (b <= a || !OpenClipboard(hwnd)) return;
    EmptyClipboard();
    std::wstring sub = tb.text.substr(a, b - a);
    size_t bytes = (sub.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* p = GlobalLock(hMem);
        if (p) {
            memcpy(p, sub.c_str(), bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
}

void paste_from_clipboard(HWND hwnd, GdiTextBox& tb) {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !OpenClipboard(hwnd)) return;
    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        const wchar_t* pTxt = static_cast<const wchar_t*>(GlobalLock(hData));
        if (pTxt) {
            size_t rawLen = wcsnlen(pTxt, 65536);
            std::wstring pasted(pTxt, rawLen);
            pasted.erase(std::remove(pasted.begin(), pasted.end(), L'\r'), pasted.end());
            pasted.erase(std::remove(pasted.begin(), pasted.end(), L'\n'), pasted.end());
            insert_text_into_box(hwnd, tb, pasted);
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
}

void draw_gdi_textbox(HWND hwnd, Gdiplus::Graphics& g, GdiTextBox& tb, const Gdiplus::RectF& parentClip) {
    float x = static_cast<float>(tb.rect.left);
    float y = static_cast<float>(tb.rect.top);
    float w = static_cast<float>(tb.rect.right - tb.rect.left);
    float h = static_cast<float>(tb.rect.bottom - tb.rect.top);
    if (w <= 2.0f || h <= 2.0f) return;

    clamp_box_text(tb);

    Gdiplus::RectF box(x, y, w, h);
    bool showUrlErr = (tb.isUrl && s_urlErrorAlpha > 0.005f);
    Gdiplus::Color bCol = showUrlErr
        ? lerp_color(UiColor::Border(), UiColor::ErrorRed(), s_urlErrorAlpha)
        : (tb.focused ? UiColor::Accent() : UiColor::Border());
    draw_flat_box(g, box, UiColor::SlotBg(), bCol, true);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fTxt(&ff, UiMetrics::GdiFontRadioPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);

    ensure_caret_visible(g, fTxt, box, tb);

    float padX = sf(8.0f);
    Gdiplus::RectF clipR(x + sf(1.5f), y + sf(1.5f),
                         std::max(2.0f, w - sf(3.0f)),
                         std::max(2.0f, h - sf(3.0f)));

    Gdiplus::GraphicsState gs = g.Save();
    g.IntersectClip(parentClip);
    g.IntersectClip(clipR);

    Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
    configure_textbox_format(fmt);
    float baseX = x + padX - tb.scrollX;
    Gdiplus::RectF textLayout(baseX, y, 100000.0f, h);

    if (tb.text.empty()) {
        if (!tb.placeholder.empty()) {
            Gdiplus::SolidBrush brPh(UiColor::TextDim());
            g.DrawString(tb.placeholder.c_str(), static_cast<INT>(tb.placeholder.size()), &fTxt,
                         Gdiplus::RectF(x + padX, y, std::max(4.0f, w - padX * 2.0f), h),
                         &fmt, &brPh);
        }
    } else {
        size_t a = std::min(tb.caretPos, tb.selAnchor);
        size_t b = std::max(tb.caretPos, tb.selAnchor);

        if (b > a) {
            float x0 = baseX + caret_offset_in_box(g, fTxt, textLayout, tb.text, a);
            float x1 = baseX + caret_offset_in_box(g, fTxt, textLayout, tb.text, b);
            float selH = sf(16.0f);
            float selY = y + (h - selH) * 0.5f;
            Gdiplus::SolidBrush brSel(UiColor::Accent());
            g.FillRectangle(&brSel, x0, selY, std::max(1.0f, x1 - x0), selH);
        }

        Gdiplus::SolidBrush brTxt(UiColor::TextMain());
        g.DrawString(tb.text.c_str(), static_cast<INT>(tb.text.size()), &fTxt, textLayout, &fmt, &brTxt);

        if (b > a) {
            std::wstring selStr = tb.text.substr(a, b - a);
            float x0 = std::max(clipR.X, baseX + caret_offset_in_box(g, fTxt, textLayout, tb.text, a));
            float x1 = std::min(clipR.GetRight(), baseX + caret_offset_in_box(g, fTxt, textLayout, tb.text, b));
            if (x1 > x0) {
                Gdiplus::GraphicsState selGs = g.Save();
                g.IntersectClip(Gdiplus::RectF(x0, y, x1 - x0, h));
                Gdiplus::SolidBrush brSelTxt(UiColor::DarkInk());
                g.DrawString(selStr.c_str(), static_cast<INT>(selStr.size()), &fTxt,
                             textLayout, &fmt, &brSelTxt);
                g.Restore(selGs);
            }
        }
    }

    if (tb.focused && tb.caretPos == tb.selAnchor && s_caretVisible) {
        float caretOff = caret_offset_in_box(g, fTxt, textLayout, tb.text, tb.caretPos);
        float cx = std::floor(baseX + caretOff);
        float ch = sf(14.0f);
        float cy = std::floor(y + (h - ch) * 0.5f);
        Gdiplus::SolidBrush brCaret(UiColor::TextMain());
        g.FillRectangle(&brCaret, cx, cy, sf(1.2f), ch);
    }

    g.Restore(gs);
    (void)hwnd;
}

void draw_preview_smooth(Gdiplus::Graphics& g, Gdiplus::Image* img, const Gdiplus::RectF& slot, float alpha) {
    if (!img || img->GetLastStatus() != Gdiplus::Ok) return;
    UINT iw = img->GetWidth();
    UINT ih = img->GetHeight();
    if (iw == 0 || ih == 0 || slot.Width <= 2.0f || slot.Height <= 2.0f) return;

    float inset = sf(1.5f);
    Gdiplus::RectF innerSlot(
        slot.X + inset,
        slot.Y + inset,
        std::max(1.0f, slot.Width - inset * 2.0f),
        std::max(1.0f, slot.Height - inset * 2.0f)
    );

    float scale = std::min(innerSlot.Width / static_cast<float>(iw), innerSlot.Height / static_cast<float>(ih));
    float dw = static_cast<float>(iw) * scale;
    float dh = static_cast<float>(ih) * scale;
    float dx = innerSlot.X + (innerSlot.Width - dw) * 0.5f;
    float dy = innerSlot.Y + (innerSlot.Height - dh) * 0.5f;

    float clampedA = std::clamp(alpha, 0.0f, 1.0f);
    Gdiplus::ColorMatrix cm = {
        1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 0.0f, clampedA, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f, 1.0f
    };

    Gdiplus::ImageAttributes ia;
    ia.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault, Gdiplus::ColorAdjustTypeBitmap);

    auto prevInterp = g.GetInterpolationMode();
    auto prevPixel = g.GetPixelOffsetMode();
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);

    Gdiplus::RectF dst(dx, dy, dw, dh);
    g.DrawImage(img, dst, 0.0f, 0.0f, static_cast<float>(iw), static_cast<float>(ih),
                Gdiplus::UnitPixel, &ia);

    if (clampedA < 0.99f) {
        BYTE dimA = static_cast<BYTE>(std::clamp(std::lround((1.0f - clampedA) * 125.0f), 0L, 255L));
        Gdiplus::SolidBrush dimBrush(Gdiplus::Color(dimA, 41, 41, 41));
        g.FillRectangle(&dimBrush, dst);
    }

    g.SetInterpolationMode(prevInterp);
    g.SetPixelOffsetMode(prevPixel);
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
        if ((c >= 0xDC00 && c <= 0xDFFF) || c == 0xFE0E || c == 0xFE0F || c == 0x200D || c == 0xFFFD) {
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

void invalidate_thumb_spinner_zone(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) return;
    RightLayoutMetrics m = calc_right_layout(hwnd);
    RECT thumbZone{
        m.innerX - s(2),
        m.b1Top + s(58),
        m.innerX + s(126),
        m.b1Top + s(156)
    };
    InvalidateRect(hwnd, &thumbZone, FALSE);
}

void start_fetch_pulse() {
    s_smoothFetchPct = 0.0f;
    s_previewFadeAlpha = 0.0f;
    s_finishingFetchAnim = false;
    if (s_pendingMetaResult) {
        delete s_pendingMetaResult;
        s_pendingMetaResult = nullptr;
    }
    if (g_hwnd && IsWindow(g_hwnd)) {
        SetTimer(g_hwnd, IDT_FETCH_PULSE, 16, nullptr);
    }
}

void stop_fetch_pulse() {
    if (g_hwnd && IsWindow(g_hwnd)) {
        KillTimer(g_hwnd, IDT_FETCH_PULSE);
    }
    s_smoothFetchPct = 0.0f;
    s_finishingFetchAnim = false;
    g_fetchMetaProgress.store(0);
    if (s_pendingMetaResult) {
        delete s_pendingMetaResult;
        s_pendingMetaResult = nullptr;
    }
}

bool is_multi_track_mode() {
    return (s_selectedLangs.size() > 1);
}

int find_format_index_case_insensitive(const std::vector<std::wstring>& fmtList, const std::wstring& targetExt) {
    std::wstring want = targetExt;
    for (wchar_t& c : want) c = static_cast<wchar_t>(std::towlower(c));
    for (size_t i = 0; i < fmtList.size(); ++i) {
        std::wstring low = fmtList[i];
        for (wchar_t& c : low) c = static_cast<wchar_t>(std::towlower(c));
        if (low == want) return static_cast<int>(i);
    }
    return -1;
}

std::wstring lookup_track_label_by_code(const std::wstring& code) {
    for (const auto& tv : s_trackVariants) {
        if (!tv.code.empty() && tv.code == code) {
            return flatten_single_line(tv.label);
        }
    }
    return flatten_single_line(code);
}

std::wstring build_selected_tracks_tooltip() {
    if (s_selectedLangs.empty()) {
        if (!s_selectedLangCode.empty()) {
            return std::wstring(AppText::SelectedTrackTipPrefix) + lookup_track_label_by_code(s_selectedLangCode);
        }
        return AppText::SelectedDefaultAuto;
    }
    if (s_selectedLangs.size() == 1) {
        return std::wstring(AppText::SelectedTrackTipPrefix) + lookup_track_label_by_code(s_selectedLangs.front());
    }
    std::wstring joined;
    for (size_t i = 0; i < s_selectedLangs.size(); ++i) {
        if (i > 0) joined += L", ";
        joined += lookup_track_label_by_code(s_selectedLangs[i]);
    }
    return std::wstring(AppText::SelectedTracksTipPrefix) + joined;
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

void register_tracks_tooltip_zone(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd) || !s_btnTracks || !IsWindow(s_btnTracks)) return;
    if (!s_metaLoaded || s_trackVariants.size() <= 1 || !IsWindowVisible(s_btnTracks)) return;
    Gdiplus::RectF tf = child_window_rect_f(hwnd, s_btnTracks);
    RECT rcClient{
        static_cast<LONG>(tf.X),
        static_cast<LONG>(tf.Y),
        static_cast<LONG>(tf.GetRight()),
        static_cast<LONG>(tf.GetBottom())
    };
    s_tips.register_zone(ID_BTN_TRACKS, rcClient, build_selected_tracks_tooltip(), true);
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
    s_previewFadeAlpha = 0.0f;
}

void update_selector_labels() {
    if (is_multi_track_mode()) {
        if (s_isAudioMode) {
            int m4aIdx = find_format_index_case_insensitive(s_audioFormats, L"m4a");
            if (m4aIdx >= 0) s_selectedFormatIdx = m4aIdx;
            SetWindowTextW(s_btnFormat, L"m4a");
        } else {
            int mkvIdx = find_format_index_case_insensitive(s_videoFormats, L"mkv");
            if (mkvIdx >= 0) s_selectedFormatIdx = mkvIdx;
            SetWindowTextW(s_btnFormat, L"mkv");
        }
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
        SetWindowTextW(s_btnQuality, s_isAudioMode ? AppText::BestAudioQuality : AppText::BestVideoQuality);
    } else {
        s_selectedQualityIdx = std::clamp(s_selectedQualityIdx, 0, static_cast<int>(list.size()) - 1);
        SetWindowTextW(s_btnQuality, list[s_selectedQualityIdx].label.c_str());
    }

    if (s_btnTracks) {
        SetWindowTextW(s_btnTracks, s_selectedLangs.size() > 1 ? AppText::TracksMultiBtn : AppText::TrackSingleBtn);
    }
}

void layout_mode_row(HWND hwnd, BOOL showTracks) {
    if (!hwnd || !IsWindow(hwnd)) return;
    RightLayoutMetrics m = calc_right_layout(hwnd);

    int optTop = m.b2Top + s(11);
    int rowH = s(24);
    int gap = s(10);
    int tracksW = s(UiMetrics::TracksBtnW);

    int x1 = m.innerX, w1 = 0;
    int x2 = 0, w2 = 0;
    UINT tracksFlags = SWP_NOZORDER | SWP_NOACTIVATE;

    if (showTracks) {
        int radAvail = std::max(s(120), m.innerW - tracksW - gap);
        int halfRad = (radAvail - gap) / 2;
        x1 = m.innerX;
        w1 = halfRad;
        x2 = m.innerX + halfRad + gap;
        w2 = halfRad;
        tracksFlags |= SWP_SHOWWINDOW;
    } else {
        int halfW = (m.innerW - gap) / 2;
        x1 = m.innerX;
        w1 = halfW;
        x2 = m.innerX + halfW + gap;
        w2 = std::max(s(60), (m.innerX + m.innerW) - x2);
        tracksFlags |= SWP_HIDEWINDOW;
    }

    HDWP hdwp = BeginDeferWindowPos(3);
    if (hdwp) {
        hdwp = DeferWindowPos(hdwp, s_radioAudio, nullptr, x1, optTop, w1, rowH, SWP_NOZORDER | SWP_NOACTIVATE);
        hdwp = DeferWindowPos(hdwp, s_radioVideo, nullptr, x2, optTop, w2, rowH, SWP_NOZORDER | SWP_NOACTIVATE);
        hdwp = DeferWindowPos(hdwp, s_btnTracks, nullptr, m.innerX + m.innerW - tracksW, optTop, tracksW, rowH, tracksFlags);
        EndDeferWindowPos(hdwp);
    }
}

void sync_options_enabled_state(bool invalidate) {
    BOOL allowOptions = (s_metaLoaded && !g_fetchingMeta.load() && !s_finishingFetchAnim) ? TRUE : FALSE;
    BOOL multiTrack = is_multi_track_mode();
    BOOL allowFormat = (allowOptions && !multiTrack) ? TRUE : FALSE;
    BOOL showTracks = (allowOptions && s_trackVariants.size() > 1) ? TRUE : FALSE;

    EnableWindow(s_radioAudio, allowOptions);
    EnableWindow(s_radioVideo, allowOptions);
    EnableWindow(s_btnFormat, allowFormat);
    EnableWindow(s_btnQuality, allowOptions);
    EnableWindow(s_btnAdd, allowOptions);
    EnableWindow(s_btnTracks, showTracks);

    if (s_btnFetch && IsWindow(s_btnFetch)) {
        EnableWindow(s_btnFetch, (!g_fetchingMeta.load() && !s_finishingFetchAnim) ? TRUE : FALSE);
    }

    layout_mode_row(g_hwnd, showTracks);

    if (s_radioAudio && IsWindow(s_radioAudio)) InvalidateRect(s_radioAudio, nullptr, FALSE);
    if (s_radioVideo && IsWindow(s_radioVideo)) InvalidateRect(s_radioVideo, nullptr, FALSE);

    if (invalidate && g_hwnd && IsWindow(g_hwnd)) {
        InvalidateRect(g_hwnd, nullptr, FALSE);
    }
}

void populate_mode_options(bool isAudio) {
    s_isAudioMode = isAudio;
    s_selectedFormatIdx = 0;
    s_selectedQualityIdx = 0;

    if (is_multi_track_mode()) {
        if (s_isAudioMode) {
            int m4aIdx = find_format_index_case_insensitive(s_audioFormats, L"m4a");
            if (m4aIdx >= 0) s_selectedFormatIdx = m4aIdx;
        } else {
            int mkvIdx = find_format_index_case_insensitive(s_videoFormats, L"mkv");
            if (mkvIdx >= 0) s_selectedFormatIdx = mkvIdx;
        }
    }

    update_selector_labels();
    sync_options_enabled_state(false);
    if (s_radioAudio && IsWindow(s_radioAudio)) InvalidateRect(s_radioAudio, nullptr, FALSE);
    if (s_radioVideo && IsWindow(s_radioVideo)) InvalidateRect(s_radioVideo, nullptr, FALSE);
    if (g_hwnd && IsWindow(g_hwnd)) InvalidateRect(g_hwnd, nullptr, FALSE);
}

void reset_right_panel_to_start() {
    stop_fetch_pulse();
    s_boxUrl.text.clear();
    s_boxUrl.caretPos = 0;
    s_boxUrl.selAnchor = 0;
    s_boxUrl.scrollX = 0.0f;
    clear_url_inline_error();
    clear_preview_image();
    s_lastFetchedThumb.clear();
    s_lastFetchedTitle.clear();
    s_lastFetchedUploader.clear();
    s_lastFetchedDuration.clear();
    s_videoFormats = {L"mp4", L"mkv", L"webm"};
    s_audioFormats = {L"mp3", L"wav", L"ogg", L"m4a"};
    s_videoQualities.clear();
    s_audioQualities.clear();
    s_selectedLangCode.clear();
    s_selectedLangs.clear();
    s_trackVariants.clear();
    s_metaLoaded = false;
    s_loadedUrl.clear();
    s_metaPlatform = AppText::DefaultSource;
    s_metaTitle = AppText::DefaultTitle;
    s_metaAuthor = std::wstring(AppText::AuthorPrefix) + L"-";
    s_metaDuration = L"-";
    populate_mode_options(false);
}

void apply_tracks_selection_to_ui(const std::vector<std::wstring>& chosenCodes) {
    s_selectedLangs = chosenCodes;
    s_selectedLangCode = chosenCodes.empty() ? L"" : chosenCodes.front();
    if (is_multi_track_mode()) {
        if (s_isAudioMode) {
            int m4aIdx = find_format_index_case_insensitive(s_audioFormats, L"m4a");
            if (m4aIdx >= 0) s_selectedFormatIdx = m4aIdx;
        } else {
            int mkvIdx = find_format_index_case_insensitive(s_videoFormats, L"mkv");
            if (mkvIdx >= 0) s_selectedFormatIdx = mkvIdx;
        }
    }
    update_selector_labels();
    sync_options_enabled_state(true);
}

std::vector<std::wstring> show_track_picker_dialog(HWND owner,
                                                   const std::wstring& title,
                                                   bool audioMode,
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
                    if (d) d->pickerTips.init(hwnd);
                    if (g_appIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_appIcon));
                    if (g_appIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g_appIconSm));
                    center_window(hwnd, cs->hwndParent);
                    return 0;
                }
                case WM_MOVE: {
                    if (st) st->pickerTips.hide();
                    break;
                }
                case WM_MOUSEMOVE: {
                    if (st) {
                        TRACKMOUSEEVENT tme{};
                        tme.cbSize = sizeof(tme);
                        tme.dwFlags = TME_LEAVE;
                        tme.hwndTrack = hwnd;
                        TrackMouseEvent(&tme);

                        POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
                        st->pickerTips.update_hover(pt);

                        if (st->draggingSlider && st->hasSlider && st->maxOffset > 0.0f) {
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
                    }
                    break;
                }
                case WM_MOUSELEAVE: {
                    if (st) {
                        st->pickerTips.reset_tracking();
                        st->pickerTips.hide();
                    }
                    break;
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
                    st->pickerTips.hide();
                    POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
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
                    draw_flat_box(g, panelR, UiColor::Panel(), UiColor::Border(), true);

                    Gdiplus::FontFamily ff(L"Segoe UI");
                    Gdiplus::Font fHdr(&ff, 9.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
                    Gdiplus::Font fMeta(&ff, 8.2f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
                    Gdiplus::Font fItem(&ff, 8.6f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
                    Gdiplus::Font fItemBold(&ff, 8.6f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
                    Gdiplus::Font fBtn(&ff, 9.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);

                    Gdiplus::SolidBrush brText(UiColor::TextMain());
                    Gdiplus::SolidBrush brAccent(UiColor::Accent());
                    Gdiplus::SolidBrush brErr(UiColor::ErrorRed());

                    Gdiplus::StringFormat singleLine;
                    singleLine.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                    singleLine.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                    float ix = panelR.X + sf(12.0f);
                    float iw = panelR.Width - sf(24.0f);
                    float y = panelR.Y + sf(10.0f);

                    g.DrawString(AppText::TrackPickerHeader,
                                 -1, &fHdr, Gdiplus::RectF(ix, y, iw, sf(20.0f)), &singleLine, &brAccent);
                    y += sf(22.0f);

                    if (st) {
                        st->pickerTips.reset_zones();
                        std::wstring uiTitle = flatten_single_line(st->title);
                        Gdiplus::RectF tBox(ix, y, iw, sf(20.0f));
                        st->titleClipped = is_text_clipped(g, uiTitle, fItemBold, tBox, singleLine);
                        g.DrawString(uiTitle.c_str(), -1, &fItemBold, tBox, &singleLine, &brText);
                        st->titleRect = RECT{
                            static_cast<LONG>(tBox.X),
                            static_cast<LONG>(tBox.Y),
                            static_cast<LONG>(tBox.GetRight()),
                            static_cast<LONG>(tBox.GetBottom())
                        };
                        std::wstring tipStr = st->fullTitle.empty() ? uiTitle : flatten_single_line(st->fullTitle);
                        st->pickerTips.register_zone(9001, st->titleRect, tipStr, st->titleClipped);
                        y += sf(20.0f);

                        Gdiplus::SolidBrush* pInfoBrush = &brAccent;
                        std::wstring infoLine;
                        if (st->checkedCodes.size() >= 2) {
                            infoLine = std::wstring(AppText::SelectedPrefix) + std::to_wstring(st->checkedCodes.size()) +
                                       L" tracks -> MKV (video) / M4A (audio)";
                            pInfoBrush = &brErr;
                        } else if (st->checkedCodes.size() == 1) {
                            infoLine = std::wstring(AppText::SelectedPrefix) + *st->checkedCodes.begin();
                        } else {
                            infoLine = AppText::SelectedDefaultAuto;
                        }
                        g.DrawString(infoLine.c_str(), -1, &fMeta,
                                     Gdiplus::RectF(ix, y, iw, sf(18.0f)), &singleLine, pInfoBrush);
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
                        Gdiplus::GraphicsState listGs = g.Save();
                        g.IntersectClip(listClipR);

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
                                          isChecked ? UiColor::Accent() : UiColor::Border(), true);

                            float boxSize = sf(14.0f);
                            float boxX = rRow.X + sf(8.0f);
                            float boxY = rRow.Y + (rRow.Height - boxSize) * 0.5f;
                            Gdiplus::RectF chkR(boxX, boxY, boxSize, boxSize);

                            Gdiplus::Color chkBorder = isChecked ? UiColor::Accent() : UiColor::Border();
                            Gdiplus::Color chkFill = isChecked ? UiColor::Accent() : UiColor::SlotBg();
                            draw_round_rect(g, chkR, sf(2.0f), chkFill, chkBorder, sf(1.1f), true);

                            if (isChecked) {
                                Gdiplus::Pen tickPen(UiColor::DarkInk(), sf(1.9f));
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
                            Gdiplus::RectF lblBox(textX, rRow.Y, std::max(sf(10.0f), rRow.GetRight() - textX - sf(8.0f)), rRow.Height);
                            bool lblClipped = is_text_clipped(g, uiLbl, isChecked ? fItemBold : fItem, lblBox, singleLine);
                            g.DrawString(uiLbl.c_str(), -1,
                                         isChecked ? &fItemBold : &fItem,
                                         lblBox, &singleLine, isChecked ? &brAccent : &brText);

                            RECT rowHit{
                                static_cast<LONG>(lblBox.X),
                                static_cast<LONG>(std::max(listTop, lblBox.Y)),
                                static_cast<LONG>(lblBox.GetRight()),
                                static_cast<LONG>(std::min(listBottom, lblBox.GetBottom()))
                            };
                            st->pickerTips.register_zone(9100 + idx, rowHit, uiLbl, lblClipped);

                            st->itemRects[st->itemCount] = RECT{
                                static_cast<LONG>(rRow.X),
                                static_cast<LONG>(std::max(listTop, rRow.Y)),
                                static_cast<LONG>(rRow.GetRight()),
                                static_cast<LONG>(std::min(listBottom, rRow.GetBottom()))
                            };
                            st->itemIndices[st->itemCount] = idx;
                            ++st->itemCount;
                            (void)isFocused;
                        }
                        g.Restore(listGs);

                        if (st->hasSlider) {
                            float trackX = ix + rowsW + sliderGap;
                            float trackH = std::max(sf(30.0f), availH);
                            Gdiplus::RectF rTrack(trackX, listTop, sliderW, trackH);
                            draw_flat_box(g, rTrack, UiColor::SlotBg(), UiColor::Border(), true);

                            float thumbH = std::max(sf(22.0f), trackH * (static_cast<float>(visibleRows) / static_cast<float>(total)));
                            thumbH = std::min(thumbH, trackH);
                            float ratio = (st->maxOffset > 0.0f) ? (st->scrollOffset / st->maxOffset) : 0.0f;
                            float thumbY = listTop + ratio * (trackH - thumbH);
                            Gdiplus::RectF rThumb(trackX, thumbY, sliderW, thumbH);
                            draw_flat_box(g, rThumb, UiColor::Accent(), UiColor::AccentLight(), false);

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
                        draw_flat_box(g, rOk, UiColor::Accent(), UiColor::AccentLight(), false);
                        Gdiplus::StringFormat okFmt;
                        okFmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                        okFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                        Gdiplus::SolidBrush brOkTxt(UiColor::DarkInk());
                        g.DrawString(AppText::ApplySelectionBtn, -1, &fBtn, rOk, &okFmt, &brOkTxt);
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
                case WM_DESTROY: {
                    if (st) st->pickerTips.destroy();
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
    state.fullTitle = title;
    state.audioMode = audioMode;
    state.variants = variants;
    for (const auto& c : initialCodes) {
        if (!c.empty()) state.checkedCodes.insert(c);
    }

    int pw = s(UiMetrics::TrackPickerW);
    int ph = s(UiMetrics::TrackPickerH);

    EnableWindow(owner, FALSE);
    HWND dlg = CreateWindowExW(
        0,
        L"VideoDownloaderTrackPicker",
        AppText::TrackPickerTitle,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, pw, ph,
        owner, nullptr, hInst, &state
    );
    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(dlg, 20, &darkMode, sizeof(darkMode));
    COLORREF capCol = RGB(25, 25, 25);
    DwmSetWindowAttribute(dlg, 35, &capCol, sizeof(capCol));
    COLORREF brdCol = RGB(41, 41, 41);
    DwmSetWindowAttribute(dlg, 34, &brdCol, sizeof(brdCol));
    center_window(dlg, owner);
    ShowWindow(dlg, SW_SHOW);
    UpdateWindow(dlg);

    MSG m{};
    while (IsWindow(dlg) && GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    if (IsWindow(owner)) {
        EnableWindow(owner, TRUE);
        InvalidateRect(owner, nullptr, FALSE);
        UpdateWindow(owner);
        SetForegroundWindow(owner);
    }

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
        s_metaTitle = cleanTitle.empty() ? AppText::UntitledVideo : cleanTitle;
        s_lastFetchedTitle = res->title;
        s_lastFetchedUploader = res->uploader;
        s_lastFetchedDuration = res->duration;
        s_lastFetchedThumb = res->thumb_bytes;
        std::wstring cleanAuthor = flatten_single_line(res->uploader);
        s_metaAuthor = std::wstring(AppText::AuthorPrefix) + (cleanAuthor.empty() ? L"-" : cleanAuthor);
        s_metaDuration = res->duration.empty() ? L"-" : res->duration;
    } else {
        s_metaLoaded = false;
        s_loadedUrl.clear();
        s_selectedLangCode.clear();
        s_selectedLangs.clear();
        s_trackVariants.clear();
        s_metaPlatform = L"-";
        s_metaTitle = AppText::FetchFailedTitle;
        s_lastFetchedTitle.clear();
        s_lastFetchedUploader.clear();
        s_lastFetchedDuration.clear();
        s_lastFetchedThumb.clear();
        std::wstring cleanErr = flatten_single_line(res->error_msg);
        s_metaAuthor = cleanErr.empty() ? AppText::InvalidUrlError : cleanErr;
        s_metaDuration = L"-";
    }

    update_selector_labels();
    sync_options_enabled_state(false);

    clear_preview_image();
    if (res->ok && !res->thumb_bytes.empty()) {
        s_previewImg = load_image_from_bytes(res->thumb_bytes, &s_previewStream);
        s_previewFadeAlpha = 1.0f;
    }

    if (g_hwnd && IsWindow(g_hwnd)) {
        InvalidateRect(g_hwnd, nullptr, FALSE);
        UpdateWindow(g_hwnd);
    }
}

void maybe_show_track_picker_and_apply(MetaResult* res) {
    bool hasTracks = (res->ok && res->track_variants.size() > 1);
    std::wstring title = res->title.empty() ? AppText::UntitledVideo : res->title;
    std::vector<TrackVariant> variants = res->track_variants;

    apply_fetched_metadata_to_ui(res);
    delete res;

    if (!hasTracks) {
        s_selectedLangs.clear();
        s_selectedLangCode.clear();
        return;
    }

    std::vector<std::wstring> chosen = show_track_picker_dialog(g_hwnd, title, s_isAudioMode, variants, {});
    apply_tracks_selection_to_ui(chosen);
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
    s_activeMenuWidth = std::max(1, static_cast<int>(r.right - r.left));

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
        if (g_hwnd && IsWindow(g_hwnd)) InvalidateRect(g_hwnd, nullptr, FALSE);
    }
}

void recreate_fonts_and_layout(HWND hwnd) {
    if (s_fontRegular) DeleteObject(s_fontRegular);
    if (s_fontBold) DeleteObject(s_fontBold);

    s_fontRegular = create_ui_font(UiMetrics::WinFontRegularHeight, FW_NORMAL);
    s_fontBold = create_ui_font(UiMetrics::WinFontBoldHeight, FW_SEMIBOLD);

    RightLayoutMetrics m = calc_right_layout(hwnd);
    int gap = s(UiMetrics::SecGap);

    int fetchW = s(UiMetrics::FetchBtnW);
    int editH = s(28);
    int editTop = m.b1Top + s(10);
    int editUrlW = std::max(s(80), m.innerW - fetchW - gap);
    s_boxUrl.rect = RECT{m.innerX, editTop, m.innerX + editUrlW, editTop + editH};

    BOOL allowOptions = (s_metaLoaded && !g_fetchingMeta.load() && !s_finishingFetchAnim) ? TRUE : FALSE;
    BOOL showTracks = (allowOptions && s_trackVariants.size() > 1) ? TRUE : FALSE;

    int comboTop = m.b2Top + s(43);
    int halfW = (m.innerW - gap) / 2;
    int rightColX = m.innerX + halfW + gap;
    int rightColW = std::max(s(60), (m.innerX + m.innerW) - rightColX);

    int dirY = m.b3Top + s(12);
    int openW = s(UiMetrics::OpenDirBtnW);
    int browseW = s(UiMetrics::BrowseDirBtnW);
    int dGap = s(UiMetrics::DirBtnGap);
    int editDirW = std::max(s(70), m.innerW - browseW - openW - dGap * 2);
    s_boxDir.rect = RECT{m.innerX, dirY, m.innerX + editDirW, dirY + editH};

    int addY = dirY + s(38);

    HDWP hdwp = BeginDeferWindowPos(7);
    if (hdwp) {
        hdwp = DeferWindowPos(hdwp, s_btnFetch, nullptr, m.innerX + m.innerW - fetchW, editTop, fetchW, editH, SWP_NOZORDER | SWP_NOACTIVATE);
        hdwp = DeferWindowPos(hdwp, s_btnFormat, nullptr, m.innerX, comboTop + s(18), halfW, s(26), SWP_NOZORDER | SWP_NOACTIVATE);
        hdwp = DeferWindowPos(hdwp, s_btnQuality, nullptr, rightColX, comboTop + s(18), rightColW, s(26), SWP_NOZORDER | SWP_NOACTIVATE);
        hdwp = DeferWindowPos(hdwp, s_btnBrowse, nullptr, m.innerX + editDirW + dGap, dirY, browseW, editH, SWP_NOZORDER | SWP_NOACTIVATE);
        hdwp = DeferWindowPos(hdwp, s_btnOpenDir, nullptr, m.innerX + editDirW + dGap + browseW + dGap, dirY, openW, editH, SWP_NOZORDER | SWP_NOACTIVATE);
        hdwp = DeferWindowPos(hdwp, s_btnAdd, nullptr, m.innerX, addY, m.innerW, s(34), SWP_NOZORDER | SWP_NOACTIVATE);
        EndDeferWindowPos(hdwp);
    }

    layout_mode_row(hwnd, showTracks);

    HWND controls[] = {
        s_btnFetch, s_radioAudio, s_radioVideo, s_btnTracks,
        s_btnFormat, s_btnQuality, s_btnBrowse, s_btnOpenDir
    };
    for (HWND c : controls) {
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(s_fontRegular), FALSE);
    }
    SendMessageW(s_btnAdd, WM_SETFONT, reinterpret_cast<WPARAM>(s_fontBold), FALSE);

    InvalidateRect(hwnd, nullptr, FALSE);
}

void trigger_fetch_metadata() {
    if (g_fetchingMeta.load() || s_finishingFetchAnim) return;
    std::wstring url = trim_w(s_boxUrl.text);
    if (url.empty()) {
        show_empty_url_error();
        return;
    }
    if (url.find(L"://") == std::wstring::npos || url.find(L'.') == std::wstring::npos) {
        show_invalid_url_error(AppText::InvalidUrlError);
        return;
    }

    clear_url_inline_error();
    clear_preview_image();
    s_lastFetchedThumb.clear();
    s_metaLoaded = false;
    s_selectedLangCode.clear();
    s_selectedLangs.clear();
    s_trackVariants.clear();
    s_boxUrl.selAnchor = s_boxUrl.caretPos;
    sync_options_enabled_state(false);

    s_metaPlatform = AppText::FetchingSource;
    s_metaTitle = AppText::FetchingTitle;
    s_metaAuthor = AppText::FetchingSubtitle;
    s_metaDuration = L"-";
    start_fetch_pulse();
    if (g_hwnd && IsWindow(g_hwnd)) {
        SetFocus(g_hwnd);
        InvalidateRect(g_hwnd, nullptr, FALSE);
    }

    start_fetch_metadata(url);
}

void trigger_enqueue_download() {
    std::wstring url = trim_w(s_boxUrl.text);
    if (url.empty()) {
        show_empty_url_error();
        return;
    }
    if (url.find(L"://") == std::wstring::npos || url.find(L'.') == std::wstring::npos) {
        show_invalid_url_error(AppText::InvalidUrlError);
        return;
    }

    if (!s_metaLoaded || s_loadedUrl != url || g_fetchingMeta.load() || s_finishingFetchAnim) {
        return;
    }

    bool multiTrack = is_multi_track_mode();
    int fmtIdx = s_selectedFormatIdx;
    if (multiTrack) {
        if (s_isAudioMode) {
            int m4aIdx = find_format_index_case_insensitive(s_audioFormats, L"m4a");
            if (m4aIdx >= 0) fmtIdx = m4aIdx;
        } else {
            int mkvIdx = find_format_index_case_insensitive(s_videoFormats, L"mkv");
            if (mkvIdx >= 0) fmtIdx = mkvIdx;
        }
    }

    std::wstring saveDir = trim_w(s_boxDir.text);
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
        pfd->SetTitle(AppText::BrowseDialogTitle);

        std::wstring curDir = trim_w(s_boxDir.text);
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
                    s_boxDir.text = pszPath;
                    clamp_box_text(s_boxDir);
                    s_boxDir.caretPos = s_boxDir.text.size();
                    s_boxDir.selAnchor = s_boxDir.caretPos;
                    s_boxDir.scrollX = 0.0f;
                    CoTaskMemFree(pszPath);
                    if (g_hwnd && IsWindow(g_hwnd)) InvalidateRect(g_hwnd, nullptr, FALSE);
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
    return AppText::DefaultAutoTrack;
}

std::wstring format_task_format_name(const QueueTask& t) {
    bool multiTrack = (t.selectedLangs.size() > 1);
    if (t.isAudio) {
        if (multiTrack) return L"m4a";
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
                    ShellExecuteW(hwnd, L"open", AppLinks::AuthorGitHub, nullptr, nullptr, SW_SHOWNORMAL);
                    return 0;
                }
                if (PtInRect(&data->ytdlpLinkRect, pt)) {
                    ShellExecuteW(hwnd, L"open", AppLinks::YtDlpReleases, nullptr, nullptr, SW_SHOWNORMAL);
                    return 0;
                }
                if (PtInRect(&data->ffmpegLinkRect, pt)) {
                    ShellExecuteW(hwnd, L"open", AppLinks::FfmpegBuilds, nullptr, nullptr, SW_SHOWNORMAL);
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
            draw_flat_box(g, boxR, UiColor::Panel(), UiColor::Border(), true);
            Gdiplus::GraphicsState boxGs = g.Save();
            g.IntersectClip(boxR);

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
                std::wstring authLine = std::wstring(AppText::AuthorPrefix) + (uiUploader.empty() ? L"-" : uiUploader);
                g.DrawString(authLine.c_str(), -1, &fAuthor,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brAccent);
                y += sf(26.0f);

                float thumbH = sf(144.0f);
                Gdiplus::RectF thumbSlot(innerX, y, innerW, thumbH);
                draw_flat_box(g, thumbSlot, UiColor::SlotBg(), UiColor::Border(), true);
                if (data->img && data->img->GetLastStatus() == Gdiplus::Ok) {
                    float inPad = sf(1.5f);
                    Gdiplus::RectF innerThumb(
                        thumbSlot.X + inPad,
                        thumbSlot.Y + inPad,
                        std::max(1.0f, thumbSlot.Width - inPad * 2.0f),
                        std::max(1.0f, thumbSlot.Height - inPad * 2.0f)
                    );
                    draw_image_aspect_fit(g, data->img, innerThumb);
                } else {
                    Gdiplus::StringFormat cFmt;
                    cFmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                    cFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    g.DrawString(AppText::NoThumbnailText, -1, &fMeta, thumbSlot, &cFmt, &brSub);
                }

                y = thumbSlot.GetBottom() + sf(12.0f);
                g.DrawString((std::wstring(AppText::SaveToPrefix) + data->task.saveDir).c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(21.0f);
                g.DrawString((std::wstring(AppText::TracksFieldPrefix) + format_task_tracks_summary(data->task)).c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(21.0f);
                g.DrawString((std::wstring(AppText::FormatFieldPrefix) + format_task_format_name(data->task)).c_str(), -1, &fMeta,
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

                std::wstring prefix = AppText::ByPrefix;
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

            g.Restore(boxGs);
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

    int pw = s(UiMetrics::DetailsPopupW);
    int ph = s(UiMetrics::DetailsPopupH);

    g_popupHwnd = CreateWindowExW(
        0,
        L"VideoDownloaderTaskPopup",
        AppText::TaskDetailsTitle,
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        CW_USEDEFAULT, CW_USEDEFAULT, pw, ph,
        g_hwnd, nullptr, hInst, payload
    );
    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(g_popupHwnd, 20, &darkMode, sizeof(darkMode));
    COLORREF capCol = RGB(25, 25, 25);
    DwmSetWindowAttribute(g_popupHwnd, 35, &capCol, sizeof(capCol));
    COLORREF brdCol = RGB(41, 41, 41);
    DwmSetWindowAttribute(g_popupHwnd, 34, &brdCol, sizeof(brdCol));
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

    Gdiplus::SolidBrush bg(selected ? UiColor::MenuHover() : UiColor::MenuBg());
    g.FillRectangle(&bg, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

    float barW = sf(3.0f);
    float barInsetY = sf(4.0f);
    float barX = sf(5.0f);
    float textPadX = sf(15.0f);

    if (checked) {
        Gdiplus::SolidBrush bar(UiColor::Accent());
        float barH = std::max(4.0f, static_cast<float>(h) - barInsetY * 2.0f);
        g.FillRectangle(&bar, barX, barInsetY, barW, barH);
    }

    std::wstring label = (idx >= 0 && idx < static_cast<int>(s_activeMenuItems.size()))
        ? flatten_single_line(s_activeMenuItems[idx])
        : L"";

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fItem(&ff, 8.8f, (selected || checked) ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::SolidBrush brText(selected ? UiColor::TextMain() : (checked ? UiColor::AccentLight() : UiColor::TextMuted()));

    Gdiplus::StringFormat sfFmt;
    sfFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::RectF textBox(textPadX, 0.0f, std::max(sf(10.0f), static_cast<float>(w) - textPadX - sf(10.0f)), static_cast<float>(h));
    g.DrawString(label.c_str(), -1, &fItem, textBox, &sfFmt, &brText);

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

    draw_flat_box(g, Gdiplus::RectF(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h)), fillCol, borderCol, true);

    wchar_t text[128]{};
    GetWindowTextW(dis->hwndItem, text, 127);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fBtn(&ff, isPrimary ? UiMetrics::GdiFontBtnPrimaryPt : UiMetrics::GdiFontBtnSecondaryPt,
                     isPrimary ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular,
                     Gdiplus::UnitPoint);

    Gdiplus::Color txtCol = disabled
        ? UiColor::TextDim()
        : (isPrimary ? UiColor::DarkInk() : UiColor::TextMain());
    Gdiplus::SolidBrush brText(txtCol);

    Gdiplus::StringFormat sfFmt;
    sfFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    if (isSelector) {
        sfFmt.SetAlignment(Gdiplus::StringAlignmentNear);
        float textPad = sf(8.0f);
        float arrowBoxW = sf(22.0f);
        g.DrawString(text, -1, &fBtn,
                     Gdiplus::RectF(textPad, 0.0f, std::max(sf(10.0f), static_cast<float>(w) - textPad - arrowBoxW), static_cast<float>(h)),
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
    bool isAudioBtn = (dis->CtlID == ID_RADIO_AUDIO);
    bool checked = !disabled && (isAudioBtn ? s_isAudioMode : !s_isAudioMode);

    float cy = static_cast<float>(h) * 0.5f;
    float r = sf(6.0f);
    float leftPad = sf(1.0f);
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
    Gdiplus::Font fLbl(&ff, UiMetrics::GdiFontRadioPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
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
    float pad = sf(static_cast<float>(UiMetrics::OuterPad));
    float colGap = sf(static_cast<float>(UiMetrics::ColGap));
    float panelH = static_cast<float>(h) - pad * 2.0f;
    float leftW = std::floor((static_cast<float>(w) - pad * 2.0f - colGap) * 0.50f);

    Gdiplus::SolidBrush bgBrush(UiColor::Bg());
    g.FillRectangle(&bgBrush, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

    Gdiplus::Color panelFill = UiColor::Panel();
    Gdiplus::Color borderCol = UiColor::Border();

    Gdiplus::RectF leftPanelR(pad, pad, leftW, panelH);
    draw_flat_box(g, leftPanelR, panelFill, borderCol, true);

    Gdiplus::RectF b1R(static_cast<float>(m.rightX), static_cast<float>(m.b1Top),
                       static_cast<float>(m.rightW), static_cast<float>(m.b1H));
    Gdiplus::RectF b2R(static_cast<float>(m.rightX), static_cast<float>(m.b2Top),
                       static_cast<float>(m.rightW), static_cast<float>(m.b2H));
    Gdiplus::RectF b3R(static_cast<float>(m.rightX), static_cast<float>(m.b3Top),
                       static_cast<float>(m.rightW), static_cast<float>(m.b3H));

    draw_flat_box(g, b1R, panelFill, borderCol, true);
    draw_flat_box(g, b2R, panelFill, borderCol, true);
    draw_flat_box(g, b3R, panelFill, borderCol, true);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fHeader(&ff, UiMetrics::GdiFontHeaderPt, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fBadge(&ff, UiMetrics::GdiFontBadgePt, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fTitle(&ff, UiMetrics::GdiFontTitlePt, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fSub(&ff, UiMetrics::GdiFontSubPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::Font fItemTitle(&ff, UiMetrics::GdiFontItemTitlePt, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
    Gdiplus::Font fItemMeta(&ff, UiMetrics::GdiFontItemMetaPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
    Gdiplus::Font fPct(&ff, UiMetrics::GdiFontPctPt, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);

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

    {
        Gdiplus::GraphicsState leftGs = g.Save();
        g.IntersectClip(leftPanelR);
        std::wstring qHdr = std::wstring(AppText::QueueHeaderPrefix) + std::to_wstring(snapshot.size()) + L")";
        g.DrawString(qHdr.c_str(), -1, &fHeader, Gdiplus::RectF(pad + sf(12.0f), pad + sf(10.0f), leftW - sf(24.0f), sf(20.0f)),
                     &singleLine, &brHeader);

        if (snapshot.empty()) {
            Gdiplus::RectF emptyRect(pad + sf(12.0f), pad + sf(36.0f), leftW - sf(24.0f), sf(22.0f));
            g.DrawString(AppText::QueueEmptyText, -1, &fItemMeta, emptyRect, &singleLine, &brSub);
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

                draw_flat_box(g, rCard, UiColor::Card(), UiColor::Border(), true);
                Gdiplus::GraphicsState cardGs = g.Save();
                g.IntersectClip(rCard);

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

                draw_flat_box(g, rClose, UiColor::BtnIdle(), UiColor::Border(), true);
                float cx = rClose.X + rClose.Width * 0.5f;
                float cy = rClose.Y + rClose.Height * 0.5f;
                float arm = std::min(rClose.Width, rClose.Height) * 0.24f;
                auto prevSmooth = g.GetSmoothingMode();
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                Gdiplus::Pen xPen(UiColor::TextMain(), sf(1.4f));
                xPen.SetStartCap(Gdiplus::LineCapRound);
                xPen.SetEndCap(Gdiplus::LineCapRound);
                g.DrawLine(&xPen, cx - arm, cy - arm, cx + arm, cy + arm);
                g.DrawLine(&xPen, cx + arm, cy - arm, cx - arm, cy + arm);
                g.SetSmoothingMode(prevSmooth);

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

                g.Restore(cardGs);
            }
        }
        g.Restore(leftGs);
    }

    {
        Gdiplus::GraphicsState b1Gs = g.Save();
        g.IntersectClip(b1R);
        draw_gdi_textbox(hwnd, g, s_boxUrl, b1R);

        if (s_urlErrorAlpha > 0.005f && !s_urlErrorText.empty()) {
            BYTE alphaByte = static_cast<BYTE>(std::clamp(std::lround(s_urlErrorAlpha * 255.0f), 0L, 255L));
            Gdiplus::Color baseErr = UiColor::ErrorRed();
            Gdiplus::SolidBrush animTxtBrush(Gdiplus::Color(alphaByte, baseErr.GetR(), baseErr.GetG(), baseErr.GetB()));
            Gdiplus::RectF errTxtR(
                static_cast<float>(s_boxUrl.rect.left),
                static_cast<float>(s_boxUrl.rect.bottom) + sf(1.0f),
                static_cast<float>(s_boxUrl.rect.right - s_boxUrl.rect.left),
                sf(14.0f)
            );
            g.DrawString(s_urlErrorText.c_str(), -1, &fItemMeta, errTxtR, &singleLine, &animTxtBrush);
        }

        float infoY = static_cast<float>(m.b1Top) + sf(60.0f);
        float thumbW = sf(122.0f);
        float thumbH = sf(94.0f);
        Gdiplus::RectF thumbRect(static_cast<float>(m.innerX), infoY, thumbW, thumbH);
        draw_flat_box(g, thumbRect, UiColor::SlotBg(), UiColor::Border(), true);

        bool fetchingNow = g_fetchingMeta.load() || s_finishingFetchAnim;
        if (s_previewImg && s_previewImg->GetLastStatus() == Gdiplus::Ok) {
            draw_preview_smooth(g, s_previewImg, thumbRect, s_previewFadeAlpha);
        } else if (fetchingNow) {
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            float diam = std::min(thumbRect.Width, thumbRect.Height) * 0.56f;
            float cx = thumbRect.X + thumbRect.Width * 0.5f;
            float cy = thumbRect.Y + thumbRect.Height * 0.5f;
            float r = diam * 0.5f;
            float penW = sf(3.2f);

            Gdiplus::RectF arcBox(cx - r, cy - r, diam, diam);
            Gdiplus::Pen trackPen(UiColor::Border(), penW);
            g.DrawEllipse(&trackPen, arcBox);

            float clampedPct = std::clamp(s_smoothFetchPct, 0.0f, 100.0f);
            float sweepAngle = (clampedPct / 100.0f) * 360.0f;
            if (sweepAngle > 0.5f) {
                Gdiplus::Pen spinPen(UiColor::Accent(), penW);
                spinPen.SetStartCap(Gdiplus::LineCapRound);
                spinPen.SetEndCap(Gdiplus::LineCapRound);
                g.DrawArc(&spinPen, arcBox, -90.0f, sweepAngle);
            }

            int shownPct = static_cast<int>(std::lround(clampedPct));
            std::wstring pctText = std::to_wstring(std::clamp(shownPct, 0, 100)) + L"%";
            Gdiplus::StringFormat sfCenter;
            sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
            sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sfCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            g.DrawString(pctText.c_str(), -1, &fBadge, arcBox, &sfCenter, &brWhite);
            g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
        } else {
            Gdiplus::StringFormat sfCenter;
            sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
            sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sfCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            g.DrawString(AppText::ThumbnailPlaceholder, -1, &fBadge, thumbRect, &sfCenter, &brSub);
        }

        float metaX = thumbRect.GetRight() + sf(10.0f);
        float metaRight = static_cast<float>(m.innerX + m.innerW);
        float metaW = std::max(sf(30.0f), metaRight - metaX);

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
                shortSource = shortSource.substr(0, p + 2) + AppText::LinkShort;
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

        std::wstring durLabeled = std::wstring(AppText::DurationPrefix) + s_metaDuration;

        Gdiplus::StringFormat durFmt;
        durFmt.SetAlignment(Gdiplus::StringAlignmentFar);
        durFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        durFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        g.DrawString(durLabeled.c_str(), -1, &fSub,
                     Gdiplus::RectF(metaX + authW + gapDur, infoY + sf(62.0f), durW, sf(20.0f)), &durFmt, &brSub);
        g.Restore(b1Gs);
    }

    {
        Gdiplus::GraphicsState b2Gs = g.Save();
        g.IntersectClip(b2R);
        Gdiplus::RectF fmtBtnR = child_window_rect_f(hwnd, s_btnFormat);
        Gdiplus::RectF qualBtnR = child_window_rect_f(hwnd, s_btnQuality);
        float lblY = static_cast<float>(m.b2Top) + sf(42.0f);

        Gdiplus::Font fFieldLbl(&ff, UiMetrics::GdiFontRadioPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
        const wchar_t* fmtLblText = s_isAudioMode ? AppText::AudioFormatLbl : AppText::VideoFormatLbl;
        const wchar_t* qualLblText = s_isAudioMode ? AppText::AudioQualityLbl : AppText::VideoQualityLbl;

        if (fmtBtnR.Width > 1.0f) {
            g.DrawString(fmtLblText, -1, &fFieldLbl,
                         Gdiplus::RectF(fmtBtnR.X, lblY, fmtBtnR.Width, sf(17.0f)),
                         &singleLine, &brSub);
        }
        if (qualBtnR.Width > 1.0f) {
            g.DrawString(qualLblText, -1, &fFieldLbl,
                         Gdiplus::RectF(qualBtnR.X, lblY, qualBtnR.Width, sf(17.0f)),
                         &singleLine, &brSub);
        }
        g.Restore(b2Gs);
    }

    {
        Gdiplus::GraphicsState b3Gs = g.Save();
        g.IntersectClip(b3R);
        draw_gdi_textbox(hwnd, g, s_boxDir, b3R);
        g.Restore(b3Gs);
    }

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);

    EndPaint(hwnd, &ps);
}

}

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
    SetWindowTextW(s_btnAdd, hasAny ? AppText::AddAnotherBtn : AppText::AddToQueueBtn);
    InvalidateRect(s_btnAdd, nullptr, FALSE);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;

        case WM_TIMER: {
            if (wParam == IDT_CARET_BLINK) {
                if (s_boxUrl.focused || s_boxDir.focused) {
                    s_caretVisible = !s_caretVisible;
                    RECT target = s_boxUrl.focused ? s_boxUrl.rect : s_boxDir.rect;
                    InvalidateRect(hwnd, &target, FALSE);
                } else {
                    KillTimer(hwnd, IDT_CARET_BLINK);
                }
                return 0;
            }
            if (wParam == IDT_FETCH_PULSE) {
                if (g_fetchingMeta.load() || s_finishingFetchAnim) {
                    float target = s_finishingFetchAnim
                        ? 100.0f
                        : static_cast<float>(std::clamp(g_fetchMetaProgress.load(), 0, 100));
                    float diff = target - s_smoothFetchPct;
                    if (std::fabs(diff) > 0.15f) {
                        s_smoothFetchPct += diff * 0.14f;
                    } else {
                        s_smoothFetchPct = target;
                    }
                    invalidate_thumb_spinner_zone(hwnd);

                    if (s_finishingFetchAnim && s_smoothFetchPct >= 99.6f) {
                        s_smoothFetchPct = 100.0f;
                        MetaResult* doneRes = s_pendingMetaResult;
                        s_pendingMetaResult = nullptr;
                        s_finishingFetchAnim = false;
                        g_fetchMetaProgress.store(0);
                        if (doneRes) {
                            maybe_show_track_picker_and_apply(doneRes);
                        }
                        if (!s_previewImg) {
                            KillTimer(hwnd, IDT_FETCH_PULSE);
                        }
                    }
                    return 0;
                }

                if (s_previewImg && s_previewFadeAlpha < 1.0f) {
                    s_previewFadeAlpha = std::min(1.0f, s_previewFadeAlpha + 0.06f);
                    invalidate_thumb_spinner_zone(hwnd);
                    if (s_previewFadeAlpha >= 1.0f) {
                        KillTimer(hwnd, IDT_FETCH_PULSE);
                    }
                } else {
                    KillTimer(hwnd, IDT_FETCH_PULSE);
                }
                return 0;
            }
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

            BOOL darkMode = TRUE;
            DwmSetWindowAttribute(hwnd, 20, &darkMode, sizeof(darkMode));
            COLORREF capCol = RGB(25, 25, 25);
            DwmSetWindowAttribute(hwnd, 35, &capCol, sizeof(capCol));
            COLORREF brdCol = RGB(41, 41, 41);
            DwmSetWindowAttribute(hwnd, 34, &brdCol, sizeof(brdCol));

            if (g_appIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_appIcon));
            if (g_appIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g_appIconSm));

            s_boxUrl.placeholder = AppText::UrlPlaceholder;
            s_boxUrl.isUrl = true;
            s_boxDir.text = default_save_dir();
            clamp_box_text(s_boxDir);
            s_boxDir.caretPos = s_boxDir.text.size();
            s_boxDir.selAnchor = s_boxDir.caretPos;
            s_boxDir.isUrl = false;

            s_btnFetch = CreateWindowExW(0, L"BUTTON", AppText::FetchInfoBtn,
                                         WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                         0, 0, 110, 28, hwnd,
                                         reinterpret_cast<HMENU>(ID_BTN_FETCH), nullptr, nullptr);

            s_radioAudio = CreateWindowExW(0, L"BUTTON", AppText::AudioOnlyRadio,
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_GROUP,
                                           0, 0, 120, 24, hwnd,
                                           reinterpret_cast<HMENU>(ID_RADIO_AUDIO), nullptr, nullptr);

            s_radioVideo = CreateWindowExW(0, L"BUTTON", AppText::VideoAudioRadio,
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 140, 24, hwnd,
                                           reinterpret_cast<HMENU>(ID_RADIO_VIDEO), nullptr, nullptr);

            s_btnTracks = CreateWindowExW(0, L"BUTTON", AppText::TrackSingleBtn,
                                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                          0, 0, 92, 24, hwnd,
                                          reinterpret_cast<HMENU>(ID_BTN_TRACKS), nullptr, nullptr);

            s_btnFormat = CreateWindowExW(0, L"BUTTON", L"mp4",
                                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                          0, 0, 120, 26, hwnd,
                                          reinterpret_cast<HMENU>(ID_BTN_FORMAT), nullptr, nullptr);

            s_btnQuality = CreateWindowExW(0, L"BUTTON", AppText::BestVideoQuality,
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 140, 26, hwnd,
                                           reinterpret_cast<HMENU>(ID_BTN_QUALITY), nullptr, nullptr);

            s_btnBrowse = CreateWindowExW(0, L"BUTTON", AppText::BrowseFolderBtn,
                                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                          0, 0, 74, 28, hwnd,
                                          reinterpret_cast<HMENU>(ID_BTN_BROWSE), nullptr, nullptr);

            s_btnOpenDir = CreateWindowExW(0, L"BUTTON", AppText::OpenFolderBtn,
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 72, 28, hwnd,
                                           reinterpret_cast<HMENU>(ID_BTN_OPEN_DIR), nullptr, nullptr);

            s_btnAdd = CreateWindowExW(0, L"BUTTON", AppText::AddToQueueBtn,
                                       WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                       0, 0, 240, 34, hwnd,
                                       reinterpret_cast<HMENU>(ID_BTN_ADD), nullptr, nullptr);

            SetWindowSubclass(s_btnTracks, TracksBtnSubclassProc, 3, 0);
            s_tips.init(hwnd);

            populate_mode_options(false);
            update_add_button_label();
            recreate_fonts_and_layout(hwnd);
            center_window(hwnd, nullptr);
            return 0;
        }

        case WM_MOUSEMOVE: {
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
            s_tips.update_hover(pt);

            GdiTextBox* dragTb = s_boxUrl.dragging ? &s_boxUrl : (s_boxDir.dragging ? &s_boxDir : nullptr);
            if (dragTb) {
                HDC hdc = GetDC(hwnd);
                Gdiplus::Graphics g(hdc);
                Gdiplus::FontFamily ff(L"Segoe UI");
                Gdiplus::Font fTxt(&ff, UiMetrics::GdiFontRadioPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
                Gdiplus::RectF box(
                    static_cast<float>(dragTb->rect.left),
                    static_cast<float>(dragTb->rect.top),
                    static_cast<float>(dragTb->rect.right - dragTb->rect.left),
                    static_cast<float>(dragTb->rect.bottom - dragTb->rect.top)
                );
                dragTb->caretPos = hit_test_textbox_index(g, fTxt, box, *dragTb, static_cast<float>(pt.x));
                ReleaseDC(hwnd, hdc);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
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
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};

            if (PtInRect(&s_boxUrl.rect, pt) || PtInRect(&s_boxDir.rect, pt)) {
                SetFocus(hwnd);
                bool hitUrl = PtInRect(&s_boxUrl.rect, pt);
                if (hitUrl && s_urlErrorAlpha > 0.0f) {
                    clear_url_inline_error();
                }
                s_boxUrl.focused = hitUrl;
                s_boxDir.focused = !hitUrl;
                GdiTextBox& tb = hitUrl ? s_boxUrl : s_boxDir;
                tb.dragging = true;
                SetCapture(hwnd);
                reset_caret_blink(hwnd);

                HDC hdc = GetDC(hwnd);
                Gdiplus::Graphics g(hdc);
                Gdiplus::FontFamily ff(L"Segoe UI");
                Gdiplus::Font fTxt(&ff, UiMetrics::GdiFontRadioPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
                Gdiplus::RectF box(
                    static_cast<float>(tb.rect.left),
                    static_cast<float>(tb.rect.top),
                    static_cast<float>(tb.rect.right - tb.rect.left),
                    static_cast<float>(tb.rect.bottom - tb.rect.top)
                );
                tb.caretPos = hit_test_textbox_index(g, fTxt, box, tb, static_cast<float>(pt.x));
                if (!(GetKeyState(VK_SHIFT) & 0x8000)) {
                    tb.selAnchor = tb.caretPos;
                }
                ReleaseDC(hwnd, hdc);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }

            s_boxUrl.focused = false;
            s_boxDir.focused = false;
            s_boxUrl.selAnchor = s_boxUrl.caretPos;
            s_boxDir.selAnchor = s_boxDir.caretPos;
            KillTimer(hwnd, IDT_CARET_BLINK);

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
            InvalidateRect(hwnd, nullptr, FALSE);
            break;
        }

        case WM_LBUTTONUP: {
            if (s_boxUrl.dragging || s_boxDir.dragging) {
                s_boxUrl.dragging = false;
                s_boxDir.dragging = false;
                ReleaseCapture();
                return 0;
            }
            break;
        }

        case WM_KEYDOWN: {
            GdiTextBox* tb = s_boxUrl.focused ? &s_boxUrl : (s_boxDir.focused ? &s_boxDir : nullptr);
            if (!tb) break;

            bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

            if (ctrl && (wParam == 'A' || wParam == L'А')) {
                tb->selAnchor = 0;
                tb->caretPos = tb->text.size();
                reset_caret_blink(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (ctrl && (wParam == 'C' || wParam == L'С')) {
                copy_selection_to_clipboard(hwnd, *tb);
                return 0;
            }
            if (ctrl && (wParam == 'X' || wParam == L'Ч')) {
                copy_selection_to_clipboard(hwnd, *tb);
                size_t a = std::min(tb->caretPos, tb->selAnchor);
                size_t b = std::max(tb->caretPos, tb->selAnchor);
                if (b > a) {
                    tb->text.erase(a, b - a);
                    tb->caretPos = a;
                    tb->selAnchor = a;
                    reset_caret_blink(hwnd);
                    if (tb->isUrl) on_url_text_changed();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (ctrl && (wParam == 'V' || wParam == L'М')) {
                paste_from_clipboard(hwnd, *tb);
                return 0;
            }

            if (wParam == VK_LEFT) {
                if (tb->caretPos > 0) --tb->caretPos;
                if (!shift) tb->selAnchor = tb->caretPos;
                reset_caret_blink(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_RIGHT) {
                if (tb->caretPos < tb->text.size()) ++tb->caretPos;
                if (!shift) tb->selAnchor = tb->caretPos;
                reset_caret_blink(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_HOME) {
                tb->caretPos = 0;
                if (!shift) tb->selAnchor = 0;
                reset_caret_blink(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_END) {
                tb->caretPos = tb->text.size();
                if (!shift) tb->selAnchor = tb->caretPos;
                reset_caret_blink(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_BACK) {
                size_t a = std::min(tb->caretPos, tb->selAnchor);
                size_t b = std::max(tb->caretPos, tb->selAnchor);
                if (b > a) {
                    tb->text.erase(a, b - a);
                    tb->caretPos = a;
                    tb->selAnchor = a;
                } else if (tb->caretPos > 0) {
                    tb->text.erase(tb->caretPos - 1, 1);
                    --tb->caretPos;
                    tb->selAnchor = tb->caretPos;
                }
                reset_caret_blink(hwnd);
                if (tb->isUrl) on_url_text_changed();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_DELETE) {
                size_t a = std::min(tb->caretPos, tb->selAnchor);
                size_t b = std::max(tb->caretPos, tb->selAnchor);
                if (b > a) {
                    tb->text.erase(a, b - a);
                    tb->caretPos = a;
                    tb->selAnchor = a;
                } else if (tb->caretPos < tb->text.size()) {
                    tb->text.erase(tb->caretPos, 1);
                    tb->selAnchor = tb->caretPos;
                }
                reset_caret_blink(hwnd);
                if (tb->isUrl) on_url_text_changed();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (wParam == VK_RETURN && tb->isUrl) {
                trigger_fetch_metadata();
                return 0;
            }
            break;
        }

        case WM_CHAR: {
            GdiTextBox* tb = s_boxUrl.focused ? &s_boxUrl : (s_boxDir.focused ? &s_boxDir : nullptr);
            if (!tb) break;
            if (GetKeyState(VK_CONTROL) & 0x8000) break;
            wchar_t ch = static_cast<wchar_t>(wParam);
            if (ch >= 32 && ch != 127) {
                insert_text_into_box(hwnd, *tb, std::wstring(1, ch));
                return 0;
            }
            break;
        }

        case WM_RBUTTONDOWN: {
            s_tips.hide();
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};

            if (PtInRect(&s_boxUrl.rect, pt) || PtInRect(&s_boxDir.rect, pt)) {
                SetFocus(hwnd);
                bool hitUrl = PtInRect(&s_boxUrl.rect, pt);
                if (hitUrl && s_urlErrorAlpha > 0.0f) {
                    clear_url_inline_error();
                }
                s_boxUrl.focused = hitUrl;
                s_boxDir.focused = !hitUrl;
                GdiTextBox& tb = hitUrl ? s_boxUrl : s_boxDir;
                paste_from_clipboard(hwnd, tb);
                return 0;
            }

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
                    hwnd, target.title, target.isAudio, target.trackVariants, target.selectedLangs);
                update_queued_task_tracks(target.id, updated);
                return 0;
            }
            break;
        }

        case WM_LBUTTONDBLCLK: {
            s_tips.hide();
            POINT pt{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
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
            if (id == ID_BTN_FETCH && code == BN_CLICKED) {
                trigger_fetch_metadata();
            } else if (id == ID_RADIO_AUDIO && code == BN_CLICKED && s_metaLoaded) {
                populate_mode_options(true);
                SetFocus(hwnd);
            } else if (id == ID_RADIO_VIDEO && code == BN_CLICKED && s_metaLoaded) {
                populate_mode_options(false);
                SetFocus(hwnd);
            } else if (id == ID_BTN_TRACKS && code == BN_CLICKED && s_metaLoaded && s_trackVariants.size() > 1) {
                std::vector<std::wstring> updated = show_track_picker_dialog(
                    hwnd, s_lastFetchedTitle, s_isAudioMode, s_trackVariants, s_selectedLangs);
                apply_tracks_selection_to_ui(updated);
            } else if (id == ID_BTN_FORMAT && code == BN_CLICKED && s_metaLoaded && !is_multi_track_mode()) {
                const auto& fmtList = s_isAudioMode ? s_audioFormats : s_videoFormats;
                std::vector<std::wstring> items = fmtList.empty()
                    ? (s_isAudioMode ? std::vector<std::wstring>{L"mp3", L"wav", L"ogg", L"m4a"} : std::vector<std::wstring>{L"mp4", L"mkv", L"webm"})
                    : fmtList;
                open_selector_popup(s_btnFormat, items, s_selectedFormatIdx);
            } else if (id == ID_BTN_QUALITY && code == BN_CLICKED && s_metaLoaded) {
                const auto& qList = s_isAudioMode ? s_audioQualities : s_videoQualities;
                std::vector<std::wstring> items;
                for (const auto& q : qList) items.push_back(q.label);
                if (items.empty()) {
                    items.push_back(s_isAudioMode ? AppText::BestAudioQuality : AppText::BestVideoQuality);
                }
                open_selector_popup(s_btnQuality, items, s_selectedQualityIdx);
            } else if (id == ID_BTN_BROWSE && code == BN_CLICKED) {
                browse_folder();
            } else if (id == ID_BTN_OPEN_DIR && code == BN_CLICKED) {
                std::wstring dir = trim_w(s_boxDir.text);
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
            g_fetchMetaProgress.store(0);
            s_finishingFetchAnim = false;
            s_smoothFetchPct = 0.0f;
            KillTimer(hwnd, IDT_FETCH_PULSE);
            sync_options_enabled_state(false);
            if (res) {
                if (!res->ok) {
                    apply_fetched_metadata_to_ui(res);
                    delete res;
                } else {
                    maybe_show_track_picker_and_apply(res);
                }
            }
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
            stop_fetch_pulse();
            KillTimer(hwnd, IDT_URL_ERROR_FADE);
            KillTimer(hwnd, IDT_CARET_BLINK);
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