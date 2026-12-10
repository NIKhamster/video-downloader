#include "downloader.h"
#include "localization.h"
#include "ui.h"
#include <wininet.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;

std::atomic<bool> g_fetchingMeta{false};
std::atomic<int> g_fetchMetaProgress{0};
std::mutex g_queueMutex;
std::vector<QueueTask> g_tasks;

std::mutex g_procMutex;
DWORD g_activeChildPid = 0;
HANDLE g_activeChildProcess = nullptr;

namespace {

std::atomic<int> s_nextTaskId{1};
std::atomic<bool> s_appExiting{false};

std::vector<std::pair<DWORD, HANDLE>> s_activeChildren;

void run_single_download_by_id(int taskId);

void register_active_child(DWORD pid, HANDLE hProc) {
    std::lock_guard<std::mutex> lk(g_procMutex);
    g_activeChildPid = pid;
    g_activeChildProcess = hProc;
    s_activeChildren.push_back({pid, hProc});
}

void unregister_active_child(DWORD pid) {
    std::lock_guard<std::mutex> lk(g_procMutex);
    s_activeChildren.erase(
        std::remove_if(s_activeChildren.begin(), s_activeChildren.end(),
                       [pid](const auto& item) { return item.first == pid; }),
        s_activeChildren.end());
    if (g_activeChildPid == pid) {
        if (!s_activeChildren.empty()) {
            g_activeChildPid = s_activeChildren.back().first;
            g_activeChildProcess = s_activeChildren.back().second;
        } else {
            g_activeChildPid = 0;
            g_activeChildProcess = nullptr;
        }
    }
}

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::string wide_to_utf8(const std::wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n, nullptr, nullptr);
    return out;
}

std::wstring to_lower_w(std::wstring s) {
    for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

std::wstring sanitize_filename(const std::wstring& raw) {
    std::wstring out;
    out.reserve(raw.size());
    bool prevSpace = true;

    for (size_t i = 0; i < raw.size(); ++i) {
        wchar_t c = raw[i];

        if (c >= 0xD800 && c <= 0xDBFF) {
            if (i + 1 < raw.size() && raw[i + 1] >= 0xDC00 && raw[i + 1] <= 0xDFFF) {
                ++i;
            }
            if (!prevSpace) {
                out.push_back(L' ');
                prevSpace = true;
            }
            continue;
        }

        if ((c >= 0xDC00 && c <= 0xDFFF) || c == 0xFE0E || c == 0xFE0F || c == 0x200D) {
            if (!prevSpace) {
                out.push_back(L' ');
                prevSpace = true;
            }
            continue;
        }

        if (c == L'<' || c == L'>' || c == L':' || c == L'"' ||
            c == L'/' || c == L'\\' || c == L'|' || c == L'?' || c == L'*' ||
            c < 32) {
            out.push_back(L'_');
            prevSpace = false;
        } else if (c == L' ') {
            if (!prevSpace) {
                out.push_back(L' ');
                prevSpace = true;
            }
        } else {
            out.push_back(c);
            prevSpace = false;
        }
    }

    while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) out.pop_back();
    if (out.empty()) out = L"download";
    if (out.size() > 140) out.resize(140);
    return out;
}

std::wstring exe_dir() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    fs::path p(buf);
    return p.parent_path().wstring();
}

std::wstring ensure_tools_extracted() {
    fs::path dir(exe_dir());
    std::error_code ec;
    fs::create_directories(dir, ec);

    struct ToolSpec {
        int resId;
        const wchar_t* fileName;
    };
    const ToolSpec tools[] = {
        {101, L"yt-dlp.exe"},
        {102, L"ffmpeg.exe"}
    };

    HMODULE hMod = GetModuleHandleW(nullptr);
    for (const auto& t : tools) {
        fs::path target = dir / t.fileName;
        if (fs::exists(target, ec) && fs::file_size(target, ec) > 0) continue;

        HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(t.resId), RT_RCDATA);
        if (!hRes) continue;
        HGLOBAL hMem = LoadResource(hMod, hRes);
        if (!hMem) continue;
        DWORD sz = SizeofResource(hMod, hRes);
        void* ptr = LockResource(hMem);
        if (!ptr || sz == 0) continue;

        std::ofstream ofs(target, std::ios::binary | std::ios::trunc);
        if (ofs.is_open()) {
            ofs.write(static_cast<const char*>(ptr), sz);
        }
    }
    return dir.wstring();
}

std::wstring quote_arg(const std::wstring& a) {
    if (a.empty()) return L"\"\"";
    if (a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring out = L"\"";
    for (wchar_t c : a) {
        if (c == L'"') out += L"\\\"";
        else out.push_back(c);
    }
    out += L"\"";
    return out;
}

std::string run_process_capture_stdout(const std::wstring& cmdLine, DWORD* outExitCode = nullptr) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hRead = nullptr, hWrite = nullptr;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return "";
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = cmdLine;
    BOOL ok = CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(hWrite);

    if (!ok) {
        CloseHandle(hRead);
        return "";
    }

    register_active_child(pi.dwProcessId, pi.hProcess);

    std::string output;
    char buf[4096];
    DWORD bytesRead = 0;
    while (ReadFile(hRead, buf, sizeof(buf), &bytesRead, nullptr) && bytesRead > 0) {
        output.append(buf, bytesRead);
        if (g_fetchingMeta.load()) {
            int cur = g_fetchMetaProgress.load();
            if (cur < 55) {
                g_fetchMetaProgress.store(std::min(55, cur + 3));
            }
        }
    }
    CloseHandle(hRead);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    if (outExitCode) *outExitCode = exitCode;

    unregister_active_child(pi.dwProcessId);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return output;
}

