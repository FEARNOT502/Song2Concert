# Run the KSPO DOME 360 UE steps in order, each as an editor commandlet, stopping at the first failure.
#   .\ue5\scripts\venues\KspoDome\Run-Pipeline.ps1 [-From convert_materials]
# Needs the web exports first (docs/ue5/venues/KspoDome/export-*.mjs) and a built Song2ConcertEditor.
[CmdletBinding()]
param(
    [string] $EngineRoot = 'C:\Program Files\Epic Games\UE_5.8',
    [string] $From = ''
)
$ErrorActionPreference = 'Stop'
$workspace = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..\..\..')).Path
$project = Join-Path $workspace 'ue5\Song2Concert.uproject'
$editorCmd = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$logDir = Join-Path $workspace '.ue5-local\logs\kspo-360-pipeline'
New-Item -ItemType Directory -Force -Path $logDir | Out-Null

$steps = 'import_scene', 'fix_collision', 'convert_materials', 'assemble_map', 'create_crowd', 'create_show', 'create_screens'
if ($From) { $steps = $steps[([array]::IndexOf($steps, $From))..($steps.Count - 1)] }
foreach ($step in $steps) {
    $script = Join-Path $PSScriptRoot "$step.py"
    $log = Join-Path $logDir "$step.log"
    $t0 = Get-Date
    & $editorCmd $project -run=pythonscript "-script=$script" -unattended -nop4 -nosplash -nullrhi -stdout *> $log
    $code = $LASTEXITCODE
    $failed = Select-String -LiteralPath $log -Pattern 'Traceback|LogPython: Error|RuntimeError' -Quiet
    "{0,-18} exit {1}  {2:N0}s{3}" -f $step, $code, ((Get-Date) - $t0).TotalSeconds, $(if ($failed) { '  (Python error)' } else { '' })
    if ($code -ne 0 -or $failed) {
        Select-String -LiteralPath $log -Pattern 'Traceback|Error|RuntimeError' | Select-Object -First 15 | ForEach-Object { $_.Line }
        exit 1
    }
}
