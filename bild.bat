@echo off
cd /d "%~dp0"

echo 1 - EN
echo 2 - RU
set /p L=Lang: 

if "%L%"=="2" (
  set D=-DAPP_LANG_RU
  set OUT=VideoDownloader_RU_x64.exe
) else (
  set D=-DAPP_LANG_EN
  set OUT=VideoDownloader_EN_x64.exe
)

set RES=
if exist resources.rc (
  windres -F pe-x86-64 resources.rc -O coff -o resources.o
  if errorlevel 1 goto err
  set RES=resources.o
)

set SRC=main.cpp ui.cpp theme.cpp downloader.cpp

g++ -m64 -std=c++17 -O3 %D% -mwindows -municode -static-libgcc %SRC% %RES% -o %OUT% -Wl,-Bstatic -l:libstdc++.a -lpthread -Wl,-Bdynamic -s -lgdiplus -lcomctl32 -lole32 -lshell32 -luuid -ldwmapi -lwininet
set BUILD_ERR=%errorlevel%

if exist resources.o del /q resources.o
if not "%BUILD_ERR%"=="0" goto err

echo.
echo OK: %OUT%
echo Checking external runtime DLLs...
objdump -p "%OUT%" | findstr /i "DLL Name:"
pause
exit /b 0

:err
echo.
echo BUILD ERROR
pause
exit /b 1