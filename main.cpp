/*
 * Video Downloader
 * Author: NIKhamster (https://github.com/NIKhamster)
 * Free to copy and modify provided original author credit is preserved.
 */

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <wininet.h>
#include <shellapi.h>
#include <commctrl.h>
#include <tlhelp32.h>
#include <objidl.h>
#include <shobjidl.h>
#include <gdiplus.h>
#include <shlobj.h>
#include <dwmapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <regex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

#define IDI_APP_ICON 1
#define IDR_YTDLP_EXE  101
#define IDR_FFMPEG_EXE 102

#if defined(APP_LANG_RU)
    #define TR(en_str, ru_str) (ru_str)
#else
    #define TR(en_str, ru_str) (en_str)
#endif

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

enum AppMsg {
    WM_APP_META_DONE = WM_APP + 1,
    WM_APP_QUEUE_UPDATE = WM_APP + 2
};

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

enum class TaskState {
    Queued,
    Downloading,
    Done,
    Error
};

struct QualityOption {
    std::wstring label;
    std::wstring selector;
};

struct QueueTask {
    int id = 0;
    std::wstring url;
    std::wstring title;
    std::wstring uploader;
    std::wstring duration;
    std::wstring kindLabel;
    std::wstring saveDir;
    std::wstring targetFileNoExt;
    std::wstring ytArgs;
    int percent = 0;
    std::wstring status;
    TaskState state = TaskState::Queued;
    std::vector<BYTE> thumbBytes;
    RECT cardRect{};
    RECT closeRect{};
};

struct MetaResult {
    std::wstring source_url;
    std::wstring platform;
    std::wstring title;
    std::wstring uploader;
    std::wstring duration;
    std::wstring thumb_url;
    std::wstring error_msg;
    std::vector<BYTE> thumb_bytes;
    std::vector<QualityOption> video_qualities;
    std::vector<QualityOption> audio_qualities;
    bool ok = false;
};

struct TaskDetailsPopupData {
    int taskId = 0;
    QueueTask task;
    Gdiplus::Image* img = nullptr;
    IStream* stream = nullptr;
};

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

HWND g_hwnd = nullptr;
HWND g_popupHwnd = nullptr;
HWND g_editUrl = nullptr;
HWND g_btnFetch = nullptr;
HWND g_radioAudio = nullptr;
HWND g_radioVideo = nullptr;
HWND g_lblFormat = nullptr;
HWND g_btnFormat = nullptr;
HWND g_lblQuality = nullptr;
HWND g_btnQuality = nullptr;
HWND g_editDir = nullptr;
HWND g_btnBrowse = nullptr;
HWND g_btnOpenDir = nullptr;
HWND g_btnAdd = nullptr;

HICON g_appIcon = nullptr;
HICON g_appIconSm = nullptr;

bool g_isAudioMode = false;
bool g_metaLoaded = false;
std::wstring g_loadedUrl;
UINT g_dpi = 96;

int g_selectedFormatIdx = 0;
int g_selectedQualityIdx = 0;
std::vector<std::wstring> g_activeMenuItems;
int g_activeMenuWidth = 140;

HFONT g_fontRegular = nullptr;
HFONT g_fontBold = nullptr;
HBRUSH g_brushCard = nullptr;
HBRUSH g_brushInput = nullptr;
HBRUSH g_brushMenu = nullptr;

ULONG_PTR g_gdiplusToken = 0;
Gdiplus::Image* g_previewImg = nullptr;
IStream* g_previewStream = nullptr;

const wchar_t* kDefaultPlatform = TR(L"SOURCE: —", L"ИСТОЧНИК: —");
const wchar_t* kDefaultTitle = TR(L"Paste a link and click \"Fetch Info\"", L"Вставь ссылку и нажми «Получить инфо»");

std::wstring g_metaPlatform = kDefaultPlatform;
std::wstring g_metaTitle = kDefaultTitle;
std::wstring g_metaAuthor = TR(L"Author: —", L"Автор: —");
std::wstring g_metaDuration = L"—";

std::wstring g_lastFetchedTitle;
std::wstring g_lastFetchedUploader;
std::wstring g_lastFetchedDuration;
std::vector<BYTE> g_lastFetchedThumb;

std::vector<QualityOption> g_videoQualities;
std::vector<QualityOption> g_audioQualities;

std::mutex g_queueMutex;
std::vector<QueueTask> g_tasks;
int g_nextTaskId = 1;
std::atomic<bool> g_workerRunning{false};
std::atomic<bool> g_fetchingMeta{false};
std::atomic<int> g_cancelTaskId{0};
std::atomic<long long> g_lastUiPostMs{0};

std::mutex g_procMutex;
DWORD g_activeChildPid = 0;
HANDLE g_activeChildProcess = nullptr;
int g_activeChildTaskId = 0;

std::wstring g_binDir;
std::wstring g_ytdlpPath;
std::wstring g_ffmpegPath;

long long now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void post_queue_update_throttled(bool force = false) {
    long long cur = now_ms();
    long long prev = g_lastUiPostMs.load();
    if (force || (cur - prev >= 80)) {
        if (g_lastUiPostMs.compare_exchange_strong(prev, cur) || force) {
            PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
        }
    }
}

void update_add_button_label() {
    if (!g_btnAdd) return;
    bool hasAny = false;
    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        hasAny = !g_tasks.empty();
    }
    SetWindowTextW(g_btnAdd, hasAny
        ? TR(L"Add Another", L"Добавить ещё")
        : TR(L"Add to Queue", L"Добавить в очередь"));
    InvalidateRect(g_btnAdd, nullptr, TRUE);
}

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

std::wstring utf8_to_wide(const std::string& str) {
    if (str.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), out.data(), len);
    return out;
}

std::string wide_to_utf8(const std::wstring& wstr) {
    if (wstr.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), nullptr, 0, nullptr, nullptr);
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.data(), static_cast<int>(wstr.size()), out.data(), len, nullptr, nullptr);
    return out;
}

int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

std::wstring decode_json_string(const std::string& raw) {
    std::wstring out;
    out.reserve(raw.size());
    size_t i = 0;
    while (i < raw.size()) {
        if (raw[i] == '\\' && i + 1 < raw.size()) {
            char c = raw[i + 1];
            if (c == 'u' && i + 5 < raw.size()) {
                int h1 = hex_val(raw[i + 2]);
                int h2 = hex_val(raw[i + 3]);
                int h3 = hex_val(raw[i + 4]);
                int h4 = hex_val(raw[i + 5]);
                if (h1 >= 0 && h2 >= 0 && h3 >= 0 && h4 >= 0) {
                    wchar_t wc = static_cast<wchar_t>((h1 << 12) | (h2 << 8) | (h3 << 4) | h4);
                    out.push_back(wc);
                    i += 6;
                    continue;
                }
            }
            if (c == 'n' || c == 't') out.push_back(L' ');
            else if (c != 'r') out.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
            i += 2;
        } else {
            size_t start = i;
            while (i < raw.size() && raw[i] != '\\') ++i;
            out += utf8_to_wide(raw.substr(start, i - start));
        }
    }
    return out;
}