std::vector<BYTE> read_file_bytes(const fs::path& p) {
    std::vector<BYTE> out;
    std::error_code ec;
    if (!fs::exists(p, ec)) return out;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return out;
    out.assign(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
    return out;
}

bool can_gdiplus_decode(const std::vector<BYTE>& data) {
    if (data.size() < 16) return false;
    IStream* st = nullptr;
    Gdiplus::Image* img = load_image_from_bytes(data, &st);
    bool ok = (img != nullptr && img->GetLastStatus() == Gdiplus::Ok && img->GetWidth() > 0 && img->GetHeight() > 0);
    if (img) delete img;
    if (st) st->Release();
    return ok;
}

std::vector<BYTE> download_url_bytes(const std::wstring& url) {
    std::vector<BYTE> result;
    if (url.empty()) return result;

    const wchar_t* ua = L"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";
    HINTERNET hInet = InternetOpenW(ua, INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
    if (hInet) {
        DWORD timeout = 8000;
        InternetSetOptionW(hInet, INTERNET_OPTION_CONNECT_TIMEOUT, &timeout, sizeof(timeout));
        InternetSetOptionW(hInet, INTERNET_OPTION_RECEIVE_TIMEOUT, &timeout, sizeof(timeout));

        HINTERNET hUrl = InternetOpenUrlW(hInet, url.c_str(), nullptr, 0,
                                          INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_SECURE, 0);
        if (!hUrl) {
            hUrl = InternetOpenUrlW(hInet, url.c_str(), nullptr, 0,
                                    INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE, 0);
        }
        if (hUrl) {
            BYTE buf[16384];
            DWORD read = 0;
            while (InternetReadFile(hUrl, buf, sizeof(buf), &read) && read > 0) {
                result.insert(result.end(), buf, buf + read);
                if (result.size() > 8 * 1024 * 1024) break;
            }
            InternetCloseHandle(hUrl);
        }
        InternetCloseHandle(hInet);
    }

    if (!result.empty() && can_gdiplus_decode(result)) return result;
    result.clear();

    wchar_t tempDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tempDir) > 0) {
        fs::path tmpImg = fs::path(tempDir) / (L"vd_thumb_" + std::to_wstring(GetTickCount64()) + L".img");
        std::wstring cmd = L"curl.exe -fsSL --max-time 8 -A " + quote_arg(ua) +
                           L" -o " + quote_arg(tmpImg.wstring()) + L" " + quote_arg(url);
        DWORD ec = 1;
        run_process_capture_stdout(cmd, &ec);
        result = read_file_bytes(tmpImg);
        std::error_code fsEc;
        fs::remove(tmpImg, fsEc);
        if (!result.empty() && can_gdiplus_decode(result)) return result;
        result.clear();
    }
    return result;
}

std::vector<BYTE> fetch_thumbnail_via_ytdlp(const std::wstring& url) {
    std::vector<BYTE> bytes;
    wchar_t tempDir[MAX_PATH]{};
    if (GetTempPathW(MAX_PATH, tempDir) == 0) return bytes;

    fs::path subDir = fs::path(tempDir) / (L"vd_th_" + std::to_wstring(GetTickCount64()));
    std::error_code ec;
    fs::create_directories(subDir, ec);

    std::wstring toolsDir = ensure_tools_extracted();
    fs::path ytdlpExe = fs::path(toolsDir) / L"yt-dlp.exe";
    fs::path outTpl = subDir / L"thumb";

    std::wstring cmd = quote_arg(ytdlpExe.wstring()) +
                       L" --no-playlist --no-warnings --skip-download --write-thumbnail --convert-thumbnails jpg -o " +
                       quote_arg(outTpl.wstring()) + L" " + quote_arg(url);
    run_process_capture_stdout(cmd, nullptr);

    for (const auto& entry : fs::directory_iterator(subDir, ec)) {
        if (entry.is_regular_file(ec)) {
            auto candidate = read_file_bytes(entry.path());
            if (!candidate.empty() && can_gdiplus_decode(candidate)) {
                bytes = std::move(candidate);
                break;
            }
        }
    }
    fs::remove_all(subDir, ec);
    return bytes;
}

std::wstring extract_json_wstring(const std::string& json, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    while (pos != std::string::npos) {
        size_t colon = json.find(':', pos + needle.size());
        if (colon == std::string::npos) break;

        bool onlyWs = true;
        for (size_t k = pos + needle.size(); k < colon; ++k) {
            if (!std::isspace(static_cast<unsigned char>(json[k]))) {
                onlyWs = false;
                break;
            }
        }
        if (!onlyWs) {
            pos = json.find(needle, pos + needle.size());
            continue;
        }

        size_t valStart = colon + 1;
        while (valStart < json.size() && std::isspace(static_cast<unsigned char>(json[valStart]))) ++valStart;
        if (valStart >= json.size() || json[valStart] != '"') {
            pos = json.find(needle, pos + needle.size());
            continue;
        }

        std::string raw;
        size_t i = valStart + 1;
        while (i < json.size()) {
            char c = json[i++];
            if (c == '\\' && i < json.size()) {
                char esc = json[i++];
                if (esc == '"' || esc == '\\' || esc == '/') raw.push_back(esc);
                else if (esc == 'n') raw.push_back('\n');
                else if (esc == 'r') raw.push_back('\r');
                else if (esc == 't') raw.push_back('\t');
                else if (esc == 'u' && i + 4 <= json.size()) {
                    unsigned int code = 0;
                    std::istringstream hex(json.substr(i, 4));
                    hex >> std::hex >> code;
                    i += 4;
                    if (code >= 0xD800 && code <= 0xDBFF &&
                        i + 6 <= json.size() && json[i] == '\\' && json[i + 1] == 'u') {
                        unsigned int low = 0;
                        std::istringstream hexLow(json.substr(i + 2, 4));
                        hexLow >> std::hex >> low;
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            i += 6;
                            wchar_t pair[2] = {
                                static_cast<wchar_t>(code),
                                static_cast<wchar_t>(low)
                            };
                            raw += wide_to_utf8(std::wstring(pair, 2));
                            continue;
                        }
                    }
                    std::wstring wch(1, static_cast<wchar_t>(code));
                    raw += wide_to_utf8(wch);
                } else {
                    raw.push_back(esc);
                }
            } else if (c == '"') {
                break;
            } else {
                raw.push_back(c);
            }
        }
        return utf8_to_wide(raw);
    }
    return L"";
}

long long extract_json_ll(const std::string& json, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return 0;
    size_t colon = json.find(':', pos + needle.size());
    if (colon == std::string::npos) return 0;
    size_t i = colon + 1;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) ++i;
    bool neg = false;
    if (i < json.size() && json[i] == '-') {
        neg = true;
        ++i;
    }
    long long val = 0;
    bool any = false;
    while (i < json.size() && std::isdigit(static_cast<unsigned char>(json[i]))) {
        any = true;
        val = val * 10 + (json[i] - '0');
        ++i;
    }
    return any ? (neg ? -val : val) : 0;
}

std::wstring format_duration_sec(long long sec) {
    if (sec <= 0) return L"-";
    long long h = sec / 3600;
    long long m = (sec % 3600) / 60;
    long long s = sec % 60;
    wchar_t buf[64]{};
    if (h > 0) {
        swprintf_s(buf, L"%lld:%02lld:%02lld", h, m, s);
    } else {
        swprintf_s(buf, L"%lld:%02lld", m, s);
    }
    return buf;
}

std::wstring detect_platform_from_metadata(const std::string& json) {
    std::wstring ext = extract_json_wstring(json, "extractor_key");
    if (ext.empty()) ext = extract_json_wstring(json, "extractor");
    if (ext.empty()) ext = extract_json_wstring(json, "ie_key");
    if (ext.empty()) ext = extract_json_wstring(json, "webpage_url_domain");

    ext = trim_w(ext);
    if (ext.empty() || to_lower_w(ext) == L"generic") {
        return AppText::UnknownPlatform;
    }

    for (wchar_t& c : ext) {
        if (c == L'_' || c == L'-') c = L' ';
    }
    if (!ext.empty() && std::iswlower(ext[0])) {
        ext[0] = static_cast<wchar_t>(std::towupper(ext[0]));
    }
    return ext;
}

