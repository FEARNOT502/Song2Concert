[CmdletBinding()]
param(
    # Packaged Song2Concert.exe. Defaults to the newest archive under .ue5-local/packages.
    [string] $Executable,
    [string] $Wav = '.ue5-local\test-audio\tagged-ko.wav',
    [int] $WarmupSeconds = 32,
    # Each step: 'shot:<name>', 'key:<vk hex>', 'click:<x>,<y>' (client px), 'move:<x>,<y>', 'wait:<ms>'
    [string[]] $Steps = @('click:60,938', 'move:960,420', 'wait:700', 'shot:00-desk-open',
        'key:31', 'wait:900', 'shot:01-intro', 'key:C0', 'wait:900', 'shot:02-auto'),
    [string[]] $ExtraArgs = @()
)
# Plays a test WAV in the packaged app and sends real keyboard and mouse input to its window,
# capturing the client area between steps. 0x31 is the 1 key; 0xC0 (VK_OEM_3) is the backtick key.

$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if (-not $Executable) {
    $newest = Get-ChildItem -LiteralPath (Join-Path $workspace '.ue5-local\packages') -Directory |
        Where-Object { Test-Path (Join-Path $_.FullName 'Windows\Song2Concert.exe') } |
        Sort-Object Name -Descending | Select-Object -First 1
    $Executable = Join-Path $newest.FullName 'Windows\Song2Concert.exe'
}
$Executable = (Resolve-Path -LiteralPath $Executable).Path
$packageRoot = Split-Path $Executable
$wavPath = (Resolve-Path -LiteralPath (Join-Path $workspace $Wav)).Path
$outDir = Join-Path $workspace ".ue5-local\captures\ui\keys-$(Get-Date -Format 'yyyyMMdd-HHmmss')"
New-Item -ItemType Directory -Path $outDir | Out-Null
$profileDir = Join-Path $outDir 'profile'

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class S2CInput {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, UIntPtr e);
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint f, UIntPtr e);
    [DllImport("user32.dll")] public static extern uint MapVirtualKey(uint code, uint type);
}
'@
[void][S2CInput]::SetProcessDPIAware()

$launchArgs = @('-windowed', '-ResX=1920', '-ResY=1080', '-ExecCmds="r.SetRes 1920x1080w"', '-nosplash', '-ForceRes', '-WinX=40', '-WinY=40',
    "-S2CPlay=$wavPath", "-UserDir=$profileDir", "-abslog=$(Join-Path $outDir 'game.log')") + $ExtraArgs
Write-Host "Launching $Executable $($launchArgs -join ' ')"
$proc = Start-Process -FilePath $Executable -ArgumentList $launchArgs -PassThru
Start-Sleep -Seconds $WarmupSeconds
$game = Get-Process | Where-Object { $_.MainWindowHandle -ne 0 -and $_.Path -and $_.Path.StartsWith($packageRoot, [StringComparison]::OrdinalIgnoreCase) } | Select-Object -First 1
if (-not $game) { throw 'No game window.' }
$hwnd = $game.MainWindowHandle

function Get-ScreenPoint([int] $X, [int] $Y) {
    $p = New-Object S2CInput+POINT
    $p.X = $X; $p.Y = $Y
    [void][S2CInput]::ClientToScreen($hwnd, [ref]$p)
    return $p
}
function Save-Shot([string] $Name) {
    $r = New-Object S2CInput+RECT
    [void][S2CInput]::GetClientRect($hwnd, [ref]$r)
    $bmp = New-Object System.Drawing.Bitmap $r.R, $r.B
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $hdc = $g.GetHdc()
    [void][S2CInput]::PrintWindow($hwnd, $hdc, 3)
    $g.ReleaseHdc($hdc); $g.Dispose()
    $bmp.Save((Join-Path $outDir "$Name.png"), [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    Write-Host "shot $Name ($($r.R)x$($r.B))"
}

# Windows only lets a process that last received input take the foreground: a bare Alt tap first.
function Enter-Foreground {
    for ($try = 0; $try -lt 5 -and [S2CInput]::GetForegroundWindow() -ne $hwnd; $try++) {
        [S2CInput]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero)
        [S2CInput]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
        [void][S2CInput]::SetForegroundWindow($hwnd)
        Start-Sleep -Milliseconds 300
    }
    # input must never land in another window
    if ([S2CInput]::GetForegroundWindow() -ne $hwnd) { $game.CloseMainWindow() | Out-Null; throw 'The game window could not take the foreground.' }
}
Enter-Foreground
foreach ($step in $Steps) {
    if ($step -match '^(click|key|move):') { Enter-Foreground }
    $kind, $arg = $step -split ':', 2
    switch ($kind) {
        'wait' { Start-Sleep -Milliseconds ([int]$arg) }
        'shot' { Save-Shot $arg }
        'move' {
            $x, $y = $arg -split ','
            $p = Get-ScreenPoint $x $y
            [void][S2CInput]::SetCursorPos($p.X, $p.Y)
            Start-Sleep -Milliseconds 300
        }
        'click' {
            $x, $y = $arg -split ','
            $p = Get-ScreenPoint $x $y
            [void][S2CInput]::SetCursorPos($p.X, $p.Y)
            Start-Sleep -Milliseconds 120
            [S2CInput]::mouse_event(0x2, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 60
            [S2CInput]::mouse_event(0x4, 0, 0, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 250
        }
        'key' {
            $vk = [Convert]::ToByte($arg, 16)
            $scan = [byte][S2CInput]::MapVirtualKey($vk, 0)
            [S2CInput]::keybd_event($vk, $scan, 0, [UIntPtr]::Zero)
            Start-Sleep -Milliseconds 80
            [S2CInput]::keybd_event($vk, $scan, 2, [UIntPtr]::Zero)
            Write-Host "key 0x$arg"
        }
    }
}

[void]$game.CloseMainWindow()
if (-not $game.WaitForExit(40000)) { $game.Kill() }
if (-not $proc.HasExited) { [void]$proc.WaitForExit(20000) }
Write-Host "Output: $outDir"