std::wstring trim_w(const std::wstring& s) {
    size_t a = 0;
    while (a < s.size() && iswspace(s[a])) ++a;
    size_t b = s.size();
    while (b > a && iswspace(s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::wstring to_lower_w(const std::wstring& s) {
    std::wstring out = s;
    std::transform(out.begin(), out.end(), out.begin(), ::towlower);
    return out;
}

std::wstring extract_youtube_id(const std::wstring& url) {
    std::wregex re1(L"(?:v=|youtu\\.be/|shorts/)([A-Za-z0-9_-]{11})");
    std::wsmatch m;
    if (std::regex_search(url, m, re1)) {
        return m[1].str();
    }
    return L"";
}

std::wstring sanitize_filename_w(const std::wstring& raw) {
    std::wstring clean;
    clean.reserve(raw.size());
    const wchar_t forbidden[] = L"<>:\"/\\|?*";
    for (wchar_t ch : raw) {
        if (ch < 32) continue;
        if (std::wcschr(forbidden, ch) != nullptr) {
            clean.push_back(L'_');
        } else {
            clean.push_back(ch);
        }
    }
    clean = trim_w(clean);
    while (!clean.empty() && (clean.back() == L'.' || clean.back() == L' ')) {
        clean.pop_back();
    }
    if (clean.empty()) return L"download";
    if (clean.size() > 120) clean.resize(120);
    return clean;
}

std::wstring reserve_unique_base_path(const std::wstring& saveDir, const std::wstring& rawTitle, const std::wstring& ext) {
    std::wstring baseName = sanitize_filename_w(rawTitle);
    std::error_code ec;

    auto nameTaken = [&](const std::wstring& candidateBase) -> bool {
        fs::path pExact = fs::path(saveDir) / (candidateBase + L"." + ext);
        if (fs::exists(pExact, ec)) return true;

        std::wstring lowCand = to_lower_w(candidateBase);
        for (const auto& entry : fs::directory_iterator(saveDir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;
            std::wstring fnLow = to_lower_w(entry.path().filename().wstring());
            if (fnLow.rfind(lowCand + L".", 0) == 0 || fnLow.rfind(lowCand + L" (", 0) == 0) {
                return true;
            }
        }

        std::lock_guard<std::mutex> lk(g_queueMutex);
        for (const auto& t : g_tasks) {
            if (to_lower_w(t.saveDir) == to_lower_w(saveDir)) {
                std::wstring existingStem = to_lower_w(fs::path(t.targetFileNoExt).filename().wstring());
                if (existingStem == lowCand) return true;
            }
        }
        return false;
    };

    if (!nameTaken(baseName)) {
        return (fs::path(saveDir) / baseName).wstring();
    }

    for (int idx = 1; idx < 1000; ++idx) {
        std::wstring cand = baseName + L" (" + std::to_wstring(idx) + L")";
        if (!nameTaken(cand)) {
            return (fs::path(saveDir) / cand).wstring();
        }
    }
    return (fs::path(saveDir) / (baseName + L" (copy)")).wstring();
}

std::wstring get_window_wstr(HWND h) {
    int len = GetWindowTextLengthW(h);
    if (len <= 0) return L"";
    std::wstring buf(len + 1, L'\0');
    GetWindowTextW(h, buf.data(), len + 1);
    buf.resize(len);
    return buf;
}

std::wstring detect_platform(const std::wstring& url) {
    std::wstring low = to_lower_w(url);
    if (low.find(L"youtube.com") != std::wstring::npos || low.find(L"youtu.be") != std::wstring::npos)
        return L"YouTube";
    if (low.find(L"tiktok.com") != std::wstring::npos)
        return L"TikTok";
    if (low.find(L"rutube.ru") != std::wstring::npos)
        return L"RuTube";
    if (low.find(L"vk.com") != std::wstring::npos || low.find(L"vkvideo.ru") != std::wstring::npos)
        return TR(L"VK Video", L"VK Видео");
    return TR(L"Web Media", L"Веб-медиа");
}

std::wstring default_save_dir() {
    wchar_t path[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, 0, path))) {
        return (fs::path(path) / L"Downloads").wstring();
    }
    wchar_t envBuf[MAX_PATH]{};
    DWORD got = GetEnvironmentVariableW(L"USERPROFILE", envBuf, MAX_PATH);
    if (got > 0 && got < MAX_PATH) {
        return (fs::path(envBuf) / L"Downloads").wstring();
    }
    return fs::current_path().wstring();
}

std::wstring quote_arg(const std::wstring& s) {
    return L"\"" + s + L"\"";
}

std::wstring format_seconds(int totalSec) {
    if (totalSec <= 0) return L"—";
    int h = totalSec / 3600;
    int m = (totalSec % 3600) / 60;
    int sec = totalSec % 60;
    wchar_t buf[32]{};
    if (h > 0) std::swprintf(buf, 31, L"%d:%02d:%02d", h, m, sec);
    else std::swprintf(buf, 31, L"%02d:%02d", m, sec);
    return buf;
}

std::wstring extract_resource(int resId, const std::wstring& fileName, bool forceOverwrite) {
    fs::path dir = fs::temp_directory_path() / L"VideoDownloaderBin";
    std::error_code ec;
    fs::create_directories(dir, ec);
    g_binDir = dir.wstring();

    fs::path outPath = dir / fileName;
    if (!forceOverwrite && fs::exists(outPath, ec) && fs::file_size(outPath, ec) > 0) {
        return outPath.wstring();
    }

    HMODULE hMod = GetModuleHandleW(nullptr);
    HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hRes) return outPath.wstring();

    DWORD size = SizeofResource(hMod, hRes);
    HGLOBAL hMem = LoadResource(hMod, hRes);
    if (!hMem || size == 0) return outPath.wstring();

    void* data = LockResource(hMem);
    if (!data) return outPath.wstring();

    HANDLE hFile = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE) {
        DWORD written = 0;
        WriteFile(hFile, data, size, &written, nullptr);
        CloseHandle(hFile);
    }
    return outPath.wstring();
}

void ensure_tools_extracted() {
    if (g_ytdlpPath.empty()) g_ytdlpPath = extract_resource(IDR_YTDLP_EXE, L"yt-dlp.exe", false);
    if (g_ffmpegPath.empty()) g_ffmpegPath = extract_resource(IDR_FFMPEG_EXE, L"ffmpeg.exe", false);
}

void prepend_bindir_to_path() {
    if (g_binDir.empty()) return;
    wchar_t oldPath[32767]{};
    DWORD n = GetEnvironmentVariableW(L"PATH", oldPath, 32767);
    std::wstring curPath = (n > 0 && n < 32767) ? oldPath : L"";
    if (curPath.find(g_binDir) == std::wstring::npos) {
        std::wstring newPath = g_binDir;
        if (!curPath.empty()) {
            newPath += L";";
            newPath += curPath;
        }
        SetEnvironmentVariableW(L"PATH", newPath.c_str());
    }
}

void terminate_process_tree_by_pid(DWORD rootPid) {
    if (rootPid == 0) return;

    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(hSnap, &pe)) {
            do {
                if (pe.th32ParentProcessID == rootPid && pe.th32ProcessID != 0) {
                    terminate_process_tree_by_pid(pe.th32ProcessID);
                }
            } while (Process32NextW(hSnap, &pe));
        }
        CloseHandle(hSnap);
    }

    HANDLE hChild = OpenProcess(PROCESS_TERMINATE, FALSE, rootPid);
    if (hChild) {
        TerminateProcess(hChild, 1);
        CloseHandle(hChild);
    }
}

void cleanup_temp_fragments_for_base(const std::wstring& targetBase) {
    if (targetBase.empty()) return;
    std::error_code ec;
    fs::path baseP(targetBase);
    fs::path dir = baseP.parent_path();
    std::wstring stemLow = to_lower_w(baseP.filename().wstring());
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec)) return;

    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        std::wstring fnLow = to_lower_w(entry.path().filename().wstring());
        std::wstring extLow = to_lower_w(entry.path().extension().wstring());

        if (fnLow.rfind(stemLow, 0) == 0) {
            if (extLow == L".part" || extLow == L".ytdl" || extLow == L".temp" || extLow == L".tmp") {
                fs::remove(entry.path(), ec);
            }
        }
    }
}

void run_queue_worker();

