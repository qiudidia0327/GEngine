@echo off
setlocal
rem Double-click launcher for the 2D zombie roguelike ("Dead Grid", templates\zombie_rogue).
rem Opens the game in its own standalone window (GERuntime, no editor UI) - like Godot's Play.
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
echo Launching Dead Grid - 2D zombie roguelike...
echo Controls: WASD move, auto-fire, Space dash, 1/2/3 choose upgrade, P pause, R restart, Esc quit.
if "%GE_ZOMBIE_COUNT%"=="" (
  "build_agent\bin\GERuntime.exe" --no-agent --project "%~dp0templates\zombie_rogue"
) else (
  echo Stress mode: GE_ZOMBIE_COUNT=%GE_ZOMBIE_COUNT%
  "build_agent\bin\GERuntime.exe" --no-agent --project "%~dp0templates\zombie_rogue" %*
)
set RC=%ERRORLEVEL%
if not "%RC%"=="0" (
  echo.
  echo GERuntime exited with code %RC%.
  echo Check logs\ge_*.log or logs\crash_*.log for details.
  pause
)
endlocal