std::wstring normalize_lang_key(const std::wstring& rawLow) {
    std::wstring s = trim_w(rawLow);
    size_t drcPos = s.find(L"-drc");
    if (drcPos != std::wstring::npos) {
        s.erase(drcPos);
    }
    while (!s.empty() && std::iswdigit(s.back())) {
        s.pop_back();
    }
    size_t sep = s.find_first_of(L"-_");
    if (sep != std::wstring::npos && sep >= 2) {
        std::wstring base = s.substr(0, sep);
        if (!lookup_language_display_name(s).empty()) return s;
        if (!lookup_language_display_name(base).empty()) return base;
    }
    return s;
}

bool is_plausible_lang_code(const std::wstring& low) {
    std::wstring norm = normalize_lang_key(low);
    if (norm.size() < 2 || norm.size() > 12) return false;
    if (norm == L"none" || norm == L"null" || norm == L"und" || norm == L"unknown" ||
        norm == L"auto" || norm == L"default" || norm == L"ext" ||
        norm == L"format_note" || norm == L"language_preference" ||
        norm == L"vcodec" || norm == L"acodec" || norm == L"protocol") {
        return false;
    }
    for (wchar_t c : norm) {
        bool ok = (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_';
        if (!ok) return false;
    }
    return true;
}

bool is_latin_or_cyrillic_only(const std::wstring& s) {
    bool hasLetter = false;
    for (wchar_t c : s) {
        if (std::iswspace(c) || std::iswpunct(c) || std::iswdigit(c)) continue;
        bool lat = (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') ||
                   (c >= 0x00C0 && c <= 0x024F);
        bool cyr = (c >= 0x0400 && c <= 0x052F);
        if (!lat && !cyr) return false;
        hasLetter = true;
    }
    return hasLetter;
}

bool is_technical_quality_note(const std::wstring& rawNote) {
    std::wstring low = to_lower_w(trim_w(rawNote));
    if (low.empty()) return true;
    static const wchar_t* kTechNotes[] = {
        L"default", L"default, low", L"default, medium", L"default, high",
        L"low", L"medium", L"high", L"lowest",
        L"low, drc", L"medium, drc", L"high, drc", L"default, drc", L"drc",
        L"dash audio", L"audio only"
    };
    for (const wchar_t* item : kTechNotes) {
        if (low == item) return true;
    }
    return false;
}

std::wstring extract_vk_track_name(const std::wstring& note) {
    std::wstring s = trim_w(note);
    if (s.empty()) return L"";

    size_t commaPos = s.find(L',');
    if (commaPos != std::wstring::npos) {
        s = trim_w(s.substr(0, commaPos));
    }
    size_t parenPos = s.find(L'(');
    if (parenPos != std::wstring::npos) {
        s = trim_w(s.substr(0, parenPos));
    }

    std::wstring low = to_lower_w(s);
    if (low.empty() || is_technical_quality_note(low) ||
        low.rfind(L"track_", 0) == 0 || low.rfind(L"dash", 0) == 0) {
        return L"";
    }
    return s;
}

std::wstring extract_youtube_track_name(const std::wstring& note, const std::wstring& langRaw) {
    std::wstring s = trim_w(note);
    size_t dashPos = s.rfind(L" - ");
    if (dashPos != std::wstring::npos) {
        std::wstring tail = to_lower_w(trim_w(s.substr(dashPos + 3)));
        if (tail == L"dubbed" || tail == L"original") {
            s = trim_w(s.substr(0, dashPos));
        }
    }

    std::wstring normLang = is_plausible_lang_code(langRaw) ? normalize_lang_key(langRaw) : L"";
    std::wstring prettyLang = normLang.empty() ? L"" : lookup_language_display_name(normLang);

    if (!prettyLang.empty()) {
        return prettyLang;
    }
    if (!s.empty() && !is_technical_quality_note(s) && is_latin_or_cyrillic_only(s)) {
        return s;
    }
    if (!normLang.empty()) {
        return normLang;
    }
    return L"";
}

void collect_track_variants(const std::string& json, MetaResult& res) {
    std::wstring extKey = to_lower_w(detect_platform_from_metadata(json));
    std::wstring webUrl = to_lower_w(extract_json_wstring(json, "webpage_url"));
    bool isYouTube = (extKey.find(L"youtube") != std::wstring::npos) ||
                     (webUrl.find(L"youtube.com") != std::wstring::npos) ||
                     (webUrl.find(L"youtu.be") != std::wstring::npos);

    std::vector<TrackVariant> streamVariants;
    std::set<std::wstring> seenNames;
    std::set<std::wstring> seenLangKeys;
    std::set<std::wstring> seenCodes;
    int fallbackIdx = 1;

    size_t fmtPos = json.find("\"formats\"");
    if (fmtPos != std::string::npos) {
        size_t arrStart = json.find('[', fmtPos);
        if (arrStart != std::string::npos) {
            size_t arrEnd = json.size();
            const char* stopKeys[] = {
                "\"thumbnails\"",
                "\"automatic_captions\"",
                "\"subtitles\"",
                "\"requested_formats\"",
                "\"requested_downloads\""
            };
            for (const char* sk : stopKeys) {
                size_t p = json.find(sk, arrStart);
                if (p != std::string::npos && p < arrEnd) {
                    arrEnd = p;
                }
            }

            std::string slice = json.substr(arrStart, arrEnd - arrStart);
            int depth = 0;
            size_t objStart = std::string::npos;
            bool inString = false;

            for (size_t i = 0; i < slice.size(); ++i) {
                char c = slice[i];
                if (c == '"' && (i == 0 || slice[i - 1] != '\\')) {
                    inString = !inString;
                }
                if (inString) continue;

                if (c == '{') {
                    if (depth == 0) objStart = i;
                    ++depth;
                } else if (c == '}') {
                    --depth;
                    if (depth == 0 && objStart != std::string::npos) {
                        std::string obj = slice.substr(objStart, i - objStart + 1);
                        objStart = std::string::npos;

                        std::wstring acodec = to_lower_w(trim_w(extract_json_wstring(obj, "acodec")));
                        std::wstring vcodec = to_lower_w(trim_w(extract_json_wstring(obj, "vcodec")));
                        std::wstring resStr = to_lower_w(trim_w(extract_json_wstring(obj, "resolution")));
                        std::wstring ext = to_lower_w(trim_w(extract_json_wstring(obj, "ext")));
                        std::wstring fmtId = trim_w(extract_json_wstring(obj, "format_id"));
                        std::wstring lowFmtId = to_lower_w(fmtId);
                        std::wstring note = trim_w(extract_json_wstring(obj, "format_note"));
                        std::wstring lowNote = to_lower_w(note);

                        if (ext == L"mhtml" ||
                            lowFmtId.rfind(L"sb", 0) == 0 ||
                            lowNote.find(L"storyboard") != std::wstring::npos ||
                            resStr.find(L"storyboard") != std::wstring::npos) {
                            continue;
                        }

                        bool isAudioStream = (!acodec.empty() && acodec != L"none") ||
                                             (resStr.find(L"audio only") != std::wstring::npos);
                        if (!isAudioStream) continue;
                        if (!vcodec.empty() && vcodec != L"none") continue;

                        std::wstring langRaw = to_lower_w(trim_w(extract_json_wstring(obj, "language")));
                        std::wstring normLang = is_plausible_lang_code(langRaw) ? normalize_lang_key(langRaw) : L"";

                        if (is_technical_quality_note(note) && normLang.empty()) {
                            continue;
                        }

                        std::wstring label;
                        if (isYouTube) {
                            label = extract_youtube_track_name(note, langRaw);
                        } else {
                            label = extract_vk_track_name(note);
                            if (label.empty()) {
                                if (!normLang.empty()) {
                                    std::wstring pretty = lookup_language_display_name(normLang);
                                    label = pretty.empty() ? normLang : pretty;
                                } else if (!fmtId.empty() && lowFmtId.rfind(L"dash_sep", 0) != 0) {
                                    label = fmtId;
                                } else {
                                    continue;
                                }
                            }
                        }

                        if (label.empty()) continue;

                        if (!normLang.empty() && !seenLangKeys.insert(normLang).second) continue;

                        std::wstring lowLbl = to_lower_w(label);
                        if (!seenNames.insert(lowLbl).second) continue;

                        std::wstring code;
                        if (isYouTube && !normLang.empty()) {
                            code = L"lang:" + normLang;
                        } else if (!fmtId.empty()) {
                            code = L"fmt:" + fmtId;
                        } else if (!normLang.empty()) {
                            code = L"lang:" + normLang;
                        } else {
                            code = L"fmt:track_" + std::to_wstring(fallbackIdx++);
                        }
                        if (code.empty() || !seenCodes.insert(code).second) continue;

                        TrackVariant tv;
                        tv.code = code;
                        tv.label = label;
                        streamVariants.push_back(std::move(tv));
                    }
                }
            }
        }
    }

    if (streamVariants.size() <= 1) return;

    TrackVariant autoVar;
    autoVar.code = L"";
    autoVar.label = AppText::DefaultAutoTrack;
    res.track_variants.push_back(std::move(autoVar));

    for (auto& tv : streamVariants) {
        res.track_variants.push_back(std::move(tv));
    }
}

bool is_clean_ext(const std::wstring& ext) {
    if (ext.empty() || ext.size() > 8) return false;
    if (ext == L"mhtml" || ext == L"unknown_video" || ext == L"unknown_audio" || ext == L"none") return false;
    for (wchar_t c : ext) {
        if (!((c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9'))) return false;
    }
    return true;
}

bool is_clean_audio_ext(const std::wstring& ext) {
    if (!is_clean_ext(ext)) return false;
    return ext == L"mp3" || ext == L"wav" || ext == L"ogg" || ext == L"m4a" ||
           ext == L"aac" || ext == L"flac" || ext == L"opus" || ext == L"webm";
}

void parse_formats_and_qualities(const std::string& json, MetaResult& res) {
    res.video_formats.clear();
    res.audio_formats.clear();
    res.video_qualities.clear();
    res.audio_qualities.clear();

    std::vector<std::wstring> vList = {L"mp4", L"mkv", L"webm"};
    std::vector<std::wstring> aList = {L"mp3", L"wav", L"ogg", L"m4a"};
    std::set<std::wstring> vSeen(vList.begin(), vList.end());
    std::set<std::wstring> aSeen(aList.begin(), aList.end());
    std::set<int, std::greater<int>> heights;

    auto add_video_ext = [&](const std::wstring& ext) {
        if (is_clean_ext(ext) && vSeen.insert(ext).second) {
            vList.push_back(ext);
        }
    };
    auto add_audio_ext = [&](const std::wstring& ext) {
        if (is_clean_audio_ext(ext) && aSeen.insert(ext).second) {
            aList.push_back(ext);
        }
    };

    size_t fmtPos = json.find("\"formats\"");
    if (fmtPos != std::string::npos) {
        size_t arrStart = json.find('[', fmtPos);
        if (arrStart != std::string::npos) {
            size_t arrEnd = json.size();
            const char* stopKeys[] = {
                "\"thumbnails\"",
                "\"automatic_captions\"",
                "\"subtitles\"",
                "\"requested_formats\"",
                "\"requested_downloads\""
            };
            for (const char* sk : stopKeys) {
                size_t p = json.find(sk, arrStart);
                if (p != std::string::npos && p < arrEnd) {
                    arrEnd = p;
                }
            }

            std::string slice = json.substr(arrStart, arrEnd - arrStart);

            size_t pos = 0;
            while ((pos = slice.find("\"height\"", pos)) != std::string::npos) {
                size_t winL = (pos > 220) ? (pos - 220) : 0;
                size_t winR = std::min(slice.size(), pos + 220);
                std::string win = slice.substr(winL, winR - winL);

                std::wstring vcodec = to_lower_w(trim_w(extract_json_wstring(win, "vcodec")));
                if (vcodec != L"none") {
                    long long h = extract_json_ll(win, "height");
                    if (h >= 144 && h <= 4320) {
                        heights.insert(static_cast<int>(h));
                    }
                    std::wstring ext = to_lower_w(trim_w(extract_json_wstring(win, "ext")));
                    add_video_ext(ext);
                }
                pos += 8;
            }

            pos = 0;
            while ((pos = slice.find("\"abr\"", pos)) != std::string::npos) {
                size_t winL = (pos > 220) ? (pos - 220) : 0;
                size_t winR = std::min(slice.size(), pos + 220);
                std::string win = slice.substr(winL, winR - winL);

                std::wstring vcodec = to_lower_w(trim_w(extract_json_wstring(win, "vcodec")));
                std::wstring acodec = to_lower_w(trim_w(extract_json_wstring(win, "acodec")));
                if ((vcodec.empty() || vcodec == L"none") && !acodec.empty() && acodec != L"none") {
                    std::wstring ext = to_lower_w(trim_w(extract_json_wstring(win, "ext")));
                    add_audio_ext(ext);
                }
                pos += 5;
            }
        }
    }

    res.video_formats = std::move(vList);
    res.audio_formats = std::move(aList);

    res.video_qualities.push_back(QualityOption{
        AppText::BestVideoQuality,
        L"bv*+ba/b"
    });
    for (int h : heights) {
        std::wstring label = std::to_wstring(h) + L"p";
        if (h >= 2160) label += L" (4K)";
        else if (h >= 1440) label += L" (2K)";
        else if (h == 1080) label += L" (Full HD)";
        else if (h == 720) label += L" (HD)";

        std::wstring sel = L"bv*[height<=" + std::to_wstring(h) + L"]+ba/b[height<=" + std::to_wstring(h) + L"]/bv*+ba/b";
        res.video_qualities.push_back(QualityOption{label, sel});
    }

    res.audio_qualities.push_back(QualityOption{AppText::BestAudioQuality, L"ba/b"});
    res.audio_qualities.push_back(QualityOption{L"320 kbps", L"abr:320"});
    res.audio_qualities.push_back(QualityOption{L"192 kbps", L"abr:192"});
    res.audio_qualities.push_back(QualityOption{L"128 kbps", L"abr:128"});
    res.audio_qualities.push_back(QualityOption{L"96 kbps", L"abr:96"});
}

std::wstring build_kind_label(bool isAudio,
                              const std::wstring& fmtStr,
                              const std::wstring& qStr,
                              const std::vector<std::wstring>& selectedLangs,
                              const std::wstring& langCode) {
    bool multiTrack = (selectedLangs.size() > 1);
    std::wstring effFmt = multiTrack ? (isAudio ? L"m4a" : L"mkv") : fmtStr;
    std::wstring label = std::wstring(isAudio ? AppText::KindAudio : AppText::KindVideo) +
                         std::wstring(L" · ") + effFmt + L" · " + qStr;
    if (multiTrack) {
        label += L" · " + std::to_wstring(selectedLangs.size()) + AppText::TracksCountSuffix;
    } else if (!langCode.empty()) {
        std::wstring shortCode = langCode;
        if (shortCode.rfind(L"lang:", 0) == 0) shortCode = shortCode.substr(5);
        else if (shortCode.rfind(L"fmt:", 0) == 0) shortCode = shortCode.substr(4);
        label += L" · " + to_lower_w(shortCode);
    }
    return label;
}

std::wstring build_audio_selector_for_code(const std::wstring& rawCode, bool isAudioOnly) {
    std::wstring c = trim_w(rawCode);
    if (c.rfind(L"fmt:", 0) == 0) {
        std::wstring fid = c.substr(4);
        return isAudioOnly ? (fid + L"/ba/b") : (fid + L"/ba/b");
    }
    if (c.rfind(L"lang:", 0) == 0) {
        c = c.substr(5);
    }
    std::wstring lc = to_lower_w(c);
    std::wstring base = normalize_lang_key(lc);
    size_t sep = base.find_first_of(L"-_");
    if (sep != std::wstring::npos) base = base.substr(0, sep);

    if (isAudioOnly) {
        if (!base.empty() && base != lc) {
            return L"ba[language=" + lc + L"]/ba[language^=" + base + L"]/ba/b";
        }
        return L"ba[language=" + lc + L"]/ba[language^=" + lc + L"]/ba/b";
    }
    return L"ba[language=" + lc + L"]";
}

bool move_or_copy_file(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    fs::rename(src, dst, ec);
    if (!ec && fs::exists(dst, ec)) return true;

    ec.clear();
    fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
    if (!ec && fs::exists(dst, ec)) {
        fs::remove(src, ec);
        return true;
    }
    return false;
}

void spawn_task_thread(int taskId) {
    if (s_appExiting.load()) return;
    std::thread th([taskId]() {
        run_single_download_by_id(taskId);
    });
    th.detach();
}

void run_single_download_by_id(int taskId) {
    QueueTask task{};
    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        bool found = false;
        for (auto& t : g_tasks) {
            if (t.id == taskId && t.state == TaskState::Queued) {
                t.state = TaskState::Downloading;
                t.status = AppText::StartingStatus;
                task = t;
                found = true;
                break;
            }
        }
        if (!found) return;
    }
    if (g_hwnd && IsWindow(g_hwnd)) PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);

    std::wstring toolsDir = ensure_tools_extracted();
    fs::path ytdlpExe = fs::path(toolsDir) / L"yt-dlp.exe";
    fs::path ffmpegExe = fs::path(toolsDir) / L"ffmpeg.exe";

    std::error_code ec;
    if (task.saveDir.empty()) task.saveDir = default_save_dir();
    fs::create_directories(task.saveDir, ec);

    bool multiTrack = (task.selectedLangs.size() > 1);
    bool isAudio = task.isAudio;

    std::wstring baseTitle = sanitize_filename(task.title.empty() ? L"video" : task.title);
    std::wstring ext;
    if (isAudio) {
        if (multiTrack) {
            ext = L"m4a";
        } else {
            if (task.formatIdx >= 0 && task.formatIdx < static_cast<int>(task.audioFormats.size())) {
                ext = task.audioFormats[task.formatIdx];
            }
            if (ext.empty() || !is_clean_audio_ext(to_lower_w(ext))) ext = L"mp3";
        }
    } else if (multiTrack) {
        ext = L"mkv";
    } else {
        if (task.formatIdx >= 0 && task.formatIdx < static_cast<int>(task.videoFormats.size())) {
            ext = task.videoFormats[task.formatIdx];
        }
        if (ext.empty()) ext = L"mp4";
    }
    std::wstring lowExt = to_lower_w(ext);

    wchar_t tempRootBuf[MAX_PATH]{};
    fs::path workDir;
    if (GetTempPathW(MAX_PATH, tempRootBuf) > 0) {
        workDir = fs::path(tempRootBuf) /
                  (L"vd_dl_" + std::to_wstring(task.id) + L"_" + std::to_wstring(GetTickCount64()));
    } else {
        workDir = fs::path(toolsDir) / (L"vd_dl_" + std::to_wstring(task.id));
    }
    fs::remove_all(workDir, ec);
    fs::create_directories(workDir, ec);

    fs::path tempOutFile = workDir / (baseTitle + L"." + ext);

    std::wstring qSel = L"ba/b";
    std::wstring audioBitrateKbps;
    if (isAudio) {
        if (task.qualityIdx >= 0 && task.qualityIdx < static_cast<int>(task.audioQualities.size())) {
            const std::wstring& rawSel = task.audioQualities[task.qualityIdx].formatSelector;
            if (rawSel.rfind(L"abr:", 0) == 0) {
                audioBitrateKbps = rawSel.substr(4);
                qSel = L"ba/b";
            } else if (!rawSel.empty()) {
                qSel = rawSel;
            }
        }
    } else {
        if (task.qualityIdx >= 0 && task.qualityIdx < static_cast<int>(task.videoQualities.size())) {
            qSel = task.videoQualities[task.qualityIdx].formatSelector;
        }
        if (qSel.empty()) qSel = L"bv*+ba/b";
    }

    std::wstring finalFormatSel = qSel;
    if (multiTrack) {
        std::wstring multiAudio;
        for (const auto& code : task.selectedLangs) {
            std::wstring trackSel = build_audio_selector_for_code(code, false);
            if (!trackSel.empty()) {
                multiAudio += multiAudio.empty() ? trackSel : (L"+" + trackSel);
            }
        }
        if (isAudio) {
            if (!multiAudio.empty()) {
                finalFormatSel = multiAudio + L"/" + qSel;
            }
        } else {
            std::wstring vPart = L"bv*";
            size_t plusPos = qSel.find(L'+');
            if (plusPos != std::wstring::npos) {
                vPart = qSel.substr(0, plusPos);
            }
            if (!multiAudio.empty()) {
                finalFormatSel = vPart + L"+" + multiAudio + L"/" + qSel;
            }
        }
    } else if (!task.langCode.empty()) {
        std::wstring singleTrackSel = build_audio_selector_for_code(task.langCode, isAudio);
        if (!singleTrackSel.empty()) {
            if (isAudio) {
                finalFormatSel = singleTrackSel;
            } else {
                std::wstring vPart = L"bv*";
                std::wstring fallbackPart = qSel;
                size_t plusPos = qSel.find(L'+');
                if (plusPos != std::wstring::npos) {
                    vPart = qSel.substr(0, plusPos);
                }
                std::wstring raw = trim_w(task.langCode);
                if (raw.rfind(L"lang:", 0) == 0) {
                    std::wstring lc = to_lower_w(raw.substr(5));
                    std::wstring base = normalize_lang_key(lc);
                    size_t sep = base.find_first_of(L"-_");
                    if (sep != std::wstring::npos) base = base.substr(0, sep);
                    finalFormatSel = vPart + L"+ba[language=" + lc + L"]/" +
                                     vPart + L"+ba[language^=" + (base.empty() ? lc : base) + L"]/" +
                                     vPart + L"+ba/" + fallbackPart;
                } else {
                    finalFormatSel = vPart + L"+" + singleTrackSel + L"/" + vPart + L"+ba/" + fallbackPart;
                }
            }
        }
    }

    std::wstringstream cmd;
    cmd << quote_arg(ytdlpExe.wstring())
        << L" --no-playlist --newline --no-warnings --no-keep-video --no-keep-fragments"
        << L" --retries 3 --fragment-retries 3 -N 8 --http-chunk-size 10M";

    if (fs::exists(ffmpegExe, ec)) {
        cmd << L" --ffmpeg-location " << quote_arg(ffmpegExe.parent_path().wstring());
    }

    if (multiTrack) {
        cmd << L" --audio-multistreams";
        std::wstring mergerArgs = L"Merger:-map 0 -c copy";
        for (size_t i = 0; i < task.selectedLangs.size(); ++i) {
            std::wstring raw = trim_w(task.selectedLangs[i]);
            if (raw.rfind(L"lang:", 0) == 0) raw = raw.substr(5);
            std::wstring normCode = normalize_lang_key(to_lower_w(raw));
            std::wstring iso3 = to_iso639_2_lang(normCode);
            if (!iso3.empty()) {
                std::wstring idxStr = std::to_wstring(i);
                mergerArgs += L" -metadata:s:a:" + idxStr + L" language=" + iso3;
            }
        }
        cmd << L" --postprocessor-args " << quote_arg(mergerArgs);
    } else if (isAudio && !audioBitrateKbps.empty() && lowExt != L"wav") {
        cmd << L" --postprocessor-args " << quote_arg(L"ExtractAudio:-b:a " + audioBitrateKbps + L"k");
    } else if (!isAudio && lowExt == L"mp4") {
        cmd << L" --postprocessor-args " << quote_arg(L"Merger:-c:v copy -c:a aac -b:a 192k");
    }

    if (isAudio) {
        cmd << L" -f " << quote_arg(finalFormatSel)
            << L" -x --audio-format " << quote_arg(ext)
            << L" -o " << quote_arg(tempOutFile.wstring())
            << L" " << quote_arg(task.url);
    } else {
        cmd << L" -f " << quote_arg(finalFormatSel)
            << L" --merge-output-format " << quote_arg(ext)
            << L" -o " << quote_arg(tempOutFile.wstring())
            << L" " << quote_arg(task.url);
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE hRead = nullptr, hWrite = nullptr;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        fs::remove_all(workDir, ec);
        std::lock_guard<std::mutex> lk(g_queueMutex);
        for (auto& t : g_tasks) {
            if (t.id == task.id) {
                t.state = TaskState::Error;
                t.status = AppText::PipeErrorStatus;
            }
        }
        if (g_hwnd && IsWindow(g_hwnd)) PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
        return;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    std::wstring cmdStr = cmd.str();
    BOOL created = CreateProcessW(nullptr, cmdStr.data(), nullptr, nullptr, TRUE,
                                  CREATE_NO_WINDOW, nullptr, workDir.c_str(), &si, &pi);
    CloseHandle(hWrite);

    if (!created) {
        CloseHandle(hRead);
        fs::remove_all(workDir, ec);
        std::lock_guard<std::mutex> lk(g_queueMutex);
        for (auto& t : g_tasks) {
            if (t.id == task.id) {
                t.state = TaskState::Error;
                t.status = AppText::YtdlpStartErrorStatus;
            }
        }
        if (g_hwnd && IsWindow(g_hwnd)) PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
        return;
    }

    register_active_child(pi.dwProcessId, pi.hProcess);

    int lastSentPct = -1;
    ULONGLONG lastUpdateTick = GetTickCount64();

    auto notify_queue_throttled = [&](bool force) {
        ULONGLONG now = GetTickCount64();
        if (force || (now - lastUpdateTick >= 220)) {
            lastUpdateTick = now;
            if (g_hwnd && IsWindow(g_hwnd)) PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
        }
    };

    std::string lineBuf;
    std::string lastErrorLine;
    char chBuf[1024];
    DWORD nRead = 0;

    auto process_line = [&](const std::string& rawLine) {
        std::wstring wline = trim_w(utf8_to_wide(rawLine));
        if (wline.empty()) return;

        if (wline.find(L"ERROR:") != std::wstring::npos) {
            lastErrorLine = wide_to_utf8(wline);
        }

        size_t pctPos = wline.find(L'%');
        if (pctPos != std::wstring::npos) {
            size_t start = pctPos;
            while (start > 0 && (std::iswdigit(wline[start - 1]) || wline[start - 1] == L'.')) {
                --start;
            }
            if (start < pctPos) {
                double val = _wtof(wline.substr(start, pctPos - start).c_str());
                int pct = std::clamp(static_cast<int>(val), 0, 100);
                bool pctChanged = (pct != lastSentPct);
                lastSentPct = pct;

                std::lock_guard<std::mutex> lk(g_queueMutex);
                for (auto& t : g_tasks) {
                    if (t.id == task.id && t.state == TaskState::Downloading) {
                        t.percent = pct;
                        t.status = wline;
                    }
                }
                notify_queue_throttled(pctChanged);
                return;
            }
        }

        std::lock_guard<std::mutex> lk(g_queueMutex);
        for (auto& t : g_tasks) {
            if (t.id == task.id && t.state == TaskState::Downloading) {
                t.status = wline;
            }
        }
        notify_queue_throttled(false);
    };

    while (ReadFile(hRead, chBuf, sizeof(chBuf), &nRead, nullptr) && nRead > 0) {
        for (DWORD i = 0; i < nRead; ++i) {
            char c = chBuf[i];
            if (c == '\r' || c == '\n') {
                if (!lineBuf.empty()) {
                    process_line(lineBuf);
                    lineBuf.clear();
                }
            } else {
                lineBuf.push_back(c);
            }
        }
    }
    if (!lineBuf.empty()) process_line(lineBuf);
    CloseHandle(hRead);

    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    unregister_active_child(pi.dwProcessId);

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    fs::path producedFile;
    if (exitCode == 0) {
        if (fs::exists(tempOutFile, ec) && fs::file_size(tempOutFile, ec) > 0) {
            producedFile = tempOutFile;
        } else {
            uintmax_t bestSize = 0;
            for (const auto& entry : fs::directory_iterator(workDir, ec)) {
                if (!entry.is_regular_file(ec)) continue;
                std::wstring fn = to_lower_w(entry.path().filename().wstring());
                if (fn.find(L".part") != std::wstring::npos ||
                    fn.find(L".ytdl") != std::wstring::npos ||
                    fn.find(L".temp") != std::wstring::npos) {
                    continue;
                }
                uintmax_t sz = fs::file_size(entry.path(), ec);
                if (!ec && sz > bestSize) {
                    bestSize = sz;
                    producedFile = entry.path();
                }
            }
        }
    }

    fs::path finalOutFile;
    bool movedOk = false;
    if (!producedFile.empty()) {
        std::wstring finalExt = producedFile.extension().wstring();
        if (finalExt.empty()) finalExt = L"." + ext;

        finalOutFile = fs::path(task.saveDir) / (baseTitle + finalExt);
        int suffix = 1;
        while (fs::exists(finalOutFile, ec)) {
            finalOutFile = fs::path(task.saveDir) / (baseTitle + L" (" + std::to_wstring(suffix++) + L")" + finalExt);
        }
        movedOk = move_or_copy_file(producedFile, finalOutFile);
    }

    fs::remove_all(workDir, ec);

    std::lock_guard<std::mutex> lk(g_queueMutex);
    for (auto& t : g_tasks) {
        if (t.id == task.id) {
            if (movedOk && fs::exists(finalOutFile, ec)) {
                t.state = TaskState::Done;
                t.percent = 100;
                t.status = std::wstring(AppText::DoneStatusPrefix) + finalOutFile.filename().wstring();
            } else {
                t.state = TaskState::Error;
                if (!lastErrorLine.empty()) {
                    t.status = utf8_to_wide(lastErrorLine);
                } else {
                    t.status = AppText::DownloadFailedStatus;
                }
            }
            break;
        }
    }
    if (g_hwnd && IsWindow(g_hwnd)) PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
}

}

std::wstring trim_w(const std::wstring& s) {
    size_t b = 0;
    while (b < s.size() && std::iswspace(s[b])) ++b;
    size_t e = s.size();
    while (e > b && std::iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring default_save_dir() {
    PWSTR pszDownloads = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &pszDownloads)) && pszDownloads) {
        std::wstring out(pszDownloads);
        CoTaskMemFree(pszDownloads);
        return out;
    }
    return exe_dir();
}

Gdiplus::Image* load_image_from_bytes(const std::vector<BYTE>& data, IStream** outStream) {
    if (data.empty()) return nullptr;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, data.size());
    if (!hMem) return nullptr;
    void* ptr = GlobalLock(hMem);
    if (!ptr) {
        GlobalFree(hMem);
        return nullptr;
    }
    memcpy(ptr, data.data(), data.size());
    GlobalUnlock(hMem);

    IStream* pStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(hMem, TRUE, &pStream)) || !pStream) {
        GlobalFree(hMem);
        return nullptr;
    }

    Gdiplus::Image* img = Gdiplus::Image::FromStream(pStream, FALSE);
    if (!img || img->GetLastStatus() != Gdiplus::Ok) {
        delete img;
        pStream->Release();
        return nullptr;
    }

    if (outStream) {
        *outStream = pStream;
    } else {
        pStream->Release();
    }
    return img;
}

