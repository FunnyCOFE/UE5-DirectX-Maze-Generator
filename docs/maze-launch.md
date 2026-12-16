# Replaying a maze

After building the Win64 Development editor target, run this from the project root in PowerShell.

```powershell
$editor = 'C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
& $editor "$PWD\MazeExplorer.uproject" -game -windowed -MazeSize=5 -MazeSeed=-2147483648 -MazePreview -stdout
```

Look for `LogMazeGame` in the console or the project log under `Saved/Logs`. The generation line records the effective seed and size even with preview off. Use both values on the same build to replay the layout.

| Optional switch | Default | Effect |
| --- | --- | --- |
| `-MazeSize=N` | 31 | Square side in cells, including walls. Accepts integers from 5 through 101. Even sizes leave an extra wall strip at the right and bottom. |
| `-MazeSeed=N` | Fresh random seed per world | Accepts decimal integers from −2147483648 through 2147483647, including zero. |
| `-MazePreview` | Off | Writes one ASCII row per log line after the start is ready. Leaves the game view unchanged. |

Use `=` with no spaces for numeric options. Names are case-insensitive. The last occurrence of each numeric option wins. A missing or invalid value logs a warning and restores that option's default. Omit the switch entirely to use its default without a warning.

The command above prints these rows after the `MazePreview` prefix. The upper left is (0,0), X increases right and Y increases down. `#` marks a wall, `.` an open cell and `S` the player start.

```text
#####
#S#.#
#.#.#
#...#
#####
```
