# Broadcasts WM_SETTINGCHANGE("Environment") so Explorer / new terminals pick up the
# updated user PATH immediately after installing or removing the optional CLI component.
$ErrorActionPreference = 'SilentlyContinue'
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class GeEnvNotify {
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr SendMessageTimeout(
        IntPtr hWnd, uint Msg, UIntPtr wParam, string lParam,
        uint fuFlags, uint uTimeout, out UIntPtr lpdwResult);

    public static void Broadcast() {
        UIntPtr result;
        SendMessageTimeout(new IntPtr(0xFFFF), 0x001A, UIntPtr.Zero, "Environment",
                           2, 5000, out result);
    }
}
'@
[GeEnvNotify]::Broadcast()