<#
.SYNOPSIS
  Install/register the GEngine MCP server for AI clients (STDIO, unified).

.DESCRIPTION
  Portable one-click installer. It works from ANY current directory because all
  paths are derived from $PSScriptRoot (this file lives in <engine>\scripts\).

  - Engine root      = parent of scripts\
  - MCP server       = <engine>\tools\mcp\ge_mcp.py (stdlib only, no pip install)
  - Default project  = engine root; pass -ProjectRoot to target another project
  - python.exe       = -PythonExe, PATH python, or common install dirs
  - GEEditor.exe     = auto-detected under build*\bin / Debug / dist (or -EditorExe)

  All clients use STDIO: command = python.exe absolute path,
  args = [ge_mcp.py absolute path, "--project", <project root>].
  Existing JSON configs are merged (other servers preserved); files are written UTF-8 no BOM.

  Client targets:
    doubao/qoder/trae/workbuddy/claude-code -> <project>\.mcp.json (mcpServers)
    claude      -> %APPDATA%\Claude\claude_desktop_config.json
    cursor      -> %USERPROFILE%\.cursor\mcp.json
    windsurf    -> %USERPROFILE%\.codeium\windsurf\mcp_config.json
    vscode      -> <project>\.vscode\mcp.json ("servers" format)
    all         -> every target above
    auto (default) -> project .mcp.json + detected global clients (claude/cursor/windsurf/vscode)

.PARAMETER Client
  auto|doubao|claude|cursor|windsurf|qoder|trae|workbuddy|vscode|claude-code|all. Default auto.

.PARAMETER DryRun
  Print the merged JSON that would be written without touching disk.

.PARAMETER ListClients
  List supported clients, their config paths and detection status, then exit.

.PARAMETER ProjectRoot
  Optional game project directory to write project configs into. Defaults to engine root.

.PARAMETER EditorExe
  Explicit path to GEEditor.exe. Auto-detected when omitted.

.PARAMETER PythonExe
  Explicit path to python.exe. Auto-detected when omitted.

.PARAMETER Global
  Legacy alias: also include Claude Desktop in auto mode.

.PARAMETER Force
  Overwrite the ge-engine entry even if it already exists (other servers preserved).

.PARAMETER SmokeTest
  Spawn the server, run initialize + tools/list + engine_info, then exit.

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install_mcp.ps1 -ListClients
.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install_mcp.ps1 -Client all -DryRun
.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\install_mcp.ps1 -SmokeTest -Force
#>

[CmdletBinding()]
param(
    [string]$ProjectRoot = "",
    [string]$EditorExe = "",
    [string]$PythonExe = "",
    [ValidateSet("auto","doubao","claude","cursor","windsurf","qoder","trae","workbuddy","vscode","claude-code","all")]
    [string]$Client = "auto",
    [switch]$DryRun,
    [switch]$ListClients,
    [switch]$Global,
    [switch]$Force,
    [switch]$SmokeTest
)

$ErrorActionPreference = "Stop"

# Emit UTF-8 so GEngine-CLI / redirected pipes decode Chinese client names correctly.
try { [Console]::OutputEncoding = [System.Text.Encoding]::UTF8 } catch { }
$OutputEncoding = [System.Text.Encoding]::UTF8

# scripts\install_mcp.ps1 -> engine root (works from any current directory).
$EngineRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path

function Resolve-ProjectRoot {
    if ($ProjectRoot -and $ProjectRoot.Trim()) {
        if (-not (Test-Path -LiteralPath $ProjectRoot)) {
            Write-Host "[mcp] ERROR: -ProjectRoot not found: $ProjectRoot" -ForegroundColor Red
            exit 1
        }
        return (Resolve-Path -LiteralPath $ProjectRoot).Path
    }
    return $EngineRoot
}

function Get-PythonVersion([string]$exe) {
    try {
        $out = & $exe -c "import sys; print('%d.%d.%d' % sys.version_info[:3])" 2>$null
        if ($LASTEXITCODE -eq 0 -and $out) {
            return ($out | Select-Object -First 1).ToString().Trim()
        }
    } catch { }
    return $null
}

