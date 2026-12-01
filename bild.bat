@echo off
chcp 65001 >nul
setlocal

echo ==================================================
echo   Video Downloader Builder (x64 / MinGW)
echo ==================================================
echo   1 - English (VideoDownloader_EN_x64.exe)
echo   2 - Russian (VideoDownloader_RU_x64.exe)
echo ==================================================
set /p choice=Select language [1/2]: 

set LANG_DEF=-DAPP_LANG_EN
set OUT_EXE=VideoDownloader_EN_x64.exe
if "%choice%"=="2" (
    set LANG_DEF=-DAPP_LANG_RU
    set OUT_EXE=VideoDownloader_RU_x64.exe
)

set CXXFLAGS=-std=c++17 -O2 -mwindows -municode -DUNICODE -D_UNICODE %LANG_DEF%
set LDLIBS=-lgdiplus -lcomctl32 -lshell32 -lshlwapi -lole32 -luuid -lwininet -ldwmapi -static -static-libgcc -static-libstdc++

echo.
echo [ 10%%] Compiling resources (resources.rc)...
windres resources.rc -O coff -o resources.res
if errorlevel 1 goto :fail

echo [ 25%%] Compiling main.cpp...
g++ %CXXFLAGS% -c main.cpp -o build_main.o
if errorlevel 1 goto :fail

echo [ 45%%] Compiling ui.cpp...
g++ %CXXFLAGS% -c ui.cpp -o build_ui.o
if errorlevel 1 goto :fail

echo [ 65%%] Compiling downloader.cpp...
g++ %CXXFLAGS% -c downloader.cpp -o build_downloader.o
if errorlevel 1 goto :fail

echo [ 80%%] Compiling visual.cpp and tooltips.cpp...
g++ %CXXFLAGS% -c visual.cpp -o build_visual.o
if errorlevel 1 goto :fail
g++ %CXXFLAGS% -c tooltips.cpp -o build_tooltips.o
if errorlevel 1 goto :fail

echo [ 92%%] Linking %OUT_EXE%...
g++ -mwindows -municode ^
    build_main.o build_ui.o build_downloader.o build_visual.o build_tooltips.o resources.res ^
    -o %OUT_EXE% %LDLIBS%
if errorlevel 1 goto :fail

echo [100%%] Cleaning temporary build files...
del /q resources.res build_main.o build_ui.o build_downloader.o build_visual.o build_tooltips.o >nul 2>&1

echo.
echo ==================================================
echo   SUCCESS [100%%]: %OUT_EXE%
echo ==================================================
pause
exit /b 0

:fail
del /q resources.res build_main.o build_ui.o build_downloader.o build_visual.o build_tooltips.o >nul 2>&1
echo.
echo ==================================================
echo   BUILD FAILED! Check errors above.
echo ==================================================
pause
exit /b 1