# Building Teleios Engine

The solution has six projects:

| Project | Output | What it is |
| --- | --- | --- |
| `Teleios Engine` | `Build\<Configuration>\TeleiosEngine.lib` | The engine, as a static library |
| `Sandbox` | `Build\<Configuration>\Sandbox.exe` | A small application that links the engine and shows a test scene |
| `Editor` | `Build\<Configuration>\Editor.exe` | The scene editor |
| `Tests` | `Build\<Configuration>\Tests.exe` | Automated tests for everything that needs no GPU |
| `Importer` | `Build\<Configuration>\Importer.lib` | Imports assets, used by the tool and the tests |
| `AssetImporter` | `Build\<Configuration>\AssetImporter.exe` | Command line tool which imports assets |

## What you need

- Windows x64 with Visual Studio 2022 Community and the **Desktop development with C++** workload
- vcpkg, integrated with MSBuild (`vcpkg integrate install`)
- Windows Developer Mode turned on
- An internet connection for the first build

vcpkg installs the libraries listed in `vcpkg.json`. The first build after a clean checkout compiles all of them, including PhysX, so it takes much longer than later builds. `steam-audio` and `rmlui` come from our own patched copies of their ports, in `VcpkgPorts/`. `stb` is there for its Vorbis decoder, `stb_vorbis.c`, which the engine compiles.

## Check that the code builds

Run this full command in **Command Prompt (cmd)**. It rebuilds everything from scratch in Debug:

```bat
"%ProgramFiles%\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" "C:\Projects\Teleios Engine\Teleios Engine.sln" /t:Rebuild /m /p:Configuration=Debug /p:Platform=x64
```

The same command in **PowerShell**:

```powershell
& "$env:ProgramFiles\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe" "C:\Projects\Teleios Engine\Teleios Engine.sln" /t:Rebuild /m /p:Configuration=Debug /p:Platform=x64
```

And in **Git Bash**, where switches need `-` because `/t:` can be converted to a path:

```bash
"/c/Program Files/Microsoft Visual Studio/2022/Community/MSBuild/Current/Bin/MSBuild.exe" "C:\Projects\Teleios Engine\Teleios Engine.sln" -t:Rebuild -m -p:Configuration=Debug -p:Platform=x64
```

The code is built correctly when:

1. MSBuild reports **0 errors** and its exit code is 0 (`echo %ERRORLEVEL%` in cmd, `$LASTEXITCODE` in PowerShell).
2. `Build\Debug\TeleiosEngine.lib` and `Build\Debug\Sandbox.exe` both have a new timestamp.

Thousands of warnings are normal, because all warnings are enabled and most come from system headers. What matters is that your change adds none in `Src/` or `Sandbox/`.

A successful build does **not** check the shaders. They compile when the program runs, so run Sandbox after changing any `.hlsl` file.

## Other builds

- **Faster everyday build:** replace `/t:Rebuild` with `/t:Build` to compile only what changed.
- **Faster Release build for trying things:** add `/p:WholeProgramOptimization=false`. After a change of one file it links in seconds instead of more than a minute, but the program is optimized less, so don't measure or ship it. Switching between the two compiles everything again.
- **Release:** use `/p:Configuration=Release`. This also copies the imported assets and the shaders beside the executable, those of the sample to `SandboxShaders/`. `Assets/` is not copied, a `Build\Release\Assets` folder of an older build can be deleted.

Always build the solution, not a single `.vcxproj`, because include paths depend on the solution folder.

`/m` builds projects side by side. `Directory.Build.props` limits the compilers of all of them together to the number of processors, and `/p:CL_MPCount=5` lowers that for each project.

The projects of the solution use a precompiled header, `Src/Includes/PrecompiledHeader.h`. It is included into every file by `TeleiosEngine.Precompiled.props`, so a missing include may only show in an application without it. Add only library headers to it which many files use: each change of it compiles everything again.

## Run

