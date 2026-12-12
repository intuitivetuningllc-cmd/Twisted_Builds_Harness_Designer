# SPDX-License-Identifier: GPL-3.0-or-later
# Drive the staged EXE on the disposable Windows CI desktop with a copied fixture.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Blank,
    [Parameter(Mandatory)][string]$PreviewName,
    [Parameter(Mandatory)][string]$DeviceDefinition,
    [Parameter(Mandatory)][string]$Evidence,
    [string]$LocalPhoto,
    [string]$SecondLocalPhoto,
    [string]$LayoutFixture,
    [string]$LayoutCalibration,
    [switch]$LayoutOnly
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

function Invoke-AppButton([System.Diagnostics.Process]$App, [System.Windows.Automation.AutomationElement]$Button, [switch]$Physical) {
    $invoke = $null
    if (-not $Physical -and $Button.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$invoke)) {
        $invoke.Invoke()
        return
    }
    # Qt can expose a button's bounds even if its platform provider does not
    # expose Invoke. Only click a point owned by the packaged process.
    $bounds = Get-VisibleAppBounds $App $Button
    if ($bounds.IsEmpty -or -not $Button.Current.IsEnabled) { throw 'The package confirmation button is unavailable.' }
    Invoke-AppPoint $App ($bounds.X + $bounds.Width / 2) ($bounds.Y + $bounds.Height / 2)
}

function Get-VisibleAppBounds([System.Diagnostics.Process]$App, [System.Windows.Automation.AutomationElement]$Element) {
    $monitor = [System.Windows.Forms.Screen]::FromHandle($App.MainWindowHandle).Bounds
    $physical = [System.Windows.Rect]::new($monitor.Left, $monitor.Top, $monitor.Width, $monitor.Height)
    [System.Windows.Rect]::Intersect($Element.Current.BoundingRectangle, $physical)
}

function Invoke-AppPoint([System.Diagnostics.Process]$App, [double]$X, [double]$Y) {
    $point = New-Object TbhPro8Native+Point
    $point.X = [int]$X
    $point.Y = [int]$Y
    [uint32]$owner = 0
    $null = [TbhPro8Native]::GetWindowThreadProcessId([TbhPro8Native]::WindowFromPhysicalPoint($point), [ref]$owner)
    if ($owner -ne $App.Id -or -not [TbhPro8Native]::SetPhysicalCursorPos($point.X, $point.Y)) {
        throw 'The package confirmation button could not be clicked in the staged application.'
    }
    [TbhPro8Native]::mouse_event(2, 0, 0, 0, [UIntPtr]::Zero)
    [TbhPro8Native]::mouse_event(4, 0, 0, 0, [UIntPtr]::Zero)
}

function Select-LayoutChoice($App, $Root, [string]$Control, [string]$Part) {
    $combo = Wait-For { Find-AppControl $App $Root $Control } "Missing $Control in the packaged Layout Properties."
    $bounds = Get-VisibleAppBounds $App $combo
    if ($bounds.IsEmpty) { throw "$Control is outside the desktop." }
    $clickX = if ($bounds.Right -lt $combo.Current.BoundingRectangle.Right) { $bounds.Left + $bounds.Width / 2 } else { $bounds.Right - 8 }
    Invoke-AppPoint $App $clickX ($bounds.Top + $bounds.Height / 2)
    $condition = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::ControlTypeProperty,
        [System.Windows.Automation.ControlType]::ListItem)
    $item = Wait-For {
        $active = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
        foreach ($parent in @($active, $root)) {
            foreach ($row in $parent.FindAll([System.Windows.Automation.TreeScope]::Descendants, $condition)) {
                if (-not $row.Current.IsOffscreen -and $row.Current.Name -match ('^' + [regex]::Escape($Part) + '(\s|$)')) {
                    return $row
                }
            }
        }
    } "The $Control popup did not list $Part."
    Start-Sleep -Milliseconds ([System.Windows.Forms.SystemInformation]::DoubleClickTime + 60)
    Invoke-AppButton $App $item -Physical
}

function Read-Dt4Project([string]$Path) {
    $zip = [IO.Compression.ZipFile]::OpenRead($Path)
    try {
        $read = {
            param($name)
            $reader = [IO.StreamReader]::new($zip.GetEntry($name).Open())
            try { $reader.ReadToEnd() } finally { $reader.Dispose() }
        }
        $all = & $read 'connectors.json' | ConvertFrom-Json
        $connector = @($all | Where-Object { $_.label -ceq 'C101' })
        if ($connector.Count -ne 1) { throw 'Expected exactly one saved C101.' }
        @{ Connector = $connector[0]; OtherConnectors = @($all | Where-Object { $_.label -cne 'C101' }); Wires = (& $read 'wires.json'); Library = (& $read 'library.json') }
    } finally { $zip.Dispose() }
}

