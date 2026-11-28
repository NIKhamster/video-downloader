#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#define IDR_YTDLP_EXE  101
#define IDR_FFMPEG_EXE 102

#if defined(APP_LANG_RU)
    #define TR(en_str, ru_str) (ru_str)
#else
    #define TR(en_str, ru_str) (en_str)
#endif

enum AppMsg {
    WM_APP_META_DONE = WM_APP + 1,
    WM_APP_QUEUE_UPDATE = WM_APP + 2
};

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

extern std::mutex g_queueMutex;
extern std::vector<QueueTask> g_tasks;
extern int g_nextTaskId;
extern std::atomic<bool> g_workerRunning;
extern std::atomic<bool> g_fetchingMeta;
extern std::atomic<int> g_cancelTaskId;

extern std::mutex g_procMutex;
extern DWORD g_activeChildPid;
extern HANDLE g_activeChildProcess;
extern int g_activeChildTaskId;

extern std::wstring g_binDir;
extern std::wstring g_ytdlpPath;
extern std::wstring g_ffmpegPath;

std::wstring trim_w(const std::wstring& s);
std::wstring to_lower_w(const std::wstring& s);
std::wstring default_save_dir();
void ensure_tools_extracted();
void terminate_process_tree_by_pid(DWORD rootPid);
void remove_single_task(int taskId);
Gdiplus::Image* load_image_from_bytes(const std::vector<BYTE>& bytes, IStream** outStream);
void start_fetch_metadata(const std::wstring& url);
void run_queue_worker();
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
                           const std::vector<QualityOption>& audioQualities);