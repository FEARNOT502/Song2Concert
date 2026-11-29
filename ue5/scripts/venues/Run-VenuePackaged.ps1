[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateNotNullOrEmpty()]
    [string] $Map,

    [string] $Executable,
    [int] $Seconds = 25,
    [int] $ResX = 1280,
    [int] $ResY = 720,
    [int] $CloseTimeoutSeconds = 90,
    [int] $Shots = 1,
    [double] $ShotInterval = 1.0,
    [string] $ExecCmds = 'HighResShot 1',
    [string[]] $ExtraArgs = @()
)

$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..\..')).Path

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
using System.Text;
public static class S2CVenueWin {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();

    public static IntPtr FindLargestWindow(int targetPid) {
        IntPtr best = IntPtr.Zero;
        long bestArea = 0;
        EnumWindows((h, l) => {
            uint pid;
            GetWindowThreadProcessId(h, out pid);
            if ((int)pid != targetPid || !IsWindowVisible(h)) return true;
            RECT r;
            if (!GetClientRect(h, out r)) return true;
            long area = (long)r.R * (long)r.B;
            if (area > bestArea) {
                bestArea = area;
                best = h;
            }
            return true;
        }, IntPtr.Zero);
        return best;
    }

    public static string GetTitle(IntPtr h) {
        var sb = new StringBuilder(256);
        GetWindowText(h, sb, 256);
        return sb.ToString();
    }
}
'@
[void][S2CVenueWin]::SetProcessDPIAware()

$launchArgs = @($Map, '-windowed', "-ResX=$ResX", "-ResY=$ResY")
if ($ExecCmds) { $launchArgs += "-ExecCmds=`"$ExecCmds`"" }
$launchArgs += $ExtraArgs
Write-Host "Launching $Executable $($launchArgs -join ' ')"
$proc = Start-Process -FilePath $Executable -ArgumentList $launchArgs -PassThru
$null = $proc.Handle
$started = Get-Date
Start-Sleep -Seconds $Seconds

$procs = Get-Process | Where-Object {
    $_.Path -and $_.Path.StartsWith($packageRoot, [StringComparison]::OrdinalIgnoreCase)
}
$game = $null
$hwnd = [IntPtr]::Zero
foreach ($pr in $procs) {
    $cand = [S2CVenueWin]::FindLargestWindow($pr.Id)
    if ($cand -ne [IntPtr]::Zero) {
        $rTest = New-Object S2CVenueWin+RECT
        [void][S2CVenueWin]::GetClientRect($cand, [ref]$rTest)
        if ($rTest.R -ge 200 -and $rTest.B -ge 200) {
            $game = $pr
            $hwnd = $cand
            break
        }
    }
}

if ($game -and $hwnd -ne [IntPtr]::Zero) {
    $null = $game.Handle
    $title = [S2CVenueWin]::GetTitle($hwnd)
    $r = New-Object S2CVenueWin+RECT
    [void][S2CVenueWin]::GetClientRect($hwnd, [ref]$r)
    Write-Host "Game window '$title' pid $($game.Id) hwnd=$hwnd rect=$($r.R)x$($r.B) image $($game.Path)"
    for ($n = 0; $r.R -gt 0 -and $r.B -gt 0 -and $n -lt [Math]::Max(1, $Shots); $n++) {
        if ($n -gt 0) { Start-Sleep -Milliseconds ([int]($ShotInterval * 1000)) }
        $bmp = New-Object System.Drawing.Bitmap $r.R, $r.B
        $g = [System.Drawing.Graphics]::FromImage($bmp)
        $hdc = $g.GetHdc()
        $ok = [S2CVenueWin]::PrintWindow($hwnd, $hdc, 3)
        $g.ReleaseHdc($hdc); $g.Dispose()
        $name = if ($Shots -le 1) { 'printwindow.png' } else { 'printwindow-{0:D2}.png' -f $n }
        $shot = Join-Path $outDir $name
        $bmp.Save($shot, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
        Write-Host ("PrintWindow ok=$ok at {0:N1} s -> $shot" -f ((Get-Date) - $started).TotalSeconds)
    }
    [void][S2CVenueWin]::PostMessage($hwnd, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)
    $closeAt = Get-Date
    if (-not $game.WaitForExit($CloseTimeoutSeconds * 1000)) { Write-Warning "Game did not exit $CloseTimeoutSeconds s after close request; killing."; $game.Kill() }
    Write-Host ("Exit took {0:N1} s after close request" -f ((Get-Date) - $closeAt).TotalSeconds)
    $game.WaitForExit()
    Write-Host "Game process exit code: $($game.ExitCode)"
} else {
    Write-Warning 'No Song2Concert game window found.'
    $procs | ForEach-Object { try { $_.Kill() } catch {} }
}
if (-not $proc.HasExited) { [void]$proc.WaitForExit(20000) }
if ($proc.HasExited) { Write-Host "Bootstrap process exit code: $($proc.ExitCode)" }

Get-ChildItem -LiteralPath $packageRoot -Filter '*.png' -File -Recurse |
    Where-Object { $_.FullName -like '*\Saved\Screenshots\*' -and $_.LastWriteTime -ge $started } |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $outDir "engine-$($_.Name)"); Write-Host "Engine screenshot: $($_.FullName)" }

$gameLog = Get-ChildItem -LiteralPath $packageRoot -Filter 'Song2Concert*.log' -File -Recurse |
    Where-Object { $_.LastWriteTime -ge $started } | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($gameLog) {
    Copy-Item -LiteralPath $gameLog.FullName -Destination (Join-Path $outDir 'Song2Concert.log')
    Write-Host "Game log: $($gameLog.FullName)"
    Select-String -LiteralPath $gameLog.FullName -Pattern 'LogLoad: LoadMap|Took .* seconds to LoadMap|RHI|D3D12.*Adapter|Error:|Fatal|Exit|Shutdown' |
        Select-Object -First 30 | ForEach-Object { $_.Line }
} else {
    Write-Warning "No fresh Song2Concert.log under $packageRoot"
}
Write-Host "Run output: $outDir"