function Start-Dt4Application([string]$Path) {
    $process = Start-Process -FilePath $Exe -ArgumentList ('"' + $Path + '"') -WorkingDirectory (Split-Path -Parent $Exe) -PassThru
    $null = $process.Handle
    try {
        $handle = Wait-For {
            $process.Refresh()
            if ($process.HasExited) { throw 'The portable executable exited during C3 startup.' }
            if ($process.MainWindowHandle -ne [IntPtr]::Zero -and $process.MainWindowTitle.Contains($PreviewName) -and
                $process.MainWindowTitle.Contains([IO.Path]::GetFileName($Path))) { $process.MainWindowHandle }
        } 'The packaged application did not open the requested C3 project.'
        $null = [TbhPro8Native]::SetForegroundWindow($handle)
        $null = Wait-For { [TbhPro8Native]::GetForegroundWindow() -eq $handle } 'The C3 project failed to take focus.'
        @{ Process = $process; Root = [System.Windows.Automation.AutomationElement]::FromHandle($handle) }
    } catch {
        if (-not $process.HasExited) { Stop-Process -Id $process.Id }
        throw
    }
}

function Hide-LayoutDock($App, $Root, [string]$Contents, [string]$Action) {
    if (-not (Find-AppControl $App $Root $Contents)) { return }
    Send-AppKeys $App '%v'
    $condition = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::ControlTypeProperty,
        [System.Windows.Automation.ControlType]::MenuItem)
    $entry = Wait-For {
        $active = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
        foreach ($parent in @($active, $Root)) {
            foreach ($item in $parent.FindAll([System.Windows.Automation.TreeScope]::Descendants, $condition)) {
                if (-not $item.Current.IsOffscreen -and $item.Current.Name -match $Action) { return $item }
            }
        }
    } "The View menu did not offer the $Contents dock toggle."
    Invoke-AppButton $App $entry -Physical
    $null = Wait-For { -not (Find-AppControl $App $Root $Contents) } "The $Contents dock remained visible."
}

function Find-Dt4LeftCanvasMark($Bounds, [double]$Scale) {
    # The leftmost drawing detail in this fixture is C101. Exclude the gray
    # workspace rulers and use the rendered screen when the maximized view is clipped.
    $left = [int]($Bounds.Left + 46 * $Scale)
    $top = [int]($Bounds.Top + 26 * $Scale)
    $width = [int]($Bounds.Right - $left - 10 * $Scale)
    $height = [int]($Bounds.Bottom - $top - 38 * $Scale)
    if ($width -le 0 -or $height -le 0) { return }
    $bitmap = [System.Drawing.Bitmap]::new($width, $height)
    $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
    try {
        $graphics.CopyFromScreen($left, $top, 0, 0, $bitmap.Size)
        for ($x = 0; $x -lt $width; $x++) {
            for ($y = 0; $y -lt $height; $y++) {
                $pixel = $bitmap.GetPixel($x, $y)
                $high = [Math]::Max($pixel.R, [Math]::Max($pixel.G, $pixel.B))
                $low = [Math]::Min($pixel.R, [Math]::Min($pixel.G, $pixel.B))
                if ($high -gt 100 -and ($high - $low) -gt 33) { return @{ X = $left + $x; Y = $top + $y } }
            }
        }
    } finally {
        $graphics.Dispose()
        $bitmap.Dispose()
    }
}

