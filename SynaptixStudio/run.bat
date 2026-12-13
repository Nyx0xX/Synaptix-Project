@echo off
setlocal
title Synaptix Studio
cd /d "%~dp0"

if not exist "dist\Synaptix Studio.exe" (
    echo [INFO] Executable not found in dist\, building release binary...
    call build.bat
    if errorlevel 1 exit /b 1
)

start "" "dist\Synaptix Studio.exe"
endlocal
