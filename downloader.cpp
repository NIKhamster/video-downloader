#include "downloader.h"
#include "ui.h"
#include <wininet.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <regex>
#include <set>
#include <thread>

namespace fs = std::filesystem;

std::mutex g_queueMutex;
std::vector<QueueTask> g_tasks;
int g_nextTaskId = 1;
std::atomic<bool> g_workerRunning{false};
std::atomic<bool> g_fetchingMeta{false};
std::atomic<int> g_cancelTaskId{0};
static std::atomic<long long> s_lastUiPostMs{0};

std::mutex g_procMutex;
DWORD g_activeChildPid = 0;
HANDLE g_activeChildProcess = nullptr;
int g_activeChildTaskId = 0;

std::wstring g_binDir;
std::wstring g_ytdlpPath;
std::wstring g_ffmpegPath;

namespace {

long long now_ms() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

void post_queue_update_throttled(bool force = false) {
    long long cur = now_ms();
    long long prev = s_lastUiPostMs.load();
    if (force || (cur - prev >= 80)) {
        if (s_lastUiPostMs.compare_exchange_strong(prev, cur) || force) {
            PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
        }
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

} // namespace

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

void ensure_tools_extracted() {
    if (g_ytdlpPath.empty()) g_ytdlpPath = extract_resource(IDR_YTDLP_EXE, L"yt-dlp.exe", false);
    if (g_ffmpegPath.empty()) g_ffmpegPath = extract_resource(IDR_FFMPEG_EXE, L"ffmpeg.exe", false);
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

void start_fetch_metadata(const std::wstring& url) {
    if (g_fetchingMeta.load() || url.empty()) return;

    g_fetchingMeta = true;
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

void enqueue_download_task(const std::wstring& url,
                           const std::wstring& saveDirInput,
                           bool isAudio,
                           int fmtIdx,
                           int qualIdx,
                           const std::wstring& fetchedTitle,
                           const std::wstring& fetchedUploader,
                           const std::wstring& fetchedDuration,
                           const std::vector<BYTE>& fetchedThumb,
                           const std::vector<QualityOption>& videoQualities,
                           const std::vector<QualityOption>& audioQualities) {
    if (url.empty()) return;

    std::wstring saveDir = saveDirInput.empty() ? default_save_dir() : saveDirInput;
    std::error_code ec;
    fs::create_directories(saveDir, ec);
    if (ec) {
        MessageBoxW(g_hwnd, TR(L"Failed to create output folder.", L"Не удалось создать папку для сохранения."), TR(L"Error", L"Ошибка"), MB_ICONERROR);
        return;
    }

    std::wstring fmt = L"mp4";
    if (isAudio) {
        const wchar_t* fmts[] = {L"mp3", L"ogg", L"wav"};
        fmt = (fmtIdx >= 0 && fmtIdx < 3) ? fmts[fmtIdx] : L"mp3";
    } else {
        const wchar_t* fmts[] = {L"mp4", L"mkv", L"webm"};
        fmt = (fmtIdx >= 0 && fmtIdx < 3) ? fmts[fmtIdx] : L"mp4";
    }

    const auto& qList = isAudio ? audioQualities : videoQualities;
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

    std::wstring displayTitle = !fetchedTitle.empty() ? fetchedTitle : url;
    std::wstring uniqueBase = reserve_unique_base_path(saveDir, displayTitle, fmt);
    std::wstring finalStem = fs::path(uniqueBase).filename().wstring();

    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        QueueTask t;
        t.id = g_nextTaskId++;
        t.url = url;
        t.title = finalStem;
        t.uploader = fetchedUploader.empty() ? L"—" : fetchedUploader;
        t.duration = fetchedDuration.empty() ? L"—" : fetchedDuration;
        t.kindLabel = kindLabel;
        t.saveDir = saveDir;
        t.targetFileNoExt = uniqueBase;
        t.ytArgs = ytArgs;
        t.percent = 0;
        t.status = TR(L"Queued", L"В очереди");
        t.state = TaskState::Queued;
        t.thumbBytes = fetchedThumb;
        g_tasks.push_back(t);
    }

    InvalidateRect(g_hwnd, nullptr, FALSE);
    run_queue_worker();
}