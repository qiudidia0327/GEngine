# Build the GEngine Windows installer (GEngine-Setup-<version>.exe) with Inno Setup.
#
# Repeatable / offline-friendly:
#   - Uses the cached Inno Setup at .tools\innosetup\app\ISCC.exe when present.
#   - Stages only release files under build_agent\installer\stage (never build logs,
#     .toolchain, tests, .git, projects or dev-only launchers).
#   - Strips copied GEEditor.exe / GERuntime.exe in the staging tree only; the
#     original build_agent\bin binaries are never modified.
#   - Downloads the official Chinese Simplified .isl and Python 3.12 Embedded zip
#     into .tools\ on first run, then reuses them.
#
# Usage (from any directory):
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build_installer.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build_installer.ps1 -NoStrip
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build_installer.ps1 -SkipPythonEmbedded

[CmdletBinding()]
param(
    [string]$Version = '4.1.0',
    [string]$BuildDir = 'build_agent',
    [string]$DistDir = '',
    [string]$IsccExe = '',
    [switch]$NoStrip,
    [switch]$SkipPythonEmbedded,
    [switch]$ForceDownload
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
try { [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12 } catch { }

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$PythonVersion = '3.12.10'
$InnoVersion = '6.7.4'
$InnoFile = "innosetup-$InnoVersion.exe"
$InnoUrl = "https://github.com/jrsoftware/issrc/releases/download/is-6_7_4/$InnoFile"
$IslUrl = 'https://raw.githubusercontent.com/jrsoftware/issrc/is-6_7_4/Files/Languages/Unofficial/ChineseSimplified.isl'

function Download-File([string]$Url, [string]$Dest) {
    $parent = Split-Path -Parent $Dest
    if ($parent -and -not (Test-Path -LiteralPath $parent)) {
        New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Write-Host "[installer] downloading $Url"
    Write-Host "[installer]          -> $Dest"
    Invoke-WebRequest -Uri $Url -OutFile $Dest -UseBasicParsing -TimeoutSec 180
    if (-not (Test-Path -LiteralPath $Dest) -or ((Get-Item -LiteralPath $Dest).Length -le 0)) {
        throw "Download failed or empty file: $Url"
    }
}

function Copy-Tree([string]$Src, [string]$Dst) {
    if (-not (Test-Path -LiteralPath $Src)) { throw "Missing source directory: $Src" }
    New-Item -ItemType Directory -Force -Path $Dst | Out-Null
    Get-ChildItem -LiteralPath $Src -Force | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination $Dst -Recurse -Force
    }
}

function Copy-One([string]$Src, [string]$Dst) {
    if (-not (Test-Path -LiteralPath $Src)) { throw "Missing source file: $Src" }
    $parent = Split-Path -Parent $Dst
    if ($parent -and -not (Test-Path -LiteralPath $parent)) {
        New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }
    Copy-Item -LiteralPath $Src -Destination $Dst -Force
}

function Resolve-Iscc {
    if ($IsccExe) {
        if (Test-Path -LiteralPath $IsccExe) { return (Resolve-Path -LiteralPath $IsccExe).Path }
        throw "-IsccExe not found: $IsccExe"
    }
    $candidates = @()
    $candidates += (Join-Path $RepoRoot ".tools\innosetup\app\ISCC.exe")
    if (${env:ProgramFiles(x86)}) { $candidates += (Join-Path ${env:ProgramFiles(x86)} 'Inno Setup 6\ISCC.exe') }
    if ($env:ProgramFiles) { $candidates += (Join-Path $env:ProgramFiles 'Inno Setup 6\ISCC.exe') }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path -LiteralPath $c)) { return $c }
    }
    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($cmd -and $cmd.Source) { return $cmd.Source }
    return $null
}

Write-Host "[installer] repo root : $RepoRoot"
Write-Host "[installer] version   : $Version"

# --- 1) Ensure Inno Setup compiler ---
$iscc = Resolve-Iscc
if (-not $iscc) {
    Write-Host '[installer] Inno Setup not found; downloading and installing 6.7.4 silently (per-user)...'
    $toolDir = Join-Path $RepoRoot '.tools\innosetup'
    $setup = Join-Path $toolDir $InnoFile
    if ($ForceDownload -or -not (Test-Path -LiteralPath $setup)) {
        Download-File $InnoUrl $setup
    }
    $appDir = Join-Path $toolDir 'app'
    $p = Start-Process -FilePath $setup -ArgumentList @('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER', "/DIR=$appDir") -Wait -PassThru
    if ($p.ExitCode -ne 0) { throw "Inno Setup silent install failed (exit $($p.ExitCode))" }
    $iscc = Join-Path $appDir 'ISCC.exe'
    if (-not (Test-Path -LiteralPath $iscc)) { throw "ISCC.exe still missing after install: $iscc" }
}
Write-Host "[installer] ISCC      : $iscc"