function Select-Dt4Layout($App, $Root, $Calibration) {
    # Reserve space for the canvas and Properties at either scale.
    Hide-LayoutDock $App $Root 'Project contents' '^Project$'
    Hide-LayoutDock $App $Root 'Problems' '^Problems(?: \(\d+\))?$'
    Invoke-AppButton $App (Wait-For { Find-AppControl $App $Root 'Layout' } 'The Layout tab is missing.') -Physical
    $view = Wait-For { Find-AppControl $App $Root 'Layout editor' } 'The Layout canvas is missing.'
    Send-AppKeys $App '^0'
    Start-Sleep -Milliseconds 200
    $bounds = Get-VisibleAppBounds $App $view
    if ($bounds.IsEmpty) { throw 'The Layout canvas is outside the desktop.' }
    $factor = [Math]::Min($bounds.Width / $Calibration.width, $bounds.Height / $Calibration.height)
    $x = $bounds.Left + $bounds.Width / 2 + $Calibration.offsetX * $factor
    $y = $bounds.Top + $bounds.Height / 2 + $Calibration.offsetY * $factor
    foreach ($delta in @(@(0,0), @(8,0), @(-8,0), @(0,8), @(0,-8), @(14,0), @(-14,0))) {
        Invoke-AppPoint $App ($x + $delta[0] * $factor) ($y + $delta[1] * $factor)
        Start-Sleep -Milliseconds 230
        if ((Find-AppControl $App $Root 'Layout item represents') -and (Find-AppControl $App $Root 'Housing variant')) { return }
    }
    $mark = Find-Dt4LeftCanvasMark $bounds $Calibration.scale
    if ($mark) {
        Write-Output "The clipped canvas placed the left drawing mark at ($($mark.X), $($mark.Y))."
        foreach ($delta in @(@(2,0), @(0,0), @(4,0), @(2,2), @(2,-2), @(6,0), @(-2,0), @(4,2), @(4,-2))) {
            Invoke-AppPoint $App ($mark.X + $delta[0]) ($mark.Y + $delta[1])
            Start-Sleep -Milliseconds 230
            if ((Find-AppControl $App $Root 'Layout item represents') -and (Find-AppControl $App $Root 'Housing variant')) { return }
        }
    }
    throw "The physical click at ($([int]$x), $([int]$y)) did not select the left C101 node."
}

function Verify-Dt4Layout {
    $calibration = Get-Content -Raw -LiteralPath $LayoutCalibration | ConvertFrom-Json
    $scaleLabel = [int][Math]::Round($calibration.scale * 100)
    $folder = Join-Path $env:RUNNER_TEMP "portable-129-dt4-$scaleLabel"
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $copy = Join-Path $folder 'CatalogReview128_DT4.tbh'
    $saved = Join-Path $folder 'DT4_Switched.tbh'
    Copy-Item -LiteralPath $LayoutFixture -Destination $copy -Force
    $original = Read-Dt4Project $copy
    if ($original.Connector.partNumber -cne 'DT06-4S' -or $original.Connector.bootPartNumber) { throw 'C3 must start with a standard, unbooted C101.' }
    $state = Start-Dt4Application $copy
    try {
        $app = $state.Process
        $root = $state.Root
        Select-Dt4Layout $app $root $calibration
        foreach ($action in @('Stay','Escape','Switch')) {
            Select-LayoutChoice $app $root 'Housing variant' 'DT06-4S-E008'
            $change = Wait-For { Find-AppControl $app $root 'Switch to DT06-4S-E008' } 'The E008 row did not open its confirmation.'
            $stay = Find-AppControl $app $root 'Stay with DT06-4S'
            if (-not $stay) { throw 'The confirmation did not identify the existing standard housing.' }
            if ($action -eq 'Stay') { Invoke-AppButton $app $stay -Physical }
            elseif ($action -eq 'Escape') { Send-AppKeys $app '{ESC}' }
            else {
                Save-AppScreenshot $app (Join-Path $Evidence "129-packaged-c3-confirmation-$scaleLabel.png") 'Switch housing variant?'
                Invoke-AppButton $app $change -Physical
            }
            $null = Wait-For { [TbhPro8Native]::GetForegroundWindow() -eq $app.MainWindowHandle } 'C3 confirmation did not return focus.'
            Send-AppKeys $app '^s'
            $expected = if ($action -eq 'Switch') { 'DT06-4S-E008' } else { 'DT06-4S' }
            $null = Wait-For { (Read-Dt4Project $copy).Connector.partNumber -ceq $expected } "The $action path did not save $expected."
        }
        $beforeBoot = Read-Dt4Project $copy
        if ($beforeBoot.Connector.bootPartNumber) { throw 'The adapter switch unexpectedly assigned a boot.' }
        Send-AppKeys $app '^z'
        Send-AppKeys $app '^s'
        $null = Wait-For { (Read-Dt4Project $copy).Connector.partNumber -ceq 'DT06-4S' } 'Undo did not restore the standard housing.'
        Send-AppKeys $app '^y'
        Send-AppKeys $app '^s'
        $null = Wait-For { (Read-Dt4Project $copy).Connector.partNumber -ceq 'DT06-4S-E008' } 'Redo did not restore the adapter.'
        Select-LayoutChoice $app $root 'Connector boot' 'RBT-DT4'
        Send-AppKeys $app '^+s'
        $null = Wait-For {
            $foreground = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
            $foreground.Current.Name -like 'Save*'
        } 'Save As did not open.'
        [System.Windows.Forms.Clipboard]::SetText($saved)
        Send-AppKeys $app '%n'
        Send-AppKeys $app '^a^v{ENTER}'
        $null = Wait-For { Test-Path -LiteralPath $saved } 'Save As did not write the C3 copy.'
        $actual = Read-Dt4Project $saved
        if ($actual.Connector.partNumber -cne 'DT06-4S-E008' -or $actual.Connector.bootPartNumber -cne 'RBT-DT4' -or
            $actual.Connector.notes -cne $original.Connector.notes -or $actual.Wires -cne $original.Wires -or
            (ConvertTo-Json -InputObject $actual.Connector.pins -Depth 8 -Compress) -cne (ConvertTo-Json -InputObject $original.Connector.pins -Depth 8 -Compress) -or
            (ConvertTo-Json -InputObject $actual.OtherConnectors -Depth 8 -Compress) -cne (ConvertTo-Json -InputObject $original.OtherConnectors -Depth 8 -Compress) -or
            $actual.Library -notmatch 'DT06-4S-E008') { throw 'The native Save As did not preserve the expected C101 data and library snapshot.' }
        Save-AppScreenshot $app (Join-Path $Evidence "129-packaged-c3-layout-$scaleLabel.png")
        if (-not $app.CloseMainWindow() -or -not $app.WaitForExit(5000)) { throw 'The first C3 application did not close normally.' }
        $state = Start-Dt4Application $saved
        $app = $state.Process
        $root = $state.Root
        Select-Dt4Layout $app $root $calibration
        Invoke-AppButton $app (Wait-For { Find-AppControl $app $root 'BOM' } 'Missing BOM tab.') -Physical
        Invoke-AppButton $app (Wait-For { Find-AppControl $app $root 'Parts' } 'Missing Parts BOM tab.') -Physical
        foreach ($number in @('DT06-4S-E008','RBT-DT4')) {
            $null = Wait-For { Find-AppControl $app $root $number } "The reopened BOM did not list $number."
        }
        Save-AppScreenshot $app (Join-Path $Evidence "129-packaged-c3-bom-$scaleLabel.png")
        "Offline staged EXE at ${scaleLabel}% exercised physical C101 and combo clicks, Stay, Escape, Switch, Undo/Redo, optional boot, Save As, restart, and the Parts BOM. Connectors, pins and wires checked in the saved project." |
            Tee-Object -FilePath (Join-Path $Evidence "129-packaged-c3-$scaleLabel.txt")
    } catch {
        if ($app -and -not $app.HasExited) {
            try { Save-AppScreenshot $app (Join-Path $Evidence "129-packaged-c3-failure-$scaleLabel.png") } catch { Write-Warning $_ }
        }
        throw
    } finally {
        if ($app -and -not $app.HasExited) {
            $null = $app.CloseMainWindow()
            if (-not $app.WaitForExit(3000)) { Stop-Process -Id $app.Id }
        }
    }
}

