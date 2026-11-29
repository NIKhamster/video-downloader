#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#define WM_APP_META_DONE (WM_APP + 101)
#define WM_APP_QUEUE_UPDATE (WM_APP + 102)

#if defined(APP_LANG_EN)
#define TR(en_str, ru_str) (en_str)
#elif defined(APP_LANG_RU)
#define TR(en_str, ru_str) (ru_str)
#else
#define TR(en_str, ru_str) (en_str)
#endif

struct QualityOption {
    std::wstring label;
    std::wstring formatSelector;
};

struct TrackVariant {
    std::wstring code;
    std::wstring label;
};

struct MetaResult {
    bool ok = false;
    std::wstring source_url;
    std::wstring platform;
    std::wstring title;
    std::wstring uploader;
    std::wstring duration;
    std::wstring error_msg;
    std::wstring selected_lang;
    std::vector<std::wstring> selected_langs;
    std::vector<BYTE> thumb_bytes;
    std::vector<std::wstring> video_formats;
    std::vector<std::wstring> audio_formats;
    std::vector<QualityOption> video_qualities;
    std::vector<QualityOption> audio_qualities;
    std::vector<TrackVariant> track_variants;
};

enum class TaskState {
    Queued,
    Downloading,
    Done,
    Error
};

struct QueueTask {
    int id = 0;
    std::wstring url;
    std::wstring saveDir;
    bool isAudio = false;
    int formatIdx = 0;
    int qualityIdx = 0;
    std::wstring langCode;
    std::vector<std::wstring> selectedLangs;
    std::vector<TrackVariant> trackVariants;
    std::wstring title;
    std::wstring uploader;
    std::wstring duration;
    std::wstring kindLabel;
    std::wstring status;
    int percent = 0;
    TaskState state = TaskState::Queued;
    std::vector<BYTE> thumbBytes;
    std::vector<std::wstring> videoFormats;
    std::vector<std::wstring> audioFormats;
    std::vector<QualityOption> videoQualities;
    std::vector<QualityOption> audioQualities;
    RECT cardRect{};
    RECT closeRect{};
};

extern std::atomic<bool> g_fetchingMeta;
extern std::mutex g_queueMutex;
extern std::vector<QueueTask> g_tasks;

extern std::mutex g_procMutex;
extern DWORD g_activeChildPid;
extern HANDLE g_activeChildProcess;

std::wstring trim_w(const std::wstring& s);
std::wstring default_save_dir();
Gdiplus::Image* load_image_from_bytes(const std::vector<BYTE>& data, IStream** outStream);

void terminate_process_tree_by_pid(DWORD rootPid);
void start_fetch_metadata(const std::wstring& url);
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
                           const std::vector<QualityOption>& audioQuals);
void update_queued_task_tracks(int taskId, const std::vector<std::wstring>& newLangs);
void remove_single_task(int taskId);
void shutdown_downloader_workers();