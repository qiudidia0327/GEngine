# GEngine isolated test runner (single entry point for ALL automated verification).
#
# Isolation contract (see .qoder/rules.md):
#  - Build directory is ALWAYS build_agent/ (never touches user's build/)
#  - Child processes: hidden window, idle priority, inside a Windows Job Object
#    (JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE, 1 GB job memory, 120 s job CPU, 180 s wall timeout)
#  - No GUI, no simulated input, no system changes, no outbound network, 127.0.0.1 only
#  - Output is written to logs/test_agent.log; exit code is propagated
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run_tests_isolated.ps1
#   ... -Filter math            (only tests whose name contains "math")
#   ... -SkipBuild              (run existing build_agent binary)
#   ... -Mode tests|smoke|benchmark|crash-test (default: tests)
#   ... -TimeoutSec 180

param(
    [string]$Filter = '',
    [int]$TimeoutSec = 180,
    [switch]$SkipBuild,
    [string]$Mode = 'tests'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

$repoRoot = Split-Path -Parent $PSScriptRoot
$logsDir = Join-Path $repoRoot 'logs'
$buildDir = Join-Path $repoRoot 'build_agent'
$logFile = Join-Path $logsDir 'test_agent.log'
$buildLog = Join-Path $logsDir 'test_agent_build.log'

New-Item -ItemType Directory -Force -Path $logsDir | Out-Null
New-Item -ItemType Directory -Force -Path $buildDir | Out-Null
$tmpDir = Join-Path $buildDir '_tmp'
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null

function Write-Lifecycle([string]$msg) {
    $line = ('[{0}] {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $msg)
    Add-Content -Path $logFile -Value $line -Encoding UTF8
    Write-Host $line
}

Set-Content -Path $logFile -Value '' -Encoding UTF8
Write-Lifecycle "Isolated runner start (mode=$Mode filter='$Filter' timeout=${TimeoutSec}s)"

$tc = Initialize-GeToolchain -RepoRoot $repoRoot

# ---------------------------------------------------------------------------
# Build (into build_agent/ only)
# ---------------------------------------------------------------------------
if (-not $SkipBuild) {
    $cmake = $tc.CmakeExe
    if (-not $cmake) {
        Write-Lifecycle 'ERROR: cmake not found (install CMake >= 3.20 or unpack portable toolchain into .toolchain/)'
        exit 127
    }
    $cache = Join-Path $buildDir 'CMakeCache.txt'
    $configureArgs = @('-B', $buildDir, '-S', $repoRoot, '-DCMAKE_BUILD_TYPE=Debug', '-DGE_AGENT_MODE=ON')
    if (-not (Test-Path $cache)) {
        if ($tc.HasLocalCompiler) {
            $gcc = Join-Path $tc.MingwBin 'gcc.exe'
            $gxx = Join-Path $tc.MingwBin 'g++.exe'
            $ninja = $tc.NinjaExe
            if (-not (Test-Path $ninja)) { $ninja = $tc.NinjaOnPath }
            if ($ninja) {
                $configureArgs += @('-G', 'Ninja', "-DCMAKE_MAKE_PROGRAM=$ninja",
                                    "-DCMAKE_C_COMPILER=$gcc", "-DCMAKE_CXX_COMPILER=$gxx")
            } else {
                $configureArgs += @('-G', 'MinGW Makefiles', "-DCMAKE_C_COMPILER=$gcc", "-DCMAKE_CXX_COMPILER=$gxx")
            }
        }
        if ($env:GE_DEPS_MIRROR) {
            $configureArgs += @("-DGE_DEPS_MIRROR=$($env:GE_DEPS_MIRROR)")
        }
        Write-Lifecycle "Configuring: cmake $($configureArgs -join ' ')"
        $cfg = Start-GeHiddenProcess -FilePath $cmake -ArgumentList $configureArgs -WorkingDirectory $repoRoot `
            -StdOutLog $buildLog -StdErrLog ($buildLog + '.err') -IdlePriority
        $cfg.WaitForExit()
        if ($cfg.ExitCode -ne 0) {
            Write-Lifecycle "ERROR: cmake configure failed with code $($cfg.ExitCode). See $buildLog"
            Get-Content ($buildLog + '.err') -Tail 30 -ErrorAction SilentlyContinue | ForEach-Object { Write-Host $_ }
            exit $cfg.ExitCode
        }
    }
    $env:CMAKE_BUILD_PARALLEL_LEVEL = '2'
    $buildArgs = @('--build', $buildDir, '--config', 'Debug', '--parallel', '2', '--target', 'GEEditor')
    Write-Lifecycle "Building: cmake $($buildArgs -join ' ')"
    $bld = Start-GeHiddenProcess -FilePath $cmake -ArgumentList $buildArgs -WorkingDirectory $repoRoot `
        -StdOutLog $buildLog -StdErrLog ($buildLog + '.err') -IdlePriority
    $bld.WaitForExit()
    if ($bld.ExitCode -ne 0) {
        Write-Lifecycle "ERROR: build failed with code $($bld.ExitCode). See $buildLog"
        Get-Content $buildLog -Tail 40 -ErrorAction SilentlyContinue | ForEach-Object { Write-Host $_ }
        Get-Content ($buildLog + '.err') -Tail 20 -ErrorAction SilentlyContinue | ForEach-Object { Write-Host $_ }
        exit $bld.ExitCode
    }
    Write-Lifecycle 'Build OK'
}

$exe = Join-Path $buildDir 'bin\GEEditor.exe'
if (-not (Test-Path $exe)) {
    Write-Lifecycle "ERROR: missing executable $exe (run without -SkipBuild first)"
    exit 2
}

# ---------------------------------------------------------------------------
# Job-object isolated execution (C# helper compiled in-process via Add-Type)
# ---------------------------------------------------------------------------
$jobSource = @'
using System;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

public static class GeJobRunner
{
    [StructLayout(LayoutKind.Sequential)]
    struct SECURITY_ATTRIBUTES { public int nLength; public IntPtr lpSecurityDescriptor; public bool bInheritHandle; }

    [StructLayout(LayoutKind.Sequential)]
    struct STARTUPINFO
    {
        public int cb; public IntPtr lpReserved; public IntPtr lpDesktop; public IntPtr lpTitle;
        public int dwX; public int dwY; public int dwXSize; public int dwYSize;
        public int dwXCountChars; public int dwYCountChars; public int dwFillAttribute; public int dwFlags;
        public short wShowWindow; public short cbReserved2; public IntPtr lpReserved2;
        public IntPtr hStdInput; public IntPtr hStdOutput; public IntPtr hStdError;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct PROCESS_INFORMATION { public IntPtr hProcess; public IntPtr hThread; public int dwProcessId; public int dwThreadId; }

    [StructLayout(LayoutKind.Sequential)]
    struct JOBOBJECT_BASIC_LIMIT_INFORMATION
    {
        public long PerProcessUserTimeLimit; public long PerJobUserTimeLimit; public uint LimitFlags;
        public UIntPtr MinimumWorkingSetSize; public UIntPtr MaximumWorkingSetSize; public uint ActiveProcessLimit;
        public UIntPtr Affinity; public uint PriorityClass; public uint SchedulingClass;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct IO_COUNTERS
    {
        public ulong ReadOperationCount; public ulong WriteOperationCount; public ulong OtherOperationCount;
        public ulong ReadTransferCount; public ulong WriteTransferCount; public ulong OtherTransferCount;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct JOBOBJECT_EXTENDED_LIMIT_INFORMATION
    {
        public JOBOBJECT_BASIC_LIMIT_INFORMATION BasicLimitInformation; public IO_COUNTERS IoInfo;
        public UIntPtr ProcessMemoryLimit; public UIntPtr JobMemoryLimit;
        public UIntPtr PeakProcessMemoryUsed; public UIntPtr PeakJobMemoryUsed;
    }

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateJobObject(IntPtr attrs, string name);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool SetInformationJobObject(IntPtr job, int infoClass, IntPtr info, uint len);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool TerminateJobObject(IntPtr job, uint exitCode);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcessW(string app, System.Text.StringBuilder cmd, IntPtr pa, IntPtr ta,
        bool inherit, uint flags, IntPtr env, string cwd, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint ResumeThread(IntPtr thread);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint WaitForSingleObject(IntPtr handle, uint ms);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool GetExitCodeProcess(IntPtr process, out uint exitCode);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool SetPriorityClass(IntPtr process, uint cls);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern SafeFileHandle CreateFileW(string name, uint access, uint share, ref SECURITY_ATTRIBUTES sa,
        uint disposition, uint flags, IntPtr template);

    const uint CREATE_SUSPENDED = 0x00000004;
    const uint CREATE_NO_WINDOW = 0x08000000;
    const uint IDLE_PRIORITY_CLASS = 0x00000040;
    const uint STARTF_USESHOWWINDOW = 0x00000001;
    const uint STARTF_USESTDHANDLES = 0x00000100;
    const uint JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x00002000;
    const uint JOB_OBJECT_LIMIT_JOB_TIME = 0x00000004;
    const uint JOB_OBJECT_LIMIT_JOB_MEMORY = 0x00000200;
    const int JobObjectExtendedLimitInformation = 9;

    // Returns process exit code, or 124 on wall-clock timeout, or -errno on setup failure.
    public static int Run(string exePath, string args, string workingDir, string outLog, int timeoutMs,
                          ulong memLimitBytes, ulong cpuLimit100ns)
    {
        IntPtr job = CreateJobObject(IntPtr.Zero, null);
        if (job == IntPtr.Zero) return -1;

        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = new JOBOBJECT_EXTENDED_LIMIT_INFORMATION();
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
            | JOB_OBJECT_LIMIT_JOB_TIME | JOB_OBJECT_LIMIT_JOB_MEMORY;
        info.BasicLimitInformation.PerJobUserTimeLimit = (long)cpuLimit100ns;
        info.JobMemoryLimit = (UIntPtr)memLimitBytes;

        int infoSize = Marshal.SizeOf(typeof(JOBOBJECT_EXTENDED_LIMIT_INFORMATION));
        IntPtr infoPtr = Marshal.AllocHGlobal(infoSize);
        Marshal.StructureToPtr(info, infoPtr, false);
        bool ok = SetInformationJobObject(job, JobObjectExtendedLimitInformation, infoPtr, (uint)infoSize);
        Marshal.FreeHGlobal(infoPtr);
        if (!ok) { CloseHandle(job); return -2; }

        SECURITY_ATTRIBUTES sa = new SECURITY_ATTRIBUTES();
        sa.nLength = Marshal.SizeOf(typeof(SECURITY_ATTRIBUTES));
        sa.bInheritHandle = true;
        SafeFileHandle logHandle = CreateFileW(outLog, 0x40000000 /*GENERIC_WRITE*/, 2 /*share read*/,
            ref sa, 1 /*CREATE_ALWAYS*/, 0x80 /*NORMAL*/, IntPtr.Zero);
        IntPtr logPtr = logHandle.IsInvalid ? IntPtr.Zero : logHandle.DangerousGetHandle();
        SafeFileHandle nulHandle = CreateFileW("NUL", 0x80000000 | 0x40000000, 3, ref sa, 3 /*OPEN_EXISTING*/, 0x80, IntPtr.Zero);
        IntPtr nulPtr = nulHandle.IsInvalid ? IntPtr.Zero : nulHandle.DangerousGetHandle();

        STARTUPINFO si = new STARTUPINFO();
        si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
        si.dwFlags = (int)(STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES);
        si.wShowWindow = 0; // SW_HIDE
        si.hStdInput = nulPtr;
        si.hStdOutput = logPtr;
        si.hStdError = logPtr;

        System.Text.StringBuilder cmd = new System.Text.StringBuilder("\"" + exePath + "\" " + args);
        PROCESS_INFORMATION pi;
        bool created = CreateProcessW(exePath, cmd, IntPtr.Zero, IntPtr.Zero, true,
            CREATE_SUSPENDED | CREATE_NO_WINDOW, IntPtr.Zero, workingDir, ref si, out pi);
        if (!created) { int err = Marshal.GetLastWin32Error(); CloseHandle(job); logHandle.Close(); nulHandle.Close(); return -(100000 + err); }

        AssignProcessToJobObject(job, pi.hProcess);
        SetPriorityClass(pi.hProcess, IDLE_PRIORITY_CLASS);
        ResumeThread(pi.hThread);

        uint wait = WaitForSingleObject(pi.hProcess, (uint)timeoutMs);
        uint exitCode = 0;
        if (wait == 0)
        {
            GetExitCodeProcess(pi.hProcess, out exitCode);
        }
        else
        {
            TerminateJobObject(job, 124);
            WaitForSingleObject(pi.hProcess, 5000);
            exitCode = 124;
        }

        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        CloseHandle(job); // KILL_ON_JOB_CLOSE terminates any leftover children
        logHandle.Close();
        nulHandle.Close();
        return (int)exitCode;
    }
}
'@

if (-not ('GeJobRunner' -as [type])) {
    Add-Type -TypeDefinition $jobSource -Language CSharp
}

# ---------------------------------------------------------------------------
# Run inside Job Object
# ---------------------------------------------------------------------------
$childLog = Join-Path $logsDir 'test_agent_child.log'
$runStamp = Get-Date
if ($Mode -eq 'tests') {
    $argLine = "--headless --run-tests $Filter"
} elseif ($Mode -eq 'smoke') {
    $argLine = '--headless --smoke'
} elseif ($Mode -eq 'benchmark') {
    $argLine = '--headless --benchmark'
} elseif ($Mode -eq 'crash-test') {
    $argLine = '--headless --crash-test'
} else {
    Write-Lifecycle "ERROR: unknown mode '$Mode'"
    exit 2
}

$memLimit = [uint64]1073741824          # 1 GB
$cpuLimit = [uint64]1200000000          # 120 s in 100ns units
$timeoutMs = $TimeoutSec * 1000

Write-Lifecycle "Running isolated: GEEditor.exe $argLine (timeout=$TimeoutSec s, mem=1GB, cpu=120s)"
$sw = [System.Diagnostics.Stopwatch]::StartNew()
$rc = [GeJobRunner]::Run($exe, $argLine, $repoRoot, $childLog, $timeoutMs, $memLimit, $cpuLimit)
$sw.Stop()
Write-Lifecycle "Child finished with exit code $rc in $([math]::Round($sw.Elapsed.TotalSeconds, 2)) s"

# Collect child output: GEEditor writes structured logs to logs/agent_<pid>.log.
$agentLogs = Get-ChildItem (Join-Path $logsDir 'agent_*.log') -ErrorAction SilentlyContinue |
    Where-Object { $_.LastWriteTime -ge $runStamp.AddSeconds(-2) } |
    Sort-Object LastWriteTime -Descending
if ($agentLogs) {
    $newest = $agentLogs | Select-Object -First 1
    Write-Lifecycle "Child log: $($newest.Name)"
    Get-Content $newest.FullName -ErrorAction SilentlyContinue | ForEach-Object {
        Add-Content -Path $logFile -Value $_ -Encoding UTF8
        Write-Host $_
    }
}
if (Test-Path $childLog) {
    Get-Content $childLog -ErrorAction SilentlyContinue | ForEach-Object {
        Add-Content -Path $logFile -Value $_ -Encoding UTF8
        Write-Host $_
    }
}

# Clean temp dir created for this run (inside build_agent/_tmp only).
if (Test-Path $tmpDir) {
    Get-ChildItem $tmpDir -ErrorAction SilentlyContinue | ForEach-Object {
        try { Remove-Item $_.FullName -Recurse -Force -ErrorAction SilentlyContinue } catch { }
    }
}

if ($rc -ne 0) {
    Write-Lifecycle "RESULT: FAILED (exit code $rc)"
    exit $rc
}
Write-Lifecycle 'RESULT: PASSED (exit code 0)'
exit 0
