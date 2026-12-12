@echo off
chcp 65001 >nul
title Install FrameHands
echo Install FrameHands
echo ===================================
echo 1. The Steam Frame: the headset must be on, with Developer Mode and SSH enabled.
echo 2. This PC: the SteamVR driver that gives games your hands while the Frame streams here.
echo Installs the newest release, or updates it; your settings are kept.
echo   Install.bat --pc-only   only this PC     Install.bat --no-pc   only the headset
echo.
set "RC=0"
if /i "%~1"=="--pc-only" goto pc
if /i "%~1"=="--no-pc" (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0packaging\deploy.ps1"
    if errorlevel 1 set "RC=1"
    goto done
)
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0packaging\deploy.ps1" %*
if errorlevel 1 set "RC=1"
echo.
:pc
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0packaging\pc_driver.ps1"
if errorlevel 1 set "RC=1"
:done
echo.
if "%RC%"=="1" (echo Installation FAILED, see the messages above.) else (echo Done.)
pause
