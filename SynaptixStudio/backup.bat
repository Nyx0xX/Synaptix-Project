@echo off
setlocal
echo ===================================================
echo Creating Synaptix Studio Backup...
echo ===================================================

cd /d "%~dp0"
set "BACKUP_FILE=..\Synaptix_Studio_Backup.zip"

echo Compressing active Rust workspace to %BACKUP_FILE%...
echo (Excluding target and dist)

powershell -NoProfile -Command ^
    "Compress-Archive -Path 'crates', 'docs', 'Cargo.toml', 'Cargo.lock', 'build.bat', 'run.bat', 'backup.bat' -DestinationPath '%BACKUP_FILE%' -Force"

if %ERRORLEVEL% equ 0 (
    echo ===================================================
    echo Backup SUCCESS!
    echo Saved to: %BACKUP_FILE%
    echo ===================================================
) else (
    echo ===================================================
    echo Backup FAILED! Please make sure PowerShell is available.
    echo ===================================================
)

pause