void terminate_process_tree_by_pid(DWORD rootPid) {
    if (rootPid == 0) return;
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) return;

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(hSnap, &pe)) {
        do {
            if (pe.th32ParentProcessID == rootPid && pe.th32ProcessID != rootPid) {
                terminate_process_tree_by_pid(pe.th32ProcessID);
            }
        } while (Process32NextW(hSnap, &pe));
    }
    CloseHandle(hSnap);

    HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, rootPid);
    if (hProc) {
        TerminateProcess(hProc, 1);
        CloseHandle(hProc);
    }
}

void start_fetch_metadata(const std::wstring& url) {
    g_fetchMetaProgress.store(5);
    g_fetchingMeta = true;
    std::thread([url]() {
        auto* res = new MetaResult();
        res->source_url = url;

        std::wstring lowUrl = to_lower_w(url);
        if (lowUrl.find(L"spotify.com") != std::wstring::npos || lowUrl.find(L"spotify:") == 0) {
            res->ok = false;
            res->platform = L"SOURCE: Spotify";
            res->error_msg = AppText::SpotifyUnsupported;
            parse_formats_and_qualities("", *res);
            g_fetchMetaProgress.store(100);
            if (g_hwnd && IsWindow(g_hwnd)) {
                PostMessageW(g_hwnd, WM_APP_META_DONE, 0, reinterpret_cast<LPARAM>(res));
            } else {
                delete res;
                g_fetchingMeta = false;
            }
            return;
        }

        g_fetchMetaProgress.store(12);
        std::wstring toolsDir = ensure_tools_extracted();
        fs::path ytdlpExe = fs::path(toolsDir) / L"yt-dlp.exe";

        g_fetchMetaProgress.store(20);
        std::wstring cmd = quote_arg(ytdlpExe.wstring()) +
                           L" --no-playlist --no-warnings -J " + quote_arg(url);

        DWORD exitCode = 1;
        std::string json = run_process_capture_stdout(cmd, &exitCode);
        g_fetchMetaProgress.store(65);

        if (exitCode == 0 && !json.empty()) {
            res->ok = true;
            res->platform = std::wstring(AppText::SourcePrefix) + detect_platform_from_metadata(json);

            res->title = extract_json_wstring(json, "title");
            res->uploader = extract_json_wstring(json, "uploader");
            if (res->uploader.empty()) res->uploader = extract_json_wstring(json, "channel");
            long long durSec = extract_json_ll(json, "duration");
            res->duration = format_duration_sec(durSec);
            g_fetchMetaProgress.store(75);

            std::wstring thumbUrl = extract_json_wstring(json, "thumbnail");
            if (!thumbUrl.empty()) {
                res->thumb_bytes = download_url_bytes(thumbUrl);
            }
            g_fetchMetaProgress.store(86);
            if (res->thumb_bytes.empty()) {
                res->thumb_bytes = fetch_thumbnail_via_ytdlp(url);
            }
            g_fetchMetaProgress.store(92);

            collect_track_variants(json, *res);
            parse_formats_and_qualities(json, *res);
            g_fetchMetaProgress.store(100);
        } else {
            res->ok = false;
            res->platform = AppText::DefaultSource;
            std::wstring errLine = trim_w(utf8_to_wide(json));
            if (errLine.size() > 160) errLine = errLine.substr(errLine.size() - 160);
            res->error_msg = errLine;
            parse_formats_and_qualities("", *res);
            g_fetchMetaProgress.store(100);
        }

        if (g_hwnd && IsWindow(g_hwnd)) {
            PostMessageW(g_hwnd, WM_APP_META_DONE, 0, reinterpret_cast<LPARAM>(res));
        } else {
            delete res;
            g_fetchingMeta = false;
        }
    }).detach();
}