function Resolve-RealPython([string]$candidate) {
    # Resolve py.exe shims / symlinks to the real python.exe.
    if (-not $candidate) { return $null }
    if (-not (Test-Path -LiteralPath $candidate)) { return $null }
    $full = (Resolve-Path -LiteralPath $candidate).Path
    try {
        $real = & $full -c "import sys; print(sys.executable)" 2>$null
        if ($LASTEXITCODE -eq 0 -and $real) {
            $real = ($real | Select-Object -First 1).ToString().Trim()
            if ($real -and (Test-Path -LiteralPath $real)) { return $real }
        }
    } catch { }
    return $full
}

function Test-SandboxPython([string]$exe) {
    if (-not $exe) { return $false }
    return ($exe -match 'sandbox_runtime' -or $exe -match 'DoubaoWork')
}

function Test-PythonUsable([string]$exe) {
    $ver = Get-PythonVersion $exe
    if (-not $ver) { return $false }
    $parts = $ver.Split('.')
    if ($parts.Length -lt 2) { return $false }
    $major = [int]$parts[0]
    $minor = [int]$parts[1]
    return ($major -gt 3 -or ($major -eq 3 -and $minor -ge 8))
}

function Find-Python {
    if ($PythonExe) {
        if (-not (Test-Path -LiteralPath $PythonExe)) {
            Write-Host "[mcp] ERROR: -PythonExe not found: $PythonExe" -ForegroundColor Red
            exit 1
        }
        $real = Resolve-RealPython $PythonExe
        if ($real -and (Test-PythonUsable $real)) { return $real }
        Write-Host "[mcp] ERROR: -PythonExe is not a usable Python 3.8+ interpreter: $PythonExe" -ForegroundColor Red
        exit 1
    }

    # 1) Python on PATH (prefer real installs over sandbox/embedded runtimes).
    foreach ($cmd in @("python", "python3", "py")) {
        $found = Get-Command $cmd -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found -and $found.Source) {
            $real = Resolve-RealPython $found.Source
            if ($real -and -not (Test-SandboxPython $real) -and (Test-PythonUsable $real)) {
                return $real
            }
        }
    }

    # 2) Common official install directories (Python 3.12 explicitly included).
    $candidates = @()
    foreach ($ver in @("314", "313", "312", "311", "310", "39")) {
        $candidates += (Join-Path $env:LOCALAPPDATA "Programs\Python\Python$ver\python.exe")
        $candidates += ("C:\Python$ver\python.exe")
        if ($env:ProgramFiles) {
            $candidates += (Join-Path $env:ProgramFiles "Python$ver\python.exe")
        }
    }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path -LiteralPath $c)) {
            $real = Resolve-RealPython $c
            if ($real -and (Test-PythonUsable $real)) { return $real }
        }
    }

    # 2b) Optional bundled Python Embedded shipped with the Windows installer (<engine>\python).
    $bundled = Join-Path $EngineRoot "python\python.exe"
    if (Test-Path -LiteralPath $bundled) {
        $real = Resolve-RealPython $bundled
        if ($real -and (Test-PythonUsable $real)) { return $real }
    }

    # 3) CMake cache may remember the interpreter used for glyph generation.
    foreach ($cache in @("build_agent\CMakeCache.txt", "build\CMakeCache.txt")) {
        $cachePath = Join-Path $EngineRoot $cache
        if (Test-Path -LiteralPath $cachePath) {
            $line = Select-String -LiteralPath $cachePath -Pattern '^GE_PYTHON_EXE:FILEPATH=(.+)$' | Select-Object -First 1
            if ($line) {
                $p = $line.Matches[0].Groups[1].Value.Trim()
                if ($p -and (Test-Path -LiteralPath $p) -and -not (Test-SandboxPython $p) -and (Test-PythonUsable $p)) {
                    return (Resolve-RealPython $p)
                }
            }
        }
    }

    # 4) Last resort: any usable python on PATH, even a sandbox one.
    foreach ($cmd in @("python", "python3", "py")) {
        $found = Get-Command $cmd -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($found -and $found.Source) {
            $real = Resolve-RealPython $found.Source
            if ($real -and (Test-PythonUsable $real)) { return $real }
        }
    }
    return $null
}

