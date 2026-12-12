# SPDX-License-Identifier: GPL-3.0-or-later
# Drive the staged EXE on the disposable Windows CI desktop with a copied fixture.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Blank,
    [Parameter(Mandatory)][string]$PreviewName,
    [Parameter(Mandatory)][string]$DeviceDefinition,
    [Parameter(Mandatory)][string]$Evidence
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.IO.Compression.FileSystem, System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class TbhPro8Native {
    [StructLayout(LayoutKind.Sequential)] public struct Point { public int X, Y; }
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr window);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("user32.dll")] public static extern IntPtr WindowFromPhysicalPoint(Point point);
    [DllImport("user32.dll")] public static extern bool SetPhysicalCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint flags, uint x, uint y, uint data, UIntPtr extra);
}
"@

function Wait-For([scriptblock]$Check, [string]$Failure) {
    $deadline = [DateTime]::UtcNow.AddSeconds(12)
    do {
        $result = & $Check
        if ($result) { return $result }
        Start-Sleep -Milliseconds 120
    } while ([DateTime]::UtcNow -lt $deadline)
    throw $Failure
}

function Find-ByName([System.Windows.Automation.AutomationElement]$Root, [string]$Name) {
    $condition = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::NameProperty, $Name)
    $Root.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $condition)
}

function Send-AppKeys([System.Diagnostics.Process]$App, [string]$Keys) {
    [uint32]$owner = 0
    $null = [TbhPro8Native]::GetWindowThreadProcessId([TbhPro8Native]::GetForegroundWindow(), [ref]$owner)
    if ($owner -ne $App.Id) { throw 'The packaged harness designer lost keyboard focus.' }
    [System.Windows.Forms.SendKeys]::SendWait($Keys)
}

function Invoke-AppButton([System.Diagnostics.Process]$App, [System.Windows.Automation.AutomationElement]$Button) {
    $invoke = $null
    if ($Button.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$invoke)) {
        $invoke.Invoke()
        return
    }
    # Qt can expose a button's bounds even if its platform provider does not
    # expose Invoke. Only click a point owned by the packaged process.
    $bounds = $Button.Current.BoundingRectangle
    if ($bounds.IsEmpty -or -not $Button.Current.IsEnabled) { throw 'The package confirmation button is unavailable.' }
    $point = New-Object TbhPro8Native+Point
    $point.X = [int]($bounds.X + $bounds.Width / 2)
    $point.Y = [int]($bounds.Y + $bounds.Height / 2)
    [uint32]$owner = 0
    $null = [TbhPro8Native]::GetWindowThreadProcessId([TbhPro8Native]::WindowFromPhysicalPoint($point), [ref]$owner)
    if ($owner -ne $App.Id -or -not [TbhPro8Native]::SetPhysicalCursorPos($point.X, $point.Y)) {
        throw 'The package confirmation button could not be clicked in the staged application.'
    }
    [TbhPro8Native]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
    [TbhPro8Native]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
}

function Save-AppScreenshot([System.Diagnostics.Process]$App, [string]$Path) {
    $foreground = [TbhPro8Native]::GetForegroundWindow()
    [uint32]$owner = 0
    $null = [TbhPro8Native]::GetWindowThreadProcessId($foreground, [ref]$owner)
    if ($owner -ne $App.Id) { throw 'The screenshot window is not owned by the packaged application.' }
    $window = [System.Windows.Automation.AutomationElement]::FromHandle($foreground)
    $bounds = $window.Current.BoundingRectangle
    if ($bounds.IsEmpty) { throw 'The packaged window has no visible bounds.' }
    $bitmap = [System.Drawing.Bitmap]::new([int]$bounds.Width, [int]$bounds.Height)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.CopyFromScreen([int]$bounds.X, [int]$bounds.Y, 0, 0, $bitmap.Size)
        $bitmap.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png)
    } finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
}

