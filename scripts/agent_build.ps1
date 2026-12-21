# Serialized shared debug build + optional test run for parallel subagents.
# A global named mutex guarantees only one agent runs cmake/ninja in build_agent at a time.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_build.ps1
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_build.ps1 -Tests "Animation."
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_build.ps1 -Target GEngine-CLI
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\agent_build.ps1 -Reconfigure
param(
    [string]$Target = 'GEEditor',
    [string]$Tests = '',
    [int]$TestTimeoutSec = 900,
    [switch]$Reconfigure,
    [int]$Jobs = 8
)
# PS 5.1 turns native stderr into terminating errors when EAP=Stop; rely on $LASTEXITCODE.
$ErrorActionPreference = 'Continue'
$repo = Split-Path -Parent $PSScriptRoot
if ([string]::IsNullOrEmpty($repo)) { $repo = 'D:\engine-poject' }
$mutex = New-Object System.Threading.Mutex($false, 'Global\GEngineAgentSharedBuild')
$got = $false
try {
    try { $got = $mutex.WaitOne([TimeSpan]::FromMinutes(30)) }
    catch [System.Threading.AbandonedMutexException] { $got = $true }
    if (-not $got) { Write-Output 'BUILD-LOCK-TIMEOUT'; exit 97 }

    $env:Path = (Join-Path $repo '.toolchain\mingw64\bin') + ';' + $env:Path
    $cmake = Join-Path $repo '.toolchain\py\cmake\data\bin\cmake.exe'
    $build = Join-Path $repo 'build_agent'
    $logDir = Join-Path $build '_agent_logs'
    New-Item -ItemType Directory -Force -Path $logDir | Out-Null
    $stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
    $log = Join-Path $logDir ("build_{0}_{1}.log" -f $stamp, $PID)
    $rc = 0
    $needConfigure = $Reconfigure -or (-not (Test-Path (Join-Path $build 'build.ninja'))) -or
                     (-not (Test-Path (Join-Path $build 'compile_commands.json')))
    if ($needConfigure) {
        $args = @('-S', $repo, '-B', $build, '-G', 'Ninja',
                  "-DCMAKE_BUILD_TYPE=Debug",
                  "-DCMAKE_C_COMPILER=$repo/.toolchain/mingw64/bin/gcc.exe",
                  "-DCMAKE_CXX_COMPILER=$repo/.toolchain/mingw64/bin/g++.exe",
                  "-DCMAKE_MAKE_PROGRAM=$repo/.toolchain/mingw64/bin/ninja.exe",
                  '-DGE_AGENT_MODE=ON', '-DCMAKE_EXPORT_COMPILE_COMMANDS=ON')
        & $cmake @args *> $log
        $rc = $LASTEXITCODE
        if ($rc -ne 0) {
            Write-Output ("CONFIGURE_EXIT={0}" -f $rc)
            Write-Output ("LOG={0}" -f $log)
            Select-String -Path $log -Pattern 'CMake Error|Error:' | Select-Object -First 30 | ForEach-Object { $_.Line }
            Get-Content $log -Tail 25
            exit $rc
        }
    }
    & $cmake --build $build -j $Jobs --target $Target *>> $log
    $rc = $LASTEXITCODE
    Write-Output ("BUILD_EXIT={0}" -f $rc)
    Write-Output ("LOG={0}" -f $log)
    if ($rc -ne 0) {
        $errs = Select-String -Path $log -Pattern 'error:|Error:|FAILED:|undefined reference|multiple definition|ld: ' | Select-Object -First 50
        if ($errs) { $errs | ForEach-Object { $_.Line } }
        Get-Content $log -Tail 15
    } else {
        Get-Content $log -Tail 3
    }
    if ($rc -eq 0 -and $Tests -and $Target -eq 'GEEditor') {
        $exe = Join-Path $build 'bin\GEEditor.exe'
        $tlog = Join-Path $logDir ("test_{0}_{1}.log" -f $stamp, $PID)
        & $exe --headless --run-tests $Tests --test-timeout 120 --no-agent *> $tlog
        $trc = $LASTEXITCODE
        Select-String -Path $tlog -Pattern '^\[PASS\]|^\[FAIL\]|\[SUMMARY\]|all tests|\[FAIL\]' | ForEach-Object { $_.Line }
        if ($trc -ne 0) { Get-Content $tlog -Tail 25 }
        Write-Output ("TEST_EXIT={0} TESTLOG={1}" -f $trc, $tlog)
        if ($trc -ne 0) { exit $trc }
    }
    exit $rc
} finally {
    if ($got) { try { $mutex.ReleaseMutex() } catch { } }
    $mutex.Dispose()
}