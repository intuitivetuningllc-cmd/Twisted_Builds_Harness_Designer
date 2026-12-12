# SPDX-License-Identifier: GPL-3.0-or-later
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_OS -ne 'Windows') { throw 'Hosted Windows runner only.' }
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
