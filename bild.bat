@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion
cd /d "%~dp0"

echo 1 - EN
echo 2 - RU
set /p LANG_CHOICE=Lang: 

if "%LANG_CHOICE%"=="1" (
    set "LANG_DEF=-DAPP_LANG_EN"
    set "OUT_EXE=VideoDownloader_EN_x64.exe"
) else if "%LANG_CHOICE%"=="2" (
    set "LANG_DEF=-DAPP_LANG_RU"
    set "OUT_EXE=VideoDownloader_RU_x64.exe"
) else (
    echo Invalid choice.
    exit /b 1
)

if exist "%OUT_EXE%" del /q "%OUT_EXE%"

set "RES_OBJ="
if exist "resources.rc" (
    windres -O coff "resources.rc" -o "resources.o"
    if errorlevel 1 (
        echo windres error.
        pause
        exit /b 1
    )
    set "RES_OBJ=resources.o"
)

g++ -std=c++17 -O2 -mwindows -municode -DUNICODE -D_UNICODE %LANG_DEF% ^
    main.cpp ui.cpp tooltips.cpp theme.cpp downloader.cpp %RES_OBJ% ^
    -static -static-libgcc -static-libstdc++ ^
    -lgdiplus -lcomctl32 -lwininet -lole32 -luuid -lshell32 -ldwmapi ^
    -o "%OUT_EXE%"

if exist "resources.o" del /q "resources.o"

if errorlevel 1 (
    echo BUILD ERROR
    pause
    exit /b 1
)

echo OK: %OUT_EXE%
if exist "objdump.exe" objdump -p "%OUT_EXE%" | findstr /i "DLL Name:"
pause