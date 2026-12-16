# Procedural Maze Explorer

Explore a sealed, randomly generated maze in first person. Each launch starts you facing an open passage. Turn around to see the amber house at the start. Find the blue diamond and enter its cell to turn the light green. You can keep exploring after that.

## Play the Windows build

1. Download [MazeExplorer-Win64.zip](MazeExplorer-Win64.zip) (about 308 MB). If you cloned the repository and the ZIP is a small text file, install Git LFS and run `git lfs pull` from the repository root.
2. Right-click the ZIP and choose **Extract All**. Keep the `Engine` and `MazeExplorer` folders alongside the launcher.
3. Open the extracted `Win64` folder and run **`MazeExplorer.exe`**.

The game runs on 64-bit Windows with a DirectX 12 capable GPU, a current graphics driver and the x64 Visual C++ runtime. You can play without installing Unreal Editor.

| Input | Action |
| --- | --- |
| W / S | Walk forward / backward |
| A / D | Strafe left / right |
| Mouse | Turn and look up or down |
| M | Toggle the optional Direct3D 12 map |
| Alt+F4 | Close the game |

Movement follows your horizontal heading even when looking up. Diagonals are speed limited. There is no jump or menu. Relaunch for a new random seed. Layouts can repeat by chance.

## Edit the game in Unreal

Open **Content → Blueprints** and choose **Class Defaults** on the relevant Blueprint. Compile, save and start a new play session to apply changes.

| Blueprint | Where to tune the game |
| --- | --- |
| [BP_MazeGameMode](Content/Blueprints/BP_MazeGameMode.uasset) | **Maze → Generation** controls size, random or fixed seed, log preview and spawn height. The game mode selects the maze actor, default pawn and HUD classes. |
| [BP_MazeActor](Content/Blueprints/BP_MazeActor.uasset) | **Maze** contains geometry, lighting, markers, exit trigger and materials. The **Walls** component supplies the shared box mesh. Use a centred box with simple collision. |
| [BP_MazeCharacter](Content/Blueprints/BP_MazeCharacter.uasset) | **Maze → Input** selects the mapping context, actions, priority and sensitivity. **Maze → Camera** sets the pitch limits. Select **Character Movement** for Max Walk Speed, **Capsule** for collision and **FirstPersonCamera** for eye offset and exposure. |
| [BP_MazeMapHUD](Content/Blueprints/BP_MazeMapHUD.uasset) | **Maze → Map Settings** controls startup visibility, screen fraction, margins, colours and arrow dimensions. |

To change keys, edit [IMC_Maze](Content/Input/IMC_Maze.uasset) under **Content → Input**. Keep **IA_Move** and **IA_Look** as Axis2D actions. Movement uses X for forward and Y for right with cumulative input. **IA_ToggleMap** is a digital action. The HUD shows the first map binding. Clear **Toggle Map Action** on the character to disable the map shortcut and its hint while keeping movement and mouse look. If you replace an action, update the mapping context and the character reference together.

For a fixed layout, turn off **Random Seed** and set **Seed** on the game mode. [Launch options and toolbar overrides](docs/maze-launch.md) take precedence. Keep the spawn height above the capsule half-height and the trigger inset slightly larger than the capsule radius. The supplied surface material receives maze and lamp dimensions from the actor.

In a Blueprint graph, cast **Get Game Mode** to **MazeGameMode** to read the active seed, size, start and exit cells, first direction and open cells. Its **Maze** reference provides **Cell To World** and **Completed**. Cast **Get HUD** to **MazeMapHUD** to call **Toggle Map** or **Is Map Visible**. During **Receive Draw HUD**, visibility reflects the last completed draw. Hiding the map clears visibility immediately. If the frame no longer fits, the map disappears and returns automatically when space permits. The HUD omits shortcut labels that would overlap the title.

## Direct3D 12 minimap

Press **M** or launch with `-d3d12 -MazeDX12Map` to reveal the layout. The white arrow tracks your position and heading. Amber marks the start and a blue tile with a white diamond marks the exit. The map starts hidden and is available only on Windows with Direct3D 12.

The [native renderer](Source/MazeExplorer/Rendering/MazeMapD3D12.cpp) uses standard C++ and the Windows SDK. It compiles HLSL vertex and pixel shaders, builds a graphics pipeline and draws one quad per open cell in a single `DrawInstanced` call. The [Unreal HUD](Source/MazeExplorer/Rendering/MazeMapHUD.cpp) supplies the device and cells, displays the resulting texture and draws the moving arrow. The static layout costs one GPU readback and texture upload per maze, on first use. The worker waits on its own fence and never writes to the engine's frame buffers.

