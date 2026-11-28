#include "ui.h"
#include "theme.h"
#include <shellapi.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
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
    ID_BTN_ADD = 110
};

HWND s_editUrl = nullptr;
HWND s_btnFetch = nullptr;
HWND s_radioAudio = nullptr;
HWND s_radioVideo = nullptr;
HWND s_lblFormat = nullptr;
HWND s_btnFormat = nullptr;
HWND s_lblQuality = nullptr;
HWND s_btnQuality = nullptr;
HWND s_editDir = nullptr;
HWND s_btnBrowse = nullptr;
HWND s_btnOpenDir = nullptr;
HWND s_btnAdd = nullptr;

bool s_isAudioMode = false;
bool s_metaLoaded = false;
std::wstring s_loadedUrl;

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
const wchar_t* kDefaultTitle = TR(L"Paste a link and click \"Fetch Info\"", L"Вставь ссылку и нажми <<Получить инфо>>");

std::wstring s_metaPlatform = kDefaultPlatform;
std::wstring s_metaTitle = kDefaultTitle;
std::wstring s_metaAuthor = TR(L"Author: -", L"Автор: -");
std::wstring s_metaDuration = L"-";

std::wstring s_lastFetchedTitle;
std::wstring s_lastFetchedUploader;
std::wstring s_lastFetchedDuration;
std::vector<BYTE> s_lastFetchedThumb;

std::vector<QualityOption> s_videoQualities;
std::vector<QualityOption> s_audioQualities;

const wchar_t* kUrlYtDlp = L"https://github.com/yt-dlp/yt-dlp/releases/latest";
const wchar_t* kUrlFfmpeg = L"https://www.gyan.dev/ffmpeg/builds/";

std::wstring get_window_wstr(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return L"";
    std::wstring buf(len + 1, L'\0');
    GetWindowTextW(h, buf.data(), len + 1);
    buf.resize(len);
    return buf;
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
    const wchar_t* vidFmts[] = {L"mp4", L"mkv", L"webm"};
    const wchar_t* audFmts[] = {L"mp3", L"ogg", L"wav"};
    int fIdx = std::clamp(s_selectedFormatIdx, 0, 2);
    SetWindowTextW(s_btnFormat, s_isAudioMode ? audFmts[fIdx] : vidFmts[fIdx]);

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

    InvalidateRect(s_btnFormat, nullptr, TRUE);
    InvalidateRect(s_btnQuality, nullptr, TRUE);
}

void sync_options_enabled_state() {
    BOOL allowOptions = (s_metaLoaded && !g_fetchingMeta.load()) ? TRUE : FALSE;
    EnableWindow(s_radioAudio, allowOptions);
    EnableWindow(s_radioVideo, allowOptions);
    EnableWindow(s_btnFormat, allowOptions);
    EnableWindow(s_btnQuality, allowOptions);
    EnableWindow(s_btnAdd, allowOptions);
    InvalidateRect(s_radioAudio, nullptr, TRUE);
    InvalidateRect(s_radioVideo, nullptr, TRUE);
    InvalidateRect(s_btnFormat, nullptr, TRUE);
    InvalidateRect(s_btnQuality, nullptr, TRUE);
    InvalidateRect(s_btnAdd, nullptr, TRUE);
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
    InvalidateRect(s_radioAudio, nullptr, TRUE);
    InvalidateRect(s_radioVideo, nullptr, TRUE);
}

