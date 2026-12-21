# Horde stress benchmark for templates/zombie_rogue (Dead Grid).
#
# Runs build_agent/bin/GERuntime.exe with --offscreen (window created hidden, never shown on the
# desktop), idle priority, inside a Job Object (1 GB memory cap, 120 s CPU cap, wall timeout),
# so the benchmark does not interfere with normal desktop use. One summary line per zombie count;
# -Report writes the table as Markdown.
param(
    [int[]]$Zombies = @(1500, 3000, 5000, 8000, 10000),
    [int]$Frames = 600,
    [int]$TimeoutSec = 240,
    [switch]$SkipBuild,
    [switch]$Profile,
    [double]$MinFps = 60,
    [string]$Report = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Get-GeRepoRoot
$buildDir = Join-Path $repoRoot 'build_agent'
$exe = Join-Path $buildDir 'bin\GERuntime.exe'
$logsDir = Join-Path $repoRoot 'logs'
$stressDir = Join-Path $buildDir '_stress'
New-Item -ItemType Directory -Force -Path $logsDir | Out-Null
New-Item -ItemType Directory -Force -Path $stressDir | Out-Null

$tc = Initialize-GeToolchain -RepoRoot $repoRoot

if (-not $SkipBuild) {
    $cmake = $tc.CmakeExe
    if (-not $cmake) { Write-Host 'ERROR: cmake not found'; exit 127 }
    if (-not (Test-Path (Join-Path $buildDir 'CMakeCache.txt'))) {
        Write-Host 'ERROR: build_agent is not configured; run scripts\run_tests_isolated.ps1 once first'
        exit 2
    }
    $buildLog = Join-Path $logsDir 'zombie_stress_build.log'
    $env:CMAKE_BUILD_PARALLEL_LEVEL = '2'
    $bld = Start-GeHiddenProcess -FilePath $cmake `
        -ArgumentList @('--build', $buildDir, '--config', 'Debug', '--parallel', '2', '--target', 'GERuntime') `
        -WorkingDirectory $repoRoot -StdOutLog $buildLog -StdErrLog ($buildLog + '.err') -IdlePriority
    $bld.WaitForExit()
    if ($bld.ExitCode -ne 0) {
        Write-Host "ERROR: GERuntime build failed ($($bld.ExitCode)). See $buildLog"
        Get-Content $buildLog -Tail 30 -ErrorAction SilentlyContinue | ForEach-Object { Write-Host $_ }
        exit $bld.ExitCode
    }
}
if (-not (Test-Path $exe)) { Write-Host "ERROR: missing $exe"; exit 2 }

$jobSource = Get-Content (Join-Path $PSScriptRoot 'GeJobRunner.cs') -Raw -Encoding UTF8
if (-not ('GeJobRunner' -as [type])) { Add-Type -TypeDefinition $jobSource -Language CSharp }

$memLimit = [uint64]1073741824
$cpuLimit = [uint64]1200000000
$timeoutMs = $TimeoutSec * 1000
$rows = @()
$failed = $false

foreach ($n in $Zombies) {
    $env:GE_ZOMBIE_COUNT = "$n"
    if ($Profile) { $env:GE_ZOMBIE_PROFILE = '1' } else { Remove-Item Env:\GE_ZOMBIE_PROFILE -ErrorAction SilentlyContinue }

    $outLog = Join-Path $stressDir "stress_$n.log"
    if (Test-Path $outLog) { Remove-Item $outLog -Force }
    $argLine = "--no-agent --project templates\zombie_rogue --offscreen 1280x720 --frames $Frames --renderer opengl --profile $Frames"
    $stamp = Get-Date
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    $rc = [GeJobRunner]::Run($exe, $argLine, $repoRoot, $outLog, $timeoutMs, $memLimit, $cpuLimit)
    $sw.Stop()

    # Profile lines are logged to the engine log file (logs/ge_<pid>.log) as well as stdout.
    $text = ''
    if (Test-Path $outLog) { $text += (Get-Content $outLog -Raw -ErrorAction SilentlyContinue) }
    $geLog = Get-ChildItem (Join-Path $logsDir 'ge_*.log') -ErrorAction SilentlyContinue |
        Where-Object { $_.LastWriteTime -ge $stamp.AddSeconds(-2) } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    if ($geLog) { $text += "`n" + (Get-Content $geLog.FullName -Raw -ErrorAction SilentlyContinue) }

    $rx = [regex]'\[FRAME PROFILE\] frames=(\d+) avg_ms=([\d.]+) update_ms=([\d.]+) render_ms=([\d.]+) present_ms=([\d.]+) max_ms=([\d.]+) fps=([\d.]+)'
    $m = $rx.Matches($text)
    if ($m.Count -eq 0) {
        Write-Host ("zombies={0,-6} rc={1} FAILED (no [FRAME PROFILE] output; see {2})" -f $n, $rc, $outLog)
        $rows += [pscustomobject]@{ Zombies = $n; Rc = $rc; AvgMs = $null; UpdateMs = $null; RenderMs = $null; MaxMs = $null; Fps = 0; WallSec = [math]::Round($sw.Elapsed.TotalSeconds, 2); Pass = $false }
        $failed = $true
        continue
    }
    $last = $m[$m.Count - 1]
    $avg = [double]$last.Groups[2].Value
    $upd = [double]$last.Groups[3].Value
    $ren = [double]$last.Groups[4].Value
    $max = [double]$last.Groups[6].Value
    $fps = [double]$last.Groups[7].Value
    $ok = ($rc -eq 0) -and ($fps -ge $MinFps)
    if (-not $ok) { $failed = $true }
    $wall = [math]::Round($sw.Elapsed.TotalSeconds, 2)
    Write-Host ("zombies={0,-6} rc={1} avg_ms={2,-6} fps={3,-7} update_ms={4,-6} render_ms={5,-6} max_ms={6,-7} wall_s={7} {8}" -f `
        $n, $rc, $avg, $fps, $upd, $ren, $max, $wall, $(if ($ok) { 'PASS' } else { 'FAIL' }))
    $rows += [pscustomobject]@{ Zombies = $n; Rc = $rc; AvgMs = $avg; UpdateMs = $upd; RenderMs = $ren; MaxMs = $max; Fps = $fps; WallSec = $wall; Pass = $ok }
}

Remove-Item Env:\GE_ZOMBIE_COUNT -ErrorAction SilentlyContinue
Remove-Item Env:\GE_ZOMBIE_PROFILE -ErrorAction SilentlyContinue

if ($Report) {
    $sb = New-Object System.Text.StringBuilder
    [void]$sb.AppendLine('# Dead Grid 压力测试报告（自动生成）')
    [void]$sb.AppendLine('')
    [void]$sb.AppendLine("> 由 ``scripts\zombie_stress.ps1`` 生成；$Frames 帧 / 1280x720 / 离屏 OpenGL / Debug 构建；最低 FPS 门槛 $MinFps。")
    [void]$sb.AppendLine('')
    [void]$sb.AppendLine('| 僵尸数 | 平均帧耗时 ms | 平均 FPS | update(脚本) ms | render(C++) ms | 峰值帧 ms | 600 帧墙钟 s | 结果 |')
    [void]$sb.AppendLine('|---:|---:|---:|---:|---:|---:|---:|:---:|')
    foreach ($r in $rows) {
        if ($null -eq $r.AvgMs) {
            [void]$sb.AppendLine("| $($r.Zombies) | - | - | - | - | - | $($r.WallSec) | FAIL (rc=$($r.Rc)) |")
        } else {
            [void]$sb.AppendLine("| $($r.Zombies) | $($r.AvgMs) | $($r.Fps) | $($r.UpdateMs) | $($r.RenderMs) | $($r.MaxMs) | $($r.WallSec) | $(if ($r.Pass) { 'PASS' } else { 'FAIL' }) |")
        }
    }
    $reportPath = if ([System.IO.Path]::IsPathRooted($Report)) { $Report } else { Join-Path $repoRoot $Report }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $reportPath) | Out-Null
    [IO.File]::WriteAllText($reportPath, $sb.ToString(), (New-Object System.Text.UTF8Encoding($false)))
    Write-Host "Report written: $reportPath"
}

if ($failed) { exit 1 }
exit 0