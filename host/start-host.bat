@echo off
title N14 Logic Analyzer - Host Server
cd /d "%~dp0"
echo.
echo  ============================================
echo    N14 Logic Analyzer - Host Server
echo  ============================================
echo.
echo  Starting server ... browser will open in 2 seconds.
echo  Keep this window OPEN. Close it = stop server.
echo.
node server.js
if errorlevel 1 (
  echo.
  echo  [ERROR] node not found in PATH. Trying full path ...
  "C:\Program Files\nodejs\node.exe" server.js
)
echo.
echo  Server stopped. Press any key to close.
pause