function Save-AppScreenshot([System.Diagnostics.Process]$App, [string]$Path, [string]$Title) {
    if ($Title) {
        $null = Wait-For {
            $active = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
            $active -and $active.Current.Name -ceq $Title
        } "The $Title dialog did not take focus for its screenshot."
        Start-Sleep -Milliseconds 220
    }
    $foreground = [TbhPro8Native]::GetForegroundWindow()
    [uint32]$owner = 0
    $null = [TbhPro8Native]::GetWindowThreadProcessId($foreground, [ref]$owner)
    if ($owner -ne $App.Id) { throw 'The screenshot window is not owned by the packaged application.' }
    $window = [System.Windows.Automation.AutomationElement]::FromHandle($foreground)
    $bounds = Get-VisibleAppBounds $App $window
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

function Find-AppControl(
    [System.Diagnostics.Process]$App,
    [System.Windows.Automation.AutomationElement]$MainWindow,
    [string]$Name
) {
    $item = Find-ByName $MainWindow $Name
    if ($item -and -not $item.Current.IsOffscreen) { return $item }
    $condition = [System.Windows.Automation.PropertyCondition]::new(
        [System.Windows.Automation.AutomationElement]::ProcessIdProperty, [int]$App.Id)
    $windows = [System.Windows.Automation.AutomationElement]::RootElement.FindAll(
        [System.Windows.Automation.TreeScope]::Children, $condition)
    foreach ($window in $windows) {
        $item = Find-ByName $window $Name
        if ($item -and -not $item.Current.IsOffscreen) { return $item }
    }
}

function Select-HelpTab(
    [System.Diagnostics.Process]$App,
    [System.Windows.Automation.AutomationElement]$MainWindow,
    [string]$Name
) {
    $tab = Wait-For { Find-AppControl $App $MainWindow $Name } "Help did not expose the $Name tab."
    $select = $null
    if ($tab.TryGetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern, [ref]$select)) {
        $select.Select()
    } else {
        Invoke-AppButton $App $tab
    }
}

