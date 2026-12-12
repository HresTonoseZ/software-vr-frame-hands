@echo off
chcp 65001 >nul
title Uninstall FrameHands
echo Remove FrameHands
echo ===================================
echo Removes FrameHands from the Steam Frame and its driver from this PC, with every file they created,
echo settings included.   Uninstall.bat --pc-only   only this PC
echo.
set "RC=0"
if /i "%~1"=="--pc-only" goto pc
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0packaging\deploy.ps1" -Uninstall %*
if errorlevel 1 set "RC=1"
echo.
:pc
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0packaging\pc_driver.ps1" -Uninstall
if errorlevel 1 set "RC=1"
echo.
if "%RC%"=="1" (echo Uninstall FAILED, see the messages above.) else (echo Done.)
pause