void remove_single_task(int taskId) {
    if (taskId <= 0) return;

    std::wstring targetBase;
    bool wasDownloading = false;

    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        for (auto it = g_tasks.begin(); it != g_tasks.end(); ++it) {
            if (it->id == taskId) {
                targetBase = it->targetFileNoExt;
                wasDownloading = (it->state == TaskState::Downloading);
                g_tasks.erase(it);
                break;
            }
        }
    }

    if (wasDownloading) {
        g_cancelTaskId = taskId;
        DWORD pidToKill = 0;
        HANDLE hProcToKill = nullptr;
        {
            std::lock_guard<std::mutex> lk(g_procMutex);
            if (g_activeChildTaskId == taskId) {
                pidToKill = g_activeChildPid;
                hProcToKill = g_activeChildProcess;
            }
        }
        if (pidToKill != 0) terminate_process_tree_by_pid(pidToKill);
        if (hProcToKill) TerminateProcess(hProcToKill, 1);
    }

    cleanup_temp_fragments_for_base(targetBase);

    if (g_popupHwnd && IsWindow(g_popupHwnd)) {
        auto* pData = reinterpret_cast<TaskDetailsPopupData*>(GetWindowLongPtrW(g_popupHwnd, GWLP_USERDATA));
        if (pData && pData->taskId == taskId) {
            DestroyWindow(g_popupHwnd);
            g_popupHwnd = nullptr;
        }
    }

    update_add_button_label();
    InvalidateRect(g_hwnd, nullptr, FALSE);
    if (!g_workerRunning.load()) {
        run_queue_worker();
    }
}

template <typename LineCallback>
int run_process_lines(const std::wstring& cmdLine, int taskId, LineCallback onLine) {
    prepend_bindir_to_path();

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hRead = nullptr, hWrite = nullptr;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return -1;
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;

    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = cmdLine;

    BOOL ok = CreateProcessW(
        nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi
    );

    CloseHandle(hWrite);
    if (!ok) {
        CloseHandle(hRead);
        return -1;
    }

    {
        std::lock_guard<std::mutex> lk(g_procMutex);
        g_activeChildPid = pi.dwProcessId;
        g_activeChildProcess = pi.hProcess;
        g_activeChildTaskId = taskId;
    }

    std::string pending;
    std::array<char, 512> buf{};
    DWORD bytesRead = 0;

    while (ReadFile(hRead, buf.data(), static_cast<DWORD>(buf.size() - 1), &bytesRead, nullptr) && bytesRead > 0) {
        if (taskId > 0 && g_cancelTaskId.load() == taskId) break;
        buf[bytesRead] = '\0';
        pending += buf.data();
        size_t pos = 0;
        while ((pos = pending.find_first_of("\r\n")) != std::string::npos) {
            std::string line = pending.substr(0, pos);
            pending.erase(0, pos + 1);
            if (!line.empty()) onLine(utf8_to_wide(line));
        }
    }
    if (!(taskId > 0 && g_cancelTaskId.load() == taskId) && !pending.empty()) {
        onLine(utf8_to_wide(pending));
    }

    if (taskId > 0 && g_cancelTaskId.load() == taskId) {
        terminate_process_tree_by_pid(pi.dwProcessId);
    }

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    {
        std::lock_guard<std::mutex> lk(g_procMutex);
        if (g_activeChildPid == pi.dwProcessId) {
            g_activeChildPid = 0;
            g_activeChildProcess = nullptr;
            g_activeChildTaskId = 0;
        }
    }

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hRead);
    return (taskId > 0 && g_cancelTaskId.load() == taskId) ? -2 : static_cast<int>(exitCode);
}

std::vector<BYTE> download_thumb_bytes(const std::wstring& thumbUrl) {
    if (thumbUrl.empty()) return {};

    HINTERNET hInternet = InternetOpenW(
        L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36",
        INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (!hInternet) return {};

    DWORD flags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_KEEP_CONNECTION;
    if (to_lower_w(thumbUrl).rfind(L"https://", 0) == 0) {
        flags |= INTERNET_FLAG_SECURE;
    }

    HINTERNET hUrl = InternetOpenUrlW(hInternet, thumbUrl.c_str(), nullptr, 0, flags, 0);
    if (!hUrl) {
        InternetCloseHandle(hInternet);
        return {};
    }

    std::vector<BYTE> out;
    out.reserve(65536);
    std::array<BYTE, 8192> chunk{};
    DWORD read = 0;
    while (InternetReadFile(hUrl, chunk.data(), static_cast<DWORD>(chunk.size()), &read) && read > 0) {
        if (out.size() + read > 25 * 1024 * 1024) {
            out.clear();
            break;
        }
        out.insert(out.end(), chunk.data(), chunk.data() + read);
    }

    InternetCloseHandle(hUrl);
    InternetCloseHandle(hInternet);
    return out;
}

std::vector<BYTE> read_file_bytes(const fs::path& filePath) {
    std::vector<BYTE> bytes;
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE) {
        DWORD sz = GetFileSize(hFile, nullptr);
        if (sz > 0 && sz < 25 * 1024 * 1024) {
            bytes.resize(sz);
            DWORD read = 0;
            if (!ReadFile(hFile, bytes.data(), sz, &read, nullptr) || read != sz) {
                bytes.clear();
            }
        }
        CloseHandle(hFile);
    }
    return bytes;
}

Gdiplus::Image* load_image_from_bytes(const std::vector<BYTE>& bytes, IStream** outStream);

std::vector<BYTE> fetch_thumb_via_ytdlp(const std::wstring& url) {
    if (g_ytdlpPath.empty() || url.empty()) return {};
    std::error_code ec;
    fs::path tmpDir = fs::temp_directory_path() / L"VideoDownloaderThumb";
    fs::create_directories(tmpDir, ec);
    for (const auto& entry : fs::directory_iterator(tmpDir, ec)) {
        if (!ec) fs::remove(entry.path(), ec);
    }

    fs::path tpl = tmpDir / L"thumb";
    std::wstring cmd = quote_arg(g_ytdlpPath) +
                       L" --no-warnings --no-playlist --no-check-certificates --ffmpeg-location " +
                       quote_arg(g_binDir) +
                       L" --skip-download --write-thumbnail --convert-thumbnails jpg -o " +
                       quote_arg(tpl.wstring()) + L" " + quote_arg(url);
    run_process_lines(cmd, 0, [](const std::wstring&) {});

    std::vector<BYTE> bytes;
    for (const auto& entry : fs::directory_iterator(tmpDir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec)) continue;
        std::wstring ext = to_lower_w(entry.path().extension().wstring());
        if (ext == L".jpg" || ext == L".jpeg" || ext == L".png") {
            std::vector<BYTE> cand = read_file_bytes(entry.path());
            IStream* st = nullptr;
            Gdiplus::Image* testImg = load_image_from_bytes(cand, &st);
            if (testImg) {
                delete testImg;
                if (st) st->Release();
                bytes = std::move(cand);
                break;
            }
            if (st) st->Release();
        }
    }

    for (const auto& entry : fs::directory_iterator(tmpDir, ec)) {
        if (!ec) fs::remove(entry.path(), ec);
    }
    return bytes;
}

Gdiplus::Image* load_image_from_bytes(const std::vector<BYTE>& bytes, IStream** outStream) {
    if (outStream) *outStream = nullptr;
    if (bytes.empty()) return nullptr;

    HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
    if (!hGlobal) return nullptr;

    void* ptr = GlobalLock(hGlobal);
    if (!ptr) {
        GlobalFree(hGlobal);
        return nullptr;
    }
    std::memcpy(ptr, bytes.data(), bytes.size());
    GlobalUnlock(hGlobal);

    IStream* st = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hGlobal, TRUE, &st)) || !st) {
        GlobalFree(hGlobal);
        return nullptr;
    }

    Gdiplus::Image* img = Gdiplus::Image::FromStream(st);
    if (!img || img->GetLastStatus() != Gdiplus::Ok) {
        delete img;
        st->Release();
        return nullptr;
    }

    if (outStream) *outStream = st;
    else st->Release();
    return img;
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

