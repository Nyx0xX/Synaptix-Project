@echo off
setlocal
echo ===================================================
echo Building Synaptix Studio (Native Rust Release)...
echo ===================================================

cd /d "%~dp0"

cargo build --release --package synaptix-studio
if errorlevel 1 goto failed

if not exist dist mkdir dist
copy /Y "target\release\synaptix-studio.exe" "dist\Synaptix Studio.exe" >nul
if errorlevel 1 goto failed

for %%V in (4.15 4.55) do (
    if not exist "dist\Synaptix Studio\%%V\Parser\input" mkdir "dist\Synaptix Studio\%%V\Parser\input"
    if not exist "dist\Synaptix Studio\%%V\Parser\output\Client\DataTable" mkdir "dist\Synaptix Studio\%%V\Parser\output\Client\DataTable"
    if not exist "dist\Synaptix Studio\%%V\Parser\output\Server\Script" mkdir "dist\Synaptix Studio\%%V\Parser\output\Server\Script"
    if not exist "dist\Synaptix Studio\%%V\Parser\output\Server\Map" mkdir "dist\Synaptix Studio\%%V\Parser\output\Server\Map"
    if not exist "dist\Synaptix Studio\%%V\Sprite\input" mkdir "dist\Synaptix Studio\%%V\Sprite\input"
    if not exist "dist\Synaptix Studio\%%V\Sprite\output" mkdir "dist\Synaptix Studio\%%V\Sprite\output"
)

(
echo Synaptix Studio - Portable Release
echo ===================================
echo.
echo Layout:
echo   Synaptix Studio.exe
echo   Synaptix Studio\
echo     4.15\
echo       Parser\input\ ^& Parser\output\{Client\DataTable, Server\Script, Server\Map}
echo       Sprite\input\ ^& Sprite\output\
echo     4.55\
echo       Parser\input\ ^& Parser\output\{Client\DataTable, Server\Script, Server\Map}
echo       Sprite\input\ ^& Sprite\output\
echo.
echo Notes:
echo   - Switch between AoP 4.15 and RF 4.55 globally from the top titlebar pill.
echo   - Open any external GameData / DataTable / Script folder via File ^> Open Folder.
echo   - Preferences are stored in %%APPDATA%%\SynaptixStudio\settings.json.
) > "dist\README.txt"

for %%I in ("dist\Synaptix Studio.exe") do set SIZE_BYTES=%%~zI
set /a SIZE_MB=%SIZE_BYTES% / 1048576

echo ===================================================
echo Build SUCCESS!
echo Output: dist\Synaptix Studio.exe (%SIZE_BYTES% bytes / ~%SIZE_MB% MB)
echo Data  : dist\Synaptix Studio\{4.15, 4.55}\
echo ===================================================
goto end

:failed
echo ===================================================
echo Build FAILED! Please check the errors above.
echo ===================================================
exit /b 1

:end
endlocal
