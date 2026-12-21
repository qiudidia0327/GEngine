# Serialized hidden-window editor capture (no visible window, no desktop focus stealing).
# Uses --offscreen-ui and a global named mutex so parallel agents never share capture dirs.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_shot.ps1 -OutDir build_agent\_shots\anim -Workspace 7
#   ... -Runtime:$false -Project D:\engine-poject\projects\MyGame -Frames 14 -Start 10 -Width 1440 -Height 960
#   ... -EnvVars 'GE_LIGHT_THEME=1;GE_UI_SCALE=1.5'
#   ... -Runtime   (uses --offscreen runtime capture instead of --offscreen-ui)
# Prints SHOT=<path to last frame>.
param(
    [Parameter(Mandatory = $true)][string]$OutDir,
    [int]$Workspace = -1,
    [string]$Project = 'D:\engine-poject\projects\MyGame',
    [int]$Frames = 12,
    [int]$Start = 9,
    [int]$Width = 1440,
    [int]$Height = 960,
    [string]$EnvVars = '',
    [string]$ExtraArgs = '',
    [switch]$Runtime,
    [string]$Exe = 'D:\engine-poject\build_agent\bin\GEEditor.exe'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrEmpty($repo)) { $repo = 'D:\engine-poject' }
$mutex = New-Object System.Threading.Mutex($false, 'Global\GEngineAgentShot')
$got = $false
try {
    try { $got = $mutex.WaitOne([TimeSpan]::FromMinutes(10)) }
    catch [System.Threading.AbandonedMutexException] { $got = $true }
    if (-not $got) { Write-Output 'SHOT-LOCK-TIMEOUT'; exit 97 }
    if (-not (Test-Path -LiteralPath $Exe)) { Write-Output "MISSING_EXE: $Exe"; exit 2 }
    if (-not [IO.Path]::IsPathRooted($OutDir)) { $OutDir = Join-Path $repo $OutDir }
    if (Test-Path -LiteralPath $OutDir) { Remove-Item -LiteralPath $OutDir -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
    $env:Path = (Join-Path $repo '.toolchain\mingw64\bin') + ';' + $env:Path
    # reset capture-related env vars
    foreach ($k in 'GE_EDITOR_WORKSPACE','GE_SHOW_SETTINGS','GE_SHOW_RECOVERY','GE_LIGHT_THEME','GE_UI_SCALE','GE_REDUCED_MOTION','GE_EDITOR_OPEN_TILEMAP','GE_EDITOR_OPEN_ANIM','GE_EDITOR_OPEN_SFX') { Remove-Item ("env:$k") -ErrorAction SilentlyContinue }
    if ($Workspace -ge 0) { $env:GE_EDITOR_WORKSPACE = [string]$Workspace }
    if ($EnvVars) {
        foreach ($kv in ($EnvVars -split ';')) {
            if ($kv -match '^\s*([^=]+)=(.*)$') { Set-Item -Path ("env:" + $Matches[1].Trim()) -Value $Matches[2].Trim() }
        }
    }
    $mode = '--offscreen-ui'
    if ($Runtime) { $mode = '--offscreen' }
    $args = @($mode, ("{0}x{1}" -f $Width, $Height), '--no-agent')
    if ($Project) { $args += @('--project', $Project) }
    $args += @('--frames', [string]$Frames, '--capture-start', [string]$Start, '--capture-dir', $OutDir)
    if ($ExtraArgs) { $args += ($ExtraArgs -split '\s+' | Where-Object { $_ }) }
    $log = Join-Path $OutDir 'run.log'
    $p = Start-Process -FilePath $Exe -ArgumentList $args -WindowStyle Hidden -PassThru -Wait -RedirectStandardOutput $log -RedirectStandardError (Join-Path $OutDir 'run.err.log')
    Write-Output ("EXIT={0}" -f $p.ExitCode)
    $frames = @(Get-ChildItem -LiteralPath $OutDir -Filter 'frame_*.png' -ErrorAction SilentlyContinue | Sort-Object Name)
    if ($frames.Count -eq 0) { Write-Output 'NO_FRAMES'; Get-Content (Join-Path $OutDir 'run.log') -Tail 20 -ErrorAction SilentlyContinue; exit 1 }
    Write-Output ("FRAMES={0}" -f $frames.Count)
    Write-Output ("SHOT={0}" -f $frames[$frames.Count - 1].FullName)
} finally {
    if ($got) { try { $mutex.ReleaseMutex() } catch { } }
    $mutex.Dispose()
}