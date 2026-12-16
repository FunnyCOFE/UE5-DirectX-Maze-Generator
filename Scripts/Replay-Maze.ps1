$editor = 'C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$project = Join-Path (Split-Path -Parent $PSScriptRoot) 'MazeExplorer.uproject'

# Additional Unreal switches can override the replay size and seed.
& $editor $project -game -MazeSize=31 -MazeSeed=0 -MazePreview -stdout -log -newconsole @args
exit $LASTEXITCODE
