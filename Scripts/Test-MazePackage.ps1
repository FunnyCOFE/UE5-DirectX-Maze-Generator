# Verify the archived Development game without opening the editor.
param(
    [ValidateRange(1, 86400)]
    [int]$TimeoutSeconds = 300
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$game = Join-Path $root 'Builds\Win64\MazeExplorer.exe'
$out = Join-Path $root "Saved\PackageChecks\$(Get-Date -Format yyyyMMdd-HHmmss-fff)"
$render = '-d3d12 -RenderOffscreen -windowed -ResX=960 -ResY=600 -ForceRes'
Write-Host "Reports and logs in $out"

function Invoke-MazeGame($name, $arguments, $dir) {
    $process = Start-Process -FilePath $game -ArgumentList $arguments -WindowStyle Hidden -PassThru
    try {
        # Retain the process handle for ExitCode in Windows PowerShell 5.1.
        $null = $process.Handle
        if ($process.WaitForExit($TimeoutSeconds * 1000)) {
            return $process.ExitCode
        }

        # The archive executable launches the game as a child. Target only this run.
        $message = "$name timed out after $TimeoutSeconds seconds. Inspect $dir.log and $dir"
        $stop = Start-Process -FilePath "$env:SystemRoot\System32\taskkill.exe" `
            -ArgumentList '/PID', $process.Id, '/T', '/F' -WindowStyle Hidden -PassThru
        try {
            if (!$stop.WaitForExit(10000) -or ($stop.ExitCode -and !$process.HasExited)) {
                throw "$message. Failed to stop process tree $($process.Id)."
            }
        } finally {
            $stop.Dispose()
        }
        throw $message
    } finally {
        $process.Dispose()
    }
}

function Invoke-MazePackageTest($name, $filter, $expected, $options) {
    $dir = Join-Path $out $name
    New-Item -ItemType Directory -Path $dir | Out-Null
    $arguments = @(
        '-unattended -nosound -nosplash -MazePreview'
        $options
        "`"-ExecCmds=t.MaxFPS 60,Automation RunTests $filter`""
        '"-TestExit=Automation Test Queue Empty"'
        "`"-ReportExportPath=$dir`""
        "`"-AbsLog=$dir.log`""
    )
    $exitCode = Invoke-MazeGame $name $arguments $dir
    if ($exitCode -ne 0) { throw "$name exited with code $exitCode. Inspect $dir.log" }
    # Unreal can exit successfully with no matching tests. Require a new, complete report.
    $report = Get-Content "$dir\index.json" -Raw | ConvertFrom-Json
    if ($report.succeeded -ne $expected -or $report.failed -or
        $report.succeededWithWarnings -or $report.notRun -or $report.inProcess -or
        (Select-String -Quiet -Path "$dir.log" -Pattern ': (Fatal )?Error:')) {
        throw "$name failed. Inspect $dir.log and $dir\index.json"
    }
    $launch = $report.tests | Where-Object fullTestPath -eq 'MazeExplorer.Boot.Launch'
    if (($launch.entries.event.message -join ' ') -notmatch 'seed=(-?\d+) layoutCRC=([0-9A-F]{8})') {
        throw "Missing launch layout in $dir"
    }
    Write-Host "$name passed $expected tests, seed $($Matches[1]), layout $($Matches[2])"
    return [pscustomobject]@{ Seed = [int]$Matches[1]; Layout = $Matches[2] }
}

Invoke-MazePackageTest Headless 'MazeExplorer.' 17 '-nullrhi -MazeSize=101 -MazeSeed=0' | Out-Null
$first = Invoke-MazePackageTest Rendered 'MazeExplorer.' 17 "$render -MazeSize=31 -MazeMapTest -MazeStartCapture -MazeArtCapture -MazeExitCapture"
$second = Invoke-MazePackageTest Relaunch 'MazeExplorer.Boot.Launch' 1 "$render -MazeSize=31 -MazeSeed=$($first.Seed) -MazeStartCapture"
if ($first.Seed -ne $second.Seed -or $first.Layout -ne $second.Layout) { throw 'Replay changed the seed or wall layout' }
foreach ($image in 'Start','StartMarker','Straight','Junction','Turn','BetweenLamps','DeadEnd','Contact','Ceiling','Floor','Approach','Completed') {
    if (!(Get-Item "$out\Rendered\$image.png").Length) { throw "Empty capture $image" }
}