# --- 2) Ensure Chinese Simplified language file ---
$isl = Join-Path $RepoRoot 'installer\ChineseSimplified.isl'
if ($ForceDownload -and (Test-Path -LiteralPath $isl)) { Remove-Item -LiteralPath $isl -Force }
if (-not (Test-Path -LiteralPath $isl)) { Download-File $IslUrl $isl }
if (-not (Test-Path -LiteralPath $isl)) {
    throw "Missing $isl. Download it from https://github.com/jrsoftware/issrc/tree/is-6_7_4/Files/Languages/Unofficial"
}

# --- 3) Validate build inputs ---
$binSrc = Join-Path $RepoRoot "$BuildDir\bin"
foreach ($required in @('GEEditor.exe', 'GERuntime.exe', 'GEngine-CLI.exe', 'libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    $full = Join-Path $binSrc $required
    if (-not (Test-Path -LiteralPath $full)) {
        throw "Missing build output: $full. Build GEEditor/GERuntime first (cmake --build $BuildDir ...)."
    }
}

# --- 4) Stage release files ---
$stage = Join-Path $RepoRoot "$BuildDir\installer\stage"
if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Force -Path $stage | Out-Null

# Core binaries + MinGW runtime DLLs (copied first; stripped ONLY in staging).
foreach ($name in @('GEEditor.exe', 'GERuntime.exe', 'GEngine-CLI.exe', 'libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
    Copy-One (Join-Path $binSrc $name) (Join-Path $stage "bin\$name")
}
# `gengine` global command wrapper installed together with GEngine-CLI.exe when the optional
# CLI component is selected. Uses %~dp0 so it keeps working regardless of install directory.
$gengineCmd = @(
    '@echo off',
    'setlocal',
    '"%~dp0GEngine-CLI.exe" %*'
) -join "`r`n"
Set-Content -LiteralPath (Join-Path $stage 'bin\gengine.cmd') -Value $gengineCmd -Encoding ASCII

if (-not $NoStrip) {
    $strip = Join-Path $RepoRoot '.toolchain\mingw64\bin\strip.exe'
    if (-not (Test-Path -LiteralPath $strip)) {
        $cmd = Get-Command strip.exe -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($cmd -and $cmd.Source) { $strip = $cmd.Source } else { $strip = $null }
    }
    if ($strip) {
        Write-Host "[installer] stripping staged binaries with $strip"
        & $strip --strip-all (Join-Path $stage 'bin\GEEditor.exe') (Join-Path $stage 'bin\GERuntime.exe') (Join-Path $stage 'bin\GEngine-CLI.exe')
        if ($LASTEXITCODE -ne 0) { throw "strip.exe failed (exit $LASTEXITCODE)" }
    } else {
        Write-Host '[installer] WARNING: strip.exe not found; binaries stay unstripped (installer will be much larger).'
    }
}

# Required runtime data: assets (i18n, shaders, branding, built-in scenes) and root docs.
Copy-Tree (Join-Path $RepoRoot 'assets') (Join-Path $stage 'assets')
Copy-Tree (Join-Path $RepoRoot 'templates') (Join-Path $stage 'templates')
Copy-Tree (Join-Path $RepoRoot 'tools\mcp') (Join-Path $stage 'tools\mcp')

# Docs: top-level .md/.json only; docs\showcase (24 screenshots, ~9 MB) is intentionally skipped.
$docsDst = Join-Path $stage 'docs'
New-Item -ItemType Directory -Force -Path $docsDst | Out-Null
Get-ChildItem -LiteralPath (Join-Path $RepoRoot 'docs') -File -Force | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination $docsDst -Force
}

# Installer / MCP scripts installed into <app>\scripts.
foreach ($s in @('install_mcp.ps1', 'start_mcp_http.ps1', 'notify_env_change.ps1')) {
    Copy-One (Join-Path $RepoRoot "scripts\$s") (Join-Path $stage "scripts\$s")
}

# Root files: one-click MCP bats, README, CHANGELOG, engine-root marker (CMakeLists.txt), license/notices.
foreach ($f in @('安装MCP.bat', '启动MCP服务.bat', '停止MCP服务.bat', '查看MCP状态.bat', 'README.md', 'CHANGELOG.md', 'CMakeLists.txt')) {
    Copy-One (Join-Path $RepoRoot $f) (Join-Path $stage $f)
}
Copy-One (Join-Path $RepoRoot 'installer\LICENSE.txt') (Join-Path $stage 'LICENSE.txt')
Copy-One (Join-Path $RepoRoot 'third_party\README.md') (Join-Path $stage 'THIRD_PARTY_NOTICES.md')

# Optional bundled Python 3.12 Embedded (used only when the system has no Python).
if (-not $SkipPythonEmbedded) {
    $zipName = "python-$PythonVersion-embed-amd64.zip"
    $zip = Join-Path $RepoRoot ".tools\python-embed\$zipName"
    $zipUrl = "https://www.python.org/ftp/python/$PythonVersion/$zipName"
    if ($ForceDownload -and (Test-Path -LiteralPath $zip)) { Remove-Item -LiteralPath $zip -Force }
    if (-not (Test-Path -LiteralPath $zip)) { Download-File $zipUrl $zip }
    $pyDst = Join-Path $stage 'python'
    New-Item -ItemType Directory -Force -Path $pyDst | Out-Null
    Write-Host "[installer] extracting $zipName"
    Expand-Archive -LiteralPath $zip -DestinationPath $pyDst -Force
    if (-not (Test-Path -LiteralPath (Join-Path $pyDst 'python.exe'))) { throw 'Python Embedded extraction failed: python.exe missing' }
} else {
    Write-Host '[installer] skipping bundled Python (inno component "python" will have no payload)'
}

# --- 5) Write stage manifest + report size ---
$stageFiles = Get-ChildItem -LiteralPath $stage -Recurse -File -Force
$stageBytes = ($stageFiles | Measure-Object -Property Length -Sum).Sum
$manifestPath = Join-Path $RepoRoot "$BuildDir\installer\stage-manifest.txt"
$lines = $stageFiles | Sort-Object FullName | ForEach-Object {
    '{0,12}  {1}' -f $_.Length, $_.FullName.Substring($stage.Length + 1)
}
Set-Content -LiteralPath $manifestPath -Value $lines -Encoding UTF8
Write-Host ("[installer] staged {0} files, {1:N2} MB -> {2}" -f $stageFiles.Count, ($stageBytes / 1MB), $stage)
Write-Host "[installer] manifest  : $manifestPath"

# --- 6) Compile installer ---
if (-not $DistDir) { $DistDir = Join-Path $RepoRoot 'dist' }
elseif (-not [IO.Path]::IsPathRooted($DistDir)) { $DistDir = Join-Path $RepoRoot $DistDir }
New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

$issPath = Join-Path $RepoRoot 'installer\GEngine.iss'
Write-Host "[installer] compiling $issPath"
& $iscc "/DMyVersion=$Version" "/DStageDir=$stage" "/DOutputDir=$DistDir" $issPath
if ($LASTEXITCODE -ne 0) { throw "ISCC compilation failed (exit $LASTEXITCODE)" }

$output = Join-Path $DistDir "GEngine-Setup-$Version.exe"
if (-not (Test-Path -LiteralPath $output)) { throw "Expected installer not found: $output" }

$info = Get-Item -LiteralPath $output
$hash = (Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash
Write-Host ''
Write-Host '[installer] DONE'
Write-Host ("  output : {0}" -f $info.FullName)
Write-Host ("  size   : {0:N2} MB ({1} bytes)" -f ($info.Length / 1MB), $info.Length)
Write-Host ("  sha256 : {0}" -f $hash)
Write-Host ("  stage  : {0}" -f $stage)

# Machine-readable summary for CI / verification scripts.
$summary = [ordered]@{
    version      = $Version
    installer    = $info.FullName
    size_bytes   = $info.Length
    sha256       = $hash
    stage_dir    = $stage
    stage_files  = $stageFiles.Count
    stage_bytes  = $stageBytes
    bundled_py   = (-not $SkipPythonEmbedded)
    stripped     = (-not $NoStrip)
}
$summary | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $RepoRoot "$BuildDir\installer\build-summary.json") -Encoding UTF8