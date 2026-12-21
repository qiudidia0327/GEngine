<#
.SYNOPSIS
  Start / stop the GEngine MCP Streamable-HTTP server for Doubao Work (豆包工作) custom connector.

.DESCRIPTION
  Starts `<engine>\tools\mcp\ge_mcp.py --http <port>` in the background (pythonw, no console window).
  The server listens on http://127.0.0.1:<port>/mcp (local machine only) and is self-locating:
  engine root = parent of scripts\, editor = auto-detected under build*\bin / dist / ...

.PARAMETER Port
  HTTP port, default 8765 (env GE_MCP_HTTP_PORT also works when calling ge_mcp.py directly).

.PARAMETER Restart
  Stop an existing server on the port, then start a fresh one.

.PARAMETER Stop
  Stop the server listening on the port and exit.

.PARAMETER Status
  Print /health and logs\mcp_status\*.json snapshots, then exit (no start/stop).

.EXAMPLE
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\start_mcp_http.ps1
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\start_mcp_http.ps1 -Stop
  powershell -NoProfile -ExecutionPolicy Bypass -File scripts\start_mcp_http.ps1 -Status
#>
param(
    [int]$Port = 8765,
    [switch]$Restart,
    [switch]$Stop,
    [switch]$Status
)

$ErrorActionPreference = 'Stop'
$Root = Split-Path -Parent $PSScriptRoot
$Server = Join-Path $Root 'tools\mcp\ge_mcp.py'

function Get-PortOwner([int]$p) {
    try {
        $c = Get-NetTCPConnection -LocalPort $p -State Listen -ErrorAction Stop | Select-Object -First 1
        if ($c) { return [int]$c.OwningProcess }
    } catch { }
    return $null
}

function Test-Health([int]$p) {
    try {
        $r = Invoke-WebRequest -Uri "http://127.0.0.1:$p/health" -UseBasicParsing -TimeoutSec 1
        return ($r.StatusCode -eq 200)
    } catch {
        return $false
    }
}

if ($Status) {
    $healthy = Test-Health $Port
    Write-Host "[status] http://127.0.0.1:$Port/health healthy=$healthy"
    if ($healthy) {
        try {
            $h = Invoke-RestMethod -Uri "http://127.0.0.1:$Port/health" -TimeoutSec 2
            Write-Host ("  server={0} v{1} pid={2} client={3} calls={4}" -f `
                $h.server, $h.version, $h.pid, $h.client, $h.call_count)
        } catch { }
    }
    $statusDir = Join-Path $Root 'logs\mcp_status'
    if (Test-Path -LiteralPath $statusDir) {
        $now = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
        $found = $false
        Get-ChildItem -LiteralPath $statusDir -Filter *.json -ErrorAction SilentlyContinue | ForEach-Object {
            $found = $true
            try {
                $s = Get-Content -LiteralPath $_.FullName -Raw -Encoding UTF8 | ConvertFrom-Json
                $age = $now - [int64]$s.last_heartbeat
                $state = if ($age -le 30) { 'ALIVE' } else { 'STALE' }
                $lastTool = if ($s.last_call) { $s.last_call.tool } else { '-' }
                Write-Host ("  [{0}] pid={1} transport={2} port={3} client={4} hb={5}s ago calls={6} last={7}" -f `
                    $state, $s.pid, $s.transport, $s.port, $s.client, $age, $s.call_count, $lastTool)
            } catch { }
        }
        if (-not $found) { Write-Host "  no status files under $statusDir" }
    } else {
        Write-Host "  no status directory: $statusDir"
    }
    exit 0
}

if ($Stop -or $Restart) {
    $ownerPid = Get-PortOwner $Port
    if ($ownerPid) {
        try { Stop-Process -Id $ownerPid -Force -ErrorAction Stop; Start-Sleep -Milliseconds 400 } catch { }
        # Force-kill bypasses the server's finally cleanup; remove its status file ourselves.
        $staleStatus = Join-Path $Root "logs\mcp_status\$ownerPid.json"
        if (Test-Path -LiteralPath $staleStatus) {
            Remove-Item -LiteralPath $staleStatus -Force -ErrorAction SilentlyContinue
        }
    }
    if ($Stop) {
        Write-Host "[OK] GEngine MCP HTTP server stopped (port $Port)."
        exit 0
    }
}

if (Test-Health $Port) {
    Write-Host "[OK] GEngine MCP HTTP server is already running."
    Write-Host "     URL: http://127.0.0.1:$Port/mcp"
    exit 0
}

if (-not (Test-Path -LiteralPath $Server)) {
    Write-Host "[ERROR] tools\mcp\ge_mcp.py was not found under: $Root"
    exit 1
}

$candidates = @()
if ($env:GE_PYTHON) { $candidates += $env:GE_PYTHON }
if ($env:LOCALAPPDATA) {
    foreach ($v in @('Python312', 'Python313', 'Python311', 'Python310', 'Python39')) {
        $candidates += (Join-Path $env:LOCALAPPDATA "Programs\Python\$v\python.exe")
    }
}
$cmd = Get-Command python -ErrorAction SilentlyContinue
if ($cmd) { $candidates += $cmd.Source }
$cmdPy = Get-Command py -ErrorAction SilentlyContinue
if ($cmdPy) { $candidates += $cmdPy.Source }
# Optional bundled Python Embedded shipped with the Windows installer (<app>\python).
$candidates += (Join-Path $Root 'python\python.exe')
$candidates += (Join-Path $Root 'python\pythonw.exe')

$py = $candidates | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
if (-not $py) {
    Write-Host "[ERROR] Python 3.8+ was not found."
    Write-Host "        Install Python from https://www.python.org/downloads/ (tick 'Add python.exe to PATH')."
    exit 1
}

$pyw = Join-Path (Split-Path -Parent $py) 'pythonw.exe'
if (-not (Test-Path -LiteralPath $pyw)) { $pyw = $py }

$argList = @("`"$Server`"", '--project', "`"$Root`"", '--http', "$Port")
try {
    Start-Process -FilePath $pyw -ArgumentList $argList -WindowStyle Hidden -WorkingDirectory $Root | Out-Null
} catch {
    Write-Host "[ERROR] failed to launch ${pyw}: $($_.Exception.Message)"
    exit 1
}

$ok = $false
for ($i = 0; $i -lt 30; $i++) {
    Start-Sleep -Milliseconds 200
    if (Test-Health $Port) { $ok = $true; break }
}

if ($ok) {
    Write-Host "[OK] GEngine MCP HTTP server is running."
    Write-Host "     URL: http://127.0.0.1:$Port/mcp"
    Write-Host "     Log: $Root\build_agent\mcp_http.log"
    Write-Host "     Python: $py"
    exit 0
}

$ownerPid = Get-PortOwner $Port
if ($ownerPid) {
    Write-Host "[ERROR] port $Port is occupied by another process (PID $ownerPid)."
    Write-Host "        Run: 启动MCP服务.bat -Port 8766   or stop that process first."
} else {
    Write-Host "[ERROR] server did not respond on port $Port."
    Write-Host "        See log: $Root\build_agent\mcp_http.log"
}
exit 1