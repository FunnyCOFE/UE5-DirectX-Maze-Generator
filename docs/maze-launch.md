# Replaying a maze

## Play In Editor

Use the **Maze Size** and **Seed** sliders beside Play in the Level Editor, or type exact numbers in the adjacent fields. Size defaults to 31 and ranges from 5 to 101 cells. Seed accepts any signed 32-bit integer, including zero. Clear the seed field to return to **Random**.

**Default** uses the generation settings on the level's game mode or the project's [BP_MazeGameMode](../Content/Blueprints/BP_MazeGameMode.uasset). The size slider follows that class default until you click or drag it. Clicking the resting thumb selects its current value explicitly. Leaving the seed field untouched preserves the Blueprint setting. To select **Random** even when the Blueprint uses a fixed seed, clear a typed seed or press Enter in the empty field. Click **Use class defaults** to clear session overrides.

The controls start with the editor's command-line values if supplied. Changes apply on the next Play In Editor run and last until you close the editor. Standalone and packaged games use their own launch options.

## Command line

After building the Win64 Development editor target, run this from the project root in PowerShell.

```powershell
$editor = 'C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
& $editor "$PWD\MazeExplorer.uproject" -game -windowed -MazeSize=5 -MazeSeed=-2147483648 -MazePreview -stdout
```

Look for `LogMazeGame` in the console or the project log under `Saved/Logs`. The generation line records the effective seed and size even with preview off. Use both values on the same build to replay the layout.

| Optional switch | Supplied Blueprint default | Effect |
| --- | --- | --- |
| `-MazeSize=N` | 31 | Square side in cells, including walls. Accepts integers from 5 through 101. Even sizes leave an extra wall strip at the right and bottom. |
| `-MazeSeed=N` | Fresh random seed per world | Accepts decimal integers from −2147483648 through 2147483647, including zero. |
| `-MazePreview` | Off | Writes one ASCII row per log line after the start is ready. Leaves the game view unchanged. |
| `-MazeDX12Map` | Off | Opens the [minimap](../README.md#direct3d-12-minimap) on launch. Press M to toggle it. Requires Windows and Direct3D 12. |

Use `=` with no spaces for numeric options. Names are case-insensitive. The last occurrence of each numeric option wins. An invalid size falls back to the class size. An invalid seed requests a random seed. Both log a warning. Omit the switch entirely to use its default without a warning.

The command above prints these rows after the `MazePreview` prefix. The upper left is (0,0), X increases right and Y increases down. `#` marks a wall, `.` an open cell and `S` the player start.

```text
#####
#S#.#
#.#.#
#...#
#####
```