void enqueue_download_task(const std::wstring& url,
                           const std::wstring& saveDir,
                           bool isAudio,
                           int formatIdx,
                           int qualityIdx,
                           const std::wstring& langCode,
                           const std::vector<std::wstring>& selectedLangs,
                           const std::vector<TrackVariant>& trackVariants,
                           const std::wstring& title,
                           const std::wstring& uploader,
                           const std::wstring& duration,
                           const std::vector<BYTE>& thumbBytes,
                           const std::vector<std::wstring>& videoFormats,
                           const std::vector<std::wstring>& audioFormats,
                           const std::vector<QualityOption>& videoQuals,
                           const std::vector<QualityOption>& audioQuals) {
    QueueTask t{};
    t.id = s_nextTaskId.fetch_add(1);
    t.url = url;
    t.saveDir = saveDir.empty() ? default_save_dir() : saveDir;
    bool multiTrack = (selectedLangs.size() > 1);
    t.isAudio = isAudio;
    t.formatIdx = formatIdx;
    t.qualityIdx = qualityIdx;
    t.langCode = langCode;
    t.selectedLangs = selectedLangs;
    t.trackVariants = trackVariants;
    t.title = title.empty() ? L"video" : title;
    t.uploader = uploader;
    t.duration = duration.empty() ? L"-" : duration;
    t.thumbBytes = thumbBytes;
    t.videoFormats = videoFormats;
    t.audioFormats = audioFormats;
    t.videoQualities = videoQuals;
    t.audioQualities = audioQuals;

    std::wstring fmtStr;
    if (t.isAudio) {
        if (multiTrack) {
            fmtStr = L"m4a";
        } else {
            fmtStr = (formatIdx >= 0 && formatIdx < static_cast<int>(audioFormats.size())) ? audioFormats[formatIdx] : L"mp3";
        }
    } else if (multiTrack) {
        fmtStr = L"mkv";
    } else {
        fmtStr = (formatIdx >= 0 && formatIdx < static_cast<int>(videoFormats.size())) ? videoFormats[formatIdx] : L"mp4";
    }

    std::wstring qStr = t.isAudio
        ? ((qualityIdx >= 0 && qualityIdx < static_cast<int>(audioQuals.size())) ? audioQuals[qualityIdx].label : AppText::BestShort)
        : ((qualityIdx >= 0 && qualityIdx < static_cast<int>(videoQuals.size())) ? videoQuals[qualityIdx].label : AppText::BestShort);

    t.kindLabel = build_kind_label(t.isAudio, fmtStr, qStr, selectedLangs, langCode);
    t.status = AppText::QueuedStatus;
    t.percent = 0;
    t.state = TaskState::Queued;

    int spawnedId = t.id;
    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        g_tasks.push_back(std::move(t));
    }

    spawn_task_thread(spawnedId);

    if (g_hwnd && IsWindow(g_hwnd)) PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
}

