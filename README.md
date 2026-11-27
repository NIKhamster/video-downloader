# Video Downloader

Minimalist dark-themed video and audio downloader built with C++17, Win32, and GDI+ on top of `yt-dlp` and `ffmpeg`.

## Downloads
- [v1.0 (English) — `VideoDownloader_EN.exe`](https://github.com/NIKhamster/video-downloader/releases/tag/v1.0-en)
- [v1.0 (Russian) — `VideoDownloader_RU.exe`](https://github.com/NIKhamster/video-downloader/releases/tag/v1.0-ru)

## Features
- Fetch video metadata, preview thumbnails, available resolutions, and audio bitrates
- Download video (`mp4`, `mkv`, `webm`) or extract audio (`mp3`, `ogg`, `wav`)
- Queue system with progress tracking, stream merging status, and automatic filename numbering
- English and Russian build variants (`EN` / `RU`)

## Build
1. Install MinGW-w64 (`g++` and `windres`) on Windows.
2. Run `bild.bat` and choose `1` for English (`VideoDownloader_EN.exe`) or `2` for Russian (`VideoDownloader_RU.exe`).

## Author & License
Created by **NIKhamster** ([GitHub](https://github.com/NIKhamster)).  
Licensed under the **MIT License** — free to copy and modify provided the original author credit is preserved.