function Show-ProductPicture([System.Diagnostics.Process]$App, $Root, [string]$Part) {
    Send-AppKeys $App '%e'
    Start-Sleep -Milliseconds 150
    Send-AppKeys $App 'l'
    $search = Wait-For {
        Find-AppControl $App $Root 'Search parts and sources'
    } 'The packaged Parts Library search did not open.'
    $search.SetFocus()
    Send-AppKeys $App '^a'
    Send-AppKeys $App $Part
    $row = Wait-For {
        Find-AppControl $App $Root $Part
    } "Parts Library did not show $Part in the staged application."
    # Qt's table cells can expose Invoke without selecting their row. Use the
    # displayed cell and check that the corresponding action became visible.
    Invoke-AppButton $App $row -Physical
    $button = Find-AppControl $App $Root 'Enlarge product picture'
    if (-not $button) {
        $table = Find-AppControl $App $Root 'Catalog results'
        if ($table) {
            $table.SetFocus()
            Send-AppKeys $App '^{HOME}'
            Send-AppKeys $App ' '
        }
        try {
            $button = Wait-For {
                Find-AppControl $App $Root 'Enlarge product picture'
            } "Parts Library did not expose the product picture button for $Part."
        } catch {
            Save-AppScreenshot $App (Join-Path $Evidence 'portable-product-selection-failure.png')
            throw
        }
    }
    Invoke-AppButton $App $button
    $null = Wait-For {
        $front = [TbhPro8Native]::GetForegroundWindow()
        $window = [System.Windows.Automation.AutomationElement]::FromHandle($front)
        $window.Current.ProcessId -eq $App.Id -and $window.Current.Name -like "Product picture*$Part"
    } "The packaged product picture did not open for $Part."
}

function Set-AppTheme([System.Diagnostics.Process]$App, [string]$Mnemonic) {
    Send-AppKeys $App '%v'
    Start-Sleep -Milliseconds 150
    Send-AppKeys $App 't'
    Start-Sleep -Milliseconds 150
    Send-AppKeys $App $Mnemonic
}

function Search-PortableCatalog([System.Diagnostics.Process]$App, $Search, [string]$Query) {
    $Search.SetFocus()
    Send-AppKeys $App '^a'
    Send-AppKeys $App $Query
}

function Select-PortableCatalogRow([System.Diagnostics.Process]$App, $Root, [string]$Number) {
    $row = Wait-For { Find-AppControl $App $Root $Number } "The staged catalog did not show $Number."
    Invoke-AppButton $App $row -Physical
}

