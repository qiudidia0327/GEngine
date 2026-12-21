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
