# Midtown Madness 3 recompilation

**The recompile is done.** Midtown Madness 3, the 2003 Xbox racing game, is recompiled into a native
program: it runs as a real Windows, Linux and Android game, not in an emulator.

- **Native DirectX 11 and Vulkan.** Both renderers draw the game directly on your graphics card, and the Vulkan
  one runs as smoothly as DirectX 11. That is why it also **runs natively on Linux and the Steam Deck**, with no
  Wine or Proton needed.
- **Native on Android** phones and tablets too, with touch controls or a Bluetooth controller.
- Your screen's resolution and widescreen, up to 120 fps, controller or keyboard, two-player split screen,
  System Link, and optional mods.
- You need your own copy of the Xbox game.

**Support the project:** this is an independent project. No website or company pays me for it, so donations are very much
appreciated. If you enjoy it, you can [donate with Revolut](https://revolut.me/lakshyasingh). It is optional, and the game
stays free.

| Your system | Download |
|---|---|
| **Windows 10/11** | **[MM3-Setup.exe](https://github.com/lakshya16157/midtown-madness-3-PC-Native/releases/latest)** (under **Assets**) |
| **Linux and Steam Deck** | **[MM3-Linux-x86_64.tar.gz](https://github.com/lakshya16157/midtown-madness-3-PC-Native/releases/latest)**, see [Linux and Steam Deck](#linux-and-steam-deck) |
| **Android 11 or newer** | **[MM3-Android-1.1.apk](https://github.com/lakshya16157/midtown-madness-3-PC-Native/releases/tag/android-v1.1)** (under **Assets**), see [Android](#android) |

## Install and play

1. **Run MM3-Setup.exe.** Windows may warn because the file is not code-signed: choose **More info**, then
   **Run anyway**.
2. **Pick your game image**: an `.iso` or `.xiso` of your own Midtown Madness 3 Xbox disc (Europe/Australia,
   USA or Japan; not Asia, see [Supported discs](#supported-discs)). Setup finds it in Downloads, Desktop or Documents by itself. See
   [Ownership, disc images and DLC](#ownership-disc-images-and-dlc).
3. **Choose options**: extra cars, game improvements (on by default) and, if you are entitled to it, the
   official DLC (14 cars, 40 races).
4. Click **Install**, then **Play now**. Later, use the **Midtown Madness 3** shortcut.

For controller-first launches, tick **Skip the settings window next time** beside **Play**.
To bring it back, open **F10 → Next launch** in the game and tick **Show the settings window**.
For a one-time override in Playnite or Steam, add `--play` to start directly or
`--settings` to open the launcher. On Windows these options work with `mm3_recomp.exe`
and the launch script. On native Linux, pass them to `play-midtown-madness-3.sh`.
Launchers can also use `--fullscreen`, `--windowed`, `--window-size 1920x1080` and
`--set NAME=VALUE` for any `MM3_` or `RECOMP_` setting; `mm3_recomp.exe --help` lists them.

**Steam:** *Add a Non-Steam Game*, **Browse** and pick `mm3_recomp.exe` in the install folder. It does what the
`.cmd` does (settings, log, controller), and Steam's FPS counter, game recording and play time follow it
directly. If you play with the Vulkan renderer, pick `mm3_recomp_vulkan.exe` instead: `mm3_recomp.exe` would
start it as a second program. If Steam starts `Play Midtown Madness 3.cmd` instead, the game loads Steam's overlay itself, because
Steam may hook only the script (a `[MM3_STEAM]` line in `logs\last-run.log` says what happened;
`MM3_STEAM_OVERLAY=0` switches it off). Steam's own FPS counter
is a Steam setting: *Settings > In Game > In-game FPS counter*.

**Steam pictures:** a game added by hand shows a grey tile. Setup draws library pictures (portrait and wide
capsule, hero, logo, icon) from the game's logo into `steam-artwork` in the install folder and copies them into
Steam for a shortcut that already starts this install; the first time Steam starts the game from a shortcut made
later, the game copies them itself. Restart Steam to see them. A picture you chose yourself is never replaced,
and `MM3_STEAM_ART=0` turns the copying off. The title stays what Steam named the shortcut (`mm3_recomp`):
rename it in Steam under *Properties*.

**Everything stays in the install folder:** the game files and saves (`game_files`), your
settings (`display.ini`, `launcher.ini`, `language.ini`), the cache (`cache`) and the logs (`logs`).
Earlier versions kept the cache in `%LocalAppData%\xboxrecomp` and the settings in
`%LocalAppData%\MM3Recomp`; the game copies those settings once, and Setup removes the old cache.
The old cache's `Partition*.img` files look large in Explorer, but they are sparse files that use
almost no disk space (check **Size on disk**).

**Updating:** press **Check for updates** in Setup or in the game's launcher, then **Update this install**.
No disc image is needed, and your saves, settings and DLC stay.

You need a Direct3D 11 graphics card and about 6 GB of free space on Windows while Setup runs (about
4.2 GB stays in use afterwards), or a Vulkan driver and about 10 GB on Linux. The first start plays the intro movies for about 3½ minutes; the game has not frozen.

## Look and gameplay

The launcher opens before the game by default. Its two mods tabs each start with a choice:

- **Visual + audio mods**: the **Original look** (the Xbox visuals, camera, menus and HUD) or the
  **Improved look** (default), with the visual mods below, most with their own switch.
  Nothing on this tab changes the gameplay.
- **Gameplay mods**: **Xbox gameplay** (default) plays exactly as the Xbox game: its
  physics and damage, its cars for you and the opponents, its races and unlocks, its race
  arrow and minimap. **Modded gameplay** adds the gameplay mods below, each with its own
  switch.

Every choice includes widescreen, anti-aliasing and sharper textures, the accurate Xbox
sound processor, controller vibration, keyboard controls, System Link and many fixes. These
include working post-race menus, console-accurate car damage at 60 fps, visible rain, and
Spanish voices in Spanish.

**Mods:**

| Visual + audio (Improved look) | Gameplay (Modded gameplay) |
|---|---|
| Longer view distance | 20 extra circuit races (Washington DC and Paris) |
| Car headlight beams and glowing tail lights | [Extra cars](#extra-cars-and-car-workshop), editable in Car Workshop |
| Better street lamps that light more of the street, tunnels included | Circuit opponents in DLC and extra cars |
| Better night lighting: lights add up and fade as real light does, and lit cars keep their colour | Trees fall over when hit |
| Names, pictures and loading-screen route maps for the DLC races | Slipstream drafting (off by default) |
| In-game Graphics Settings menu | Rollover assist (off by default) |
| Exhaust smoke from each car's own pipes (off by default) | Route line on the map, race arrow hidden |
| Quit in the main menu, minimap compass pins hidden | Improved minimap, which shows more of the map at speed |
| Softer car paint reflections | Opponents match your car (off by default) |
| Photo mode: **F2** holds the race, **F8** then flies the camera, **F3** saves a picture, **F4** hides the HUD | Car damage, from no damage to 3x (Xbox values by default) |
| HD HUD: speedometers, icons and arrows at 4x, made by Setup from your own disc | Your car's damage, on top of car damage: invulnerable to 3x (Xbox by default) |
| | Opponents' difficulty 0 to 9 (5 = Xbox by default) |
| | Opponents use full-detail cars, as yours does (off by default) |
| | Free camera on a key of your choice (on with Modded gameplay) |
| | Freeze opponents and Stop the time limit: check boxes in the **F10** settings window, until you untick them or quit |
| | Unlock all vehicles, developer tools (off by default) |

## Graphics settings

| Setting | Where | Original look | Improved look |
|---|---|---|---|
| Window size, fullscreen, screen, aspect ratio | Launcher **Settings** | Yes | Yes |
| Maximum FPS (1-120: 120 is the game engine's limit, its car physics runs 120 steps a second), VSync (off shows each frame at once; the picture may tear), FPS in the title | Launcher **Settings** | Yes | Yes |
| Internal resolution, anti-aliasing, texture filtering | Launcher **Settings** | Yes | Yes |
| Object detail and building view distance | Launcher **Settings** | Xbox distances | 1x to 4x |
| Minimap style | Launcher **Settings** | Xbox minimap | Xbox, or improved with Modded gameplay |
| Widescreen HUD, smooth skyline, depth fog, field of view | Launcher **Visual + audio mods** | Yes | Yes |
| Lighting and the other visual mods | Launcher **Visual + audio mods** | Off | Each on or off |
| Night brightness | Launcher **Visual + audio mods** and **F10** | Xbox night | Darker to brighter, with Better night lighting |
| Renderer: DirectX 11 or Vulkan | Launcher **Visual + audio mods** | Yes | Yes |
| Don't wait for the GPU (off by default) | Launcher **Visual + audio mods** | Yes | Yes |
| Load all shaders before playing (on by default) | Launcher **Visual + audio mods** | Yes | Yes |

**Don't wait for the GPU** is for slow graphics chips such as the Steam Deck's. It is off on Windows and
on in the native Linux build, where waiting was the main slowdown. Each frame the game
reads a few small pictures back from the GPU, as on the Xbox: which lamp glows are visible, and the
sun flare. Normally it waits until the GPU has finished them. Ticked, it carries on without waiting:
faster when the GPU is slow, but it then reads last frame's pictures, so lamp glows can flash on
building windows. On a fast PC it makes no difference to the frame rate, so leave it off.

**Load all shaders before playing** (Vulkan only, on by default) stops the first-time stutter. The GPU has to
build a "pipeline" the first time the game draws something in a new way. The game saves every pipeline it builds,
and Setup adds a list built on the developer's PC. With this box ticked, start-up builds all of them on several
threads before the first frame (a few seconds); unticked, they are built in the background while the game starts.
A pipeline nobody has seen yet still builds once, the first time it is needed, and is then saved. DirectX 11 is
not affected.

While playing:

- **F10** opens the settings window with either look. Changes that need a restart say so.
  The **Freeze opponents** box at its top holds every race opponent's car where it is, at once,
  until you untick it (your own car is never held). **Stop the time limit** beside it holds the
  time left in Blitz races and timed Career jobs the same way. The window can be moved and resized.
  Settings the launcher fixes for this run (for example the Xbox view distance in the
  Original look) are greyed out, with the reason.
  **On Linux** F10 opens the same kind of window inside the game (the Windows one is a separate
  dialog): Freeze opponents, Stop the time limit, Maximum FPS, VSync, FPS in the title, Internal resolution and Night
  brightness, each applied and saved at once. Window size, anti-aliasing, texture filtering and view
  distance still change in the launcher Settings (restart). On a controller, Back plus a click of the
  right stick opens it.
- With the **Improved look**, **Graphics Settings** is also in the main menu (between Options
  and Profiles) and in the pause menu, so you can change them with the controller.
- **F11** or **Alt+Enter** switches fullscreen on and off.
- With **Modded gameplay** and **Free camera** ticked (Gameplay mods tab, where you can also
  pick its key), **F8** in a race frees the camera: **W/A/S/D** or the left stick fly, **Q/E**
  or the triggers go down and up, the arrow keys, the right stick or the mouse with its right
  button held look around, **Shift**/**RB** is faster and **Ctrl**/**LB** slower. Your car
  gets no input while the camera flies, and the camera stays within 400 m of it (the city
  only loads around your car). **F8** again goes back to the game's camera.
- **Photo mode** (Gameplay mods tab, **Photo mode**, on by default, with either gameplay): **F2**
  in a race holds the whole race still, with no menu (cars, traffic, police and the race clock
  stop; the game's own pause, **Start**, is unchanged). The camera stays on your car. While the
  race is held, **F8** (the free camera's key) frees the camera to frame a shot, even with
  **Free camera** off or Xbox gameplay; **F8** again puts it back:
  - **W/A/S/D** move, **Q/E** go down and up.
  - The **mouse** looks around, no button needed; the arrow keys turn too.
  - **Shift** moves faster, **Ctrl** slower.
  - On a controller: the left stick moves, the right stick looks, the triggers go down and up,
    **RB**/**LB** faster and slower, **A** takes the picture, **X** hides the HUD, **Y** lets
    the race run again.

  **F3** saves a picture of the window as a PNG in *Pictures\Midtown Madness 3* (the folder in
  `MM3_PHOTO_DIR` if set), at the window's size; a Windows chime confirms it. **F4** hides the
  race HUD (minimap, speedometer, name tags and the checkpoint arrow) for a clean picture and
  shows it again; it comes back by itself when the race ends. Menus are never hidden.
  **F2** again lets the race go on; a camera freed only for the hold goes back to your car. The
  game gets no input while the camera flies, and it stays within 400 m of your car. Sounds keep playing,
  and **F2** does nothing with System Link on. `MM3_PAUSE_KEY`, `MM3_PHOTO_KEY` and
  `MM3_HUD_KEY` (Windows virtual-key numbers) change the keys.
- **Opponents' difficulty** (Gameplay mods tab) sets how hard race opponents drive: **5** is
  the Xbox game; above 5 they accelerate harder, brake later and harder, take corners a little
  faster and stop holding back in the early races; below 5 they are slower.

## Extra cars and Car Workshop

Setup's **Add extra cars** adds nine community cars (see the [credits](#extra-car-credits)).
With **Modded gameplay** they appear in the car list after the original and DLC cars. To
hide them, untick **Extra installed cars** on the launcher's Gameplay mods tab. Xbox
gameplay always leaves them out, and opponents in the original races always drive Xbox cars.

**Car Workshop** lets you change them: name, menu ratings, top speed and acceleration,
weight, grip, gears, speedometer, paint and body.

1. Install [Python 3](https://www.python.org/downloads/) (keep the default options).
2. Download this project (**Code > Download ZIP** at the top of this page) and unzip it.
3. Close the game. In the unzipped folder, run
   `tools\car-mods\editor.cmd --game-dir "<install folder>\game_files"`, for example
   `--game-dir "C:\Games\Midtown Madness 3\game_files"`.
4. Pick a car under **Added**. Hover over any value for a tip. **Compare with** shows
   another car's values beside yours, and one click copies a value.
5. Click **Save & Apply**, then start the game to try your car.

The full guide is in [tools/car-mods/README.md](tools/car-mods/README.md).

## Controls

- **Controller:** Xbox and PlayStation (DualSense) controllers work, with vibration. Up to
  four players.
- **Keyboard:**
  - Driving: arrows drive, **Space** is the handbrake, **C** changes the camera.
  - Menus: **Z** confirms, **X** or **Escape** goes back, **Enter** pauses.
  - Hold **Ctrl** to enlarge the map.
- **Two players (split screen):** in the launcher's **Controls** tab choose what **Player 1** and
  **Player 2** play with: a controller, **Keyboard (arrows)** or **Keyboard 2 (WASD)**. Two players
  can share one keyboard with no key in common:
  - Player 1, right half: arrows drive, **Right Ctrl** = A / handbrake, **Right Shift** = camera,
    **/** = back, **Enter** = pause.
  - Player 2, left half: **W A S D** drive, **Space** = A / handbrake, **Left Shift** = camera,
    **Q** = back, **Tab** = pause.
- **Change bindings** in the launcher's **Controls** tab (Keyboard 2 has its own lists).
- **Graphics:** see [Graphics settings](#graphics-settings).

### Racing wheel

In the launcher's **Controls → Racing wheel** section, enable the wheel for Player 1 and
set the **Force feedback strength**. The wheel handles steering and separate accelerator and brake
pedals. The game gives a thumbstick and the triggers a 20% dead zone. The wheel makes up for it, so
small turns and light pedal presses register.

Set **Rotation** to how far your wheel turns from lock to lock, as set in its driver (900 on many
wheels). The game then steers fully at 90 degrees each way, and turning further holds full lock.
Left blank, the wheel's whole turn steers, which suits 180 to 270 degree wheels. Enter a smaller
number than your wheel's real rotation for quicker steering.

Wheel buttons 1 to 10 press A, B, X, Y, Black, White, Start, Back and the left and right stick
clicks, in that order. The wheel's hat is the d-pad. To choose your own, pick **Racing wheel
buttons (player 1)** in the Controls tab's **Bindings** list, select an action, press **Capture
wheel button** and press the button on the wheel. With a wheel the game uses Configuration C:
**X** shifts up, **A** shifts down (in a car with the manual gearbox), **B** is the handbrake and
**Black** changes the camera. The log (`logs\last-run.log`) lists each button you press by number.

Each pedal is released at whichever end of its axis it rests when the game starts, so pedals work
either way round. The log names each axis the first time it moves across most of its range
(`[WHEEL] Axis 3 moved from ...`), which tells you the axis numbers to enter.

When the game sets up driving controls with a detected wheel, it automatically uses the original
Xbox **Configuration C** for Player 1. **Options → Controller Setup** continues to show your
saved gamepad preset. The game uses that preset again the next time it sets up driving controls
without the wheel. Set **Vibration** to **On** in Controller Setup to feel wheel effects.

If the defaults don't match your wheel, adjust the three axis numbers. Add a minus sign to reverse
an axis. Leave the USB ID empty for automatic detection or enter your wheel's `VID:PID`.

**F10 → Next launch** also lets you enable the wheel and adjust feedback for the next session.
Feedback defaults to 0%. Above 0 it adds a centring spring while you drive and plays the game's
vibration signal, on drivers that expose the steering motor. Use the wheel's native device mode so the game can detect its axes and motor.

## Multiplayer (System Link)

Every player needs the same version and their own game files.

1. In the launcher's **Settings**, tick **Enable System Link**.
2. Enter the other PCs as **Peers** (for example `192.168.1.51:3075`).
3. In the game, choose **Multiplayer > System Link**.

Players on different networks can join through a private VPN. Allow the game's UDP port
(3075) through Windows Firewall. The full guide, for the internet and up to eight
players, is in [docs/MULTIPLAYER.md](docs/MULTIPLAYER.md).

## Linux and Steam Deck

### Native Linux (no Wine or Proton)

The native build runs on the Vulkan renderer, the same one Windows can use, so it plays as smoothly as on
Windows; this is the way to play on the Steam Deck.

Download **`MM3-Linux-x86_64.tar.gz`** from the [latest release](https://github.com/lakshya16157/midtown-madness-3-PC-Native/releases),
unpack it and run the installer. You need your own game image (`.iso`), Python 3.9 or newer
(`python3-tk` for the window), a Vulkan graphics driver and about 10 GB of free space:

```sh
tar -xzf MM3-Linux-x86_64.tar.gz
cd MM3-Linux
sh install.sh            # a window opens; or: sh install.sh --cli --iso /path/to/game.iso --cars --shortcuts
```

It installs to `~/Games/Midtown Madness 3`, adds a Desktop and applications-menu entry, and starts with
`play-midtown-madness-3.sh` there. The build runs on Ubuntu 22.04 / Debian 12 or newer (any distribution
with glibc 2.35+, including the Steam Deck's SteamOS). Unlike Windows, the downloadable races' loading
screens are not drawn (they keep the car picture), and Setup does not update itself: download the new
tarball. Saves and settings are kept when you install again. Please report problems on the
[issue page](https://github.com/lakshya16157/midtown-madness-3-PC-Native/issues).

**Steam Deck tip:** Steam's own frame limit (Quick Access menu, Performance) caps every game. If the game stays
at 40 fps whatever you choose in its settings, set that frame limit to **Off**.

### Proton or Wine (the Windows build)

The Windows build also runs on Linux and the Steam Deck through **Proton 8 or newer
(Proton Experimental recommended)** or a recent **Wine**. Install it with the same tool you play it
with, then start `mm3_recomp.exe` from the install folder:

- **Steam (also Steam Deck):** in Steam, **Add a Non-Steam Game** and pick `MM3-Setup.exe`; in its
  **Properties > Compatibility**, tick **Force the use of a specific Steam Play compatibility tool** and
  choose **Proton Experimental**. Run it to install. Then add `mm3_recomp.exe` from the install folder
  the same way (same Proton) and play that one. Controllers work through Steam Input.
- **Lutris, Bottles or Heroic:** add a Windows game with a Wine-GE or Proton-GE runner, run
  `MM3-Setup.exe` in it to install, then point the game's executable at `mm3_recomp.exe` in the install
  folder.
- **Plain Wine:** `wine MM3-Setup.exe`, then in the install folder
  `sh "Play Midtown Madness 3 (Linux).sh"` (Setup writes it; `WINE=/path/to/wine` picks another Wine).

The game brings its graphics shaders with it, so it does not depend on Wine's shader compiler (that
gave a white screen with sound before 2.3). The launcher, settings, saves and logs work the same as
on Windows (`logs` in the install folder). Proton 7 and older are not supported.

## Android

A native app for 64-bit ARM phones and tablets, drawn with Vulkan. The app contains no game files: it installs the
game from your own disc image.

1. Copy your own disc image (`.iso`, European, USA or Japanese disc) to the phone or tablet.
2. On the device, open the [Android release](https://github.com/lakshya16157/midtown-madness-3-PC-Native/releases?q=android&expanded=true), download the **`.apk`** under
   **Assets** and open it. Android asks once to allow installing apps from your browser or file manager.
3. Open **Midtown Madness 3**, tap **Choose the disc image** and pick the file. After a few minutes, tap **Play**.
   You can delete the `.iso` afterwards.

If you already have the PC version, you can copy its folder to the device and choose that instead.

- **You need** Android 11 or newer, a 64-bit processor with Vulkan (Snapdragon 845 or similar and newer recommended)
  and about 3 GB of free space, plus the disc image while installing.
- **Controls:** a virtual joystick, left and right keys, a wheel or tilt, with automatic gas if you like. The gear
  button opens these settings while you drive. Xbox and PlayStation controllers work by Bluetooth or USB.
- **Speed:** the game measures your device while you drive and picks a resolution that suits it for the next start.
  It never changes during a race. The first start shows *Preparing the graphics* for up to a minute.
- **Updates:** the app looks for a new version once a day and offers it with one button. Your game files and saves stay.
- **Tested on** two devices so far, with test versions: Honor MagicPad 2 (1080p, 60 fps) and Redmi Note 13 Pro+ 5G (540p, 60 fps).
  If something goes wrong on yours, use **Save logs for a bug report** on the start screen and
  [open an issue](https://github.com/lakshya16157/midtown-madness-3-PC-Native/issues).

The Android parts and how to build them are in [android/](android/README.md).

## Problems?

- **Which version do I have?** The launcher's title shows it, and Setup shows its own
  version next to **Check for updates**. Update to the latest release first.
- **A race doesn't finish:** in circuit races, checkpoints count only in order. If you miss
  one, the game tells you which, and you need to go back for it.
- **A save from a real Xbox says it is damaged:** run
  `python tools\saves\resign_save.py <its UDATA folder> <new folder>`, then copy the new
  `4d53002a` folder into `game_files\UDATA`.
- **No police ever appear in Cruise (cops set above None):** the game folder may be missing
  a disc file. The log says so in a line like `[MM3_POLICE] ... the model file
  Cars\washingtonpolice_lod1\body.cmp is NOT in this game folder`. Run Setup again with your
  disc image: it puts back only the files that are missing (or empty) and leaves everything
  else, saves and DLC included, as it is.
- **Stutter, a black screen while loading, or a picture glitch:** in the launcher, tick
  **Detailed log (for bug reports)** (Visual + audio mods) and play. It also logs every missing
  game file and the controller input, so use it for any problem you want to report. Every moment the game stops
  drawing for over a tenth of a second is logged with the game functions it was busy in.
  When the problem is on screen, press **F9**: the game saves the last seconds of frames
  (a picture sheet and a table) next to the log in `logs`. Attach the newest log and F9
  files to your issue, then untick the box (it costs a little speed).
- **Something else:** the game writes `logs\last-run.log` in the install folder.
  [Open an issue](https://github.com/lakshya16157/midtown-madness-3-PC-Native/issues) and
  attach it.

Your saves are kept when you run Setup again.

**Uninstall:** in Setup, pick the install folder and press **Uninstall...**. It removes the
program, the shortcuts and the cache, then asks whether to delete `game_files` (saved games and
settings) as well. From a command line: `MM3-Setup.exe --uninstall --dest <folder>`, plus
`--delete-game-files` to remove the saves too. Deleting the install folder by hand also works;
then remove the Desktop and Start menu shortcuts yourself.

## Official known issues

These come from the original Xbox game. They are kept so the game plays and sounds as it
does on the Xbox.

- **Paris police radio speaks Italian when the game is in Spanish:** the Spanish disc has
  no recording of the Paris police radio and plays the Italian one instead. Every other
  language has its own, and no Spanish recording exists.

## Support me

I am an independent developer and no website pays me for this project, so donations are very much appreciated. If you enjoy it, you can support me on Revolut:
**[revolut.me/lakshyasingh](https://revolut.me/lakshyasingh)**

## Extra car credits

The nine extra cars were made by members of the Midtown Madness modding community and
converted for Midtown Madness 3 by this project's tools. Thank you to every author.

| Car | Converted for Midtown Madness 2 by | Original model | Download page |
|---|---|---|---|
| Panoz GTR-1 | **Aaro4130** | ISI (original rFactor model); skins by Thunder-ice and Alexi99 | [Panoz GTR-1](https://www.mm2x.com/download-1336-panoz-gtr-1#1336) |
| McLaren F1 GTR (1995) | **Tsutarja495** | Firemint (Real Racing 2 model and textures) | [1995 McLaren F1 GTR](https://www.mm2x.com/download-2214-1995-mclaren-f1-gtr#2214) |
| Ferrari F2007 (Formula 1) | **Kunal** (Kunal2045) | Image Space Incorporated (original rFactor model); tested by Franch88, Riva and Sajmon14 | [Ferrari F2007 F1](https://www.mm2x.com/download-1220-ferrari-f2007-f1#1220) |
| Ford GT (2017) | **mm2mm1fan** | Firemonkeys (Real Racing 3 model), extracted by Eclipse 72rus | [2017 Ford GT](https://www.mm2x.com/download-2049-2017-ford-gt#2049) |
| McLaren Senna (2019) | **Tsutarja495** | Firemonkeys (Real Racing 3 model and textures) | [McLaren Senna 2-Pack](https://www.mm2x.com/download-2221-mclaren-senna-2-pack#2221) |
| McLaren Senna GTR (2020) | **Tsutarja495** | Firemonkeys (Real Racing 3 model and textures) | [McLaren Senna 2-Pack](https://www.mm2x.com/download-2221-mclaren-senna-2-pack#2221) |
| Ferrari FXX K (2015) | **Matyii** (Matyasd at MMArchive) | Firemonkeys Studios (Real Racing 3 model) | [2015 Ferrari FXX K](https://www.mm2x.com/download-1806-2015-ferrari-fxx-k#1806) |
| Koenigsegg Regera (2015) | **Matyii** (Matyasd at MMArchive) | Firemonkeys Studios (Real Racing 3 model) | [2015 Koenigsegg Regera](https://www.mm2x.com/download-1715-2015-koenigsegg-regera#1715) |
| Lamborghini Aventador LP700-4 | **BUGATTIMAN253MPH** | Firemonkeys (Real Racing 3 body); wheels, brake discs and calipers by Gameloft (GT Racing 2) | [Lamborghini Aventador LP700-4](https://www.mm2x.com/download-1465-lamborghini-aventador-lp700-4#1465) |

Several authors ask that their cars are not modified or reposted without permission. Each
pack's original readme is saved next to the game in `Extra cars - credits.txt`.

## Ownership, disc images and DLC

**You need a legal copy of Midtown Madness 3:** you must own the original Xbox game, and use
only DLC you are entitled to. The best way is to make the disc image from your own disc,
where your local law allows it. Setup does not include or download the game or its DLC.
A PC DVD drive cannot read Xbox discs: copy the disc with a modded original Xbox (an FTP or
file-manager dashboard such as XBMC4Xbox or UnleashX) or a drive with Kreon firmware, then
make the image with `extract-xiso -c <copied folder> MidtownMadness3.iso`. Setup's
**Make an image...** button shows the same steps.

### Supported discs

| Disc | Supported |
|---|---|
| Europe/Australia (English, French, German, Spanish, Italian) | Yes |
| USA | Yes |
| Japan | Yes |
| Asia | No: its game program is a different build, so Setup refuses it |

Setup checks the disc's game program and tells you if your image is not one of the supported ones.

These are the game image and DLC Setup was tested with. Download them only if you own a
legal copy of the game and your local law allows it:

- **Game image** (Europe/Australia, in English, French, German, Spanish and Italian):
  [Internet Archive](https://archive.org/details/midtown-madness-3-europe-australia-en-fr-de-es-it)
  (open **Download options** on the page).
- **Official DLC** (four car packs with 14 cars, two race packs with 40 Blitz and Checkpoint
  races): [MidtownMadness3DLC.zip from Digiex](https://download.digiex.net/Consoles/Xbox/DLC/MidtownMadness3DLC.zip)
  ([about the pack](https://digiex.net/threads/xbox-offline-xbox-live-downloadable-content-dlc-installers.675/)).
  The same pack is also on [Xbox-Scene](https://www.xbox-scene.info/files/file/167-midtown-madness-3/).
  Select the ZIP in Setup; do not run the Xbox installer inside it.

A link being online does not give you the right to use it. The full notes are in
[DEVELOPERS.md](DEVELOPERS.md#ownership-disc-images-and-dlc).

## Also from the shared mm3-recomp port

This version carries Matt Graham's current [mm3-recomp](https://github.com/MattSG/mm3-recomp)
work too. Where both ports changed the same thing, the behaviour above is the default. Added:

- **Renderer and platforms:** an SDL3 GPU renderer (Vulkan or Direct3D 12) next to Direct3D 11,
  with the Linux build scripts: `python scripts/setup.py --renderer SDL3_GPU`, or the
  `scripts/build_gui.py` builder.
- **Mods:** keyboard driving, menu mouse, skip intro movies, console-rate
  simulation, the collision cell guard and developer tools. Each has a `MM3_MOD_*` switch listed
  in [src/mods/mods.c](src/mods/mods.c). Its RmlUi launcher with the Mods tab stays available:
  start the game with `MM3_RMLUI_LAUNCHER=1`.
- **Debug tools:** an in-game ImGui interface and a teleport pipe, described in
  [docs/IMGUI_DEBUG_TOOLS.md](docs/IMGUI_DEBUG_TOOLS.md) and [docs/DEBUG_TELEPORT.md](docs/DEBUG_TELEPORT.md).
- **Multiplayer:** Xbox Live names are routed to [Insignia](https://insignia.live); sign-in is not
  verified yet.

The code is [GPL-3.0-only](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md) lists what it builds on.

## Credits and developers

Built on [mm3-recomp by Matt Graham (MattSG)](https://github.com/MattSG/mm3-recomp) and the
[xboxrecomp toolkit](https://github.com/MattSG/xboxrecomp). Maintained by
[lakshya16157](https://github.com/lakshya16157).

Building from source, tools and technical notes are in [DEVELOPERS.md](DEVELOPERS.md).
