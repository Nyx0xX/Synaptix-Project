@echo off
chcp 65001 >nul
title Synaptix Unified Build Engine

set "ROOT_DIR=%~dp0"
if "%ROOT_DIR:~-1%"=="\" set "ROOT_DIR=%ROOT_DIR:~0,-1%"

powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT_DIR%\Tools\Build-Solution.ps1" %*
set "EXIT_CODE=%errorlevel%"

:: Hanya tahan jendela jika dipanggil tanpa argumen (misal double-click di Explorer)
if "%~1"=="" (
    echo %cmdcmdline% | find /i "%~0" >nul
    if not errorlevel 1 (
        echo.
        pause
    )
)

exit /b %EXIT_CODE%
