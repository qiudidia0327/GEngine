param(
    [switch]$UpdateBaseline,
    [int]$W = 1440,
    [int]$H = 960
)

# Hidden-window golden screenshot smoke test for the editor UI.
# Captures the editor with --offscreen-ui (no visible window is ever created), downscales the
# frames and compares them against the baselines in tests/golden/ui. Run with -UpdateBaseline
# after intentional UI changes.

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing

$repo = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrEmpty($repo)) { $repo = 'D:\engine-poject' }
$exe = Join-Path $repo 'build_agent\bin\GEEditor.exe'
$proj = Join-Path $repo 'projects\MyGame'
$goldenDir = Join-Path $repo 'tests\golden\ui'
$tmpRoot = Join-Path $repo 'build_agent\_ui_smoke'
New-Item -ItemType Directory -Force -Path $goldenDir | Out-Null
New-Item -ItemType Directory -Force -Path $tmpRoot | Out-Null

if (-not (Test-Path $exe)) {
    Write-Host "GEEditor.exe not found: $exe" -ForegroundColor Red
    exit 2
}

# name, workspace, useProject, extra env
$cases = @(
    @{ name = 'welcome';  ws = '';  proj = $false; env = @{ GE_REDUCED_MOTION = '1' } },
    @{ name = 'editor_main'; ws = '0'; proj = $true; env = @{} },
    @{ name = 'editor_2d';   ws = '1'; proj = $true; env = @{} },
    @{ name = 'blueprint';   ws = '3'; proj = $true; env = @{} },
    @{ name = 'settings';    ws = '0'; proj = $true; env = @{ GE_SHOW_SETTINGS = '1' } },
    @{ name = 'light_theme'; ws = '0'; proj = $true; env = @{ GE_LIGHT_THEME = '1' } }
)

function Reset-Env {
    $env:GE_EDITOR_WORKSPACE = $null
    $env:GE_SHOW_SETTINGS = $null
    $env:GE_SHOW_RECOVERY = $null
    $env:GE_LIGHT_THEME = $null
    $env:GE_UI_SCALE = $null
    $env:GE_REDUCED_MOTION = $null
}

function Capture-Case($c) {
    $dir = Join-Path $tmpRoot $c.name
    if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    Reset-Env
    $env:GE_EDITOR_WORKSPACE = $c.ws
    foreach ($k in $c.env.Keys) { Set-Item -Path "env:$k" -Value $c.env[$k] }
    $args = @('--offscreen-ui', "${W}x${H}", '--no-agent')
    if ($c.proj) { $args += @('--project', $proj) }
    $args += @('--frames', '12', '--capture-start', '9', '--capture-dir', $dir)
    $p = Start-Process -FilePath $exe -ArgumentList $args -WindowStyle Hidden -PassThru -Wait
    if ($p.ExitCode -ne 0) { throw "case $($c.name) exited with $($p.ExitCode)" }
    $frames = Get-ChildItem $dir -Filter 'frame_*.png' | Sort-Object Name
    if (-not $frames -or $frames.Count -eq 0) { throw "case $($c.name) produced no frames" }
    return $frames[$frames.Count - 1].FullName
}

function Load-Scaled([string]$path, [int]$tw, [int]$th) {
    $src = [System.Drawing.Image]::FromFile($path)
    try {
        $bmp = New-Object System.Drawing.Bitmap($tw, $th, [System.Drawing.Imaging.PixelFormat]::Format24bppRgb)
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
        $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
        $g.DrawImage($src, 0, 0, $tw, $th)
        $g.Dispose()
        return $bmp
    } finally {
        $src.Dispose()
    }
}

function Compare-Images([string]$aPath, [string]$bPath) {
    $tw = 320; $th = 214
    $a = Load-Scaled $aPath $tw $th
    $b = Load-Scaled $bPath $tw $th
    try {
        $diffPixels = 0
        $sumAbs = 0.0
        $total = $tw * $th
        for ($y = 0; $y -lt $th; $y++) {
            for ($x = 0; $x -lt $tw; $x++) {
                $ca = $a.GetPixel($x, $y)
                $cb = $b.GetPixel($x, $y)
                $d = ([Math]::Abs($ca.R - $cb.R) + [Math]::Abs($ca.G - $cb.G) + [Math]::Abs($ca.B - $cb.B)) / 3.0
                $sumAbs += $d
                if ($d -gt 14.0) { $diffPixels++ }
            }
        }
        return @{ changed = ($diffPixels / [double]$total); meanAbs = ($sumAbs / [double]$total) }
    } finally {
        $a.Dispose(); $b.Dispose()
    }
}

$failed = 0
$rows = @()
foreach ($c in $cases) {
    $shot = Capture-Case $c
    $baseline = Join-Path $goldenDir ($c.name + '.png')
    if ($UpdateBaseline -or -not (Test-Path $baseline)) {
        Copy-Item -Force $shot $baseline
        $rows += [pscustomobject]@{ Case = $c.name; Result = 'BASELINE'; Changed = '-'; MeanAbs = '-' }
        continue
    }
    $m = Compare-Images $shot $baseline
    $ok = ($m.changed -le 0.06 -and $m.meanAbs -le 6.0)
    if (-not $ok) { $failed++ }
    $rows += [pscustomobject]@{
        Case = $c.name
        Result = $(if ($ok) { 'PASS' } else { 'FAIL' })
        Changed = ('{0:P2}' -f $m.changed)
        MeanAbs = ('{0:F2}' -f $m.meanAbs)
    }
}
Reset-Env
$rows | Format-Table -AutoSize
if ($failed -gt 0) {
    Write-Host "UI smoke test FAILED ($failed case(s))" -ForegroundColor Red
    exit 1
}
Write-Host "UI smoke test PASSED" -ForegroundColor Green
exit 0