function Verify-SplitCatalog([System.Diagnostics.Process]$App, $Root) {
    Set-AppTheme $App 'l'
    Send-AppKeys $App '%e'
    Start-Sleep -Milliseconds 150
    Send-AppKeys $App 'l'
    $search = Wait-For { Find-AppControl $App $Root 'Search parts and sources' } 'Parts Library did not open.'
    $expect = [ordered]@{ dtm = 34; dtm0 = 24; dtm04 = 12; dtm06 = 12; 'dtm04-4' = 1; 'dtm04-4P' = 1; dtm4 = 3 }
    if ($PreviewName -in @('CatalogReview1.27','CatalogReview1.28','CatalogReview1.29')) {
        $expect['dtm'] = 36
        $expect['dtm0'] = 25
        $expect['dtm06'] = 13
        $expect['dtm4'] = 4
        $expect['DTM06-4S-E007'] = 1
    }
    if ($PreviewName -in @('CatalogReview1.28','CatalogReview1.29')) {
        $expect['dtm'] = 61
        $expect['dtm0'] = 29
        $expect['dtm04'] = 13
        $expect['dtm06'] = 16
        $expect['DT06-2S-E008'] = 1
        $expect['DT06-4S-E008'] = 1
        $expect['WM-4P'] = 1
    }
    foreach ($query in $expect.Keys) {
        Search-PortableCatalog $App $search $query
        $count = $expect[$query]
        $display = if ($count -eq 1) { '1 match' } else { "$count matches" }
        $null = Wait-For {
            (Find-AppControl $App $Root $display) -or (Find-AppControl $App $Root "$count match(es)")
        } "The staged catalog did not show $count results for $query."
    }

    Search-PortableCatalog $App $search 'DTM04-4P'
    Select-PortableCatalogRow $App $Root 'DTM04-4P'
    $null = Wait-For { Find-AppControl $App $Root 'Enlarge verified pinout' } 'The DTM pinout did not appear.'
    Save-AppScreenshot $App (Join-Path $Evidence '22-packaged-dtm-light.png')
    $ellipsis = [char]0x2026
    $attach = Wait-For { Find-AppControl $App $Root "Choose local photo$ellipsis" } 'The local photo action did not appear.'
    Invoke-AppButton $App $attach -Physical
    $null = Wait-For {
        $window = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
        $window.Current.Name -like 'Choose photo of DTM04-4P*'
    } 'The file picker did not open for DTM04-4P.'
    [System.Windows.Forms.Clipboard]::SetText($LocalPhoto)
    Send-AppKeys $App '%n'
    Send-AppKeys $App '^v'
    Send-AppKeys $App '{ENTER}'
    $photo = Wait-For { Find-AppControl $App $Root 'Enlarge product photo' } 'The exact local DTM photo did not decode.'
    $pinout = Wait-For { Find-AppControl $App $Root 'Enlarge verified pinout' } 'Attaching the photo removed the DTM pinout.'
    if ($photo.Current.BoundingRectangle.Left -ge $pinout.Current.BoundingRectangle.Left -and
        $photo.Current.BoundingRectangle.Top -ge $pinout.Current.BoundingRectangle.Top) {
        throw 'The DTM photo is neither left of nor above its pinout.'
    }
    Invoke-AppButton $App $photo -Physical
    $null = Wait-For {
        $window = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
        $window.Current.Name -like 'Product photo*DTM04-4P'
    } 'The packaged photo did not enlarge independently.'
    Send-AppKeys $App '{ESC}'
    $null = Wait-For { Find-AppControl $App $Root 'Remove photo' } 'Closing the photo lost the selected DTM row.'
    Search-PortableCatalog $App $search 'no-review126-parts'
    $null = Wait-For {
        -not (Find-AppControl $App $Root 'Enlarge product photo') -and
        -not (Find-AppControl $App $Root 'Enlarge verified pinout')
    } 'The empty search retained a stale connector picture.'
    Search-PortableCatalog $App $search 'DTM04-4P'
    Select-PortableCatalogRow $App $Root 'DTM04-4P'
    $remove = Wait-For { Find-AppControl $App $Root 'Remove photo' } 'The exact local photo association was lost.'
    Invoke-AppButton $App $remove -Physical
    $null = Wait-For {
        -not (Find-AppControl $App $Root 'Enlarge product photo') -and (Find-AppControl $App $Root 'Enlarge verified pinout')
    } 'Removing the local image also removed its independent pinout.'
    Send-AppKeys $App '{ESC}'

    Set-AppTheme $App 'd'
    Send-AppKeys $App '%e'
    Start-Sleep -Milliseconds 150
    Send-AppKeys $App 'l'
    $search = Wait-For { Find-AppControl $App $Root 'Search parts and sources' } 'Parts Library did not reopen.'
    Search-PortableCatalog $App $search 'DTM04-4P'
    Select-PortableCatalogRow $App $Root 'DTM04-4P'
    $pinout = Wait-For { Find-AppControl $App $Root 'Enlarge verified pinout' } 'The DTM pinout did not appear in dark theme.'
    Save-AppScreenshot $App (Join-Path $Evidence '23-packaged-dtm-dark.png')
    Invoke-AppButton $App $pinout -Physical
    $null = Wait-For {
        $window = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
        $window.Current.Name -like 'Documented connector pinout*DTM04-4P'
    } 'The packaged DTM pinout did not enlarge independently.'
    Save-AppScreenshot $App (Join-Path $Evidence '24-packaged-dtm-pinout.png')
    Send-AppKeys $App '{ESC}'
    Search-PortableCatalog $App $search 'HDP26-24-91SN-P064'
    Select-PortableCatalogRow $App $Root 'HDP26-24-91SN-P064'
    $null = Wait-For { Find-AppControl $App $Root 'Pinout status' } 'The unknown pinout state was not displayed.'
    if (Find-AppControl $App $Root 'Enlarge verified pinout') { throw 'The unverified P064 pinout was enabled.' }
    Save-AppScreenshot $App (Join-Path $Evidence '25-packaged-hdp20-unavailable.png')
    Search-PortableCatalog $App $search '151-01493'
    Select-PortableCatalogRow $App $Root '151-01493'
    $null = Wait-For {
        (Find-AppControl $App $Root 'Product photo status') -and -not (Find-AppControl $App $Root 'Pinout status')
    } 'The clamp failed to use a standalone product-photo pane.'
    Save-AppScreenshot $App (Join-Path $Evidence '26-packaged-clamp-photo-state.png')
    if ($PreviewName -in @('CatalogReview1.28','CatalogReview1.29')) {
        Search-PortableCatalog $App $search 'DT06-4S-E008'
        Select-PortableCatalogRow $App $Root 'DT06-4S-E008'
        $face = Wait-For { Find-AppControl $App $Root 'Enlarge verified pinout' } 'The verified E008 wire-entry view did not appear.'
        Invoke-AppButton $App $face -Physical
        $null = Wait-For {
            $window = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
            $window.Current.Name -like 'Documented connector pinout*DT06-4S-E008'
        } 'The verified E008 view did not enlarge.'
        Save-AppScreenshot $App (Join-Path $Evidence '27-packaged-dt4-e008-pinout.png')
        Send-AppKeys $App '{ESC}'
    }
    'Staged EXE with outbound network blocked passed all seven search counts, selected and enlarged the exact local DTM04-4P photo, enlarged its independent verified wire-entry view, cleared stale results and removed the photo. Supplier photo pixels excluded from shared screenshots.' |
        Tee-Object -FilePath (Join-Path $Evidence 'packaged-photo-search-verification.txt')
    if ($PreviewName -eq 'CatalogReview1.29') {
        Verify-OfflinePhotoBatch $App $Root $search
    }
    Send-AppKeys $App '{ESC}'
    Set-AppTheme $App 's'
}