$Exe = (Resolve-Path -LiteralPath $Exe).Path
$Blank = (Resolve-Path -LiteralPath $Blank).Path
$definition = Get-Content -Raw -LiteralPath $DeviceDefinition | ConvertFrom-Json
$copyDir = Join-Path $env:RUNNER_TEMP 'pro8-packaged-workflow'
New-Item -ItemType Directory -Force -Path $copyDir | Out-Null
$copy = Join-Path $copyDir 'Portable_Pro8_Check.tbh'
Copy-Item -LiteralPath $Blank -Destination $copy
$originalHash = (Get-FileHash -LiteralPath $Blank).Hash
$copyHash = (Get-FileHash -LiteralPath $copy).Hash
# The Qt setup action exports SDK plugin search paths. Only this disposable
# process and its child should exercise the package's own qt.conf.
[Environment]::SetEnvironmentVariable('QT_PLUGIN_PATH', $null, 'Process')
[Environment]::SetEnvironmentVariable('QT_QPA_PLATFORM_PLUGIN_PATH', $null, 'Process')
$app = Start-Process -FilePath $Exe -ArgumentList ('"' + $copy + '"') -WorkingDirectory (Split-Path -Parent $Exe) -PassThru
$null = $app.Handle

try {
    $handle = Wait-For {
        $app.Refresh()
        if ($app.HasExited) { throw 'The packaged application exited during startup.' }
        if ($app.MainWindowHandle -ne [IntPtr]::Zero -and $app.MainWindowTitle.Contains($PreviewName) -and
            $app.MainWindowTitle.Contains([IO.Path]::GetFileName($copy))) {
            $app.MainWindowHandle
        }
    } "The packaged executable did not show the $PreviewName test project."
    $stageRoot = (Split-Path -Parent (Split-Path -Parent $Exe)) + [IO.Path]::DirectorySeparatorChar
    foreach ($name in @('Qt6Core.dll','Qt6Gui.dll','Qt6Widgets.dll','qwindows.dll')) {
        $module = @($app.Modules | Where-Object { $_.ModuleName -eq $name })
        if ($module.Count -ne 1 -or -not $module[0].FileName.StartsWith($stageRoot, [StringComparison]::OrdinalIgnoreCase)) {
            $paths = $module.FileName -join ', '
            throw "Portable runtime module $name was not loaded from the staged application. Loaded paths: [$paths]"
        }
    }
    Write-Output 'The staged application loaded its own Qt runtime and Windows platform plugin.'
    $root = [System.Windows.Automation.AutomationElement]::FromHandle($handle)
    $null = [TbhPro8Native]::SetForegroundWindow($handle)
    $null = Wait-For {
        [TbhPro8Native]::GetForegroundWindow() -eq $handle
    } 'The packaged application did not take keyboard focus.'

    Send-AppKeys $app 'c'
    $partNumber = Wait-For {
        Find-ByName $root 'Connector part number'
    } 'Add Connector did not expose the Part number field.'
    $partNumber.SetFocus()
    Send-AppKeys $app 'pro8'

    # The complete ECU is the first match for this exact alias. Going Down
    # selects it without relying on screen dimensions or the popup position.
    Send-AppKeys $app '{DOWN}'
    Send-AppKeys $app '{ENTER}'
    $condition = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::ProcessIdProperty, [int]$app.Id)
    $confirm = Wait-For {
        $windows = [System.Windows.Automation.AutomationElement]::RootElement.FindAll(
            [System.Windows.Automation.TreeScope]::Children, $condition)
        foreach ($window in $windows) {
            $button = Find-ByName $window 'Add package to Schematic'
            if ($button) { return $button }
        }
    } 'Selecting the first pro8 result did not open the complete ECU review.'
    Write-Output 'The pro8 search opened the complete ECU package review in the staged EXE.'
    Invoke-AppButton $app $confirm
    $null = Wait-For {
        [TbhPro8Native]::GetForegroundWindow() -eq $handle
    } 'The complete ECU review did not close and return focus to the packaged application.'

    Send-AppKeys $app '^s'
    $null = Wait-For {
        (Get-FileHash -LiteralPath $copy).Hash -ne $copyHash
    } 'The packaged application did not save the grouped project.'
    Write-Output 'The staged EXE confirmed the group and saved the synthetic project.'
    $zip = [IO.Compression.ZipFile]::OpenRead($copy)
    try {
        $reader = [IO.StreamReader]::new($zip.GetEntry('connectors.json').Open())
        try { $connectors = ConvertFrom-Json -InputObject $reader.ReadToEnd() } finally { $reader.Dispose() }
        $reader = [IO.StreamReader]::new($zip.GetEntry('wires.json').Open())
        try { $wires = ConvertFrom-Json -InputObject $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally {
        $zip.Dispose()
    }

    if ($connectors.Count -ne 3 -or $wires.Count -ne 0) { throw 'Expected three connectors and no wires.' }
    $instances = @($connectors | ForEach-Object { $_.deviceMember.instanceId } | Select-Object -Unique)
    if ($instances.Count -ne 1 -or -not $instances[0]) { throw 'The three connectors do not share one saved device identity.' }
    $checked = 0
    foreach ($expected in $definition.connectors) {
        $actual = @($connectors | Where-Object { $_.deviceMember.role -eq $expected.role })
        if ($actual.Count -ne 1 -or $actual[0].partNumber -cne $expected.housing.partNumber -or
            $actual[0].pins.Count -ne $expected.pins.Count) {
            throw "Unexpected packaged placement for Connector $($expected.role)."
        }
        for ($row = 0; $row -lt $expected.pins.Count; $row++) {
            $pin = $actual[0].pins[$row]
            $source = $expected.pins[$row]
            if ($pin.label -cne ($expected.role + $source.position) -or $pin.baseFunction -cne $source.baseFunction -or
                $pin.circuitText) {
                throw "Unexpected packaged pin snapshot for $($expected.role)$($source.position)."
            }
            $checked++
        }
    }
    if ($checked -ne 94) { throw "Expected 94 pins, checked $checked." }
    if ((Get-FileHash -LiteralPath $Blank).Hash -ne $originalHash) { throw 'The source fixture was modified.' }
    "Packaged EXE placed and saved A/B/C, 94/94 functions, one device identity, zero wires. Original fixture unchanged." |
        Tee-Object -FilePath (Join-Path $Evidence 'packaged-pro8-workflow.txt')
    if ($PreviewName -eq 'CatalogReview1.24') {
        Send-AppKeys $app '%h'
        Send-AppKeys $app 'e'
        $search = Wait-For {
            $foreground = [TbhPro8Native]::GetForegroundWindow()
            if ($foreground -ne $handle) {
                Find-ByName ([System.Windows.Automation.AutomationElement]::FromHandle($foreground)) 'Search error codes'
            }
        } 'Help > Error Codes did not open the search in the packaged application.'
        $search.SetFocus()
        Send-AppKeys $app '107'
        Start-Sleep -Milliseconds 350
        Save-AppScreenshot $app (Join-Path $Evidence '12-packaged-error-codes.png')
        Send-AppKeys $app '{ESC}'
        $null = Wait-For { [TbhPro8Native]::GetForegroundWindow() -eq $handle } 'Help did not return focus to the packaged application.'
        Send-AppKeys $app '%h'
        Send-AppKeys $app 'b'
        $null = Wait-For {
            $foreground = [TbhPro8Native]::GetForegroundWindow()
            if ($foreground -ne $handle) {
                Find-ByName ([System.Windows.Automation.AutomationElement]::FromHandle($foreground)) 'Best Workflow Practices walkthrough'
            }
        } 'Help > Best Workflow Practices did not open in the packaged application.'
        Save-AppScreenshot $app (Join-Path $Evidence '13-packaged-best-workflow.png')
        Send-AppKeys $app '{ESC}'
    }
} finally {
    if (-not $app.HasExited) {
        $null = $app.CloseMainWindow()
        if (-not $app.WaitForExit(3000)) { Stop-Process -Id $app.Id }
    }
}