Ending play does not wait for the minimap. The worker holds its own device reference and gives the copy fence two seconds to complete. On timeout, the map stays hidden. If queue signaling fails, the HUD schedules up to three background retries on the original queue. Cleanup checks back at increasing intervals up to five seconds and releases resources only after fence completion or device removal. Press M to retry rendering.

To check the renderer independently, run the [WARP test](Tools/TestMazeMapD3D12.cpp) from an x64 Visual Studio Developer Command Prompt at the project root. It uses Microsoft's software D3D12 adapter to check fence timeout, recovery after an injected queue signal failure and every cell centre on three grids. Only the standalone test enables failure injection.

```bat
if not exist Saved mkdir Saved
cl /std:c++20 /EHsc /W4 /WX /DMAZE_MAP_TEST /ISource\MazeExplorer /FoSaved\ /Fe:Saved\TestMazeMap.exe Tools\TestMazeMapD3D12.cpp Source\MazeExplorer\Rendering\MazeMapD3D12.cpp d3d12.lib d3dcompiler.lib dxgi.lib
Saved\TestMazeMap.exe
```

In the Development game, add `-d3d12 -MazeMapTest` to a `MazeExplorer.Boot.Launch` automation run to exercise the configured shortcut and verify texture reuse. With the optional action disabled, the test toggles the HUD directly. It restores the configured startup visibility before screenshots.

## Build from source

Use Windows PowerShell from the directory containing [MazeExplorer.uproject](MazeExplorer.uproject). Close the editor first. The tested setup was Windows 11 x64, UE 5.9.0 with Win64 support, MSVC 14.50 and Windows SDK 10.0.22621.0. Install Visual Studio's **Game development with C++** workload and the Unreal prerequisites. Allow writes to Unreal's per-user logs and caches. Enhanced Input ships with the engine and is enabled in the project.

Start in an empty, short writable path with the project file, `Config`, `Content`, `Source` and `Scripts` from the same revision. Include `Content/Materials/M_Maze.uasset`. No generated solution, local caches, asset generation or existing binaries are needed. Keep `Tools` and `docs` for reference. Adjust the engine path below if needed.

```powershell
$engine = 'C:\Program Files\Epic Games\UE_5.9\Engine'
$project = "$PWD\MazeExplorer.uproject"
$archive = "$PWD\Builds\Win64"
& "$engine\Build\BatchFiles\RunUAT.bat" BuildCookRun `
    "-project=$project" -noP4 -unattended -utf8output -platform=Win64 `
    -clientconfig=Development -build -cook -map=/Engine/Maps/Entry `
    -stage -pak -iostore -package -archive "-archivedirectory=$archive" -UbtArgs=-NoUBA