function Find-Editor {
    if ($EditorExe) {
        if (Test-Path -LiteralPath $EditorExe) { return (Resolve-Path -LiteralPath $EditorExe).Path }
        Write-Host "[mcp] WARNING: -EditorExe not found: $EditorExe (auto-detecting instead)" -ForegroundColor Yellow
    }

    $patterns = @(
        "build_agent\bin\GEEditor.exe",
        "build\bin\GEEditor.exe",
        "build\Debug\GEEditor.exe",
        "build_agent\Debug\GEEditor.exe",
        "bin\GEEditor.exe",
        "dist\GEEditor.exe"
    )
    foreach ($p in $patterns) {
        $full = Join-Path $EngineRoot $p
        if (Test-Path -LiteralPath $full) { return (Resolve-Path -LiteralPath $full).Path }
    }

    $found = Get-ChildItem -LiteralPath $EngineRoot -Filter "GEEditor.exe" -Recurse -Depth 4 -ErrorAction SilentlyContinue |
        Where-Object { $_.FullName -match '\\(build[^\\]*|out|dist|builds)\\' } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($found) { return $found.FullName }
    return $null
}

function Find-Runtime([string]$EditorPath) {
    if ($EditorPath) {
        $rt = Join-Path (Split-Path $EditorPath -Parent) "GERuntime.exe"
        if (Test-Path -LiteralPath $rt) { return $rt }
    }
    foreach ($p in @("build_agent\bin\GERuntime.exe", "build\bin\GERuntime.exe", "build\Debug\GERuntime.exe", "bin\GERuntime.exe")) {
        $full = Join-Path $EngineRoot $p
        if (Test-Path -LiteralPath $full) { return (Resolve-Path -LiteralPath $full).Path }
    }
    return $null
}

$TargetRoot = Resolve-ProjectRoot

function Get-ClientTargets {
    param([string]$Root)
    $projectMcp = Join-Path $Root ".mcp.json"
    # Fall back to USERPROFILE/HOME when APPDATA is missing (e.g. restricted spawn env).
    $appData = if ($env:APPDATA) { $env:APPDATA }
               elseif ($env:USERPROFILE) { Join-Path $env:USERPROFILE "AppData\Roaming" }
               else { "" }
    $userHome = if ($env:USERPROFILE) { $env:USERPROFILE }
                elseif ($env:HOME) { $env:HOME }
                else { "" }
    $claudeDir = if ($appData) { Join-Path $appData "Claude" } else { "" }
    $cursorDir = if ($userHome) { Join-Path $userHome ".cursor" } else { "" }
    $windsurfDir = if ($userHome) { Join-Path $userHome ".codeium\windsurf" } else { "" }
    $vscodeDir = Join-Path $Root ".vscode"
    $claudeConfig = if ($claudeDir) { Join-Path $claudeDir "claude_desktop_config.json" } else { "" }
    $cursorConfig = if ($cursorDir) { Join-Path $cursorDir "mcp.json" } else { "" }
    $windsurfConfig = if ($windsurfDir) { Join-Path $windsurfDir "mcp_config.json" } else { "" }
    $vscodeConfig = Join-Path $vscodeDir "mcp.json"
    return @(
        [pscustomobject]@{ Id = "doubao";      Kind = "project"; Name = "豆包工作 (project .mcp.json)"; Path = $projectMcp; Format = "mcpServers"; DetectPath = $projectMcp }
        [pscustomobject]@{ Id = "qoder";        Kind = "project"; Name = "Qoder (project .mcp.json)";     Path = $projectMcp; Format = "mcpServers"; DetectPath = $projectMcp }
        [pscustomobject]@{ Id = "trae";         Kind = "project"; Name = "Trae (project .mcp.json)";      Path = $projectMcp; Format = "mcpServers"; DetectPath = $projectMcp }
        [pscustomobject]@{ Id = "workbuddy";    Kind = "project"; Name = "WorkBuddy (project .mcp.json)"; Path = $projectMcp; Format = "mcpServers"; DetectPath = $projectMcp }
        [pscustomobject]@{ Id = "claude-code";  Kind = "project"; Name = "Claude Code (project .mcp.json)"; Path = $projectMcp; Format = "mcpServers"; DetectPath = $projectMcp }
        [pscustomobject]@{ Id = "claude";       Kind = "global";  Name = "Claude Desktop"; Path = $claudeConfig; Format = "mcpServers"; DetectPath = $claudeDir }
        [pscustomobject]@{ Id = "cursor";       Kind = "global";  Name = "Cursor";         Path = $cursorConfig; Format = "mcpServers"; DetectPath = $cursorDir }
        [pscustomobject]@{ Id = "windsurf";     Kind = "global";  Name = "Windsurf";       Path = $windsurfConfig; Format = "mcpServers"; DetectPath = $windsurfDir }
        [pscustomobject]@{ Id = "vscode";       Kind = "project"; Name = "VS Code (.vscode/mcp.json)"; Path = $vscodeConfig; Format = "servers"; DetectPath = $vscodeDir }
    )
}

