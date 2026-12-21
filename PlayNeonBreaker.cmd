@echo off
setlocal
rem Double-click launcher for the built-in 3D arcade game ("Neon Breaker").
rem 3D neon arkanoid on the Vulkan renderer (falls back to OpenGL if Vulkan is unavailable).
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
echo Launching Neon Breaker 3D...
echo Controls: A / D or Left / Right move, Space launch, R restart, Esc quit.
echo Tip: if you do nothing for 1.4s the autopilot takes over (AUTO DEMO).
"build_agent\bin\GERuntime.exe" --no-agent --project "%~dp0templates\neon_breaker"
set RC=%ERRORLEVEL%
if not "%RC%"=="0" (
  echo.
  echo GERuntime exited with code %RC%.
  echo Check logs\ge_*.log or logs\crash_*.log for details.
  pause
)
endlocal