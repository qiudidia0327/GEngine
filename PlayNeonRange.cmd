@echo off
setlocal
rem Double-click launcher for the built-in 3D FPS range game ("Neon Range").
rem Runs the standalone runtime against templates\fps_target (3D renderer + Lua controller).
cd /d "%~dp0"
if not exist "build_agent\bin\GERuntime.exe" (
  echo GERuntime.exe not found: build_agent\bin\GERuntime.exe
  echo Build it first: powershell -NoProfile -ExecutionPolicy Bypass -File scripts\dev_build.ps1 -Config Release
  pause
  exit /b 1
)
if not exist "build_agent\bin\libstdc++-6.dll" (
  if exist ".toolchain\mingw64\bin\libstdc++-6.dll" copy /y ".toolchain\mingw64\bin\libstdc++-6.dll" "build_agent\bin\" >nul
  if exist ".toolchain\mingw64\bin\libgcc_s_seh-1.dll" copy /y ".toolchain\mingw64\bin\libgcc_s_seh-1.dll" "build_agent\bin\" >nul
  if exist ".toolchain\mingw64\bin\libwinpthread-1.dll" copy /y ".toolchain\mingw64\bin\libwinpthread-1.dll" "build_agent\bin\" >nul
)
echo Launching Neon Range 3D FPS...
echo Controls: WASD move, arrow keys look, Space / Left click shoot, R reset targets, Esc quit.
"build_agent\bin\GERuntime.exe" --no-agent --project "%~dp0templates\fps_target"
set RC=%ERRORLEVEL%
if not "%RC%"=="0" (
  echo.
  echo GERuntime exited with code %RC%.
  echo Check logs\ge_*.log or logs\crash_*.log for details.
  pause
)
endlocal
