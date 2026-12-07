# SPDX-License-Identifier: GPL-3.0-or-later
# Run the staged Windows executable on the disposable CI runner desktop.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Project,
    [Parameter(Mandatory)][string]$PreviewName
)
$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path -LiteralPath $Exe).Path
$Project = (Resolve-Path -LiteralPath $Project).Path
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class TbhStartupCheck {
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct MonitorInfo { public int Size; public Rect Monitor, Work; public int Flags; }
    [DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr h);
    [DllImport("user32.dll", EntryPoint="GetWindowLongW")] public static extern int GetWindowLong(IntPtr h, int index);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out Rect rect);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromWindow(IntPtr h,int flags);
    [DllImport("user32.dll", EntryPoint="GetMonitorInfoW")] public static extern bool GetMonitorInfo(IntPtr monitor, ref MonitorInfo info);
    [DllImport("user32.dll")] public static extern bool ShowWindowAsync(IntPtr h,int command);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h,IntPtr after,int x,int y,int width,int height,uint flags);
}
'@
function Wait-Condition([scriptblock]$Condition, [string]$Failure) {
    $deadline = [DateTime]::UtcNow.AddSeconds(15)
    do {
        if (& $Condition) { return }
        Start-Sleep -Milliseconds 100
    } while ([DateTime]::UtcNow -lt $deadline)
    throw $Failure
}
function Get-Rect([IntPtr]$Handle) {
    $r = New-Object TbhStartupCheck+Rect
    if (-not [TbhStartupCheck]::GetWindowRect($Handle, [ref]$r)) { throw 'Cannot read main window rectangle.' }
    return $r
}
function Assert-Maximized([IntPtr]$Handle) {
    Wait-Condition { [TbhStartupCheck]::IsZoomed($Handle) } 'Main window is not maximized.'
    # Native title bar, system menu, resizing border, minimize and maximize controls.
    $required = 0x00CF0000
    if (([TbhStartupCheck]::GetWindowLong($Handle, -16) -band $required) -ne $required) {
        throw 'Main window is missing normal desktop frame/control styles.'
    }
    $r = Get-Rect $Handle
    $info = New-Object TbhStartupCheck+MonitorInfo
    $info.Size = [Runtime.InteropServices.Marshal]::SizeOf($info)
    $monitor = [TbhStartupCheck]::MonitorFromWindow($Handle, 2)
    if (-not [TbhStartupCheck]::GetMonitorInfo($monitor, [ref]$info)) { throw 'Cannot read monitor work area.' }
    # Maximized native frames can extend slightly beyond the work area.
    foreach ($edge in @('Left','Top','Right','Bottom')) {
        if ([Math]::Abs($r.$edge - $info.Work.$edge) -gt 24) { throw "Window does not fill the desktop work area ($edge)." }
    }
    Write-Output "Maximized with normal controls, work area $($info.Work.Right-$info.Work.Left) x $($info.Work.Bottom-$info.Work.Top)."
}
function Test-Launch([bool]$WithProject) {
    $params = @{ FilePath=$Exe; WorkingDirectory=(Split-Path -Parent $Exe); PassThru=$true }
    if ($WithProject) { $params.ArgumentList = '"' + $Project + '"' }
    $p = Start-Process @params
    $null = $p.Handle
    try {
        $expected = if ($WithProject) { [IO.Path]::GetFileName($Project) } else { 'Untitled' }
        Wait-Condition {
            $p.Refresh()
            -not $p.HasExited -and $p.MainWindowHandle -ne [IntPtr]::Zero -and
                $p.MainWindowTitle.Contains($PreviewName) -and $p.MainWindowTitle.Contains($expected)
        } "GUI launch did not present the expected title ($expected)."
        $handle = $p.MainWindowHandle
        Write-Output "Launch verified: $($p.MainWindowTitle)"
        Assert-Maximized $handle
        $null = [TbhStartupCheck]::ShowWindowAsync($handle, 9) # SW_RESTORE
        Wait-Condition { -not [TbhStartupCheck]::IsZoomed($handle) } 'Restore Down failed.'
        $before = Get-Rect $handle
        $width = [Math]::Max(880, [Math]::Min(1100, $before.Right - $before.Left - 80))
        $height = [Math]::Max(520, [Math]::Min(680, $before.Bottom - $before.Top - 80))
        if (-not [TbhStartupCheck]::SetWindowPos($handle, [IntPtr]::Zero, 0, 0, $width, $height, 0x16)) { throw 'Normal window resize failed.' }
        Wait-Condition {
            $after = Get-Rect $handle
            ($after.Right - $after.Left) -ne ($before.Right - $before.Left) -or
                ($after.Bottom - $after.Top) -ne ($before.Bottom - $before.Top)
        } 'Restored window did not resize.'
        Write-Output 'Restore Down and normal resizing verified.'
        $null = [TbhStartupCheck]::ShowWindowAsync($handle, 3) # SW_MAXIMIZE
        Assert-Maximized $handle
        if (-not $p.CloseMainWindow() -or -not $p.WaitForExit(15000) -or $p.ExitCode -ne 0) { throw 'Main window did not exit normally.' }
    } finally {
        # Clean up only our own disposable smoke-test process on failure.
        if (-not $p.HasExited) {
            $null = $p.CloseMainWindow()
            if (-not $p.WaitForExit(3000)) { Stop-Process -Id $p.Id }
        }
    }
}
$beforeProject = (Get-FileHash -LiteralPath $Project).Hash
Test-Launch $false
Test-Launch $true
if ((Get-FileHash -LiteralPath $Project).Hash -ne $beforeProject) { throw 'Project file changed during the launch check.' }
Write-Output 'Both packaged GUI startup paths passed; project file unchanged.'