The working directory must be `Build\<Configuration>\`, because Debug finds shaders through `..\..\` and imported assets through `..\Content\`. Visual Studio is already set up for this. From cmd:

```bat
cd /d "C:\Projects\Teleios Engine\Build\Debug"
Sandbox.exe
```

This opens a window to pick a sample. It hides while the sample runs and comes back when it is closed. Every argument below starts a sample directly, `Sandbox.exe -launcher` opens the window explicitly.

`Sandbox.exe -physics` starts the physics sample, as does any argument which names no sample: **F** shoots a ball, **G** pushes the object in the centre of the view, **R** resets the scene. Its panel shows PASS or FAIL for each physics check a few seconds after start or reset. Shooting at objects before then can make a check fail.

`Sandbox.exe -playground` starts the playground, with a walking character, a vehicle, joints and controls which can be rebound. With `-demo` it plays by itself and prints its checks, for example `-playground -demo -report 60 -exit`. `Sandbox.exe -models` starts the model scene, `Sandbox.exe -ecs` the entity component system sample, and `Sandbox.exe -audio` the audio sample, best heard with headphones. Their panels list the keys. `Sandbox.exe -animation` shows skinned characters, cross-fades and a crowd, and with `-duration <s>` it ends by itself and prints its checks. `Sandbox.exe -networking` is described below. In Visual Studio, set the argument under Sandbox > Properties > Debugging > Command Arguments.

The samples write their messages and those of the engine to `Logs\Sandbox.log` beside the executable, for example `Build\Release\Logs\Sandbox.log`. The log of the run before is `Sandbox.previous.log`, and a second sample which runs at the same time writes `Sandbox-2.log`. The launcher and the networking samples write none.

`Sandbox.exe -level` loads a level made of models and prefabs from `Assets/Scenes/Level.scene`: **F** spawns a crate in front of the camera, **L** saves the running level to a temporary file and loads it into its place. It prints a check of what was loaded, ids, names and colliders.

| Argument | Meaning |
| --- | --- |
| `-level -headless` | no window, GPU or audio system: loads the level as a server does, steps it and prints its check, exit code 0 or 1 |
| `-level -check` | loads it in the window and headless, and returns 0 only if both have the same level and saving it gives the bytes of the file |
| `-level -build` | no window: makes the level and its prefabs from code again (`LevelSampleBuilder.cpp`), writes them into `Assets/` and lists them. Build afterwards to import them |

`Sandbox.exe -world` streams a map of 8x8 regions of 256 m (2 x 2 km), each with a tile of terrain, trees, rocks, houses, crates and decals, around the camera and a car. **V** drives the car (**W**, **S**, **A**, **D**, **Space**), **R** puts it back on the road, **T** teleports. The panel has a map of the regions, counts and the radii. The world is made from code on the first start into `World/` beside the program (about 34 MB, a few seconds, not in the repository) and again when its generator changes.

| Argument | What it does |
| --- | --- |
| `-world -build` | no window: builds the world anew and prints a hash of its files, which is the same for every build |
| `-world -headless` | no window or GPU: drives the car over seven regions with two more players, and checks that bodies stay on the ground and that a round trip leaves as many regions, entities and materials. Exit code 0 or 1 |
| `-cross` | drives the car along the road at 25 m/s while the camera flies at 50 m/s, then prints frame times, the longest frames with their steps and memory. `-trips <n>` then jumps along the road n times, `-quit` ends |
| `-stand <s>` | the same report without moving |
| `-at x,above,z,yaw,pitch`, `-radius load,unload`, `-far <m>`, `-nofog`, `-nograss` | camera, streaming and what is drawn |

`Sandbox.exe -terrain` shows four tiles of terrain made in code, with a hole, a room below it, meshes, grass and balls on the height field colliders: **F** drops a ball, **G** removes or restores a tile. Where the middle of the screen points, **R** raises, **T** lowers, **Y** flattens, **U** smooths, **P** paints, **H** cuts holes and **J** closes them. Its panel has the brush, the distance of the levels of detail, level colors and a wireframe.

`Sandbox.exe -ragdoll` shows walking characters which fall and get up: a click or **F** pushes the one in the middle of the view, **H** only its arm or head, **G** gets them up. A mark is left for each footstep event. `-auto` does all of it by itself, `-pictures <start of a path>` saves pictures of it and exits.

`Sandbox.exe -navigation` shows a crowd which finds its way over terrain, steps, a ramp and around walls: **left click** sends it to a place, **B** drops a wall in front of it or takes it away, **G** sends it to the other side, **M**, **T** and **P** show the mesh, the tiles and paths, **R** and **F** raise and lower the ground under the cursor. `-agents <1..2000>` sets the crowd (300), `-demo` does it by itself and `-debug` shows the lines, for example `-navigation -demo -report 60 -exit`.

`Sandbox.exe -picking` shows what an editor needs from the engine: the simulation is paused, what is under the mouse is listed and marked, and its panel can be docked. `-demo` picks a list of entities by itself and moves a body, `-pictures <start of a path>` does that, saves a picture with the interface and exits with 0 if everything was found.

`Sandbox.exe -renderer` extends the renderer without a change of the engine: surface shaders (`Sandbox/Shaders/Surface_*.hlsli`) on stations beside each other, behind them a mesh made in code and instances with their own tint and data, debug lines and passes of the application at all five stages. **1** to **7** turn the passes on and off, **-** and **=** change the last one, **0** turns all off, **8** shows debug lines, **V** shows a view model and **C** goes to the next view. `-effects all` or `-effects snow,outline,viewmodel` starts with them on (`snow`, `outline`, `sonar`, `shockwave`, `echo`, `streaks`, `scan`, `lines`), `-view <0..7>` at a view, and `-demo` shows everything in turn, for example `-renderer -demo -report 55 -exit`.

| Argument | Meaning |
| --- | --- |
| `-view <near\|far\|border\|hole\|spot\|high\|grazing>` | where the camera starts |
| `-tiles <2..8>` | tiles per side |
| `-levels`, `-wire` | colors of the levels of detail, edges of the triangles |
| `-drop`, `-move`, `-cycle` | drops balls at the start, moves the camera forwards and back, removes and adds a tile all the time |
| `-crack` | magenta sky without fog, so that a gap in the ground shows |
| `-no-terrain-shadows` | terrain casts no shadows |
| `-edit` | makes a fixed set of changes of the ground after a few frames |

`Sandbox.exe -endpoints` loads a scene file with a trigger and a UI document with a button and an input, and shows what the listeners of their endpoints get; `-demo` types a name, moves onto the button and presses it by itself. Its scene file names the menu, and the sample plays the sounds of the menu.

`Sandbox.exe -ui` shows the game UI: a menu with settings, a HUD and, with **I** and **L**, an inventory with drag and drop and a list of 1000 rows; **M** opens the menu again.

| Argument | Meaning |
| --- | --- |
| `-screen <menu\|settings\|hud\|inventory\|list>` | the screen at the start |
| `-ui-scale <0.5..1.3>` | scale of the interface |

### Upscaling and window

These work with every sample except networking, together with its own arguments:

| Argument | Meaning |
| --- | --- |
| `-upscaler <none\|dlss>` | DLSS needs an RTX card. Without one the scene is drawn as usual and the inspector tells why |
| `-quality <auto\|nativeaa\|quality\|balanced\|performance\|ultraperformance>` | `nativeaa` is DLAA. Given alone, it turns DLSS on |
| `-preset <default\|e\|f\|j\|k\|l\|m>` | model of DLSS, for all qualities. It doesn't turn DLSS on by itself |
| `-render-scale <0.1..1>` | render width / window width, within what the quality allows |
| `-exposure <automatic\|scene>`, `-mip-bias <offset>`, `-jitter-phases <n>` | the finer settings, see `UpscalerSettings.h` |
| `-screenshot <file.png>`, `-exit` | together with `-report <seconds>`: saves the picture without the interface, and ends the program. The exit code is 1 if the upscaler which was asked for isn't active |
| `-size <width> <height>` | size of the picture, which is also what is upscaled to |
| `-fullscreen`, `-no-vsync` | borderless fullscreen, and no waiting for the monitor. In the window, Alt+Enter and the Performance window change both |

`Sandbox.exe -upscaler-test` goes through every quality and preset, prints a table with timings and returns 0 if all of them worked. It takes about 2 minutes. `-duration <seconds>` sets the time for each of them, `-screenshots <folder>` saves a picture of each.

## The editor

`Editor.exe [folder of a game or .scene] [-size 1280x720]` opens, edits and saves scene files. It does not simulate and has no code of any game. Without an argument it starts with a new scene and the assets of this repository; **File > Open folder** takes a game's.

The folder of a game may hold:

- `.types` files with its component types, which the game writes with `ComponentTypes::SaveSchema`. Components without one are shown and kept as the scene has them
- `.scene` files, listed in the Project panel. `Build`, `vcpkg_installed`, `ThirdParty` and folders starting with a dot are not searched
- imported assets in `Build\Content\` or `Content\`. One process uses one content folder, and it needs the sky picture of the engine too: copy `Assets\Images\wooden_studio_09_4k.hdr` into the game, then run `AssetImporter.exe add Assets/Images/wooden_studio_09_4k.hdr usage=data mips=no compression=no --root <game>`. Without it the editor warns and uses its own assets. Opening a game with other assets starts the editor again

To open `.scene` files by double click: in Explorer right click one, **Open with > Choose another app**, pick `Editor.exe` (**Choose an app on your PC**) and **Always**. The editor changes nothing in Windows by itself.

A new scene has a sky of two colours, a sun and light from all sides. Sky, ambient light, fog, post process and time scale are in the **Scene settings** panel. The **Endpoints** panel lists every endpoint of the scene, searches them and warns about those a game would never hear, such as a trigger kind without a trigger body. A click selects the entity. The grid on the ground (**View > Grid**) is not saved.

A new map is made from the **Create** menu, or by a short right click in the viewport, which makes the object at the point under the mouse, standing on what is there. Models and prefabs are picked from the imported assets. The handles of the selected objects move, turn and scale them, and one drag is one step of undo. Lights, cameras, sounds and everything else without a mesh are shown by icons, the selected ones also with their range, view or shape (**View > Shapes of all** for the others). A game finds things by the names which **Endpoints** components give them.

**Materials** of the scene are listed in their own panel: add, duplicate, rename, delete, and change every value with undo. Drag one onto an object for the mesh under the mouse, onto the tree for all of its meshes. Materials of models are read only until **Change it** makes one of the scene. The **Assets** panel shows what is imported: drag models, prefabs and sounds into the scene, textures onto objects. **Make a prefab of it** (Edit menu) writes `Assets\Prefabs\<name>.prefab` into the game. **Import** runs `AssetImporter` while the scene stays open, and files copied into `Assets\` of the game are offered in the panel, never imported by themselves.

**Terrain** is made by **Create > Terrain...**: tiles of a size, resolution and height range around the point, with grass, dirt, rock and sand to paint and a static collider unless it is switched off. The **Terrain** panel has the brushes (raise and lower, smooth, flatten, hole, paint, plants), the layers with their textures and a fill by slope and height, the kinds of plants (grass, flowers, pines or an imported model, with density, size, colours, slope, height and layer limits) and tiles which are added beside, whose edges fit. A stroke is one step of undo. While a brush is chosen the handles and picking rest. Plants are saved as maps of where they grow, and scattered again from them and the ground when the scene is shown.

Saving never loses parts of a game which the editor doesn't know: components without a type and surface shaders are kept. Where something can't be kept, such as a sound whose clip is gone, the editor says what before it saves over the file.

| Keys | |
| --- | --- |
| Right button held | Fly with **W A S E**, **Space** and **Ctrl**, the wheel changes the speed |
| **Alt** + left button, middle button | Orbit around the selection, pan |
| Numpad **1**, **3**, **7** (with **Ctrl** from the other side) | Look from the front, right or top, also **View > Look from** |
| Right click | Menu of the viewport |
| Click, **Ctrl** + click | Select, add to the selection. The first click on a model takes all of it, the next one the part |
| **W**, **E**, **R** | Handles which move, rotate, scale |
| **X**, **C** | Axes of the world or of the object, turn and scale around the middle or each around itself |
| **1** to **6** | Brush: raise, smooth, flatten, hole, paint, plants. The same key or **Escape** ends it |
| Left button with a brush | Sculpt or paint. **Shift** lowers, closes holes, paints the first layer, erases plants. **Escape** or right button takes the stroke back |
| **Ctrl**, **Shift**, both + wheel | Radius, strength, softness of the brush |
| **Ctrl** while dragging | Snap to the steps of the **Snap** menu |
| **Escape** or right button while dragging | Take the drag back |
| **Ctrl+D**, **Delete** | Duplicate, delete |
| **Ctrl+C**, **Ctrl+V**, **Ctrl+G** | Copy, paste (also into another scene), group |
| **F**, **F2**, **Escape** | Look at the selection, rename, select nothing |
| **Ctrl+Z**, **Ctrl+Y** | Undo, redo |
| **Ctrl+N**, **Ctrl+O**, **Ctrl+S**, **Ctrl+Shift+S** | New, open, save, save as |

At a start without an argument the editor offers to open the last scene. While a scene has unsaved changes, a copy of it is written every three minutes into `%LOCALAPPDATA%\Teleios Editor\Autosave\`, never over your file. After a crash the next start offers the copy: restore it, delete it or ask again later. A copy goes when the scene is saved or the changes are given up, and after two weeks.

The layout of the panels and the recent files are in `%LOCALAPPDATA%\Teleios Editor\`, the log in `Logs\Editor.log` beside the executable.

### Large worlds (`.data`)

A world is a grid of square regions, each with a scene of its own, which `WorldStreaming` loads around the players. **File > New world** makes one, **Open world** (or `Editor.exe <world>.data`) opens one. The **Map** panel shows it from above: wheel zooms, right or middle drag moves. A double click opens a region, on a free place it offers a new region, or a copy of another one moved there. Dragging a region to a free place moves it. **Remove from the world** only takes it out of the list, the scene file stays. The size of regions and the origin can be changed while there are none. The map has its own undo and **Save world**, **Ctrl+S** saves both.

The open region is edited like any scene, its border is drawn on the ground. Around it the neighbours are shown as they were saved last (**View > Neighbour regions** and the distance below); they can't be selected. Objects which stand outside of the region are marked in the tree and listed in **Issues**, where **Move to the region where it is** writes the selected ones into that region, after a question. Where the terrain doesn't fit a neighbour, the edge is drawn red, and **Issues** offers to take over the neighbour's heights.

A new region has no sun, a game has one for the whole world; the editor shows it with a sun of its own. A game loads imported files: after saving, **Import for the game** in the map panel imports what changed.

`Editor.exe -check <world>.data` opens the region with the most neighbours, prints how long that took and takes pictures, without changing a file. `-check` without a scene also builds a small world, and loads it as a game does.

### Screens of a game (`.rml`)

A scene names its screens: **Create > UI screen** and pick the `.rml` in the inspector; **Open** there or a double click in the Scene panel opens it. The viewport doesn't show them.

The same editor changes the UI documents of a game: **File > Open** takes a `.rml`, the Project panel lists those of the folder, **File > New UI document** makes one. The scene stays open behind it, the menu bar switches between **Scene** and the document, and each keeps its own undo history. Only the text which is changed is written, so comments, `{{ }}` and `data-` bindings stay. Its `.rcss` sheets are saved with it, and the editor asks when one was changed by another program.

The picture is the document at the resolution of the menu bar, as a game shows it, scaled into the middle of the window. A click selects. **React** hands mouse and keys to the document instead. Elements with `position: absolute` are moved by dragging and resized at their corners and sides (arrows move by one unit, with **Shift** by 8, **Ctrl** while dragging snaps to 8), which writes `left`, `top`, `right`, `bottom`, `width` and `height` in the units they have. Others change their place among their neighbours. The **Element** panel changes text, id, classes, attributes, the endpoint and the styles: **Changes go to** says whether a style is written to the element or to a rule, and how many elements use that rule. The **Sample data** panel holds values in the place of those of the game (kept with the settings of the editor). Keys: **Ctrl+S**, **Ctrl+Z**, **Ctrl+Y**, **Ctrl+D**, **Delete**.

`Editor.exe <folder or .rml> -check-ui [-pictures <folder>]` works on a copy of the documents: saves each unchanged, changes a text, a class, a rule and a position, compares what the saved files load with what was shown, undoes everything and compares the bytes.

`Editor.exe -check [scene] [-pictures <folder>]` opens the scene, or makes one of its own, edits it, undoes, deletes a model, a shape, a light and a decal and brings them back. Without a scene it then also builds a small map from nothing, saves and opens it, drags each kind of handle and shows every icon, operates menus and dialogs with mouse messages posted to its window (your mouse is neither used nor does it disturb) and takes pictures of the panels, the grid and a new scene, and makes a landscape with the brushes (sculpting, paint, a hole, plants), compares its pictures where it changed and undoes all of it. It compares the bytes of the saves and the pictures, prints what it checked and exits with 0 if all was right. The scene itself is not written to. `-settings <folder>` changes where the settings are.

## Import assets

The engine loads models, textures, audio and definitions only from imported files. `AssetImporter.exe` imports what is listed in `Assets\AssetList.txt` into `Build\Content\`, only what changed, and needs no window or GPU. Building `Sandbox` or `Tests` runs it by itself, and an asset which fails makes the build fail. Release builds copy the files to `Build\Release\Content\`.

To use a new model, texture, sound or definition, add it and build again, or run `AssetImporter.exe` without arguments. The textures of a model are added by themselves. A texture which code loads alone needs its settings: `usage=data` for everything but color (albedo) images, `mips=no` and `compression=no` for the flags of `Texture`. Commit `Assets\AssetList.txt`, it holds the ids.

A `.dds` which you made yourself can lie beside an image under the same name. It is used instead of the image then, with its own format and mips. A compressed one has to have mips, or `mips=no` in the list.

```bat
cd /d "C:\Projects\Teleios Engine\Build\Release"
AssetImporter.exe
AssetImporter.exe add Assets/Images/brickwall.jpg usage=data
AssetImporter.exe list
```

`add` puts a model (`.gltf`, `.obj`, `.fbx`), a texture (`.png`, `.jpg`, `.bmp`, `.gif`, `.tif`, `.tga`, `.hdr`, `.dds`), a sound (`.wav`, `.flac`, `.mp3`, `.ogg` with Vorbis), a definition (`.data`, saved by `DataFile::Save`), a scene (`.scene`, saved by `SceneFile::SaveToFile`), a tile of terrain (`.terrain`) or a prefab (`.prefab`, saved by `Prefab::SaveToFile`) into the list, relative to the root of the repository or the working directory. Only textures have settings. `--force` imports everything again, `--root <folder>` and `--content <folder>` use other folders. The exit code is 1 if an asset failed.

`terrain` makes tiles of terrain from a heightmap, writes them as `<picture>_<x>_<z>.terrain` into a folder inside of the root, adds them to the list and prints where the corner of each one goes:

```bat
AssetImporter.exe terrain C:/maps/island.png Assets/Terrain/Island tilesx=2 tilesz=2 range=300
```

The picture is a greyscale PNG or TIFF with 16 bits, or little endian 16 bit values without a header (`.raw`, `.r16`). Its top row is at the highest z, so it looks as the terrain does from above. 0 is the lowest height and 65535 the top of the range. A picture with `tiles * (samples - 1) + 1` pixels per side is taken as it is, another one is resampled. Running the command again replaces the tiles, with what was changed in them.

| Setting | Meaning | Default |
| --- | --- | --- |
| `size` | Metres of one tile | 1024 |
| `samples` | Height samples per side of a tile, 2^k + 1 | 257 |
| `lowest`, `range` | Height of the value 0, and from there to 65535, in metres | 0, 100 |
| `tilesx`, `tilesz` | Number of tiles | 1, 1 |
| `weights` | Texels per side of the weights of the layers | 256 |
| `width`, `height` | Pixels of a RAW file | square |

## Networking playground

`Sandbox.exe -networking` opens a menu for server, client, peer to peer or an offline playground. Its Instances tab starts more windows, bots and servers, which close together with the window that started them. At most one mode can be given directly:

| Argument | Meaning |
| --- | --- |
| `-server`, `-client` | window, server with a player or client |
| `-host`, `-join` | window, peer to peer |
| `-dedicated`, `-introducer` | no window: server, or a host which only brings peers together. Ctrl+C ends it |
| `-selftest` | no window: all scripted checks, exit code 0 if they passed. `-filter <text>` runs some of them |
| `-address <host>`, `-port <n>` | 127.0.0.1 and 27015 by default |
| `-tcp` | TCP for client and server |
| `-name <text>`, `-bot` | player name, player which moves by itself |
| `-key <64 digits>` | public key of the server or host to connect to, which it prints at its start. Without it the sample takes any server |
| `-loss <0..1>`, `-duplication <0..1>`, `-latency <ms>`, `-jitter <ms>` | bad network, outgoing UDP |
| `-duration <s>`, `-tile <0..3>` | ends by itself and prints a log, quarter of the screen |
| `-visible <m>` | `-server` and `-dedicated`: a client only gets the entities this near to its player |

For example, a server and a client side by side:

```bat
start Sandbox.exe -networking -server -tile 0
start Sandbox.exe -networking -client -bot -tile 1
```

## If vcpkg reports "no version database entry"

The vcpkg copy on the machine is older than `vcpkg.json` needs. Update it with `git pull` in its folder. Until then `/p:VcpkgManifestInstall=false` builds with the packages which are installed already, but these may be outdated: without our newest `steam-audio` patches the test "Default HRTF is symmetric" fails.

## Run the automated tests

`Tests.exe` needs no window, GPU or sound device. It uses the imported assets, and reads source files from `..\..\Assets\`. Run it from its own folder:

```bat
cd /d "C:\Projects\Teleios Engine\Build\Release"
Tests.exe
```

Use `/t:Rebuild` for a Release build whose results matter: one incremental Release build produced a broken `Tests.exe`, and a clean one fixed it.

It prints a summary and returns 0 when everything passed. `Tests.exe -ts=Audio` runs one suite (`Animation`, `Audio`, `AudioBalance`, `AudioScene`, `Ecs`, `Headless`, `Input`, `Network`, `Physics`, `Playground`, `Replication`, `Assets`, `Importer`, `Upscaling` and more), and `Tests.exe -ltc` lists all tests.

## Use the engine in your own application

`Sandbox/` is the template. An application project in this solution needs:

1. a project reference to `Teleios Engine`
2. `Src` on its include path, and the same C++ standard and runtime library settings as Sandbox
3. the same linker inputs as Sandbox, and vcpkg manifest mode on
4. its output in `Build\<Configuration>\`, beside the DLLs and the `D3D12\` folder
5. `TeleiosEngine.Content.targets` imported, which imports the assets and copies them in Release. A Debug build has to call `ContentPaths::SetContentFolder` with the `Build\Content\` folder of the engine

`Examples/MinimalApplication` does this from a solution of its own.

Then derive from `Application`, override `InitializeScene`, `OnFixedUpdate`, `OnUpdate` and `OnLateUpdate` as needed, and call `Run()`. A static library does not contain the third-party DLLs it uses, so those must be shipped beside the executable.

## Release an application with DLSS

`nvngx_dlss.dll` is copied beside the executable by the build and has to be shipped with it. The license of NVIDIA (`vcpkg_installed/x64-windows/x64-windows/share/nvidia-dlss/copyright`) has conditions for a release. Among others, the application has to name DLSS and show the NVIDIA marks on its splash screen, in its about box and in the credits of a game. Read it before you publish anything.

## Common problems

| Problem | Cause |
| --- | --- |
| `MSBuild.exe` is not recognized | It is not on `PATH`. Use the full command above. |
| `LNK1168` or "file in use" | Sandbox is still running. Close it and build again. |
| A shader or model is not found at startup | Wrong working directory. See **Run**. |
| `AssetIndex.bin is missing, the assets have to be imported` | Build the application, or run `AssetImporter.exe`. |
| `... is not imported. Add it with: ...` | The asset is not in `Assets\AssetList.txt` with these settings. Run the command of the message. |
| `LNK2038` runtime mismatch | The application and the engine use different configurations or runtime libraries. |
