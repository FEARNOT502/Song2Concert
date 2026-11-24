[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $Executable,
    [ValidateSet('dome', 'venue', 'library', 'help', 'queue')][string[]] $Views = @('dome', 'venue', 'library', 'help', 'queue')
)
$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$captureDir = Join-Path $workspace '.ue5-local\captures\ui'
$runDir = Join-Path $workspace '.ue5-local\runs'
$runner = Join-Path $PSScriptRoot 'Run-Packaged.ps1'


function Save-UiCapture {
    param([string] $Name, [string[]] $ExtraArgs = @(), [int] $Seconds = 25)
    $prior = @(Get-ChildItem $runDir -Directory -ErrorAction SilentlyContinue | ForEach-Object FullName)
    & $runner -Executable $Executable -Seconds $Seconds -ResX 1920 -ResY 1080 -ExecCmds 'r.SetRes 1920x1080w' -CloseTimeoutSeconds 40 -ExtraArgs (@('-nosplash', '-ForceRes', '-WinX=40', '-WinY=40') + $ExtraArgs)
    $run = Get-ChildItem $runDir -Directory | Where-Object { $_.FullName -notin $prior } | Sort-Object Name -Descending | Select-Object -First 1
    if (!$run) { throw "Missing run directory for $Name" }
    $shot = Join-Path $run.FullName 'printwindow.png'
    if (!(Test-Path -LiteralPath $shot)) { throw "Missing game-window capture for $Name. See $($run.FullName)." }
    $image = [Drawing.Image]::FromFile($shot)
    try {
        if ($image.Width -ne 1920 -or $image.Height -ne 1080) { throw "Unexpected capture size for $Name. UE=$($image.Size)." }
    } finally {
        $image.Dispose()
    }
    Copy-Item -LiteralPath $shot -Destination (Join-Path $captureDir "ue-slate-$Name.png")
}
function Join-UiCapture {
    param([string] $Name)
    $web = [Drawing.Image]::FromFile((Join-Path $captureDir "web-ui-$Name.png"))
    $ue = [Drawing.Image]::FromFile((Join-Path $captureDir "ue-slate-$Name.png"))
    try {
        if ($web.Size -ne $ue.Size -or $ue.Width -ne 1920 -or $ue.Height -ne 1080) {
            throw "Unexpected capture size for $Name. Web=$($web.Size), UE=$($ue.Size)"
        }
        $sheet = [Drawing.Bitmap]::new(3840, 1080)
        $graphics = [Drawing.Graphics]::FromImage($sheet)
        try {
            $graphics.DrawImageUnscaled($web, 0, 0)
            $graphics.DrawImageUnscaled($ue, 1920, 0)
            $sheet.Save((Join-Path $captureDir "compare-slate-$Name.png"), [Drawing.Imaging.ImageFormat]::Png)
        } finally {
            $graphics.Dispose()
            $sheet.Dispose()
        }
    } finally {
        $web.Dispose()
        $ue.Dispose()
    }
}
Add-Type -AssemblyName System.Drawing
foreach ($view in $Views) {
    switch ($view) {
        'dome' {
            Save-UiCapture 'dome'
            Join-UiCapture 'dome'
        }
        'venue' {
            Save-UiCapture 'venue' @('-S2CPanel=venue')
            Join-UiCapture 'venue'
        }
        'library' {
            $testLibrary = (Resolve-Path (Join-Path $workspace '.ue5-local\test-library')).Path
            Save-UiCapture 'library' @("-S2CLibraryFolder=$testLibrary", '-S2CPanel=library')
        }
        'queue' {
            $testLibrary = (Resolve-Path (Join-Path $workspace '.ue5-local\test-library')).Path
            $fixtureProfile = Join-Path $captureDir ('queue-profile-' + [guid]::NewGuid().ToString('N'))
            $fixtureLog = Join-Path $captureDir 'capture-queue-fixtures.log'
            Save-UiCapture 'queue' @("-S2CLibraryFolder=$testLibrary", '-S2CEnqueueAll', "-UserDir=$fixtureProfile", "-abslog=$fixtureLog")
            if (!(Select-String -LiteralPath $fixtureLog -Pattern 'song loaded' -Quiet)) {
                throw "The queue fixture capture did not start playback. See $fixtureLog."
            }
        }
        'help' {
            Save-UiCapture 'help' @('-S2CPanel=help')
        }
    }
}
