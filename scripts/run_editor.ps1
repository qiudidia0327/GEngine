# Launches the GEEditor GUI for manual viewing (human use only; AI agents must not run GUI).
#
# Why a launcher: the build_agent binary is compiled with GE_AGENT_MODE=ON (headless by
# default) and needs the portable MinGW DLL directory on PATH. This script fixes both in the
# current process only (no system/user PATH changes):
#   - prepends .toolchain\mingw64\bin to PATH
#   - passes --no-agent so the full editor window opens
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run_editor.ps1
#   ... -BuildDir build            (use a Release build made by scripts\dev_build.ps1)
#   ... -Project some\projectDir -Scene assets\scenes\main.gescene
param(
    [string]$BuildDir = 'build_agent',
    [string]$Project = '',
    [string]$Scene = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Split-Path -Parent $PSScriptRoot
$tc = Initialize-GeToolchain -RepoRoot $repoRoot

$exe = Join-Path $repoRoot (Join-Path $BuildDir 'bin\GEEditor.exe')
if (-not (Test-Path $exe)) {
    Write-Host "GEEditor.exe not found: $exe"
    Write-Host 'Build it first, e.g.: powershell -NoProfile -ExecutionPolicy Bypass -File scripts\dev_build.ps1 -Config Release'
    exit 1
}

$editorArgs = @('--no-agent')
if ($Project) { $editorArgs += @('--project', $Project) }
if ($Scene) { $editorArgs += @('--scene', $Scene) }

Write-Host "Launching $exe $($editorArgs -join ' ')"
Push-Location $repoRoot
try {
    & $exe @editorArgs
} finally {
    Pop-Location
}
