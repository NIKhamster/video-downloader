# Video Downloader

Minimalist dark-themed video and audio downloader built with C++17, Win32, and GDI+ on top of `yt-dlp` and `ffmpeg`.

## Features
- Fetch video metadata, preview thumbnails, available resolutions, and audio bitrates
- Download video (`mp4`, `mkv`, `webm`) or extract audio (`mp3`, `ogg`, `wav`)
- Queue system with progress tracking, stream merging status, and automatic filename numbering
- English and Russian build variants (`EN` / `RU`)

## Build
1. Install MinGW-w64 (`g++` and `windres`) on Windows.
2. Run `bild.bat` and choose `1` for English (`VideoDownloader_EN.exe`) or `2` for Russian (`VideoDownloader_RU.exe`).
3. Place `yt-dlp.exe` and `ffmpeg.exe` in the same folder next to the built `.exe` — `yt-dlp` fetches media/metadata and `ffmpeg` merges streams or converts audio (`mp3`, `ogg`, `wav`).

## Author & License
Created by **NIKhamster** ([GitHub](https://github.com/NIKhamster)).  
Licensed under the **MIT License** — free to copy and modify provided the original author credit is preserved.