void update_queued_task_tracks(int taskId, const std::vector<std::wstring>& newLangs) {
    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        for (auto& t : g_tasks) {
            if (t.id == taskId && t.state == TaskState::Queued) {
                t.selectedLangs = newLangs;
                t.langCode = newLangs.empty() ? L"" : newLangs.front();

                bool multiTrack = (t.selectedLangs.size() > 1);
                if (multiTrack) {
                    if (t.isAudio) {
                        int m4aIdx = -1;
                        for (size_t i = 0; i < t.audioFormats.size(); ++i) {
                            if (to_lower_w(t.audioFormats[i]) == L"m4a") {
                                m4aIdx = static_cast<int>(i);
                                break;
                            }
                        }
                        if (m4aIdx >= 0) t.formatIdx = m4aIdx;
                    } else {
                        int mkvIdx = -1;
                        for (size_t i = 0; i < t.videoFormats.size(); ++i) {
                            if (to_lower_w(t.videoFormats[i]) == L"mkv") {
                                mkvIdx = static_cast<int>(i);
                                break;
                            }
                        }
                        if (mkvIdx >= 0) t.formatIdx = mkvIdx;
                    }
                }

                std::wstring fmtStr;
                if (t.isAudio) {
                    if (multiTrack) fmtStr = L"m4a";
                    else fmtStr = (t.formatIdx >= 0 && t.formatIdx < static_cast<int>(t.audioFormats.size())) ? t.audioFormats[t.formatIdx] : L"mp3";
                } else if (multiTrack) {
                    fmtStr = L"mkv";
                } else {
                    fmtStr = (t.formatIdx >= 0 && t.formatIdx < static_cast<int>(t.videoFormats.size())) ? t.videoFormats[t.formatIdx] : L"mp4";
                }

                std::wstring qStr = t.isAudio
                    ? ((t.qualityIdx >= 0 && t.qualityIdx < static_cast<int>(t.audioQualities.size())) ? t.audioQualities[t.qualityIdx].label : AppText::BestShort)
                    : ((t.qualityIdx >= 0 && t.qualityIdx < static_cast<int>(t.videoQualities.size())) ? t.videoQualities[t.qualityIdx].label : AppText::BestShort);

                t.kindLabel = build_kind_label(t.isAudio, fmtStr, qStr, t.selectedLangs, t.langCode);
                break;
            }
        }
    }
    if (g_hwnd && IsWindow(g_hwnd)) PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
}

void remove_single_task(int taskId) {
    {
        std::lock_guard<std::mutex> lk(g_queueMutex);
        g_tasks.erase(std::remove_if(g_tasks.begin(), g_tasks.end(),
                                     [taskId](const QueueTask& t) { return t.id == taskId; }),
                      g_tasks.end());
    }
    update_add_button_label();
    if (g_hwnd && IsWindow(g_hwnd)) PostMessageW(g_hwnd, WM_APP_QUEUE_UPDATE, 0, 0);
}

void shutdown_downloader_workers() {
    s_appExiting = true;
    std::vector<DWORD> pids;
    {
        std::lock_guard<std::mutex> lk(g_procMutex);
        for (const auto& item : s_activeChildren) {
            if (item.first != 0) pids.push_back(item.first);
        }
    }
    for (DWORD pid : pids) {
        terminate_process_tree_by_pid(pid);
    }
}