void parse_available_qualities_from_json(const std::string& jsonStr,
                                         std::vector<QualityOption>& outVideo,
                                         std::vector<QualityOption>& outAudio) {
    outVideo.clear();
    outAudio.clear();

    outVideo.push_back({TR(L"Best with Audio", L"Лучшее со звуком"), L"bestvideo*+bestaudio/best"});

    std::set<int> heights;
    size_t pos = 0;
    while ((pos = jsonStr.find("\"height\"", pos)) != std::string::npos) {
        pos += 8;
        while (pos < jsonStr.size() && (jsonStr[pos] == ' ' || jsonStr[pos] == ':' || jsonStr[pos] == '\t')) ++pos;
        int h = 0;
        bool hasDigit = false;
        while (pos < jsonStr.size() && jsonStr[pos] >= '0' && jsonStr[pos] <= '9') {
            h = h * 10 + (jsonStr[pos] - '0');
            hasDigit = true;
            ++pos;
        }
        if (hasDigit && h >= 144 && h <= 2160) heights.insert(h);
    }

    if (heights.empty()) {
        heights.insert({1080, 720, 480, 360});
    }

    for (auto it = heights.rbegin(); it != heights.rend(); ++it) {
        int h = *it;
        std::wstring lbl = std::to_wstring(h) + L"p";
        std::wstring sel = L"bestvideo[height<=" + std::to_wstring(h) + L"]+bestaudio/best[height<=" + std::to_wstring(h) + L"]/best";
        outVideo.push_back({lbl, sel});
    }

    outAudio.push_back({TR(L"Best Quality", L"Лучшее качество"), L"bestaudio/best"});

    std::set<int> bitrates;
    const char* brKeys[] = {"\"abr\"", "\"tbr\""};
    for (const char* k : brKeys) {
        size_t kLen = std::strlen(k);
        size_t p = 0;
        while ((p = jsonStr.find(k, p)) != std::string::npos) {
            p += kLen;
            while (p < jsonStr.size() && (jsonStr[p] == ' ' || jsonStr[p] == ':' || jsonStr[p] == '\t')) ++p;
            double val = std::strtod(jsonStr.c_str() + p, nullptr);
            int br = static_cast<int>(val + 0.5);
            if (br >= 32 && br <= 512) bitrates.insert(br);
        }
    }

    if (bitrates.empty()) {
        bitrates.insert({320, 192, 128});
    }

    for (auto it = bitrates.rbegin(); it != bitrates.rend(); ++it) {
        int br = *it;
        outAudio.push_back({std::to_wstring(br) + L" kbps", L"bestaudio[abr<=" + std::to_wstring(br) + L"]/bestaudio/best"});
    }
}

void update_selector_labels() {
    const wchar_t* vidFmts[] = {L"mp4", L"mkv", L"webm"};
    const wchar_t* audFmts[] = {L"mp3", L"ogg", L"wav"};
    int fIdx = std::clamp(g_selectedFormatIdx, 0, 2);
    SetWindowTextW(g_btnFormat, g_isAudioMode ? audFmts[fIdx] : vidFmts[fIdx]);

    const auto& list = g_isAudioMode ? g_audioQualities : g_videoQualities;
    if (list.empty()) {
        g_selectedQualityIdx = 0;
        SetWindowTextW(g_btnQuality, g_isAudioMode
            ? TR(L"Best Quality", L"Лучшее качество")
            : TR(L"Best with Audio", L"Лучшее со звуком"));
    } else {
        g_selectedQualityIdx = std::clamp(g_selectedQualityIdx, 0, static_cast<int>(list.size()) - 1);
        SetWindowTextW(g_btnQuality, list[g_selectedQualityIdx].label.c_str());
    }

    InvalidateRect(g_btnFormat, nullptr, TRUE);
    InvalidateRect(g_btnQuality, nullptr, TRUE);
}

void sync_options_enabled_state() {
    BOOL allowOptions = (g_metaLoaded && !g_fetchingMeta.load()) ? TRUE : FALSE;
    EnableWindow(g_radioAudio, allowOptions);
    EnableWindow(g_radioVideo, allowOptions);
    EnableWindow(g_btnFormat, allowOptions);
    EnableWindow(g_btnQuality, allowOptions);
    EnableWindow(g_btnAdd, allowOptions);
    InvalidateRect(g_radioAudio, nullptr, TRUE);
    InvalidateRect(g_radioVideo, nullptr, TRUE);
    InvalidateRect(g_btnFormat, nullptr, TRUE);
    InvalidateRect(g_btnQuality, nullptr, TRUE);
    InvalidateRect(g_btnAdd, nullptr, TRUE);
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
    if (hwnd == g_editUrl && (msg == WM_CHAR || msg == WM_PASTE || msg == WM_CUT || msg == WM_CLEAR || msg == WM_KEYDOWN)) {
        std::wstring curUrl = trim_w(get_window_wstr(g_editUrl));
        if (curUrl != g_loadedUrl) {
            g_metaLoaded = false;
            g_lastFetchedTitle.clear();
            sync_options_enabled_state();
        }
    }
    return res;
}

void populate_mode_options(bool isAudio) {
    g_isAudioMode = isAudio;
    g_selectedFormatIdx = 0;
    g_selectedQualityIdx = 0;

    if (isAudio) {
        SetWindowTextW(g_lblFormat, TR(L"Audio Format", L"Формат звука"));
        SetWindowTextW(g_lblQuality, TR(L"Audio Quality", L"Качество звука"));
    } else {
        SetWindowTextW(g_lblFormat, TR(L"Video Format", L"Формат видео"));
        SetWindowTextW(g_lblQuality, TR(L"Resolution", L"Разрешение"));
    }

    update_selector_labels();
    InvalidateRect(g_radioAudio, nullptr, TRUE);
    InvalidateRect(g_radioVideo, nullptr, TRUE);
}

void open_selector_popup(HWND anchorBtn, const std::vector<std::wstring>& items, int& targetIdx) {
    if (items.empty() || !IsWindowEnabled(anchorBtn)) return;

    RECT r{};
    GetWindowRect(anchorBtn, &r);
    g_activeMenuItems = items;
    g_activeMenuWidth = std::max(110, static_cast<int>(r.right - r.left));

    HMENU hMenu = CreatePopupMenu();
    for (size_t i = 0; i < items.size(); ++i) {
        UINT flags = MF_OWNERDRAW;
        if (static_cast<int>(i) == targetIdx) flags |= MF_CHECKED;
        AppendMenuW(hMenu, flags, 1000 + static_cast<UINT>(i), items[i].c_str());
    }

    MENUINFO mi{};
    mi.cbSize = sizeof(mi);
    mi.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    mi.hbrBack = g_brushMenu;
    SetMenuInfo(hMenu, &mi);

    int chosen = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
                                r.left, r.bottom, 0, g_hwnd, nullptr);
    DestroyMenu(hMenu);

    if (chosen >= 1000 && chosen < 1000 + static_cast<int>(items.size())) {
        targetIdx = chosen - 1000;
        update_selector_labels();
    }
}

void clear_preview_image() {
    if (g_previewImg) {
        delete g_previewImg;
        g_previewImg = nullptr;
    }
    if (g_previewStream) {
        g_previewStream->Release();
        g_previewStream = nullptr;
    }
}

void reset_right_panel_to_start() {
    SetWindowTextW(g_editUrl, L"");
    clear_preview_image();
    g_lastFetchedThumb.clear();
    g_lastFetchedTitle.clear();
    g_lastFetchedUploader.clear();
    g_lastFetchedDuration.clear();
    g_videoQualities.clear();
    g_audioQualities.clear();
    g_metaLoaded = false;
    g_loadedUrl.clear();
    g_metaPlatform = kDefaultPlatform;
    g_metaTitle = kDefaultTitle;
    g_metaAuthor = TR(L"Author: —", L"Автор: —");
    g_metaDuration = L"—";
    populate_mode_options(false);
    sync_options_enabled_state();
}

