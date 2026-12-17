@echo off
title Reforged Faith Online - Local Loopback Development Launcher
cd /d "%~dp0"
rem Local loopback development launcher ONLY (binds API and Vite to 127.0.0.1).
rem For production deployments, build the workspace and run NODE_ENV=production with npm start.
set "HOST=127.0.0.1"
set "VITE_HOST=127.0.0.1"
echo.
echo   Starting Reforged Faith Online Platform (Local Loopback Dev Launcher)...
echo   - Web Platform : http://127.0.0.1:5173
echo   - Backend API  : http://127.0.0.1:4150
echo   - Note         : Local dev only. For production, build and run NODE_ENV=production + npm start.
echo.
start "" cmd /c "timeout /t 4 /nobreak >nul & start "" http://127.0.0.1:5173"
call npm run dev
pause