function Verify-OfflinePhotoBatch([System.Diagnostics.Process]$App, $Root, $Search) {
    $folder = Join-Path $env:RUNNER_TEMP 'portable-private-photo-batch'
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    $manifest = Join-Path $folder 'catalog-photos.json'
    Copy-Item -LiteralPath $LocalPhoto -Destination (Join-Path $folder 'DTM04-4P.jpg')
    Copy-Item -LiteralPath $SecondLocalPhoto -Destination (Join-Path $folder 'WM-4P.jpg')
    $parts = @(
        @{ category = 'connectors'; partNumber = 'DTM04-4P'; view = 'mating' },
        @{ category = 'contacts-seals-plugs'; partNumber = 'WM-4P'; view = 'three-quarter' }
    )
    foreach ($part in $parts) {
        $part.manufacturer = 'TE Connectivity'
        $part.file = "$($part.partNumber).jpg"
        $part.sha256 = (Get-FileHash -LiteralPath (Join-Path $folder $part.file)).Hash
        $part.credit = 'BuyDeutsch'
        $part.sourceUrl = 'https://www.buydeutsch.com/products/' + $part.partNumber.ToLowerInvariant()
        $part.permission = 'personal-use'
        $part.scope = 'Private developer demonstration. No redistribution.'
    }
    @{ version = 1; photos = $parts } | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $manifest -Encoding Ascii
    $null = Wait-For { Find-AppControl $App $Root 'Search parts and sources' } 'Parts Library lost focus before photo import.'
    $update = Wait-For { Find-AppControl $App $Root 'Update Library' } 'Missing Update Library button.'
    Invoke-AppButton $App $update -Physical
    $submenu = Wait-For { Find-AppControl $App $Root 'Install Product Photos' } 'Missing Install Product Photos submenu.'
    Invoke-AppButton $App $submenu -Physical
    $ellipsis = [char]0x2026
    $choose = Wait-For { Find-AppControl $App $Root "Choose photo manifest$ellipsis" } 'Missing photo manifest action.'
    Invoke-AppButton $App $choose -Physical
    $null = Wait-For {
        $foreground = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
        $foreground.Current.Name -like 'Choose local photo manifest*'
    } 'The local photo manifest picker did not open.'
    [System.Windows.Forms.Clipboard]::SetText($manifest)
    Send-AppKeys $App '%n'
    Send-AppKeys $App '^v'
    Send-AppKeys $App '{ENTER}'
    $apply = Wait-For {
        if (Find-AppControl $App $Root 'Photo batch decisions') { Find-AppControl $App $Root 'Apply' }
    } 'The local batch did not open its exact-part review.'
    Save-AppScreenshot $App (Join-Path $Evidence '129-packaged-photo-batch-review.png') 'Review product photo batch'
    Invoke-AppButton $App $apply -Physical
    foreach ($part in $parts) {
        Search-PortableCatalog $App $search $part.partNumber
        Select-PortableCatalogRow $App $Root $part.partNumber
        $photo = Wait-For { Find-AppControl $App $Root 'Enlarge product photo' } "The offline batch did not attach $($part.partNumber)."
        Invoke-AppButton $App $photo -Physical
        $null = Wait-For {
            $foreground = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
            $foreground.Current.Name -like "Product photo*$($part.partNumber)"
        } "The installed $($part.partNumber) photograph did not enlarge."
        Send-AppKeys $App '{ESC}'
        $remove = Wait-For { Find-AppControl $App $Root 'Remove batch photos' } 'The installed photo has no removal action.'
        Invoke-AppButton $App $remove -Physical
        $null = Wait-For { -not (Find-AppControl $App $Root 'Enlarge product photo') } 'Removing batch photos did not clear this part.'
    }
    'The offline packaged application installed, enlarged and removed two exact private photos in Connectors and Contacts, Seals & Plugs. Only the review table was captured for distribution.' |
        Tee-Object -FilePath (Join-Path $Evidence '129-packaged-photo-batch.txt')
}