void recreate_fonts_and_layout(HWND hwnd) {
    if (g_fontRegular) DeleteObject(g_fontRegular);
    if (g_fontBold) DeleteObject(g_fontBold);

    g_fontRegular = CreateFontW(-s(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_fontBold = CreateFontW(-s(14), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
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
    SetWindowPos(g_editUrl, nullptr, rightX + s(10), s(22), rightW - s(20) - fetchW - uGap, s(28), SWP_NOZORDER);
    SetWindowPos(g_btnFetch, nullptr, rightX + rightW - s(10) - fetchW, s(22), fetchW, s(28), SWP_NOZORDER);

    int optTop = s(198);
    int halfW = (rightW - s(26)) / 2;
    SetWindowPos(g_radioAudio, nullptr, rightX + s(10), optTop, halfW, s(22), SWP_NOZORDER);
    SetWindowPos(g_radioVideo, nullptr, rightX + s(16) + halfW, optTop, halfW, s(22), SWP_NOZORDER);

    int comboTop = optTop + s(26);
    SetWindowPos(g_lblFormat, nullptr, rightX + s(10), comboTop, halfW, s(16), SWP_NOZORDER);
    SetWindowPos(g_btnFormat, nullptr, rightX + s(10), comboTop + s(18), halfW, s(26), SWP_NOZORDER);

    SetWindowPos(g_lblQuality, nullptr, rightX + s(16) + halfW, comboTop, halfW, s(16), SWP_NOZORDER);
    SetWindowPos(g_btnQuality, nullptr, rightX + s(16) + halfW, comboTop + s(18), halfW, s(26), SWP_NOZORDER);

    int dirY = s(304);
    int openW = s(72);
    int browseW = s(74);
    int dGap = s(6);
    int editDirW = std::max(s(70), rightW - s(20) - browseW - openW - dGap * 2);
    SetWindowPos(g_editDir, nullptr, rightX + s(10), dirY, editDirW, s(28), SWP_NOZORDER);
    SetWindowPos(g_btnBrowse, nullptr, rightX + s(10) + editDirW + dGap, dirY, browseW, s(28), SWP_NOZORDER);
    SetWindowPos(g_btnOpenDir, nullptr, rightX + s(10) + editDirW + dGap + browseW + dGap, dirY, openW, s(28), SWP_NOZORDER);

    int addY = dirY + s(38);
    SetWindowPos(g_btnAdd, nullptr, rightX + s(10), addY, rightW - s(20), s(34), SWP_NOZORDER);

    HWND controls[] = {
        g_editUrl, g_btnFetch, g_radioAudio, g_radioVideo,
        g_lblFormat, g_btnFormat, g_lblQuality, g_btnQuality,
        g_editDir, g_btnBrowse, g_btnOpenDir
    };
    for (HWND c : controls) {
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontRegular), TRUE);
    }
    SendMessageW(g_btnAdd, WM_SETFONT, reinterpret_cast<WPARAM>(g_fontBold), TRUE);
    sync_options_enabled_state();
    InvalidateRect(hwnd, nullptr, TRUE);
}

void start_fetch_metadata() {
    if (g_fetchingMeta.load()) return;
    std::wstring url = trim_w(get_window_wstr(g_editUrl));
    if (url.empty()) {
        MessageBoxW(g_hwnd, TR(L"Paste a link first.", L"Сначала вставь ссылку."), L"Video Downloader", MB_ICONINFORMATION);
        return;
    }

    clear_preview_image();
    g_lastFetchedThumb.clear();
    g_fetchingMeta = true;
    g_metaLoaded = false;
    EnableWindow(g_btnFetch, FALSE);
    sync_options_enabled_state();

    g_metaPlatform = TR(L"SOURCE: ", L"ИСТОЧНИК: ") + detect_platform(url);
    g_metaTitle = TR(L"Fetching video info...", L"Подгрузка данных о видео...");
    g_metaAuthor = TR(L"Please wait...", L"Подожди пару секунд...");
    g_metaDuration = L"—";
    InvalidateRect(g_hwnd, nullptr, FALSE);

    std::thread([url]() {
        ensure_tools_extracted();

        auto* res = new MetaResult();
        res->source_url = url;
        res->platform = TR(L"SOURCE: ", L"ИСТОЧНИК: ") + detect_platform(url);

        std::string jsonOut;
        jsonOut.reserve(65536);
        std::wstring jsonCmd = quote_arg(g_ytdlpPath) +
                                L" --no-warnings --no-playlist --no-check-certificates --skip-download --dump-single-json "
                                + quote_arg(url);

        int jCode = run_process_lines(jsonCmd, 0, [&](const std::wstring& line) {
            std::string u8 = wide_to_utf8(line);
            if (u8.find("ERROR:") != std::string::npos && res->error_msg.empty()) {
                res->error_msg = line;
            } else {
                jsonOut += u8;
            }
        });

        auto extractJsonStr = [&](const std::string& key) -> std::wstring {
            std::regex re("\"" + key + "\"\\s*:\\s*\"((?:\\\\.|[^\"\\\\])*)\"");
            std::smatch m;
            if (std::regex_search(jsonOut, m, re)) {
                return decode_json_string(m[1].str());
            }
            return L"";
        };

        res->title = extractJsonStr("title");
        res->uploader = extractJsonStr("uploader");
        std::wstring durStr = extractJsonStr("duration_string");
        if (!durStr.empty() && durStr.find(L':') != std::wstring::npos) {
            res->duration = durStr;
        } else {
            std::regex dRe("\"duration\"\\s*:\\s*([0-9]+(?:\\.[0-9]+)?)");
            std::smatch dm;
            if (std::regex_search(jsonOut, dm, dRe)) {
                int sec = static_cast<int>(std::atof(dm[1].str().c_str()) + 0.5);
                res->duration = format_seconds(sec);
            } else {
                res->duration = durStr.empty() ? L"—" : durStr;
            }
        }
        res->thumb_url = extractJsonStr("thumbnail");

        parse_available_qualities_from_json(jsonOut, res->video_qualities, res->audio_qualities);

        auto tryLoadValidImage = [&](const std::vector<BYTE>& b) -> bool {
            if (b.empty()) return false;
            IStream* st = nullptr;
            Gdiplus::Image* testImg = load_image_from_bytes(b, &st);
            if (testImg) {
                delete testImg;
                if (st) st->Release();
                return true;
            }
            if (st) st->Release();
            return false;
        };

        if (!res->thumb_url.empty()) {
            std::vector<BYTE> cand = download_thumb_bytes(res->thumb_url);
            if (tryLoadValidImage(cand)) res->thumb_bytes = std::move(cand);
        }

        if (res->thumb_bytes.empty()) {
            std::wstring vidId = extract_youtube_id(url);
            if (vidId.empty()) vidId = extractJsonStr("id");
            if (!vidId.empty() && vidId.size() == 11) {
                const wchar_t* sizes[] = {L"hqdefault.jpg", L"mqdefault.jpg", L"sddefault.jpg"};
                for (const wchar_t* sz : sizes) {
                    std::vector<BYTE> cand = download_thumb_bytes(L"https://i.ytimg.com/vi/" + vidId + L"/" + sz);
                    if (tryLoadValidImage(cand)) {
                        res->thumb_bytes = std::move(cand);
                        break;
                    }
                }
            }
        }

        if (res->thumb_bytes.empty()) {
            res->thumb_bytes = fetch_thumb_via_ytdlp(url);
        }

        res->ok = (!res->title.empty()) || (jCode == 0 && !jsonOut.empty());
        if (!res->ok && res->error_msg.empty()) {
            res->error_msg = TR(L"yt-dlp error (code ", L"Ошибка yt-dlp (код ") + std::to_wstring(jCode) + L")";
        }
        PostMessageW(g_hwnd, WM_APP_META_DONE, 0, reinterpret_cast<LPARAM>(res));
    }).detach();
}

void run_queue_worker() {
    if (g_workerRunning.exchange(true)) return;

    std::thread([]() {
        ensure_tools_extracted();

        while (true) {
            int taskId = -1;
            std::wstring url, ytArgs, saveDir, targetBase;

            {
                std::lock_guard<std::mutex> lk(g_queueMutex);
                for (auto& t : g_tasks) {
                    if (t.state == TaskState::Queued) {
                        t.state = TaskState::Downloading;
                        t.status = TR(L"Starting...", L"Запуск...");
                        taskId = t.id;
                        url = t.url;
                        ytArgs = t.ytArgs;
                        saveDir = t.saveDir;
                        targetBase = t.targetFileNoExt;
                        break;
                    }
                }
            }

            if (taskId == -1) {
                g_workerRunning = false;
                post_queue_update_throttled(true);
                break;
            }

            post_queue_update_throttled(true);

            std::wstring outTpl = targetBase + L".%(ext)s";
            std::wstring fullCmd = quote_arg(g_ytdlpPath) +
                                   L" --newline --no-warnings --no-playlist --no-check-certificates --no-overwrites --no-continue --ffmpeg-location " +
                                   quote_arg(g_binDir) + L" " + ytArgs +
                                   L" -o " + quote_arg(outTpl) + L" " + quote_arg(url);

            std::wregex pctRe(L"\\[download\\]\\s+([0-9]+(?:\\.[0-9]+)?)%");
            std::wregex spdRe(L"(?:at|~)\\s*([0-9]+(?:\\.[0-9]+)?\\s*[KMG]i?B/s)");
            std::wregex etaRe(L"ETA\\s+([0-9:]+|Unknown)");
            std::wstring lastError;

            int code = run_process_lines(fullCmd, taskId, [&](const std::wstring& line) {
                if (g_cancelTaskId.load() == taskId) return;
                std::wsmatch m;
                if (std::regex_search(line, m, pctRe)) {
                    double pct = std::wcstod(m[1].str().c_str(), nullptr);
                    std::wstring spd, eta;
                    std::wsmatch sm, em;
                    if (std::regex_search(line, sm, spdRe)) spd = trim_w(sm[1].str());
                    if (std::regex_search(line, em, etaRe)) eta = trim_w(em[1].str());

                    std::wstring info = TR(L"Speed: ", L"Скорость: ") + (spd.empty() ? L"—" : spd);
                    if (!eta.empty()) info += TR(L"  •  ETA: ", L"  •  Осталось: ") + eta;

                    bool changed = false;
                    {
                        std::lock_guard<std::mutex> lk(g_queueMutex);
                        for (auto& t : g_tasks) {
                            if (t.id == taskId && t.state == TaskState::Downloading) {
                                int newPct = std::clamp(static_cast<int>(pct + 0.5), 0, 100);
                                if (t.percent != newPct || t.status != info) {
                                    t.percent = newPct;
                                    t.status = info;
                                    changed = true;
                                }
                                break;
                            }
                        }
                    }
                    if (changed) post_queue_update_throttled(false);
                } else if (line.find(L"[Merger]") != std::wstring::npos ||
                           line.find(L"[ExtractAudio]") != std::wstring::npos ||
                           line.find(L"[VideoRemuxer]") != std::wstring::npos ||
                           line.find(L"[Fixup") != std::wstring::npos) {
                    {
                        std::lock_guard<std::mutex> lk(g_queueMutex);
                        for (auto& t : g_tasks) {
                            if (t.id == taskId && t.state == TaskState::Downloading) {
                                t.percent = 99;
                                t.status = TR(L"Merging streams...", L"Склейка звука и видео");
                                break;
                            }
                        }
                    }
                    post_queue_update_throttled(true);
                } else if (line.find(L"ERROR:") != std::wstring::npos && lastError.empty()) {
                    lastError = line;
                }
            });

            if (g_cancelTaskId.load() == taskId || code == -2) {
                if (g_cancelTaskId.load() == taskId) g_cancelTaskId = 0;
                cleanup_temp_fragments_for_base(targetBase);
                post_queue_update_throttled(true);
                continue;
            }

            {
                std::lock_guard<std::mutex> lk(g_queueMutex);
                for (auto& t : g_tasks) {
                    if (t.id == taskId) {
                        if (code == 0) {
                            t.percent = 100;
                            t.state = TaskState::Done;
                            t.status = TR(L"Completed", L"Готово");
                        } else {
                            t.state = TaskState::Error;
                            t.status = lastError.empty() ? TR(L"Download failed", L"Ошибка загрузки") : lastError;
                        }
                        break;
                    }
                }
            }
            post_queue_update_throttled(true);
        }
    }).detach();
}

void enqueue_download() {
    if (!g_metaLoaded || g_fetchingMeta.load()) {
        MessageBoxW(g_hwnd, TR(L"Click \"Fetch Info\" first.", L"Сначала нажми «Получить инфо»."), L"Video Downloader", MB_ICONINFORMATION);
        return;
    }

    std::wstring url = trim_w(get_window_wstr(g_editUrl));
    if (url.empty()) {
        MessageBoxW(g_hwnd, TR(L"Paste a link first.", L"Сначала вставь ссылку."), L"Video Downloader", MB_ICONINFORMATION);
        return;
    }

    std::wstring saveDir = trim_w(get_window_wstr(g_editDir));
    if (saveDir.empty()) saveDir = default_save_dir();

    std::error_code ec;
    fs::create_directories(saveDir, ec);
    if (ec) {
        MessageBoxW(g_hwnd, TR(L"Failed to create output folder.", L"Не удалось создать папку для сохранения."), TR(L"Error", L"Ошибка"), MB_ICONERROR);
        return;
    }

    bool isAudio = g_isAudioMode;
    int fmtIdx = g_selectedFormatIdx;
    int qualIdx = g_selectedQualityIdx;

    std::wstring fmt = L"mp4";
    if (isAudio) {
        const wchar_t* fmts[] = {L"mp3", L"ogg", L"wav"};
        fmt = (fmtIdx >= 0 && fmtIdx < 3) ? fmts[fmtIdx] : L"mp3";
    } else {
        const wchar_t* fmts[] = {L"mp4", L"mkv", L"webm"};
        fmt = (fmtIdx >= 0 && fmtIdx < 3) ? fmts[fmtIdx] : L"mp4";
    }

    const auto& qList = isAudio ? g_audioQualities : g_videoQualities;
    std::wstring qualLabel = (qualIdx >= 0 && qualIdx < static_cast<int>(qList.size()))
        ? qList[qualIdx].label
        : (isAudio ? TR(L"Best Quality", L"Лучшее качество") : TR(L"Best with Audio", L"Лучшее со звуком"));

    std::wstring ytArgs;
    std::wstring kindLabel;

    if (isAudio) {
        std::wstring qVal = L"0";
        if (fmt == L"mp3") {
            if (qualLabel.find(L"128") != std::wstring::npos) qVal = L"128K";
            else if (qualLabel.find(L"192") != std::wstring::npos) qVal = L"192K";
            else qVal = L"320K";
        } else if (fmt == L"ogg") {
            if (qualLabel.find(L"128") != std::wstring::npos) qVal = L"4";
            else if (qualLabel.find(L"192") != std::wstring::npos) qVal = L"6";
            else qVal = L"8";
        }
        std::wstring fSel = (qualIdx >= 0 && qualIdx < static_cast<int>(qList.size()))
            ? qList[qualIdx].selector
            : L"bestaudio/best";
        ytArgs = L"-f " + quote_arg(fSel) + L" -x --audio-format " + fmt + L" --audio-quality " + qVal;
        kindLabel = TR(L"AUDIO • ", L"ЗВУК • ") + fmt + L" • " + qualLabel;
    } else {
        std::wstring fSel = (qualIdx >= 0 && qualIdx < static_cast<int>(qList.size()))
            ? qList[qualIdx].selector
            : L"bestvideo*+bestaudio/best";
        if (fmt == L"mp4") {
            ytArgs = L"-f " + quote_arg(fSel) + L" --merge-output-format mp4 --postprocessor-args \"ffmpeg:-c:v copy -c:a aac\"";
        } else {
            ytArgs = L"-f " + quote_arg(fSel) + L" --merge-output-format " + fmt;
        }
        kindLabel = TR(L"VIDEO • ", L"ВИДЕО • ") + fmt + L" • " + qualLabel;
    }

    std::wstring displayTitle = !g_lastFetchedTitle.empty() ? g_lastFetchedTitle : url;
    std::wstring uniqueBase = reserve_unique_base_path(saveDir, displayTitle, fmt);
    std::wstring finalStem = fs::path(uniqueBase).filename().wstring();

    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        QueueTask t;
        t.id = g_nextTaskId++;
        t.url = url;
        t.title = finalStem;
        t.uploader = g_lastFetchedUploader.empty() ? L"—" : g_lastFetchedUploader;
        t.duration = g_lastFetchedDuration.empty() ? L"—" : g_lastFetchedDuration;
        t.kindLabel = kindLabel;
        t.saveDir = saveDir;
        t.targetFileNoExt = uniqueBase;
        t.ytArgs = ytArgs;
        t.percent = 0;
        t.status = TR(L"Queued", L"В очереди");
        t.state = TaskState::Queued;
        t.thumbBytes = g_lastFetchedThumb;
        g_tasks.push_back(t);
    }

    reset_right_panel_to_start();
    update_add_button_label();
    InvalidateRect(g_hwnd, nullptr, FALSE);
    run_queue_worker();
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

        std::wstring curDir = trim_w(get_window_wstr(g_editDir));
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
                    SetWindowTextW(g_editDir, pszPath);
                    CoTaskMemFree(pszPath);
                }
                pItem->Release();
            }
        }
        pfd->Release();
    }
}

