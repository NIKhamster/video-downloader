@echo off
chcp 65001 >nul
cd /d "%~dp0"

if not exist "main.cpp" (
    echo [ERROR] main.cpp not found.
    pause
    exit /b 1
)

if not exist "app.ico" (
    echo [ERROR] app.ico not found.
    pause
    exit /b 1
)

echo Select language:
echo   1 - English (EN)
echo   2 - Russian (RU)
set /p "LANG_CHOICE=Choice [1/2]: "

set "LANG_DEF=-DAPP_LANG_EN"
set "OUT_EXE=VideoDownloader_EN.exe"

if "%LANG_CHOICE%"=="2" (
    set "LANG_DEF=-DAPP_LANG_RU"
    set "OUT_EXE=VideoDownloader_RU.exe"
)

set "RES_OBJ="
if exist "resources.rc" (
    echo Compiling resources...
    windres "resources.rc" -O coff -o "resources.o"
    if errorlevel 1 (
        echo [ERROR] Failed to compile resources.
        pause
        exit /b 1
    )
    set "RES_OBJ=resources.o"
)

echo Building %OUT_EXE%...
g++ -std=c++17 -O3 -fno-ident -fvisibility=hidden ^
    -ffunction-sections -fdata-sections ^
    %LANG_DEF% ^
    -mwindows -municode ^
    -Wl,-Bstatic -lpthread -Wl,-Bdynamic ^
    -static-libgcc -static-libstdc++ ^
    "main.cpp" %RES_OBJ% -o "%OUT_EXE%" ^
    -Wl,--gc-sections -Wl,--strip-all -Wl,--dynamicbase -Wl,--nxcompat -s ^
    -lgdiplus -lcomctl32 -lole32 -lshell32 -luuid -ldwmapi -lwininet

if exist "resources.o" del /q "resources.o" >nul 2>&1

if errorlevel 1 (
    echo [ERROR] Build failed.
    pause
    exit /b 1
)

echo Done: %OUT_EXE% built successfully.
pause