@echo off
title Reforged Faith Online - Development Platform
cd /d "%~dp0"
echo.
echo   Starting Reforged Faith Online Platform...
echo   - Web Platform : http://localhost:5173
echo   - Backend API  : http://127.0.0.1:4150
echo.
start "" cmd /c "timeout /t 4 /nobreak >nul & start "" http://localhost:5173"
npm run dev
pause