$Exe = (Resolve-Path -LiteralPath $Exe).Path
$Blank = (Resolve-Path -LiteralPath $Blank).Path
# Use only the runtime plugin paths from the portable folder.
[Environment]::SetEnvironmentVariable('QT_PLUGIN_PATH', $null, 'Process')
[Environment]::SetEnvironmentVariable('QT_QPA_PLATFORM_PLUGIN_PATH', $null, 'Process')
if ($LayoutOnly) {
    Verify-Dt4Layout
    exit
}
if ($PreviewName -in @('CatalogReview1.26','CatalogReview1.27','CatalogReview1.28','CatalogReview1.29')) {
    if (-not $LocalPhoto) { throw 'Supply the reviewed exact local product photo for the offline check.' }
    $LocalPhoto = (Resolve-Path -LiteralPath $LocalPhoto).Path
}
$definition = Get-Content -Raw -LiteralPath $DeviceDefinition | ConvertFrom-Json
$copyDir = Join-Path $env:RUNNER_TEMP 'pro8-packaged-workflow'
New-Item -ItemType Directory -Force -Path $copyDir | Out-Null
$copy = Join-Path $copyDir 'Portable_Pro8_Check.tbh'
Copy-Item -LiteralPath $Blank -Destination $copy
$originalHash = (Get-FileHash -LiteralPath $Blank).Hash
$copyHash = (Get-FileHash -LiteralPath $copy).Hash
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
    if ($PreviewName -in @('CatalogReview1.24','CatalogReview1.25','CatalogReview1.26','CatalogReview1.27','CatalogReview1.28','CatalogReview1.29')) {
        # F1 opens the same Help dialog as the direct menu actions exercised
        # by the Qt test. Use the visible tabs rather than menu mnemonic timing.
        Send-AppKeys $app '{F1}'
        Select-HelpTab $app $root 'Error Codes'
        $search = Wait-For {
            Find-AppControl $app $root 'Search error codes'
        } 'The Error Codes tab did not expose the search in the packaged application.'
        $search.SetFocus()
        Send-AppKeys $app '107'
        $null = Wait-For {
            $value = $null
            $search.TryGetCurrentPattern([System.Windows.Automation.ValuePattern]::Pattern, [ref]$value) -and
                $value.Current.Value -eq '107'
        } 'Typing 107 did not update the packaged Error Codes search.'
        Save-AppScreenshot $app (Join-Path $Evidence '12-packaged-error-codes.png')
        Select-HelpTab $app $root 'Best Workflow Practices'
        $null = Wait-For {
            Find-AppControl $app $root 'Best Workflow Practices walkthrough'
        } 'The Best Workflow Practices tab did not become visible in the packaged application.'
        Save-AppScreenshot $app (Join-Path $Evidence '13-packaged-best-workflow.png')
        Send-AppKeys $app '{ESC}'
    }
    if ($PreviewName -eq 'CatalogReview1.25') {
        Set-AppTheme $app 'l'
        Show-ProductPicture $app $root '151-01493'
        Save-AppScreenshot $app (Join-Path $Evidence '18-packaged-clamp-light.png')
        Send-AppKeys $app '{ESC}'
        Send-AppKeys $app '{ESC}'
        Set-AppTheme $app 'd'
        Show-ProductPicture $app $root '151-01493'
        Save-AppScreenshot $app (Join-Path $Evidence '19-packaged-clamp-dark.png')
        Send-AppKeys $app '{ESC}'
        Send-AppKeys $app '{ESC}'
        Show-ProductPicture $app $root 'JS-12-00'
        Save-AppScreenshot $app (Join-Path $Evidence '20-packaged-jiffy-dark.png')
        Send-AppKeys $app '{ESC}'
        Send-AppKeys $app '{ESC}'
        Set-AppTheme $app 's'
        Write-Output 'The staged Parts Library opened the exact clamp and the Jiffy housing exterior.'
    }
    if ($PreviewName -in @('CatalogReview1.26','CatalogReview1.27','CatalogReview1.28','CatalogReview1.29')) {
        Verify-SplitCatalog $app $root
    }
} finally {
    if (-not $app.HasExited) {
        $null = $app.CloseMainWindow()
        if (-not $app.WaitForExit(3000)) { Stop-Process -Id $app.Id }
    }
}
