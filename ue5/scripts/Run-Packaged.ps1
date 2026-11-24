[CmdletBinding()]
param(
    # Packaged Song2Concert.exe. Defaults to the newest archive under .ue5-local/packages.
    [string] $Executable,
    [int] $Seconds = 25,
    [int] $ResX = 1280,
    [int] $ResY = 720,
    [int] $CloseTimeoutSeconds = 90,
    # Game-window captures taken $ShotInterval seconds apart, starting after $Seconds
    [int] $Shots = 1,
    [double] $ShotInterval = 1.0,
    # Startup console commands (UE -ExecCmds, comma separated)
    [string] $ExecCmds = 'HighResShot 1',
    [string[]] $ExtraArgs = @()
)

$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path

if (-not $Executable) {
    $newest = Get-ChildItem -LiteralPath (Join-Path $workspace '.ue5-local\packages') -Directory |
        Where-Object { Get-ChildItem -LiteralPath $_.FullName -Filter 'Song2Concert.exe' -File -Recurse } |
        Sort-Object LastWriteTime -Descending | Select-Object -First 1
    $exe = if ($newest) {
        Get-ChildItem -LiteralPath $newest.FullName -Filter 'Song2Concert.exe' -File -Recurse |
            Sort-Object { $_.FullName.Length } | Select-Object -First 1
    }
    if (-not $exe) { throw 'No packaged Song2Concert.exe under .ue5-local\packages' }
    $Executable = $exe.FullName
}
$Executable = (Resolve-Path -LiteralPath $Executable).Path
$packageRoot = Split-Path $Executable
$outDir = Join-Path $workspace ".ue5-local\runs\$(Get-Date -Format 'yyyyMMdd-HHmmss')"
New-Item -ItemType Directory -Path $outDir | Out-Null

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class S2CWin {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
[void][S2CWin]::SetProcessDPIAware()

# No -log: it opens a console window that becomes the process main window. The packaged
# Development build writes Saved\Logs\Song2Concert.log regardless. HighResShot is taken in-engine
# from the first rendered frames; PrintWindow below captures only the game window's own content,
# never whatever else is on screen.
$launchArgs = @('-windowed', "-ResX=$ResX", "-ResY=$ResY", "-ExecCmds=`"$ExecCmds`"") + $ExtraArgs
Write-Host "Launching $Executable $($launchArgs -join ' ')"
$proc = Start-Process -FilePath $Executable -ArgumentList $launchArgs -PassThru
$null = $proc.Handle  # keep a handle so ExitCode is readable after exit
$started = Get-Date
Start-Sleep -Seconds $Seconds

# Song2Concert.exe is a bootstrap; a content-only project runs Engine\Binaries\Win64\UnrealGame.exe
# from the same package, so pick the windowed process whose image lives under the package root.
$game = Get-Process | Where-Object {
    $_.MainWindowHandle -ne 0 -and $_.Path -and $_.Path.StartsWith($packageRoot, [StringComparison]::OrdinalIgnoreCase)
} | Select-Object -First 1
if ($game) {
    $null = $game.Handle
    Write-Host "Game window '$($game.MainWindowTitle)' pid $($game.Id) image $($game.Path)"
    $r = New-Object S2CWin+RECT
    [void][S2CWin]::GetClientRect($game.MainWindowHandle, [ref]$r)
    for ($n = 0; $r.R -gt 0 -and $r.B -gt 0 -and $n -lt [Math]::Max(1, $Shots); $n++) {
        if ($n -gt 0) { Start-Sleep -Milliseconds ([int]($ShotInterval * 1000)) }
        $bmp = New-Object System.Drawing.Bitmap $r.R, $r.B
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $hdc = $g.GetHdc()
        $ok = [S2CWin]::PrintWindow($game.MainWindowHandle, $hdc, 3)  # PW_CLIENTONLY | PW_RENDERFULLCONTENT
        $g.ReleaseHdc($hdc); $g.Dispose()
        $name = if ($Shots -le 1) { 'printwindow.png' } else { 'printwindow-{0:D2}.png' -f $n }
        $shot = Join-Path $outDir $name
        $bmp.Save($shot, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
        Write-Host ("PrintWindow ok=$ok at {0:N1} s -> $shot" -f ((Get-Date) - $started).TotalSeconds)
    }
    [void]$game.CloseMainWindow()
    $closeAt = Get-Date
    if (-not $game.WaitForExit($CloseTimeoutSeconds * 1000)) { Write-Warning "Game did not exit $CloseTimeoutSeconds s after close request; killing."; $game.Kill() }
    Write-Host ("Exit took {0:N1} s after close request" -f ((Get-Date) - $closeAt).TotalSeconds)
    $game.WaitForExit()
    Write-Host "Game process exit code: $($game.ExitCode)"
} else {
    Write-Warning 'No Song2Concert game window found.'
}
if (-not $proc.HasExited) { [void]$proc.WaitForExit(20000) }
if ($proc.HasExited) { Write-Host "Bootstrap process exit code: $($proc.ExitCode)" }

Get-ChildItem -LiteralPath $packageRoot -Filter '*.png' -File -Recurse |
    Where-Object { $_.FullName -like '*\Saved\Screenshots\*' -and $_.LastWriteTime -ge $started } |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $outDir "engine-$($_.Name)"); Write-Host "Engine screenshot: $($_.FullName)" }

$gameLog = Get-ChildItem -LiteralPath $packageRoot -Filter 'Song2Concert.log' -File -Recurse |
    Where-Object { $_.LastWriteTime -ge $started } | Select-Object -First 1
if ($gameLog) {
    Copy-Item -LiteralPath $gameLog.FullName -Destination (Join-Path $outDir 'Song2Concert.log')
    Write-Host "Game log: $($gameLog.FullName)"
    Select-String -LiteralPath $gameLog.FullName -Pattern 'LogLoad: LoadMap|Took .* seconds to LoadMap|RHI|D3D12.*Adapter|Error:|Fatal|Exit|Shutdown' |
        Select-Object -First 30 | ForEach-Object { $_.Line }
} else {
    Write-Warning "No fresh Song2Concert.log under $packageRoot"
}
Write-Host "Run output: $outDir"