void reset_right_panel_to_start() {
    SetWindowTextW(s_editUrl, L"");
    clear_preview_image();
    s_lastFetchedThumb.clear();
    s_lastFetchedTitle.clear();
    s_lastFetchedUploader.clear();
    s_lastFetchedDuration.clear();
    s_videoQualities.clear();
    s_audioQualities.clear();
    s_metaLoaded = false;
    s_loadedUrl.clear();
    s_metaPlatform = kDefaultPlatform;
    s_metaTitle = kDefaultTitle;
    s_metaAuthor = TR(L"Author: -", L"Автор: -");
    s_metaDuration = L"-";
    populate_mode_options(false);
    sync_options_enabled_state();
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
        if (curUrl != s_loadedUrl) {
            s_metaLoaded = false;
            s_lastFetchedTitle.clear();
            sync_options_enabled_state();
        }
    }
    return res;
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

    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right - rc.left;
    int pad = s(12);
    int colGap = s(12);

    int leftW = MulDiv(cw - pad * 2 - colGap, 50, 100);
    int rightX = pad + leftW + colGap;
    int rightW = cw - pad - rightX;

    int fetchW = s(112);
    int uGap = s(6);
    SetWindowPos(s_editUrl, nullptr, rightX + s(10), s(22), rightW - s(20) - fetchW - uGap, s(28), SWP_NOZORDER);
    SetWindowPos(s_btnFetch, nullptr, rightX + rightW - s(10) - fetchW, s(22), fetchW, s(28), SWP_NOZORDER);

    int optTop = s(198);
    int halfW = (rightW - s(26)) / 2;
    SetWindowPos(s_radioAudio, nullptr, rightX + s(10), optTop, halfW, s(22), SWP_NOZORDER);
    SetWindowPos(s_radioVideo, nullptr, rightX + s(16) + halfW, optTop, halfW, s(22), SWP_NOZORDER);

    int comboTop = optTop + s(26);
    SetWindowPos(s_lblFormat, nullptr, rightX + s(10), comboTop, halfW, s(16), SWP_NOZORDER);
    SetWindowPos(s_btnFormat, nullptr, rightX + s(10), comboTop + s(18), halfW, s(26), SWP_NOZORDER);

    SetWindowPos(s_lblQuality, nullptr, rightX + s(16) + halfW, comboTop, halfW, s(16), SWP_NOZORDER);
    SetWindowPos(s_btnQuality, nullptr, rightX + s(16) + halfW, comboTop + s(18), halfW, s(26), SWP_NOZORDER);

    int dirY = s(304);
    int openW = s(72);
    int browseW = s(74);
    int dGap = s(6);
    int editDirW = std::max(s(70), rightW - s(20) - browseW - openW - dGap * 2);
    SetWindowPos(s_editDir, nullptr, rightX + s(10), dirY, editDirW, s(28), SWP_NOZORDER);
    SetWindowPos(s_btnBrowse, nullptr, rightX + s(10) + editDirW + dGap, dirY, browseW, s(28), SWP_NOZORDER);
    SetWindowPos(s_btnOpenDir, nullptr, rightX + s(10) + editDirW + dGap + browseW + dGap, dirY, openW, s(28), SWP_NOZORDER);

    int addY = dirY + s(38);
    SetWindowPos(s_btnAdd, nullptr, rightX + s(10), addY, rightW - s(20), s(34), SWP_NOZORDER);

    HWND controls[] = {
        s_editUrl, s_btnFetch, s_radioAudio, s_radioVideo,
        s_lblFormat, s_btnFormat, s_lblQuality, s_btnQuality,
        s_editDir, s_btnBrowse, s_btnOpenDir
    };
    for (HWND c : controls) {
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(s_fontRegular), TRUE);
    }
    SendMessageW(s_btnAdd, WM_SETFONT, reinterpret_cast<WPARAM>(s_fontBold), TRUE);
    sync_options_enabled_state();
    InvalidateRect(hwnd, nullptr, TRUE);
}

void trigger_fetch_metadata() {
    if (g_fetchingMeta.load()) return;
    std::wstring url = trim_w(get_window_wstr(s_editUrl));
    if (url.empty()) {
        MessageBoxW(g_hwnd, TR(L"Paste a link first.", L"Сначала вставь ссылку."), L"Video Downloader", MB_ICONINFORMATION);
        return;
    }

    clear_preview_image();
    s_lastFetchedThumb.clear();
    s_metaLoaded = false;
    EnableWindow(s_btnFetch, FALSE);
    sync_options_enabled_state();

    s_metaPlatform = TR(L"SOURCE: ", L"ИСТОЧНИК: ") + url.substr(0, std::min<size_t>(url.size(), 40));
    s_metaTitle = TR(L"Fetching video info...", L"Подгрузка данных о видео...");
    s_metaAuthor = TR(L"Please wait...", L"Подожди пару секунд...");
    s_metaDuration = L"-";
    InvalidateRect(g_hwnd, nullptr, FALSE);

    start_fetch_metadata(url);
}

