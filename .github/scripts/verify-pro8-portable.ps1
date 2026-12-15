# SPDX-License-Identifier: GPL-3.0-or-later
# Drive the staged EXE on the disposable Windows CI desktop with a copied fixture.
param(
    [Parameter(Mandatory)][string]$Exe,
    [Parameter(Mandatory)][string]$Blank,
    [Parameter(Mandatory)][string]$PreviewName,
    [Parameter(Mandatory)][string]$DeviceDefinition,
    [Parameter(Mandatory)][string]$Evidence,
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

function Verify-ConnectorCatalog([System.Diagnostics.Process]$App, $Root) {
    $expect = [ordered]@{ dtm = 86; dtm0 = 32; dtm04 = 13; dtm06 = 19; 'dtm04-4' = 1; 'dtm04-4P' = 1; dtm4 = 4 }
    if ($PreviewName -eq 'CatalogReview1.35') { $expect['dtm'] = 88 }
    foreach ($theme in @('l', 'd')) {
        Set-AppTheme $App $theme
        Send-AppKeys $App '%e'
        Start-Sleep -Milliseconds 150
        Send-AppKeys $App 'l'
        $search = Wait-For { Find-AppControl $App $Root 'Search parts and sources' } 'Parts Library did not open.'
        if ($theme -eq 'l') {
            foreach ($query in $expect.Keys) {
                Search-PortableCatalog $App $search $query
                $count = $expect[$query]
                $display = if ($count -eq 1) { '1 match' } else { "$count matches" }
                $null = Wait-For {
                    (Find-AppControl $App $Root $display) -or (Find-AppControl $App $Root "$count match(es)")
                } "The staged catalog did not show $count results for $query."
            }
            $null = Wait-For { Find-AppControl $App $Root 'Bootability filter' } 'The packaged catalog lacks the Bootable filter.'
            if ($PreviewName -in @('CatalogReview1.33', 'CatalogReview1.34', 'CatalogReview1.35')) {
                Search-PortableCatalog $App $search 'E30'
                $null = Wait-For {
                    (Find-AppControl $App $Root '61131378419') -and (Find-AppControl $App $Root '61131378417')
                } 'The packaged catalog did not show both E30 housings.'
                Save-AppScreenshot $App (Join-Path $Evidence '133-packaged-bmw-e30.png')
                Search-PortableCatalog $App $search 'HELUKABEL'
                $null = Wait-For { Find-AppControl $App $Root 'Catalog results' } 'The packaged wire inventory was unavailable.'
                Save-AppScreenshot $App (Join-Path $Evidence '133-packaged-wire-catalog.png')
            }
            if ($PreviewName -in @('CatalogReview1.34', 'CatalogReview1.35')) {
                foreach ($entry in @(@{ Query = 'M22759/18'; Count = 260 }, @{ Query = 'M22759/32'; Count = 592 })) {
                    Search-PortableCatalog $App $search $entry.Query
                    $count = $entry.Count
                    $null = Wait-For {
                        (Find-AppControl $App $Root "$count matches") -or (Find-AppControl $App $Root "$count match(es)")
                    } "The packaged catalog did not show $count results for $($entry.Query)."
                }
                Search-PortableCatalog $App $search 'M22759/32-20-29'
                Select-PortableCatalogRow $App $Root 'M22759/32-20-29'
                Save-AppScreenshot $App (Join-Path $Evidence '134-packaged-m22759-specifications.png')
            }
            if ($PreviewName -eq 'CatalogReview1.35') {
                foreach ($entry in @(@{Query='202K132-25-0'; Article='878495-000'}, @{Query='462A011-25-0'; Article='820055-000'}, @{Query='NB16012001'; Article='NB16012001'})) {
                    Search-PortableCatalog $App $search $entry.Query
                    Select-PortableCatalogRow $App $Root $entry.Article
                    Save-AppScreenshot $App (Join-Path $Evidence "135-packaged-$($entry.Article).png")
                }
            }
        }

        $number = if ($theme -eq 'l') { 'DTM06-4S' } else { 'DTM04-4P' }
        Search-PortableCatalog $App $search $number
        Select-PortableCatalogRow $App $Root $number
        $face = Wait-For { Find-AppControl $App $Root 'Enlarge verified pinout' } "The pinout for $number did not appear."
        if (Find-AppControl $App $Root 'Product photo status') { throw 'A legacy photo pane appeared.' }
        $name = if ($theme -eq 'l') { 'plug-light' } else { 'mate-dark' }
        Save-AppScreenshot $App (Join-Path $Evidence "130-packaged-dtm-$name.png")
        Invoke-AppButton $App $face -Physical
        $null = Wait-For {
            $window = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
            $window.Current.Name -like "Documented connector pinout*$number"
        } "The staged pinout for $number did not enlarge."
        Save-AppScreenshot $App (Join-Path $Evidence "130-packaged-dtm-$name-pinout.png")
        Send-AppKeys $App '{ESC}'
        Search-PortableCatalog $App $search 'no-review130-parts'
        $null = Wait-For { -not (Find-AppControl $App $Root 'Enlarge verified pinout') } 'The empty search retained a stale pinout.'
        if ($theme -eq 'd') {
            Search-PortableCatalog $App $search 'HDP26-24-91SN-P064'
            Select-PortableCatalogRow $App $Root 'HDP26-24-91SN-P064'
            $null = Wait-For { Find-AppControl $App $Root 'Pinout status' } 'The P064 pinout status was missing.'
            $null = Wait-For { Find-AppControl $App $Root 'Enlarge insert reference' } 'The P064 rear insert reference was missing.'
            if (Find-AppControl $App $Root 'Enlarge verified pinout') { throw 'The P064 insert was promoted to a verified housing face.' }
            # Preserve the file name consumed by the portable artifact check.
            Save-AppScreenshot $App (Join-Path $Evidence '130-packaged-hdp20-unverified.png')
        }
        if ($PreviewName -in @('CatalogReview1.33', 'CatalogReview1.34', 'CatalogReview1.35')) {
            Search-PortableCatalog $App $search '8STA61620PN'
            Select-PortableCatalogRow $App $Root '8STA61620PN'
            $eaton = Wait-For { Find-AppControl $App $Root 'Enlarge verified pinout' } 'The Eaton 16-20 pinout was unavailable.'
            Invoke-AppButton $App $eaton -Physical
            $null = Wait-For {
                $window = [System.Windows.Automation.AutomationElement]::FromHandle([TbhPro8Native]::GetForegroundWindow())
                $window.Current.Name -like 'Documented connector pinout*8STA61620PN'
            } 'The Eaton 16-20 pinout did not enlarge.'
            Save-AppScreenshot $App (Join-Path $Evidence "133-packaged-eaton-$theme.png")
            Send-AppKeys $App '{ESC}'
        }
        Send-AppKeys $App '{ESC}'
    }
    Set-AppTheme $App 's'
    'Packaged Windows catalog passed the seven stock DTM search counts, Bootability filter visibility, both exact DTM wire-entry enlargements, light and dark themes, stale result clearing and the P064 insert-only reference with app outbound traffic blocked.' |
        Tee-Object -FilePath (Join-Path $Evidence '130-packaged-catalog.txt')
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
    & {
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
    Verify-ConnectorCatalog $app $root
} finally {
    if (-not $app.HasExited) {
        $null = $app.CloseMainWindow()
        if (-not $app.WaitForExit(3000)) { Stop-Process -Id $app.Id }
    }
}