if ($LASTEXITCODE) { throw 'Win64 packaging failed' }
```

Unreal Automation Tool builds the editor and native game targets, cooks Entry and its dependencies, stages the build under `Saved\StagedBuilds\Windows`, then packages and archives it. Look for `BUILD SUCCESSFUL`. The archive's `Manifest_UFSFiles_Win64.txt` should include Entry, Cube, BasicShapeMaterial and M_Maze, the four maze Blueprints and the input assets. Development includes the client automation suite.

The local build creates `Builds\Win64\MazeExplorer.exe`. Git ignores this output and the test reports. The ZIP at the repository root is tracked separately with Git LFS.

## Verify the archive

The verification script and replay example below expect `Builds\Win64\MazeExplorer.exe`. To use the downloaded ZIP, extract it directly into the project's `Builds` folder. If you built from source using the command above, the game is already in place.

Close the editor and run the following from the project root.

```powershell
.\Scripts\Test-MazePackage.ps1
```

[The check script](Scripts/Test-MazePackage.ps1) launches the archived executable three times. It checks JSON counts and log errors because Unreal can exit with code zero even when no tests match. Each launch has a five-minute timeout. Pass `-TimeoutSeconds 600` to allow ten minutes per launch. On timeout the script stops that launch and its child processes and reports the log and output paths.

| Run | Expected observations |
| --- | --- |
| Headless | 17 passed with NullRHI at size 101, seed 0. Expect 5,202 walls. |
| Rendered | 17 passed on offscreen D3D12 at 960×600, size 31 and the configured seed policy. Expect 512 walls and 12 PNGs. |
| Relaunch | Boot.Launch replays the effective seed at size 31 and verifies that the full wall layout CRC matches Rendered. |

Open the printed folder under `Saved\PackageChecks` for logs, per-run `index.json` and screenshots. Compare `Rendered/Start.png` with `Relaunch/Start.png` for the same starting view. Check the floor, ceiling, junctions and turns for continuous surfaces, readable lighting and missing materials. Compare the blue light in `Approach.png` with green in `Completed.png`.

The [C++ tests](Source/MazeExplorer/Tests) check grid bounds, determinism, connectivity, sealed edges, startup, mesh placement and collision. They send mouse deltas and key events through the game viewport. The movement and collision tests use controlled passages for repeatable measurements. For a hands-on check, launch normally, turn and strafe, walk into a wall, then hold W+D into a corner. You should stay grounded inside the maze and be able to back away.

## Replay a layout

```powershell
.\Builds\Win64\MazeExplorer.exe -windowed -MazeSize=5 -MazeSeed=-2147483648 -MazePreview
```

The optional debug switches accept a square side of 5–101 cells (default 31) and a signed 32-bit seed. Preview writes ASCII rows to the game log under `Builds\Win64\MazeExplorer\Saved\Logs`. Use the same build, size and seed to reproduce a layout. See [launch options and sample grid](docs/maze-launch.md).

## Measure maze construction

For frame timing, run `MazeExplorer.Boot.Launch` with `-d3d12 -MazeProfile -MazeSeed=0`, size 31 or 101, and `-ReportExportPath` set to a writable directory. Each 360-frame capture uses a unique file and replaces `Spawn.csv` or `Interior.csv` only after writing finishes. Check the automation result before using reports from a reused directory.

Use the same Development build, rendering mode, size and seed for each run. Find the first `Maze construction CPU` line in the log for the startup maze. Later lines may belong to test fixtures. The times are game-thread milliseconds.

| Log field | Work measured |
|---|---|
| `wallInstances` | Adding the precomputed wall transforms to the instance batch |
| `wallCollision` | Creating physics bodies for the populated wall batch |
| `ceilingLighting` | Selecting lamp positions, creating and registering spotlights, and adding fixtures |

The separate `Maze CPU time` line reports grid generation and total actor construction. The total includes other work such as materials, floor and ceiling slabs, and endpoint markers. GPU frame time is outside these measurements.

## C++ maintenance

Give each function a single responsibility and aim for 50 lines or fewer, including editor code, tests and standalone tools. Allow up to 65 lines when a cohesive algorithm, Slate layout or test sequence reads more clearly together. Prefer named helpers local to the implementation file. Preserve cleanup, execution order and useful comments when splitting a function.

## How it works

- The [MazeExplorerEditor module](Source/MazeExplorerEditor/MazeExplorerEditor.cpp) registers the [Play toolbar](Source/MazeExplorerEditor/Toolbar/MazePlayToolbar.cpp) and contains the [toolbar and PIE tests](Source/MazeExplorerEditor/Tests/MazeEditorTests.cpp). It depends on the runtime module for launch options. The runtime module builds independently of the editor.
- [Game mode](Source/MazeExplorer/Game/MazeGameMode.cpp) generates once in `InitGame`, builds one maze actor and replaces the play world's start with one facing the first passage. The engine's blank `/Engine/Maps/Entry` stays unchanged. For a blank baseline, launch the executable with `/Engine/Maps/Entry?game=/Script/Engine.GameModeBase`.
- [Generation](Source/MazeExplorer/Generation/MazeGenerator.cpp) uses seeded, iterative randomized depth-first search. Starting at (1,1) in a solid grid, choose an unvisited interior room two cells away, open it and the intervening wall, then push it. Pop at dead ends. Each new room has one parent, so the passages form a connected tree with a closed perimeter. The first deepest room is a farthest reachable exit. For width W and height H, generation takes **O(W × H) time and space**, including the grid and worst-case stack. Each room is pushed and popped once, checking at most four directions per step.
- [Rendering](Source/MazeExplorer/Rendering/MazeActor.cpp) uses 2 m cells and 3 m walls. One instanced static mesh component batches blocking engine cubes. A continuous floor supports the capsule. The ceiling, fixtures and markers are visual. Static geometry is built once. Instancing limits actor and draw overhead, while collision bodies and individual lights still cost setup time and memory.
- **Visual bonuses** include the original [procedural surface shader](Tools/MazeSurface.hlsl) baked into the material asset, ceiling lamps, amber start and a one-shot blue-to-green exit. Maze-relative coordinates maintain texture scale. Junctions get lighting priority, spotlights fade by 30 m and cast no shadows. Geometry and light placement scan the grid with bounded work per cell. Large layouts can still hitch.
- [Player](Source/MazeExplorer/Player/MazeCharacter.cpp) binds Enhanced Input assets, clamps pitch to ±85° by default and uses CharacterMovement for walking and capsule collision.