void trigger_enqueue_download() {
    if (!s_metaLoaded || g_fetchingMeta.load()) {
        MessageBoxW(g_hwnd, TR(L"Click \"Fetch Info\" first.", L"Сначала нажми <<Получить инфо>>."), L"Video Downloader", MB_ICONINFORMATION);
        return;
    }

    std::wstring url = trim_w(get_window_wstr(s_editUrl));
    if (url.empty()) {
        MessageBoxW(g_hwnd, TR(L"Paste a link first.", L"Сначала вставь ссылку."), L"Video Downloader", MB_ICONINFORMATION);
        return;
    }

    std::wstring saveDir = trim_w(get_window_wstr(s_editDir));
    enqueue_download_task(url, saveDir, s_isAudioMode, s_selectedFormatIdx, s_selectedQualityIdx,
                          s_lastFetchedTitle, s_lastFetchedUploader, s_lastFetchedDuration,
                          s_lastFetchedThumb, s_videoQualities, s_audioQualities);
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

LRESULT CALLBACK TaskDetailsProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* data = reinterpret_cast<TaskDetailsPopupData*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            auto* d = reinterpret_cast<TaskDetailsPopupData*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(d));
            if (d) d->img = load_image_from_bytes(d->task.thumbBytes, &d->stream);
            if (g_appIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_appIcon));
            if (g_appIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g_appIconSm));
            return 0;
        }
        case WM_SETCURSOR: {
            if (reinterpret_cast<HWND>(wParam) == hwnd && LOWORD(lParam) == HTCLIENT && data) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd, &pt);
                if (PtInRect(&data->ytdlpLinkRect, pt) || PtInRect(&data->ffmpegLinkRect, pt)) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            if (data) {
                POINT pt{LOWORD(lParam), HIWORD(lParam)};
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
            float innerX = pad + sf(12.0f);
            float innerW = static_cast<float>(w) - innerX * 2.0f;

            Gdiplus::RectF boxR(pad, pad, static_cast<float>(w) - pad * 2.0f, static_cast<float>(h) - pad * 2.0f);
            draw_flat_box(g, boxR, UiColor::Panel(), UiColor::Border());
            g.SetClip(boxR);

            float thumbH = sf(160.0f);
            Gdiplus::RectF thumbSlot(innerX, pad + sf(12.0f), innerW, thumbH);

            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font fTitle(&ff, 9.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
            Gdiplus::Font fMeta(&ff, 8.8f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
            Gdiplus::Font fLink(&ff, 8.8f, Gdiplus::FontStyleUnderline, Gdiplus::UnitPoint);
            Gdiplus::SolidBrush brWhite(UiColor::TextMain());
            Gdiplus::SolidBrush brSub(UiColor::TextMuted());
            Gdiplus::SolidBrush brLink(UiColor::Accent());

            if (data && data->img && data->img->GetLastStatus() == Gdiplus::Ok) {
                draw_image_aspect_fit(g, data->img, thumbSlot);
            } else {
                draw_flat_box(g, thumbSlot, UiColor::SlotBg(), UiColor::Border());
                Gdiplus::StringFormat cFmt;
                cFmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                cFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                g.DrawString(TR(L"No Thumbnail", L"Нет превью"), -1, &fMeta, thumbSlot, &cFmt, &brSub);
            }

            if (data) {
                Gdiplus::StringFormat singleLine;
                singleLine.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                singleLine.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

                Gdiplus::StringFormat wrapLine;
                wrapLine.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                float y = thumbSlot.GetBottom() + sf(12.0f);
                g.DrawString(data->task.title.c_str(), -1, &fTitle,
                             Gdiplus::RectF(innerX, y, innerW, sf(42.0f)), &wrapLine, &brWhite);

                y += sf(46.0f);
                std::wstring authLine = TR(L"Author: ", L"Автор: ") + (data->task.uploader.empty() ? L"-" : data->task.uploader);
                g.DrawString(authLine.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(24.0f);
                std::wstring durLine = TR(L"Duration: ", L"Длительность: ") + (data->task.duration.empty() ? L"-" : data->task.duration);
                g.DrawString(durLine.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(24.0f);
                std::wstring kindLine = TR(L"Settings: ", L"Параметры: ") + data->task.kindLabel +
                                        TR(L"   -   Progress: ", L"   -   Прогресс: ") + std::to_wstring(data->task.percent) + L"%";
                g.DrawString(kindLine.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(24.0f);
                g.DrawString(data->task.status.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(24.0f);
                g.DrawString((TR(L"Folder: ", L"Папка: ") + data->task.saveDir).c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(24.0f);
                g.DrawString(TR(L"By NIKhamster (github.com/NIKhamster)", L"Автор: NIKhamster (github.com/NIKhamster)"), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(20.0f)), &singleLine, &brSub);

                y += sf(26.0f);
                Gdiplus::RectF rYt(innerX, y, innerW, sf(20.0f));
                g.DrawString(TR(L"Official yt-dlp releases", L"Официальный yt-dlp (GitHub)"), -1, &fLink, rYt, &singleLine, &brLink);
                data->ytdlpLinkRect = RECT{
                    static_cast<LONG>(rYt.X),
                    static_cast<LONG>(rYt.Y),
                    static_cast<LONG>(rYt.GetRight()),
                    static_cast<LONG>(rYt.GetBottom())
                };

                y += sf(22.0f);
                Gdiplus::RectF rFf(innerX, y, innerW, sf(20.0f));
                g.DrawString(TR(L"Official ffmpeg builds", L"Официальный ffmpeg (Windows)"), -1, &fLink, rFf, &singleLine, &brLink);
                data->ffmpegLinkRect = RECT{
                    static_cast<LONG>(rFf.X),
                    static_cast<LONG>(rFf.Y),
                    static_cast<LONG>(rFf.GetRight()),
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
    int ph = MulDiv(540, static_cast<int>(g_dpi), 96);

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
        ? s_activeMenuItems[idx]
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

    Gdiplus::SolidBrush cardBg(UiColor::Panel());
    g.FillRectangle(&cardBg, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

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

    float pad = sf(12.0f);
    float colGap = sf(12.0f);
    float topPad = sf(12.0f);
    float panelH = static_cast<float>(h) - topPad - pad;

    float leftW = std::floor((static_cast<float>(w) - pad * 2.0f - colGap) * 0.50f);
    float rightX = pad + leftW + colGap;
    float rightW = static_cast<float>(w) - pad - rightX;

    Gdiplus::SolidBrush bgBrush(UiColor::Bg());
    g.FillRectangle(&bgBrush, 0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));

    Gdiplus::Color panelFill = UiColor::Panel();
    Gdiplus::Color borderCol = UiColor::Border();

    Gdiplus::RectF leftPanelR(pad, topPad, leftW, panelH);
    draw_flat_box(g, leftPanelR, panelFill, borderCol);

    float secGap = sf(10.0f);
    float b1H = sf(172.0f);
    float b2H = sf(96.0f);
    float b3Y = topPad + b1H + secGap + b2H + secGap;
    float b3H = std::max(sf(96.0f), (topPad + panelH) - b3Y);

    Gdiplus::RectF b1R(rightX, topPad, rightW, b1H);
    Gdiplus::RectF b2R(rightX, topPad + b1H + secGap, rightW, b2H);
    Gdiplus::RectF b3R(rightX, b3Y, rightW, b3H);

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

    std::vector<QueueTask> snapshot;
    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        snapshot = g_tasks;
    }

    g.SetClip(leftPanelR);
    std::wstring qHdr = TR(L"DOWNLOADS & QUEUE (", L"ЗАГРУЗКИ И ОЧЕРЕДЬ (") + std::to_wstring(snapshot.size()) + L")";
    g.DrawString(qHdr.c_str(), -1, &fHeader, Gdiplus::RectF(pad + sf(12.0f), topPad + sf(10.0f), leftW - sf(24.0f), sf(20.0f)),
                 &singleLine, &brHeader);

    if (snapshot.empty()) {
        Gdiplus::RectF emptyRect(pad + sf(12.0f), topPad + sf(36.0f), leftW - sf(24.0f), sf(22.0f));
        g.DrawString(TR(L"Empty - paste a link on the right, click \"Fetch Info\" and add a task",
                        L"Пусто - вставь ссылку справа, нажми <<Получить инфо>> и добавь задачу"),
                     -1, &fItemMeta, emptyRect, &singleLine, &brSub);
    } else {
        float rowTop = topPad + sf(34.0f);
        float rowH = sf(66.0f);
        float rowGap = sf(7.0f);
        std::lock_guard<std::mutex> lk(g_queueMutex);

        for (size_t i = 0; i < g_tasks.size(); ++i) {
            float y = rowTop + static_cast<float>(i) * (rowH + rowGap);
            if (y + rowH > topPad + panelH - sf(10.0f)) {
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

            std::wstring headLine = L"[" + t.kindLabel + L"]  " + t.title;
            float titleW = std::max(sf(20.0f), pctRight - pctW - lx - sf(4.0f));
            Gdiplus::RectF tRect(lx, y + sf(5.0f), titleW, sf(18.0f));
            g.DrawString(headLine.c_str(), -1, &fItemTitle, tRect, &singleLine, &brWhite);

            std::wstring pctStr = std::to_wstring(t.percent) + L"%";
            Gdiplus::StringFormat rightFmt;
            rightFmt.SetAlignment(Gdiplus::StringAlignmentFar);
            rightFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            Gdiplus::SolidBrush* pctBrush = (t.state == TaskState::Error) ? &brErr : &brOk;
            g.DrawString(pctStr.c_str(), -1, &fPct, Gdiplus::RectF(pctRight - pctW, y + sf(4.0f), pctW, sf(18.0f)), &rightFmt, pctBrush);

            Gdiplus::RectF sRect(lx, y + sf(25.0f), std::max(sf(20.0f), rx - lx), sf(16.0f));
            g.DrawString(t.status.c_str(), -1, &fItemMeta, sRect, &singleLine, &brSub);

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
    float infoY = topPad + sf(60.0f);
    float thumbW = sf(122.0f);
    float thumbH = sf(94.0f);
    Gdiplus::RectF thumbRect(rightX + sf(10.0f), infoY, thumbW, thumbH);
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
    float metaW = std::max(sf(30.0f), rightX + rightW - sf(10.0f) - metaX);

    g.DrawString(s_metaPlatform.c_str(), -1, &fBadge,
                 Gdiplus::RectF(metaX, infoY + sf(4.0f), metaW, sf(18.0f)), &singleLine, &brAccent);
    g.DrawString(s_metaTitle.c_str(), -1, &fTitle,
                 Gdiplus::RectF(metaX, infoY + sf(26.0f), metaW, sf(24.0f)), &singleLine, &brWhite);

    float durW = sf(136.0f);
    float gapDur = sf(8.0f);
    float authW = std::max(sf(30.0f), metaW - durW - gapDur);

    g.DrawString(s_metaAuthor.c_str(), -1, &fSub,
                 Gdiplus::RectF(metaX, infoY + sf(56.0f), authW, sf(22.0f)), &singleLine, &brSub);

    std::wstring durLabeled = TR(L"Duration: ", L"Длительность: ") + s_metaDuration;

    Gdiplus::StringFormat durFmt;
    durFmt.SetAlignment(Gdiplus::StringAlignmentFar);
    durFmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    durFmt.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    g.DrawString(durLabeled.c_str(), -1, &fSub,
                 Gdiplus::RectF(metaX + authW + gapDur, infoY + sf(56.0f), durW, sf(22.0f)), &durFmt, &brSub);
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
    InvalidateRect(s_btnAdd, nullptr, TRUE);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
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
                         reinterpret_cast<LPARAM>(TR(L"Paste link...", L"Вставь ссылку...")));

            s_btnFetch = CreateWindowExW(0, L"BUTTON", TR(L"Fetch Info", L"Получить инфо"),
                                         WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                         0, 0, 110, 28, hwnd,
                                         reinterpret_cast<HMENU>(ID_BTN_FETCH), nullptr, nullptr);

            s_radioAudio = CreateWindowExW(0, L"BUTTON", TR(L"Audio Only", L"Только звук"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_GROUP,
                                           0, 0, 120, 22, hwnd,
                                           reinterpret_cast<HMENU>(ID_RADIO_AUDIO), nullptr, nullptr);

            s_radioVideo = CreateWindowExW(0, L"BUTTON", TR(L"Video + Audio", L"Видео со звуком"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 140, 22, hwnd,
                                           reinterpret_cast<HMENU>(ID_RADIO_VIDEO), nullptr, nullptr);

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

            s_btnBrowse = CreateWindowExW(0, L"BUTTON", TR(L"Browse...", L"Папка..."),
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

            populate_mode_options(false);
            update_add_button_label();
            recreate_fonts_and_layout(hwnd);
            return 0;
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

        case WM_LBUTTONDBLCLK: {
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
                if (curUrl != s_loadedUrl) {
                    s_metaLoaded = false;
                    s_lastFetchedTitle.clear();
                    sync_options_enabled_state();
                }
            } else if (id == ID_BTN_FETCH && code == BN_CLICKED) {
                trigger_fetch_metadata();
            } else if (id == ID_RADIO_AUDIO && code == BN_CLICKED && s_metaLoaded) {
                populate_mode_options(true);
            } else if (id == ID_RADIO_VIDEO && code == BN_CLICKED && s_metaLoaded) {
                populate_mode_options(false);
            } else if (id == ID_BTN_FORMAT && code == BN_CLICKED && s_metaLoaded) {
                std::vector<std::wstring> items = s_isAudioMode
                    ? std::vector<std::wstring>{L"mp3", L"ogg", L"wav"}
                    : std::vector<std::wstring>{L"mp4", L"mkv", L"webm"};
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

            if (!res->video_qualities.empty()) s_videoQualities = res->video_qualities;
            if (!res->audio_qualities.empty()) s_audioQualities = res->audio_qualities;
            s_selectedQualityIdx = 0;
            update_selector_labels();

            if (res->ok) {
                s_metaLoaded = true;
                s_loadedUrl = res->source_url;
                s_metaPlatform = res->platform;
                s_metaTitle = res->title.empty() ? TR(L"Untitled", L"Без названия") : res->title;
                s_lastFetchedTitle = res->title;
                s_lastFetchedUploader = res->uploader;
                s_lastFetchedDuration = res->duration;
                s_lastFetchedThumb = res->thumb_bytes;
                s_metaAuthor = TR(L"Author: ", L"Автор: ") + (res->uploader.empty() ? L"-" : res->uploader);
                s_metaDuration = res->duration.empty() ? L"-" : res->duration;
            } else {
                s_metaLoaded = false;
                s_loadedUrl.clear();
                s_metaTitle = TR(L"Failed to fetch info", L"Не удалось получить данные");
                s_lastFetchedTitle.clear();
                s_lastFetchedUploader.clear();
                s_lastFetchedDuration.clear();
                s_lastFetchedThumb.clear();
                s_metaAuthor = res->error_msg.empty()
                    ? TR(L"Check the link or network connection", L"Проверь ссылку или подключение к сети")
                    : res->error_msg;
                s_metaDuration = L"-";
            }

            sync_options_enabled_state();

            clear_preview_image();
            if (!res->thumb_bytes.empty()) {
                s_previewImg = load_image_from_bytes(res->thumb_bytes, &s_previewStream);
            }

            delete res;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        case WM_APP_QUEUE_UPDATE: {
            InvalidateRect(hwnd, nullptr, FALSE);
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