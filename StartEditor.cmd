@echo off
setlocal
rem Double-click launcher for the GEngine editor GUI.
rem The build_agent binary is compiled with GE_AGENT_MODE=ON (headless by default), so it must
rem be started with --no-agent to open the editor window. Runtime DLLs sit next to GEEditor.exe.
cd /d "%~dp0"
if not exist "build_agent\bin\GEEditor.exe" (
  echo GEEditor.exe not found: build_agent\bin\GEEditor.exe
  echo Build it first: powershell -NoProfile -ExecutionPolicy Bypass -File scripts\dev_build.ps1 -Config Release
  pause
  exit /b 1
)
"build_agent\bin\GEEditor.exe" --no-agent %*
set RC=%ERRORLEVEL%
if not "%RC%"=="0" (
  echo.
  echo GEEditor exited with code %RC%.
  echo Check logs\ge_*.log or logs\crash_*.log for details.
  pause
)
endlocal
