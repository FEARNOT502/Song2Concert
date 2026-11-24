[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $EngineRoot,
    # Map to open, e.g. /Game/Dev/SeatTest. Uncooked maps work because this runs the editor binary.
    [Parameter(Mandatory)] [string] $Map,
    [Parameter(Mandatory)] [string] $Name,
    # Console commands run at startup, comma separated (UE -ExecCmds syntax).
    [string] $ExecCmds = '',
    [int] $Seconds = 25,
    [int] $ResX = 1280,
    [int] $ResY = 720,
    [string] $OutDir,
    [string[]] $ExtraArgs = @()
)

$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$project = Join-Path $workspace 'ue5\Song2Concert.uproject'
$editor = Join-Path (Resolve-Path -LiteralPath $EngineRoot).Path 'Engine\Binaries\Win64\UnrealEditor.exe'
if (-not $OutDir) { $OutDir = Join-Path $workspace ".ue5-local\captures\$(Get-Date -Format 'yyyyMMdd-HHmmss')" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

Add-Type -AssemblyName System.Drawing
if (-not ('S2CCap' -as [type])) {
    Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class S2CCap {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
'@
}
[void][S2CCap]::SetProcessDPIAware()

$launchArgs = @("`"$project`"", $Map, '-game', '-windowed', "-ResX=$ResX", "-ResY=$ResY", '-nosplash', '-nop4', "-log=$Name.log")
if ($ExecCmds) { $launchArgs += "-ExecCmds=`"$ExecCmds`"" }
$launchArgs += $ExtraArgs
Write-Host "Launching UnrealEditor -game $Map ($Name)"
$proc = Start-Process -FilePath $editor -ArgumentList $launchArgs -PassThru
$null = $proc.Handle
Start-Sleep -Seconds $Seconds

$proc.Refresh()
if ($proc.HasExited) { throw "Editor exited early with $($proc.ExitCode)" }
$hwnd = $proc.MainWindowHandle
if ($hwnd -eq 0) { throw 'No game window' }
$r = New-Object S2CCap+RECT
[void][S2CCap]::GetClientRect($hwnd, [ref]$r)
$bmp = New-Object System.Drawing.Bitmap $r.R, $r.B
$g = [System.Drawing.Graphics]::FromImage($bmp)
$hdc = $g.GetHdc()
$ok = [S2CCap]::PrintWindow($hwnd, $hdc, 3)  # PW_CLIENTONLY | PW_RENDERFULLCONTENT: this window only
$g.ReleaseHdc($hdc); $g.Dispose()
$shot = Join-Path $OutDir "$Name.png"
$bmp.Save($shot, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
Write-Host "Captured ($ok) $shot  [$($r.R)x$($r.B)]"

[void]$proc.CloseMainWindow()
if (-not $proc.WaitForExit(90000)) { Write-Warning 'Editor did not exit; killing.'; $proc.Kill(); $proc.WaitForExit() }
Write-Host "Exit code: $($proc.ExitCode)"
$log = Join-Path $workspace "ue5\Saved\Logs\$Name.log"
if (Test-Path -LiteralPath $log) {
    Copy-Item -LiteralPath $log -Destination $OutDir
    Select-String -LiteralPath $log -Pattern 'LoadMap:|Took .* LoadMap|Error:' | Select-Object -First 10 | ForEach-Object { $_.Line }
}
Write-Host "Output: $OutDir"
