[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateNotNullOrEmpty()]
    [string] $EngineRoot,

    [switch] $VerifySdkOnly
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$workspace = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$engine = (Resolve-Path -LiteralPath $EngineRoot).Path
$versionFile = Join-Path $engine 'Engine\Build\Build.version'
$editorCmd = Join-Path $engine 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$runUat = Join-Path $engine 'Engine\Build\BatchFiles\RunUAT.bat'
foreach ($file in @($versionFile, $editorCmd, $runUat)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Unreal Engine installation is incomplete. Missing $file"
    }
}

$version = Get-Content -LiteralPath $versionFile -Raw | ConvertFrom-Json
Write-Host "Unreal Engine $($version.MajorVersion).$($version.MinorVersion).$($version.PatchVersion) at $engine"

$project = Join-Path $workspace 'ue5\Song2Concert.uproject'
if (-not $VerifySdkOnly -and -not (Test-Path -LiteralPath $project -PathType Leaf)) {
    throw "Create the Blank project with a saved default map first. Project not found at $project"
}

$runId = "$(Get-Date -Format 'yyyyMMdd-HHmmss-fff')-$PID"
$logDir = Join-Path $workspace ".ue5-local\logs\$runId"
New-Item -ItemType Directory -Path $logDir | Out-Null

function Invoke-Uat {
    param([string[]] $Arguments, [string] $LogName)

    $logPath = Join-Path $logDir $LogName
    # -WaitForUATMutex: another worktree's package (one AutomationTool per machine) is waited for, not failed on
    & $runUat -WaitForUATMutex @Arguments 2>&1 | Tee-Object -FilePath $logPath
    if ($LASTEXITCODE -ne 0) {
        throw "RunUAT $($Arguments[0]) exited with $LASTEXITCODE. Log: $logPath"
    }
}

Invoke-Uat -Arguments @('Turnkey', '-command=VerifySdk', '-platform=Win64', '-unattended') -LogName 'verify-sdk.log'
if ($VerifySdkOnly) { return }

$archive = Join-Path $workspace ".ue5-local\packages\$runId"
$cookArgs = @(
    'BuildCookRun', "-project=$project", '-platform=Win64', '-clientconfig=Development',
    '-build', '-cook', '-stage', '-pak', '-package', '-archive', "-archivedirectory=$archive", '-unattended'
)
# Another worktree's UnrealBuildTool holds the machine's build mutex now and then (UAT's own build step does not
# wait for it): try again until it lets go.
for ($try = 1; ; $try++) {
    try { Invoke-Uat -Arguments $cookArgs -LogName 'build-cook-run.log'; break }
    catch {
        $busy = Select-String -LiteralPath (Join-Path $logDir 'build-cook-run.log') -Pattern 'ConflictingInstance|Live Coding is active' -Quiet
        if (-not $busy -or $try -ge 40) { throw }
        Write-Host "Another worktree is building or running the editor; retrying in 30 s (try $try)"
        Start-Sleep -Seconds 30
    }
}

$executable = Get-ChildItem -LiteralPath $archive -File -Filter 'Song2Concert.exe' -Recurse |
    Sort-Object { $_.FullName.Length } | Select-Object -First 1
if (-not $executable) {
    throw "BuildCookRun finished without an archived Song2Concert.exe. Log: $logDir\build-cook-run.log"
}

# The Development automation tests resolve fixtures relative to ProjectDir.
# In the archive, ProjectDir is Windows/Song2Concert, so mirror only their data in Windows/docs.
$packageRoot = $executable.Directory.FullName
foreach ($fixtures in @('docs/ue5/analysis/vectors', 'docs/ue5/audio-impl/fixtures', 'docs/ue5/palette')) {
    $source = Join-Path $workspace $fixtures
    $targetParent = Join-Path $packageRoot (Split-Path -Parent $fixtures)
    New-Item -ItemType Directory -Force -Path $targetParent | Out-Null
    Copy-Item -LiteralPath $source -Destination $targetParent -Recurse -Force
}
Write-Host "Packaged executable: $($executable.FullName)"
Write-Host "UAT logs: $logDir"
