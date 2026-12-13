@echo off
chcp 65001 >nul
title Synaptix Safe Release Deployer

set "ROOT_DIR=%~dp0"
if "%ROOT_DIR:~-1%"=="\" set "ROOT_DIR=%ROOT_DIR:~0,-1%"

:: Jika ada argumen CLI (misal: deploy.bat -Apply atau deploy.bat -ClientDir ...), jalankan langsung tanpa prompt
if not "%~1"=="" goto run_cli

:: Mode Interaktif (Jika di-klik 2x dari Windows Explorer atau tanpa argumen)
:menu
cls
echo =========================================================
echo        SYNAPTIX SAFE RELEASE DEPLOYER
echo =========================================================
echo.
echo Target Client : ..\RFO_AoP_415\Client
echo Target Server : ..\RFO_AoP_415\Server\Zoneserver\RF_Bin
echo.
echo Pilih tindakan:
echo.
echo  [1] Dry Run     (Preview file yang akan disalin - Aman)
echo  [2] Live Deploy (Salin release ke game Client dan Server)
echo  [0] Keluar
echo.
echo =========================================================
set /p "choice=Masukkan pilihan (1/2/0): "

if "%choice%"=="1" (
    echo.
    powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT_DIR%\Tools\Deploy-Release.ps1"
    echo.
    pause
    goto menu
)

if "%choice%"=="2" (
    echo.
    powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT_DIR%\Tools\Deploy-Release.ps1" -Apply
    echo.
    pause
    goto menu
)

if "%choice%"=="0" exit /b 0

echo Pilihan tidak valid.
timeout /t 2 >nul
goto menu

:run_cli
powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT_DIR%\Tools\Deploy-Release.ps1" %*
exit /b %errorlevel%
