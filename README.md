# Video Downloader

<img src="assets/icon.png" alt="App Icon" width="64" align="left" />

Minimalist dark-themed video and audio downloader built with C++17, Win32, and GDI+ on top of `yt-dlp` and `ffmpeg`.

<br clear="left" />

![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?style=flat-square)
![Platform](https://img.shields.io/badge/Platform-Windows%20x64-181A1F?style=flat-square)
![License](https://img.shields.io/badge/License-MIT-76B900?style=flat-square)
![Release](https://img.shields.io/badge/Release-v1.2-76B900?style=flat-square)

## Preview
![Main Window](assets/screenshot.png)

## Features
- Fetch video metadata, preview thumbnails, available resolutions, and audio bitrates
- Download video (`mp4`, `mkv`, `webm`) or extract audio (`mp3`, `ogg`, `wav`)
- Multi-track audio selection with automatic `mkv` container muxing and `ISO 639-2` track language/title metadata
- Queue system with progress tracking, double-click download details, and automatic filename numbering
- English and Russian `x64` builds (`VideoDownloader_EN_x64.exe` / `VideoDownloader_RU_x64.exe`)

## Build
1. Install 64-bit MinGW-w64 (`g++` and `windres`) on Windows.
2. Download official [`yt-dlp.exe`](https://github.com/yt-dlp/yt-dlp/releases/latest) and [`ffmpeg.exe`](https://www.gyan.dev/ffmpeg/builds/) and put both in the project folder next to `resources.rc` before building - `windres` embeds both binaries into the executable (`RCDATA`), and at runtime the app extracts them automatically so the built `.exe` can run standalone in its own folder.
3. Run `bild.bat` and choose `1` for English (`VideoDownloader_EN_x64.exe`) or `2` for Russian (`VideoDownloader_RU_x64.exe`).

## Author & License
Created by **NIKhamster** ([GitHub](https://github.com/NIKhamster)).  
Licensed under the **MIT License** - free to copy and modify provided the original author credit is preserved.