void draw_flat_box(Gdiplus::Graphics& g, Gdiplus::RectF r, Gdiplus::Color fill, Gdiplus::Color border) {
    Gdiplus::SolidBrush b(fill);
    g.FillRectangle(&b, r);
    Gdiplus::Pen p(border, 1.0f);
    g.DrawRectangle(&p, r.X, r.Y, r.Width, r.Height);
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

            float thumbH = sf(180.0f);
            Gdiplus::RectF thumbSlot(innerX, pad + sf(12.0f), innerW, thumbH);

            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font fTitle(&ff, 9.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPoint);
            Gdiplus::Font fMeta(&ff, 8.8f, Gdiplus::FontStyleRegular, Gdiplus::UnitPoint);
            Gdiplus::SolidBrush brWhite(UiColor::TextMain());
            Gdiplus::SolidBrush brSub(UiColor::TextMuted());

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

                float y = thumbSlot.GetBottom() + sf(14.0f);
                g.DrawString(data->task.title.c_str(), -1, &fTitle,
                             Gdiplus::RectF(innerX, y, innerW, sf(44.0f)), &wrapLine, &brWhite);

                y += sf(50.0f);
                std::wstring authLine = TR(L"Author: ", L"Автор: ") + (data->task.uploader.empty() ? L"—" : data->task.uploader);
                g.DrawString(authLine.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(22.0f)), &singleLine, &brSub);

                y += sf(26.0f);
                std::wstring durLine = TR(L"Duration: ", L"Длительность: ") + (data->task.duration.empty() ? L"—" : data->task.duration);
                g.DrawString(durLine.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(22.0f)), &singleLine, &brSub);

                y += sf(26.0f);
                std::wstring kindLine = TR(L"Settings: ", L"Параметры: ") + data->task.kindLabel +
                                        TR(L"   •   Progress: ", L"   •   Прогресс: ") + std::to_wstring(data->task.percent) + L"%";
                g.DrawString(kindLine.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(22.0f)), &singleLine, &brSub);

                y += sf(26.0f);
                g.DrawString(data->task.status.c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(22.0f)), &singleLine, &brSub);

                y += sf(26.0f);
                g.DrawString((TR(L"Folder: ", L"Папка: ") + data->task.saveDir).c_str(), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(22.0f)), &singleLine, &brSub);

                y += sf(26.0f);
                g.DrawString(TR(L"By NIKhamster (github.com/NIKhamster)", L"Автор: NIKhamster (github.com/NIKhamster)"), -1, &fMeta,
                             Gdiplus::RectF(innerX, y, innerW, sf(22.0f)), &singleLine, &brSub);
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
    int ph = MulDiv(520, static_cast<int>(g_dpi), 96);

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

    std::wstring label = (idx >= 0 && idx < static_cast<int>(g_activeMenuItems.size()))
        ? g_activeMenuItems[idx]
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
    bool checked = !disabled && ((dis->CtlID == ID_RADIO_AUDIO) ? g_isAudioMode : !g_isAudioMode);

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
        g.DrawString(TR(L"Empty — paste a link on the right, click \"Fetch Info\" and add a task",
                        L"Пусто — вставь ссылку справа, нажми «Получить инфо» и добавь задачу"),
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
            g.DrawString(L"×", -1, &fClose, rClose, &cFmt, &brWhite);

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

    if (g_previewImg && g_previewImg->GetLastStatus() == Gdiplus::Ok) {
        draw_image_aspect_fit(g, g_previewImg, thumbRect);
    } else {
        Gdiplus::StringFormat sfCenter;
        sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        g.DrawString(TR(L"THUMBNAIL", L"ОБЛОЖКА"), -1, &fBadge, thumbRect, &sfCenter, &brSub);
    }

    float metaX = thumbRect.GetRight() + sf(10.0f);
    float metaW = std::max(sf(30.0f), rightX + rightW - sf(10.0f) - metaX);

    g.DrawString(g_metaPlatform.c_str(), -1, &fBadge,
                 Gdiplus::RectF(metaX, infoY + sf(4.0f), metaW, sf(18.0f)), &singleLine, &brAccent);
    g.DrawString(g_metaTitle.c_str(), -1, &fTitle,
                 Gdiplus::RectF(metaX, infoY + sf(26.0f), metaW, sf(24.0f)), &singleLine, &brWhite);

    float durW = sf(136.0f);
    float gapDur = sf(8.0f);
    float authW = std::max(sf(30.0f), metaW - durW - gapDur);

    g.DrawString(g_metaAuthor.c_str(), -1, &fSub,
                 Gdiplus::RectF(metaX, infoY + sf(56.0f), authW, sf(22.0f)), &singleLine, &brSub);

    std::wstring durLabeled = TR(L"Duration: ", L"Длительность: ") + g_metaDuration;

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

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            g_dpi = get_hwnd_dpi(hwnd);
            g_brushCard = CreateSolidBrush(UiColor::WinStaticBg());
            g_brushInput = CreateSolidBrush(UiColor::WinEditBg());
            g_brushMenu = CreateSolidBrush(UiColor::WinMenuBg());

            if (g_appIcon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(g_appIcon));
            if (g_appIconSm) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(g_appIconSm));

            g_editUrl = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                        0, 0, 100, 28, hwnd,
                                        reinterpret_cast<HMENU>(ID_EDIT_URL), nullptr, nullptr);
            SendMessageW(g_editUrl, EM_SETCUEBANNER, TRUE,
                         reinterpret_cast<LPARAM>(TR(L"Paste link...", L"Вставь ссылку...")));

            g_btnFetch = CreateWindowExW(0, L"BUTTON", TR(L"Fetch Info", L"Получить инфо"),
                                         WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                         0, 0, 110, 28, hwnd,
                                         reinterpret_cast<HMENU>(ID_BTN_FETCH), nullptr, nullptr);

            g_radioAudio = CreateWindowExW(0, L"BUTTON", TR(L"Audio Only", L"Только звук"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_GROUP,
                                           0, 0, 120, 22, hwnd,
                                           reinterpret_cast<HMENU>(ID_RADIO_AUDIO), nullptr, nullptr);

            g_radioVideo = CreateWindowExW(0, L"BUTTON", TR(L"Video + Audio", L"Видео со звуком"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 140, 22, hwnd,
                                           reinterpret_cast<HMENU>(ID_RADIO_VIDEO), nullptr, nullptr);

            g_lblFormat = CreateWindowExW(0, L"STATIC", TR(L"Video Format", L"Формат видео"),
                                          WS_CHILD | WS_VISIBLE,
                                          0, 0, 120, 16, hwnd, nullptr, nullptr, nullptr);

            g_btnFormat = CreateWindowExW(0, L"BUTTON", L"mp4",
                                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                          0, 0, 120, 26, hwnd,
                                          reinterpret_cast<HMENU>(ID_BTN_FORMAT), nullptr, nullptr);

            g_lblQuality = CreateWindowExW(0, L"STATIC", TR(L"Resolution", L"Разрешение"),
                                           WS_CHILD | WS_VISIBLE,
                                           0, 0, 120, 16, hwnd, nullptr, nullptr, nullptr);

            g_btnQuality = CreateWindowExW(0, L"BUTTON", TR(L"Best with Audio", L"Лучшее со звуком"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 140, 26, hwnd,
                                           reinterpret_cast<HMENU>(ID_BTN_QUALITY), nullptr, nullptr);

            g_editDir = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", default_save_dir().c_str(),
                                        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                        0, 0, 200, 28, hwnd,
                                        reinterpret_cast<HMENU>(ID_EDIT_DIR), nullptr, nullptr);

            g_btnBrowse = CreateWindowExW(0, L"BUTTON", TR(L"Browse...", L"Папка..."),
                                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                          0, 0, 74, 28, hwnd,
                                          reinterpret_cast<HMENU>(ID_BTN_BROWSE), nullptr, nullptr);

            g_btnOpenDir = CreateWindowExW(0, L"BUTTON", TR(L"Open", L"Открыть"),
                                           WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                           0, 0, 72, 28, hwnd,
                                           reinterpret_cast<HMENU>(ID_BTN_OPEN_DIR), nullptr, nullptr);

            g_btnAdd = CreateWindowExW(0, L"BUTTON", TR(L"Add to Queue", L"Добавить в очередь"),
                                       WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                       0, 0, 240, 34, hwnd,
                                       reinterpret_cast<HMENU>(ID_BTN_ADD), nullptr, nullptr);

            SetWindowSubclass(g_editUrl, EditSubclassProc, 1, 0);
            SetWindowSubclass(g_editDir, EditSubclassProc, 2, 0);

            populate_mode_options(false);
            update_add_button_label();
            recreate_fonts_and_layout(hwnd);
            return 0;
        }

        case WM_MEASUREITEM: {
            auto* mis = reinterpret_cast<MEASUREITEMSTRUCT*>(lParam);
            if (mis && mis->CtlType == ODT_MENU) {
                mis->itemWidth = static_cast<UINT>(g_activeMenuWidth);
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
            return reinterpret_cast<INT_PTR>(g_brushCard);
        }

        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, UiColor::WinEditText());
            SetBkColor(hdc, UiColor::WinEditBg());
            return reinterpret_cast<INT_PTR>(g_brushInput);
        }

        case WM_COMMAND: {
            int id = LOWORD(wParam);
            int code = HIWORD(wParam);
            if (id == ID_EDIT_URL && code == EN_CHANGE) {
                std::wstring curUrl = trim_w(get_window_wstr(g_editUrl));
                if (curUrl != g_loadedUrl) {
                    g_metaLoaded = false;
                    g_lastFetchedTitle.clear();
                    sync_options_enabled_state();
                }
            } else if (id == ID_BTN_FETCH && code == BN_CLICKED) {
                start_fetch_metadata();
            } else if (id == ID_RADIO_AUDIO && code == BN_CLICKED && g_metaLoaded) {
                populate_mode_options(true);
            } else if (id == ID_RADIO_VIDEO && code == BN_CLICKED && g_metaLoaded) {
                populate_mode_options(false);
            } else if (id == ID_BTN_FORMAT && code == BN_CLICKED && g_metaLoaded) {
                std::vector<std::wstring> items = g_isAudioMode
                    ? std::vector<std::wstring>{L"mp3", L"ogg", L"wav"}
                    : std::vector<std::wstring>{L"mp4", L"mkv", L"webm"};
                open_selector_popup(g_btnFormat, items, g_selectedFormatIdx);
            } else if (id == ID_BTN_QUALITY && code == BN_CLICKED && g_metaLoaded) {
                const auto& qList = g_isAudioMode ? g_audioQualities : g_videoQualities;
                std::vector<std::wstring> items;
                for (const auto& q : qList) items.push_back(q.label);
                if (items.empty()) {
                    items.push_back(g_isAudioMode
                        ? TR(L"Best Quality", L"Лучшее качество")
                        : TR(L"Best with Audio", L"Лучшее со звуком"));
                }
                open_selector_popup(g_btnQuality, items, g_selectedQualityIdx);
            } else if (id == ID_BTN_BROWSE && code == BN_CLICKED) {
                browse_folder();
            } else if (id == ID_BTN_OPEN_DIR && code == BN_CLICKED) {
                std::wstring dir = trim_w(get_window_wstr(g_editDir));
                if (!dir.empty()) {
                    std::error_code ec;
                    fs::create_directories(dir, ec);
                    ShellExecuteW(hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWDEFAULT);
                }
            } else if (id == ID_BTN_ADD && code == BN_CLICKED) {
                enqueue_download();
            }
            return 0;
        }

        case WM_APP_META_DONE: {
            auto* res = reinterpret_cast<MetaResult*>(lParam);
            g_fetchingMeta = false;
            EnableWindow(g_btnFetch, TRUE);

            if (!res->video_qualities.empty()) g_videoQualities = res->video_qualities;
            if (!res->audio_qualities.empty()) g_audioQualities = res->audio_qualities;
            g_selectedQualityIdx = 0;
            update_selector_labels();

            if (res->ok) {
                g_metaLoaded = true;
                g_loadedUrl = res->source_url;
                g_metaPlatform = res->platform;
                g_metaTitle = res->title.empty() ? TR(L"Untitled", L"Без названия") : res->title;
                g_lastFetchedTitle = res->title;
                g_lastFetchedUploader = res->uploader;
                g_lastFetchedDuration = res->duration;
                g_lastFetchedThumb = res->thumb_bytes;
                g_metaAuthor = TR(L"Author: ", L"Автор: ") + (res->uploader.empty() ? L"—" : res->uploader);
                g_metaDuration = res->duration.empty() ? L"—" : res->duration;
            } else {
                g_metaLoaded = false;
                g_loadedUrl.clear();
                g_metaTitle = TR(L"Failed to fetch info", L"Не удалось получить данные");
                g_lastFetchedTitle.clear();
                g_lastFetchedUploader.clear();
                g_lastFetchedDuration.clear();
                g_lastFetchedThumb.clear();
                g_metaAuthor = res->error_msg.empty()
                    ? TR(L"Check the link or network connection", L"Проверь ссылку или подключение к сети")
                    : res->error_msg;
                g_metaDuration = L"—";
            }

            sync_options_enabled_state();

            clear_preview_image();
            if (!res->thumb_bytes.empty()) {
                g_previewImg = load_image_from_bytes(res->thumb_bytes, &g_previewStream);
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
            if (g_fontRegular) DeleteObject(g_fontRegular);
            if (g_fontBold) DeleteObject(g_fontBold);
            if (g_brushCard) DeleteObject(g_brushCard);
            if (g_brushInput) DeleteObject(g_brushInput);
            if (g_brushMenu) DeleteObject(g_brushMenu);
            if (g_appIcon && g_appIcon != LoadIconW(nullptr, IDI_APPLICATION)) DestroyIcon(g_appIcon);
            if (g_appIconSm && g_appIconSm != LoadIconW(nullptr, IDI_APPLICATION)) DestroyIcon(g_appIconSm);
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    enable_high_dpi();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gdipInput{};
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdipInput, nullptr);

    load_app_icons(hInst);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = g_appIcon;
    wc.hIconSm = g_appIconSm;
    wc.lpszClassName = L"VideoDownloaderGuiClass";
    RegisterClassExW(&wc);

    UINT initDpi = get_hwnd_dpi(nullptr);
    int winW = MulDiv(880, static_cast<int>(initDpi), 96);
    int winH = MulDiv(480, static_cast<int>(initDpi), 96);

    RECT wr{0, 0, winW, winH};
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRectEx(&wr, style, FALSE, 0);

    int fullW = wr.right - wr.left;
    int fullH = wr.bottom - wr.top;
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    int posX = std::max(0, (screenW - fullW) / 2);
    int posY = std::max(0, (screenH - fullH) / 2);

    g_hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"Video Downloader",
        style,
        posX, posY,
        fullW, fullH,
        nullptr, nullptr, hInst, nullptr
    );

    BOOL darkMode = TRUE;
    DwmSetWindowAttribute(g_hwnd, 20, &darkMode, sizeof(darkMode));

    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Gdiplus::GdiplusShutdown(g_gdiplusToken);
    CoUninitialize();
    return static_cast<int>(msg.wParam);
}