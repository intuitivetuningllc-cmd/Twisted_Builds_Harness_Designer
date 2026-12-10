# SPDX-License-Identifier: GPL-3.0-or-later
param([Parameter(Mandatory=$true)][string]$Exe,[Parameter(Mandatory=$true)][string]$Evidence)
$ErrorActionPreference='Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_OS -ne 'Windows') { throw 'Hosted Windows runner only.' }
# Temporary resolution changes on the disposable runner, never the customer's
# desktop. Some hosted/virtual display drivers reject particular modes; record
# the exact return code and exercise the actual available work area instead.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class TbhLabelDisplay {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    public struct Mode {
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)] public string device;
        public short spec, driver, size, extra;
        public int fields, posX, posY, orientation, fixedOutput;
        public short color, duplex, yRes, tt, collate;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)] public string form;
        public short logPixels;
        public int bits, width, height, flags, frequency, icmMethod, icmIntent, mediaType, ditherType, reserved1, reserved2, panningWidth, panningHeight;
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    public static extern bool EnumDisplaySettings(string device,int mode,ref Mode settings);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]
    public static extern int ChangeDisplaySettings(ref Mode settings,int flags);
    public static Mode Current() {
        var m=new Mode();m.size=(short)Marshal.SizeOf(typeof(Mode));
        if(!EnumDisplaySettings(null,-1,ref m)) throw new InvalidOperationException("EnumDisplaySettings failed");
        return m;
    }
    public static int TrySize(int width,int height) {
        var m=Current();m.width=width;m.height=height;m.fields=0x180000;
        return ChangeDisplaySettings(ref m,0);
    }
}
'@
$initial=[TbhLabelDisplay]::Current()
$report=Join-Path $Evidence 'label-display-verification-1.17.txt'
"Initial physical mode: $($initial.width)x$($initial.height)" | Set-Content -LiteralPath $report
$env:QT_QPA_PLATFORM='windows'
function Test-FirstOpen([string]$tag,[string]$scale,[bool]$normal) {
    $env:QT_SCALE_FACTOR=$scale
    $env:TBH_LABEL_DISPLAY_TAG=$tag
    if($normal){$env:TBH_EXPECT_NORMAL_LABEL_VISIBILITY='1'}else{Remove-Item Env:TBH_EXPECT_NORMAL_LABEL_VISIBILITY -ErrorAction SilentlyContinue}
    $log=Join-Path $Evidence "label-first-open-1.17-$tag.txt"
    $test=Start-Process -FilePath $Exe -ArgumentList 'labelCreationUnifiedDraftAndInitialVisibility','propertiesDockFullDr25Range','-o',('"'+$log+',txt"') -WorkingDirectory (Split-Path -Parent $Exe) -WindowStyle Hidden -PassThru
    $null=$test.Handle
    if(-not $test.WaitForExit(60000)){Stop-Process -Id $test.Id;throw "First-open test timed out: $tag"}
    Get-Content -LiteralPath $log | Tee-Object -FilePath $report -Append
    if($test.ExitCode -ne 0){throw "First-open test failed: $tag, exit $($test.ExitCode)"}
}
try {
    $tested=0
    foreach($target in @(@{w=1920;h=1080},@{w=2048;h=1280},@{w=3200;h=2000})){
        $ret=[TbhLabelDisplay]::TrySize($target.w,$target.h)
        Start-Sleep -Milliseconds 500
        $actual=[TbhLabelDisplay]::Current()
        "Requested $($target.w)x$($target.h): return=$ret, actual=$($actual.width)x$($actual.height)" | Tee-Object -FilePath $report -Append
        if($ret -eq 0 -and $actual.width -eq $target.w -and $actual.height -eq $target.h){
            foreach($scale in @('1','1.5')){Test-FirstOpen "$($target.w)x$($target.h)-$scale" $scale $true}
            $tested++
        }
    }
    if($tested -lt 3){
        # Also attempt a larger ordinary mode to bracket the unavailable
        # requested desktop; explicitly distinguish it from an exact match.
        $ret=[TbhLabelDisplay]::TrySize(2560,1440)
        Start-Sleep -Milliseconds 500
        $actual=[TbhLabelDisplay]::Current()
        "Additional larger mode 2560x1440: return=$ret, actual=$($actual.width)x$($actual.height)" | Tee-Object -FilePath $report -Append
        if($ret -eq 0 -and $actual.width -eq 2560 -and $actual.height -eq 1440){
            foreach($scale in @('1','1.5')){Test-FirstOpen "2560x1440-$scale" $scale $true}
        }
        $null=[TbhLabelDisplay]::TrySize($initial.width,$initial.height)
        foreach($scale in @('1','1.5')){Test-FirstOpen "available-$scale" $scale $false}
        'One or more requested physical modes unavailable on this hosted display; actual available-resolution and constrained fallback evidence recorded, not a claimed target-mode pass.' | Tee-Object -FilePath $report -Append
    }
} finally {
    $null=[TbhLabelDisplay]::TrySize($initial.width,$initial.height)
    Remove-Item Env:QT_SCALE_FACTOR,Env:TBH_LABEL_DISPLAY_TAG,Env:TBH_EXPECT_NORMAL_LABEL_VISIBILITY -ErrorAction SilentlyContinue
}