# -ListClients is a pure read-only listing: exit immediately, never run Python/editor discovery.
if ($ListClients) {
    Write-Host "[mcp] supported clients (engine root: $EngineRoot, project: $TargetRoot)"
    foreach ($t in (Get-ClientTargets $TargetRoot)) {
        $detected = if ($t.DetectPath) { Test-Path -LiteralPath $t.DetectPath } else { $false }
        $exists = if ($t.Path) { Test-Path -LiteralPath $t.Path } else { $false }
        $shownPath = if ($t.Path) { $t.Path } else { "<unavailable: env missing>" }
        Write-Host ("  {0,-12} {1,-42} detected={2,-5} config_exists={3,-5} path={4}" -f `
            $t.Id, $t.Name, $detected, $exists, $shownPath)
    }
    exit 0
}

$serverPy = Join-Path $EngineRoot "tools\mcp\ge_mcp.py"
if (-not (Test-Path -LiteralPath $serverPy)) {
    Write-Host "[mcp] ERROR: MCP server script not found: $serverPy" -ForegroundColor Red
    exit 1
}

$py = Find-Python
if (-not $py) {
    Write-Host "[mcp] ERROR: Python 3.8+ not found." -ForegroundColor Red
    Write-Host "  Install Python from https://www.python.org/downloads/ and tick 'Add python.exe to PATH'."
    Write-Host "  Expected e.g. $env:LOCALAPPDATA\Programs\Python\Python312\python.exe"
    Write-Host "  Or pass -PythonExe <full path to python.exe>."
    exit 1
}
$script:PythonPath = $py
$pyVersion = Get-PythonVersion $py

$editor = Find-Editor
$runtime = Find-Runtime $editor

Write-Host "[mcp] engine root  : $EngineRoot"
Write-Host "[mcp] project root : $TargetRoot"
Write-Host "[mcp] python       : $py (v$pyVersion)"
Write-Host "[mcp] editor       : $editor"
Write-Host "[mcp] runtime      : $runtime"
Write-Host "[mcp] server script: $serverPy"

# Unified STDIO entry: python.exe absolute path + [ge_mcp.py, --project, root].
# ge_mcp.py self-locates the engine root from its own path; env is optional.
$envMap = [ordered]@{}
if ($EditorExe -and $editor) { $envMap.GE_EDITOR_EXE = $editor }

$serverEntry = [ordered]@{
    command = $py
    args    = @($serverPy, "--project", $TargetRoot)
}
if ($envMap.Count -gt 0) {
    $serverEntry.env = $envMap
}

function Write-McpConfig {
    param([string]$Path, [string]$Format, [object]$Entry, [switch]$DryRun)
    $topKey = if ($Format -eq "servers") { "servers" } else { "mcpServers" }
    $out = [ordered]@{}
    $existing = $null
    if (Test-Path -LiteralPath $Path) {
        try { $existing = Get-Content -LiteralPath $Path -Raw -Encoding UTF8 | ConvertFrom-Json } catch { $existing = $null }
    }
    if ($existing) {
        foreach ($p in $existing.PSObject.Properties) { $out[$p.Name] = $p.Value }
    }
    $merged = [ordered]@{}
    if ($out.Contains($topKey) -and $out[$topKey]) {
        foreach ($p in $out[$topKey].PSObject.Properties) { $merged[$p.Name] = $p.Value }
    }
    $merged["ge-engine"] = $Entry
    $out[$topKey] = $merged
    $json = ($out | ConvertTo-Json -Depth 30)

    if ($DryRun) {
        Write-Host "[mcp] DRY-RUN -> $Path ($Format)" -ForegroundColor Yellow
        Write-Host $json
        return
    }
    $dir = Split-Path $Path -Parent
    if ($dir -and -not (Test-Path -LiteralPath $dir)) {
        New-Item -ItemType Directory -Force -Path $dir | Out-Null
    }
    # PS 5.1: always write UTF-8 without BOM for JSON configs.
    [System.IO.File]::WriteAllText($Path, $json + "`n", (New-Object System.Text.UTF8Encoding($false)))
    Write-Host "[mcp] wrote $Path ($Format)"
}

# ---- select targets ----
$allTargets = Get-ClientTargets $TargetRoot
$selected = @()
if ($Client -eq "all") {
    $selected = @($allTargets)
} elseif ($Client -eq "auto") {
    $sharedProjectIds = @("doubao", "qoder", "trae", "workbuddy", "claude-code")
    foreach ($t in $allTargets) {
        if ($sharedProjectIds -contains $t.Id) {
            $selected += $t
        } elseif (Test-Path -LiteralPath $t.DetectPath) {
            $selected += $t
        }
    }
    if ($Global) {
        $claude = $allTargets | Where-Object { $_.Id -eq "claude" } | Select-Object -First 1
        if ($claude -and ($selected -notcontains $claude)) { $selected += $claude }
    }
} else {
    $match = $allTargets | Where-Object { $_.Id -eq $Client } | Select-Object -First 1
    if (-not $match) {
        Write-Host "[mcp] ERROR: unknown -Client '$Client'. Run -ListClients." -ForegroundColor Red
        exit 1
    }
    $selected = @($match)
}

# Dedupe by config path (several client ids share the project .mcp.json).
$writtenPaths = @{}
foreach ($t in $selected) {
    if ($writtenPaths.ContainsKey($t.Path)) { continue }
    $writtenPaths[$t.Path] = $true
    Write-McpConfig -Path $t.Path -Format $t.Format -Entry $serverEntry -DryRun:$DryRun
}
$projectConfig = Join-Path $TargetRoot ".mcp.json"

$failed = $false
if ($SmokeTest) {
    Write-Host "[mcp] smoke test: initialize + tools/list + engine_info ..."

    $initialize = '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"install","version":"1"}}}'
    $listReq    = '{"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}}'
    $infoReq    = '{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"engine_info","arguments":{}}}'
    $inputJson  = $initialize + "`n" + $listReq + "`n" + $infoReq + "`n"

    $tmpIn  = [System.IO.Path]::GetTempFileName()
    $tmpOut = [System.IO.Path]::GetTempFileName()
    $tmpErr = [System.IO.Path]::GetTempFileName()
    [System.IO.File]::WriteAllText($tmpIn, $inputJson, (New-Object System.Text.UTF8Encoding($false)))

    # Match the generated config's environment: clear inherited GE_* overrides
    # so the smoke test really exercises script self-location.
    $geKeys = @("GE_PROJECT_ROOT", "GE_EDITOR_EXE", "GE_RUNTIME_EXE")
    $saved = @{}
    foreach ($k in $geKeys) {
        $saved[$k] = [Environment]::GetEnvironmentVariable($k, "Process")
        $val = $null
        if ($envMap.Contains($k)) { $val = $envMap[$k] }
        [Environment]::SetEnvironmentVariable($k, $val, "Process")
    }

    try {
        $proc = Start-Process -FilePath $py -ArgumentList "`"$serverPy`" --project `"$TargetRoot`"" `
            -WorkingDirectory $TargetRoot `
            -RedirectStandardInput $tmpIn -RedirectStandardOutput $tmpOut -RedirectStandardError $tmpErr `
            -NoNewWindow -PassThru -Wait
        $out = Get-Content -LiteralPath $tmpOut -Raw -Encoding UTF8
        $err = Get-Content -LiteralPath $tmpErr -Raw -Encoding UTF8

        # Parse the JSON-RPC lines instead of matching escaped JSON text.
        $responses = @()
        foreach ($line in ($out -split "`r?`n")) {
            if (-not $line -or -not $line.Trim().StartsWith("{")) { continue }
            try { $responses += ($line | ConvertFrom-Json) } catch { }
        }
        $initResp = $responses | Where-Object { $_.id -eq 1 } | Select-Object -First 1
        $listResp = $responses | Where-Object { $_.id -eq 2 } | Select-Object -First 1
        $infoResp = $responses | Where-Object { $_.id -eq 3 } | Select-Object -First 1

        $ok = ($proc.ExitCode -eq 0) -and $initResp -and $listResp -and $infoResp
        if ($ok) {
            $ok = $ok -and ($initResp.result.serverInfo.name -eq "ge-mcp")
            $ok = $ok -and ($initResp.result.serverInfo.version -eq "0.1.0")
            $ok = $ok -and (@($listResp.result.tools).Count -ge 22)
            $infoText = $infoResp.result.content[0].text
            $infoObj = $null
            try { $infoObj = $infoText | ConvertFrom-Json } catch { }
            $ok = $ok -and ($null -ne $infoObj)
            if ($ok) {
                $ok = $ok -and ($infoObj.engine_root -and (Test-Path -LiteralPath $infoObj.engine_root))
                $ok = $ok -and ($infoObj.root_source -in @("script", "GE_PROJECT_ROOT", "project_open"))
                if ($editor) {
                    $ok = $ok -and ($infoObj.engine_version -match '^\d+\.\d+')
                }
                Write-Host ("[mcp] engine_info: root={0} ({1}) editor={2} version={3}" -f `
                    $infoObj.engine_root, $infoObj.root_source, $infoObj.editor_exe, $infoObj.engine_version)
            }
        }
        if ($ok) {
            Write-Host "[mcp] smoke test OK" -ForegroundColor Green
        } else {
            $failed = $true
            Write-Host "[mcp] smoke test FAILED (exit=$($proc.ExitCode))." -ForegroundColor Red
            Write-Host "----- stdout -----"
            Write-Host $out
            Write-Host "----- stderr -----"
            Write-Host $err
        }
    } finally {
        foreach ($k in $geKeys) {
            [Environment]::SetEnvironmentVariable($k, $saved[$k], "Process")
        }
        Remove-Item -LiteralPath $tmpIn, $tmpOut, $tmpErr -ErrorAction SilentlyContinue
    }
}

Write-Host ""
if ($DryRun) {
    Write-Host "[mcp] DryRun complete; no files were written." -ForegroundColor Yellow
} else {
    Write-Host "==== installed targets ====" -ForegroundColor Cyan
    foreach ($p in $writtenPaths.Keys) { Write-Host "  $p" }
    if (Test-Path -LiteralPath $projectConfig) {
        Write-Host "==== $projectConfig ====" -ForegroundColor Cyan
        Write-Host (Get-Content -LiteralPath $projectConfig -Raw -Encoding UTF8)
    }
    Write-Host ""
    Write-Host "Next: restart the AI client and enable the 'ge-engine' MCP server."
    Write-Host "See docs\MCP使用手册.md and tools\mcp\README.md for details."
}

if ($failed) { exit 1 }
exit 0