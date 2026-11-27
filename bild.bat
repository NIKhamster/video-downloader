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

if exist resources.rc (
  windres -F pe-x86-64 resources.rc -O coff -o resources.o
  if errorlevel 1 goto err
  set RES=resources.o
) else (
  set RES=
)

g++ -m64 -std=c++17 -O3 %D% -mwindows -municode -static -static-libgcc -static-libstdc++ main.cpp %RES% -o %OUT% -Wl,-Bstatic -Wl,--whole-archive -lpthread -Wl,--no-whole-archive -Wl,-Bdynamic -s -lgdiplus -lcomctl32 -lole32 -lshell32 -luuid -ldwmapi -lwininet
set BUILD_ERR=%errorlevel%

if exist resources.o del /q resources.o
if not "%BUILD_ERR%"=="0" goto err

echo OK: %OUT%
pause
exit /b 0

:err
echo BUILD ERROR
pause
exit /b 1