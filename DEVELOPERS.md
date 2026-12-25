# Midtown Madness 3 PC Native: developer guide

Players: see the [README](README.md). This guide covers building from source, the tools and the technical notes.

## For developers and contributors

The Windows installer above is built from [installer/](installer/README.md), which packs
the native build, the disc extractor and the optional car pack into one `MM3-Setup.exe`.
The rest of this document covers building from source.

**Midtown Madness 3 PC Native** brings the Xbox arcade racing game to Windows
10 and Windows 11 x64 through static recompilation. This native MM3 PC port
uses the [xboxrecomp](tools/xboxrecomp) runtime and a Direct3D 11 renderer.

An improved and modded PC version with keyboard controls, widescreen graphics,
custom-car tools, gameplay repairs and performance work. Build it from your own
supported game disc with the instructions below. Recent quality-of-life updates
add a selectable transparent road minimap in the bottom-left corner, cleaner
logs and safer crash reports.

**Choose Graphics Settings in the main menu**, between Options and Profile.
Adjust resolution, fullscreen, maximum FPS, VSync and render quality, then choose **Apply**. Your
choices are saved, and settings that need a restart are clearly marked.
F10 also opens the desktop settings panel while playing.

**Credits:** This project builds on the original
[mm3-recomp by Matt Graham (MattSG)](https://github.com/MattSG/mm3-recomp) and the
[xboxrecomp toolkit](https://github.com/MattSG/xboxrecomp). Credit for that foundation
belongs to the original author and upstream contributors.

This fork is maintained by [lakshya16157](https://github.com/lakshya16157), with
assistance from OpenAI Codex on performance and runtime improvements, gameplay
fixes, and the custom-car tools.

## Project keywords

Terms that describe this project and help players find the right repository:

- **Game and project:** Midtown Madness 3, Midtown Madness 3 PC Native,
  Midtown Madness 3 on PC, Midtown Madness 3 PC port, Midtown Madness 3 for
  Windows, MM3 PC, MM3 native, MM3 recompilation, mm3-recomp.
- **Platform and technology:** Xbox to PC, native PC gaming, Windows 10,
  Windows 11, x64, x86-64, static recompilation, Xbox recompilation,
  xboxrecomp, Direct3D 11, D3D11.
- **Mods and improvements:** Midtown Madness 3 mods, MM3 car mods, custom cars,
  car workshop, car model conversion, keyboard controls, widescreen,
  graphics fixes, gameplay bug fixes, performance improvements,
  shader caching, frame pacing, improved draw distance.
- **Gameplay:** arcade racing, driving game, Paris, Washington DC,
  free-roam driving, Blitz races, Checkpoint races.

## How this fork was developed

The maintainer built and tested this fork from a Midtown Madness 3 `.iso`/XISO,
using the [xemu Xbox emulator](https://xemu.app/) to run the original Xbox game
as a reference during development. The native build extracts the game files
from a supported disc image and statically recompiles its Xbox CPU code into
a Windows executable; it then runs on the xboxrecomp runtime with Direct3D 11.
Launching that native executable does not require xemu.

Bring your own game disc or supported image. Game data, disc images, xemu BIOS
files and emulator hard disks are not distributed in this repository. The
[disc notes below](#which-disc) explain accepted native-build images; xemu's
reference workflow uses a bare XDVDFS XISO rather than a two-part redump image.

## Improvements in this fork

- **New in 2.2** (2.1 was pushed but never published as a release, so its changes ship here):
  - **Street props as far as everything else:** cones, bollards, the highway's white posts, barrels, benches and signs (the city's breakable objects) keep their 3D model to 125 m along the view, cross-fade to a flat billboard until 175 m and are billboards beyond (`sub_0016946B`, called for each prop by `sub_0016AEDB`; `sub_0016A476` sorts the billboards and draws them in two batches split at 175 m; `sub_00168DE5`, `sub_00168EC2` and `sub_00169171` derive the fade from both). The two distances are XBE constants at 0x3A8C90/0x3A8C94 that no setter reaches (`renderObjectsSetBillboardDistance` and `renderSetCityLodZones` are empty in this build), so with the 2x object distances thin props faded out long before the cars and buildings around them (user 10-30). `prop_distance_defaults` in src/mm3_render_distance.c scales both once by the object/LOD multiplier (`RECOMP_DRAW_DISTANCE`; 1 with the Original look) when it finds the retail 125/175, and logs `[MM3_DISTANCE] street props: 3D model to 250 m, billboards from 350 m`. The 50 m check beside it (`sub_0016AD55`) only draws a debug overlay. Test: tests/mm3_render_distance_contract.c reads both constants from the XBE and checks they are scaled once.
  - **Photo mode** (Gameplay mods tab, Pause and photos, on by default with either gameplay): **F2** holds the race still by running the engine timer's counter at 1/100000 (`sub_0016FC89`, src/mm3_pause_clock.c; no menu, the game's own pause unchanged) and nothing else (issue #59); while held the free camera key (F8) flies the camera even with the Free camera switch off (that flight lands when the race runs): W/A/S/D, Q/E, the mouse without a button (or the sticks and triggers); **F3** saves a PNG of the window (`nv2a_d3d_request_screenshot`, src/mm3_photo.c, Pictures\Midtown Madness 3); **F4** hides the race HUD (`nv2a_d3d_set_hud_hidden`: race frames skip their flat 2D HUD draws; the checkpoint arrow through `mm3_hud_race_arrow`) and it comes back by itself when races stop drawing. On a controller in the free camera Y holds, A takes the picture and X hides the HUD. Keys: `MM3_PAUSE_KEY`, `MM3_PHOTO_KEY`, `MM3_HUD_KEY`. Tests: tests/mm3_photo_regression.py, tests/mm3_cheats_regression.py.
  - **Typed cheat codes removed** (user 10-30): the opponents' difficulty is only the launcher's Opponents' difficulty (`MM3_AI_LEVEL`); `howhardcanitbe` and the launcher's Typed cheat codes option are gone (old settings files with `MM3_CHEAT_CODES` still load).
  - **Free camera** (F8, Modded gameplay), **Opponents' difficulty** 0-9 and **Your car's damage** (2.1): see the README.
  - **Freeze opponents** (check box at the top of the F10 settings window, works on click, session only; replaced "Opponents stop before the finish", which could not follow every Undercover mission's own Lua counting): `mm3_cheat_ai_frozen()` in `src/mm3_cheat_keys.c`; `mm3_ai_freeze_player()` (`src/mm3_ai_difficulty.c`), called around each car's update `sub_002203E5` (`src/mods/teleport.c`), pins every non-human player's car body (player+0x19C, +8, +0x3C, +4: pose +0xA4 0x30 bytes, motion cleared). The race-AI state hook `sub_0014194C` is not reached by opponents in practice (no `[MM3_AI_LEVEL]` line in any log). Logs `[MM3_AI_FREEZE]`. The F10 window opens at most 85% of the screen tall, resizes, and scrolls its settings above the buttons.
  - **Crash after a race fixed** (2.1): the best-times file holds 80 race tables on the Xbox and the circuit races make 100, so the writer padded with a negative count and ran out of memory after a race. Up to 100 tables are saved unpadded and read back in full; files with 80 or fewer stay byte-identical (src/mm3_score_tables.c).
  - **Check for updates** in Setup and the launcher (2.1, src/mm3_update.c, installer.py): GitHub's latest stable release, links limited to this repository's release downloads, SHA-256 and size checked. Every release must attach `MM3-Setup.exe` and `MM3-Setup.exe.sha256`, and `VERSION`/`MM3_VERSION` must equal the tag.
  - **Setup repairs a damaged install:** an existing `game_files` with the retail `default.xbe` but missing or empty disc files (a tester's Washington police model) gets only those files back from the disc image; nothing is overwritten. **Make an image...** in Setup explains how to copy your own disc. `[MM3_POLICE]` lines log the cruise police pool and a missing police model.
  - **Setup updates an install without the image** (installer.py `check_existing_install`, `install(None, ...)`, `--cli --update-game`, README "Update this install"): a folder with `setup-options.json` whose `default.xbe` is the retail one and whose recorded disc files (`setup-disc-files.json`) are all there is refreshed in place (exe, pdb, runtime, extra cars, circuit races, DLC loading screens, launcher script, shortcuts) and keeps game_files, DLC, saves and settings; anything essential missing sends the player to the image (`restore_missing_files`). The exe is replaced only if its SHA-256 still equals `exe_sha256` (the developer's own exe is kept). Tests: `UpdateInstallTest` and `WindowTest` in tests/test_installer_experience.py.
- **New in 2.0:**
  - **Headlights keep to the road:** in tunnels the wall beside the car turned pure white whenever the camera faced it (look left/right, or the chase view close to a wall), and it flashed as the camera moved. The light pass has no surface angle and the composite multiplies the light by the albedo twice (`4 x albedo x (base + albedo x light)`), so a light tunnel tile takes about ten times the light of asphalt. The front beam was 22 m wide (+-33 degrees at its widest) and the near-field pool 10 m wide, reaching 4 m back beside the doors. Now the beam is 12 m wide (a low beam's +-20 degrees: both lanes ahead, walls only further on) and the pool 5 m wide and 2.5 m tall, from the lamps to 14 m ahead. Open streets keep the same lit road (old and new shapes compared at the same spots). Found with two development commands on the teleport pipe: `carfields <mask>` (queue only some kinds of car field) and `carshape` (other front-field sizes, live); see DEBUG_TELEPORT.md. The flash that was left on a camera cut is fixed too: see "No flash when looking left, right or back".
  - **Pause menus dim the whole wide screen:** the race pause, the Cruise pause and the "Are you sure?" dialog dimmed only the 4:3 middle and left the scene at the sides at full brightness (measured on screenshots: sides 42/88 against 4/9 inside). The pause turns the race HUD off, so its full-screen dimmer took the menu path onto the 4:3 canvas, and the dialog's blended 256 px dimmer passed for menu artwork. In `nv2a_d3d11.c` a frame with at least `FRAME_SCENE_DRAWS` (150) depth-tested draws into a display-sized target has a live 3D view behind its menus (a race draws hundreds; the main menu's animated background and the car-select turntable a few dozen): there a dimmer, tint or fade across the canvas covers the whole display, and a blended full-canvas quad is never artwork (`[HUD] full-screen overlay over the 3D view` once). Menus without that view keep their black side bars. Test: `scene_overlays` in tools/xboxrecomp/tests/test_menu_placement.py, with two mutations that must fail.
  - **No race picture beside the loading screen:** after Restart, the loading screen showed the last race frame at the widescreen sides. The game draws it with the CPU into the displayed buffer after its last GPU frame; the 640x480 picture lands in the 4:3 middle of the widened surface and the sides kept what the GPU drew there. When the idle-CPU path (`nv2a_d3d_tick`) finds the shown buffer changed, `surface_black_sides` now blacks its sides, as a cleared menu frame has them.
  - **Checkpoint count without switched-off circuits:** with circuits off (Xbox gameplay) the profile box read "Checkpoint: 12/30": the installed circuits are races 20-29 of the Checkpoint list. `src/mm3_circuit_races.c` now leaves them out of the box's race count (`sub_001E0F69` from 0x10F994) and its won count (`sub_001E4F97` from 0x10F974, which tests the city's 64-bit Checkpoint medal mask at profile + 0x80 + (3 x city + 2) x 8: circuit bits are hidden for the call), so it reads "x/20" like the Checkpoint list. Other callers keep the game's numbers. Test: tests/mm3_circuit_strip_regression.py.
  - **"Cars: 50/46" in the profile box:** the owned count (`sub_001DE995`, called only by the main menu's profile box `sub_0010F9A3`) walks every catalog car and counts each whose unlock requirements are met, while the total is the length of the menu's list. The installer's nine cars have no requirements, so with them left out of the menu (Original look, Xbox gameplay) the box counted them as owned but not in the total. They are now moved past the end of the list for that count and put back afterwards (`src/mm3_car_order.c`). Test: the `hidden` case of tests/mm3_car_order_contract.c, which fails without the fix.
  - **Circuit rival in a faster car, not a slower one:** the circuit rival (Angelina or Mathilda, the first opponent) was meant to take the best car of a class two above the player's, but MM3's performance classes count down to the fastest (`VEHICLECLASS` 0 is the Koenigsegg's, 1 the Viper's, 3 the Mini's, 7 the trucks'; retail `placePlayerVehicle` gives classes above 3 the "normal" personalities), and `circuitRivalCar` asked for class + 2. Against the DLC R4000 (class 1) she drove a Mini every race (tester report). It now asks for class - 2, else class - 1, else the player's own class, and never for a class below 0. Each circuit opponent's car is logged as `[MM3_CIRCUIT] car <n> <model> (player's group <class>)`. Test: the mock catalog in tests/mm3_circuit_races_regression.py now numbers its groups the game's way (0 the fastest) and fails with the old direction.
  - **Car damage** (Gameplay mods tab, Difficulty: `MM3_DAMAGE_PERCENT` 0-400, 100 by default; Xbox gameplay sets 100). Damage: each hit adds its share times the car's damage factor (component +0x8718) times 0.0287 to the nearest zone, so `src/mm3_damage_diagnostics.c` scales that factor for the damage step `sub_001CDB6C` and puts it back; every car is affected and the game's zone cap still applies. Logs `[MM3_DAMAGE] car damage xN`.
  - **Stop the time limit** (check box at the top of the F10 settings window, beside Freeze opponents; works on click, session only; replaced the launcher's "Time limits" percentage, whose old `MM3_TIME_PERCENT` key is dropped quietly on load). Every time limit the scripts set is the timer `race_timer` (Blitz, timed Career jobs). `src/mm3_stop_timer.c` notes which timer object the list's create `sub_001F5F24` (name std::string in EAX) gives its seconds with `sub_001F5DBF` (ESI = timer). Timer object: +4 expired, +5 paused, +0xC start seconds, +0x10 start clock, +0x14 time left, +0x18 counts up, +0x19 repeats. While stopped, after each update `sub_001F5E01` (left = start seconds - elapsed; AL 0 on expiry fires the time-out) the start seconds move by what the frame took so time left holds, and an expiry is taken back. Bonuses still add; other timers and the race clock run. `mm3_cheat_timer_stopped()` in `src/mm3_cheat_keys.c`. Logs `[MM3_TIME]`.
  - **Night glass, wider:** glass that reads the display copy now reads the blank copy whenever the scene is lit (a light composite this frame or the last), also when it is drawn before this frame's composite or before this frame's copy (then it would show the previous frame's copy: ghosts that trail the camera). Logs `[D3D11] translucent glass read the display copy before this frame's light composite` once when that happens.
  - **Every tunnel uplighter lit:** the Peripherique tunnels' wall lamps are lamp-coloured 7 m spots aimed up (density byte 3), and `lamp_is_restored` took only lamps all round or aimed down, so retail's one-in-three rule left two in three completely dark: no glow, no light on the walls or road. Thinned spots aimed at least 0.3 up (`LAMP_UPLIGHT_MIN`) are now restored too, with the road pool `lamp_uplighter_spill` already gives the lit ones. With `RECOMP_D3D_PROFILE` on (Steam launches), each kind of fixture still left at the retail density is named once: `[MM3_LAMPS] left at retail density (one in N): colour, reach, aim, mount`.
  - **F9 traces the next frame:** besides the pictures, F9 on the game window writes the next frame's draws to the log (`[FTRACE]`: target, blend, depth, combiner and every stage's texture, without vertex programs or constants), at most 12 a run, so a capture of a rendering fault says which draws made it (`RECOMP_F9_FRAME_TRACE=0` disables). The pb executor polls the key itself, so the renderer tests that include `nv2a_d3d11.c` need nothing new.
  - **Tail and brake lamps light the road behind:** at night (and in the evening) each was a world-aligned cube around the lens, 4.4 m for a tail lamp and 6.8 m for a brake lamp, so every post, pole and wall within a couple of metres of the rear flashed saturated red as the car passed (a knocked-over crossing sign glowed red, user 10-27). They are now a low, lane-wide field like the reversing field (`CAR_REAR_WIDTH` 2.6 m, `CAR_REAR_HEIGHT` 1.4 m, tail 3 m and brake 5 m long, centred 1 m and 1.8 m behind the lamps, 0.35 m lower), along the car's rearward axis (`car_light_rear_heading`: exactly opposite its HeadLightEnv axis when known). Daylight keeps the faint field at the lens.
  - **Lamp posts no longer glow from top to bottom:** a glow-only lantern bulb (Paris FFCA85 bulbs beside a 7 m 60-degree spot aimed at the road, or a 9 m point; most of Washington's) got an added pool centred in the lantern: on a 5.2 m post its 4.7 m point (1.75 x the 2.7 m locator height; the post object's origin is 2.5 m above the road) lit the post from top to bottom (the light pass has no surface direction) and never reached the road, so every post showed a bright line as you drove by (user 10-27). Measured with `MM3_LIGHT_DUMP` and the live light queue: the line was record 00856945, W=H=L 9.44, at the lantern; the fixture's own spot (001C160F, 2.8 m up, aimed down) lights the pavement. Now a bulb whose fixture type has a lamp-coloured light of its own (reach 15 m or less) keeps only its glow, as on the Xbox; bulbs with no light of their own keep their pool. The fixture is looked up in LocalObject.bin as loaded (`lamp_effect_table`: "OTF0" v7, type records whose first byte counts their 0x56-byte effects) and logged once per kind: `[MM3_LAMPS] bulb ... keeps only its glow`. In the test scene the post's light fell from 26 to 5 while the road kept the same light. Test: `fixture_bulbs` in tests/mm3_lamp_lighting_regression.py.
  - **Street lamps light the street (pool spots):** going through every fixture type in both cities (inventory from LocalObject.bin; placements with `MM3_LAMP_SURVEY=1`, which logs each effect's type, authored light, locator table, object origin and world position once; ground heights by teleporting beside each type) showed the main street lamps light the road through a "pool spot": a lamp-coloured spot aimed down, set out from the post, in a fixture with a glowing bulb (Paris E9002163 1.06 m out and 0D17322D 2.49 m out, 1.7-2.3 m up; Washington's sodium cobra heads E9006FA2 2.18 m out, 2.2 m up). Its intensity byte (+0x11, which scales the colour before submission) left the pool at 15-20% of the lamp colour, and the PC's architectural gain at about 11%, so night streets were dark between glowing lanterns. `lamp_is_pool_spot` now lights it at `LAMP_STREET_POOL` (30%) of the lamp colour at the retail 7-8 m reach and 60-degree cone (the street reach and cone made the pools floodlight-sized: light mean x6), and `lamp_pool_spot_place` moves the pushed record (the free slot at the queue count, type 1) out to `LAMP_POOL_OFFSET` (3.5 m; `MM3_LAMP_POOL_OFFSET` tunes it) from the post along its own direction, so the post stands at its pool's dim edge instead of being lit up to the apex. Measured with light dumps at every third circuit gate: Paris pools appear along the pavements (frame light mean at the E9002163 crossing 21 -> 77) and lit post detections fell back to the pre-change set (sign brackets, a pole in a traffic light's beam, highway poles against the sky); Washington's lit pole bases went from 52 detections in 26 views to 14 in 9, all faint. A spot inside a globe on its post's axis (Washington 74606803, E9005B70) shines down the post itself and keeps the retail strength. Tests: `pool_spots` in tests/mm3_lamp_lighting_regression.py.
  - **No more light lines beside lit edges:** at night every lit silhouette (lamp posts, cars, kerbs, signs) had a thin bright line of lit background on one side and a dark line on the object itself. LightDraw reads the scene depth at the title's own tap, `u = 2x + 1.5`, `v = y + 0.5` in texels of the Y16 depth view (written by the volume builder at vertex +0x14/+0x18 from the screen position), aimed at the lit pixel's own high-word texel in Xbox pixel conventions. Upscaled, that tap landed about 2 host pixels right of and 1 below the lit pixel at 2.67x (measured by cross-correlating light-buffer edges with depth edges in `MM3_LIGHT_DUMP` frames). The light pass now loads the lit pixel's own texel (`ps_flags` 0x1000 in `shade()`; the local-light view of `y16d_ps` is unshifted), and light and depth edges coincide (measured offset 0 in x and y). Test: `nv2a_light_volume` `check_depth_own_pixel`, which fails without the fix (the pixel left of a depth edge read the far side).
  - **Light volume watch** (`src/mm3_light_watch.c`, on with `MM3_LIGHT_WATCH=1` only; Steam launches had it on until the 2.0 release, but it matches every light against both neighbouring frames on the game thread, the limit at long view distances): the native volume builder `sub_00013068` (record in EAX, 22 arguments, output polygon of 0x40-byte screen vertices; it clips each box at the near plane, projects the corners and keeps their gift-wrap outline, `sub_0022FE8C`) is watched over three frames, and lights whose record moves, aim turns, volume is not drawn, polygon jumps, or that vanish or appear for one frame are logged as `[MM3_LIGHT_JUMP]` with a QPC time (`qpc_ms`, the clock of `[ODD_FRAME]`), at most 120 lines a run, plus a count each minute. A rejected light that covered the screen a frame earlier also gets the builder's leftover stack dumped (corner depths, clipped corners, projected points, bounds). Findings so far: the volumes are built correctly; one-frame changes are traffic relocations, lights leaving the view and look-alike tunnel lamps.
  - **No flash when looking left, right or back:** with the Improved car lighting, a right-stick look in a tunnel showed about one frame in three looks much brighter or darker, sometimes with a white silhouette of the car where it stood a frame earlier (self-play, Night Driver, teleport 1858.8 -653.8 3.961). A look is a camera cut, and MM3 draws the first frame of the new view with the lights and objects it chose for the old one: light dumps over ten cuts show that frame's light buffer at about half the brightness of the next, with a tunnel lamp missing and about 600 extra world draws; the next frame is right. The first fog pass of each frame (`sub_000F8DCE`, `cut_send` in src/mm3_native_fog.c) now compares its camera's rotation with the last frame's, and on a turn past 45 degrees (no camera turns that fast) sends an ordered host command (`NV2A_HOST_HOLD_TAG`, a no-op on the Xbox) that keeps that frame off the screen: the old view stays up one refresh longer, the flip still paces, and the flip after a held one is always shown (never sent into a push buffer the title is recording for replay). Self-play A/B at that spot, one-minute rounds switched with the dev pipe's `cuthold`: 3 and 6 flashes in 98 and 152 looks with the hold, 38, 35 and 6 in 92, 80 and 80 without. With every cut timestamped (`MM3_CAMERA_CUT_LOG=1`, 634 cuts), no flash followed any of the ~300 held look cuts; without the hold they came 2-8 ms after the cut (the cut frame itself). The few left in both modes came 3-6 frames after the debug teleport swung the camera round (66-76 degrees, then several fast frames), which driving does not do. Part of the car lighting; `MM3_CAMERA_CUT_HOLD=0` turns it off. `[MM3_CUT]` names the first cuts, `[D3D11] held back a frame` the first hold, and `[DISPLAY]` counts refreshes repeated "for flips the title held back". Tests: the cut cases of tests/mm3_native_fog_contract.c, the hold tag in tests/mm3_native_fog_decoder_regression.py, `hold_cases` in tests/mm3_present_pacing_contract.c and the held flip in tools/xboxrecomp/tests/nv2a_display_stats. Tools added on the way: `RECOMP_FRAME_TRACE_FRAMES=<n>` traces n consecutive frames per flag file, `RECOMP_FRAME_TRACE_LIGHT=1` leaves out vertex programs, trace and light-dump lines carry `qpc_ms`, `MM3_LIGHT_DUMP_FRAMES=<n>` dumps n consecutive light frames, and `[D3D11_LIGHT] light pass reads a depth view from N frames ago` reports a cached depth view.
  - **No old frame's lighting left on screen at night:** swerving left and right sometimes left an earlier frame's lighting on screen, lit patches staying where walls and arches had been a moment before. Right before the light pass MM3 draws its 40x30 brightness probe with the scene's depth buffer address; when that draw inherits a stencil test from the one before it, the renderer binds a 40x30 depth buffer of its own there. LightDraw's depth view was looked up before its own targets went on, found that small buffer and rebuilt its view, then, after binding, sampled the scene buffer's view, last rebuilt whenever the lookup had last found the scene: an old frame's depth, so the lights fell where things had been. In a tester's log the profile's `light-depth src=002DC000:90x68` (the probe's buffer) showed only in the seconds before each of their F9 presses (10 of 133 one-second reports, none in the first 82 s of night driving). Depth-format textures now read the most recently bound depth buffer at that address that covers them (`depth_find_texture`), and `[D3D11_LIGHT] depth view at ... reads the 640x480 depth buffer, not the 40x30 one bound there since` names the first times that decides; `RECOMP_D3D_DEPTH_LAST_BOUND=1` restores the old lookup. Test: `check_probe_depth` in tools/xboxrecomp/tests/nv2a_world_lighting (dark with the old lookup, lit now).
  - **Read-back no longer pastes the glow into the light buffer:** MM3 draws its glow and blur (320x240) in the memory of the 640x480 light buffer. The flip's read-back of those images looked like CPU writes to the light buffer, whose next sync pasted them in: normally before its clear, where only its unused alpha kept them, but a read-back landing late, after the clear, put the old blur over the new light (one upload in the tester's logs touched only the blur's rows, as a late one does). Write-back now hands its bytes to every other target over the same memory as theirs (`writeback_share_row`; a swizzled target through the raw bytes its shadow is decoded from). `RECOMP_D3D_SHARED_UPLOAD=1` restores the paste. Test: `shared_memory` in tools/xboxrecomp/tests/nv2a_surface_sync.
  - **Stefano's madness (Washington 05/01) winnable by ramming at 60 fps:** the player's hits on Stefano's limo did little or nothing, while his own hits on Michael's limo counted. The job's script drops Stefano's damage factor (`playerSetDamageFactor`, component +0x24 via `sub_00218A58`) from 0.16 to 0.0001 for 0.2 s whenever the player hits him. The Xbox applies a hit within its frame, before the script can react; the 60 fps damage grouping (see "Car damage at 60 fps everywhere") applied part of each hit in the next game frame, after the drop, so the player's hit kept only what its own game frame applied (none of it when found in a console frame's later game frame). Each hit now keeps the factor it was found with. No other job changes a factor in reaction to hits. Test: the 05/01 case in tests/mm3_damage_frame_regression.py.
  - **Night brightness setting** (launcher Visual + audio mods tab, under the lighting options; F10 "HUD and lighting", applied live): the night world light, the share of the game's own night colours the Improved world lighting keeps where no lamp, headlight or window lights a surface (`MM3_NIGHT_WORLD_LIGHT`, 0-100, default 25). It is a display setting (`night_light` in display.ini, `mm3_world_lighting_set_night_light`), greyed in both places when Improved world lighting is off or the Original look is chosen. Tests: tests/mm3_display_ui_regression.py, the live case in tests/mm3_world_lighting_regression.py, tests/mm3_launcher_regression.py (layout).
  - **Lamps light more ground, falling off as real light does** (user, 2026-10-28: "increase the area of illumination of all types of street, road, underground lamps a bit more" and "added using real life physics, not just linearly"):
    - Every lamp-coloured, lamp-sized light (street lamps and their pool spots, tunnel, wall and low road lamps, the tunnels' uplighter pools; not floodlights, signs, neon or signals) reaches 1.3x further (`LAMP_AREA_REACH`, `MM3_LAMP_REACH` 1-2).
    - MM3's light pass uses one volume texture for every light (Light/LightVolume_Point, read at guest 0x80577000 and compared byte for byte; LightVolume_Spot is not bound): 1 - d^2 from the volume's centre, a flat-topped disc. With `nv2a_d3d_set_local_light_falloff` each light's energy is scale * k / (d^2 + k) * (1 - d^4), d^2 read back as 1 - attenuation, k the source size (0.5; k 1 is the authored profile itself) and the scale (1.27) the one that keeps the authored total over the volume: inverse-square from a source of that size, bright under the lamp, fading outward, ending at the volume's edge (see "Night lighting without the strobe" for the first, sharper version).
    - With `nv2a_d3d_set_local_light_sum` lights add as light does: each screen-blended LightDraw writes 1 - exp(-E), so the 8-bit buffer holds 1 - exp(-sum of E) in any order (screen accumulation alone gave two half lights less than one full one); the composite decodes the sum, applies the gain and eases the brightest channel above 0.6 toward the white point 0.9 (a camera's shoulder) instead of the old 0.85 ceiling. Lone dim lights are unchanged.
    - Night A/B in self-play (Night Driver, four spots, `MM3_LIGHT_SUM=0 MM3_LAMP_REACH=1` for the old look): same overall brightness, the road in front of the car up to 19% brighter. `MM3_LIGHT_SUM=0` restores the screen ceiling and the authored profile, `MM3_LIGHT_FALLOFF=0` the authored profile only; `[MM3_LIGHTING] ... accumulation=energy sum falloff=inverse square` reports it. GPU tests: `check_light_sum` and `check_light_falloff` in tools/xboxrecomp/tests/nv2a_world_lighting/test_light_volume.c, sum-mode composite cases in test_world_lighting.c; tests/mm3_lamp_lighting_regression.py `lamp_area`.
  - **Night lighting without the strobe** (user, 2026-10-29: "When I drive in the night. The car gets black white black white too much"):
    - At 200 km/h on the Peripherique (the tester's route, from their log's camera positions) the car passed two or three lamps a second. The first falloff (k 0.16 with a (1 - d^4)^2 edge, scaled 2.22 on the volume's centre slice) gave a car roof 3.8 m below a lamp about 1.2 and 7 m further along the road 0.07, 19:1 where the authored profile gives 3:1, and on the road plane it kept only 57-71% of the authored total. Now k 0.5 with the authored edge, scaled to the authored total over the volume, and the shoulder levels off at 0.9 (`nv2a_d3d_set_local_light_shape`, set in src/mm3_world_lighting.c; the renderer computes the scale).
    - Self-play along the street under the Peripherique, 60 steps of 3 m with the car's brightness measured in each picture: its brightest step 87/255 instead of 123, and a lamp that took it to 89 now gives 32. The dark steps (9-10/255) are the night world light, the same for every shape; F10's Night brightness lifts them (15 at 50%).
    - Tunnels were the white half: down the Night Driver tunnel the car reached 232/255 and the near wall was white. The uplighters' road pools (every uplighter lit since 10-27, 1.3x reach since 10-28, adding up) overlapped; half-strength restored lamps changed little. `LAMP_SPILL_PEAK` is now 0x24 (was 0x48): the car at most 125, on average 49 instead of 60, the road still lit.
    - Measured live with three new teleport-pipe commands: `lightshape`, `lamptune` and `nightlight` (DEBUG_TELEPORT.md). Tests: `check_light_falloff` (the default and the authored shape, the scales 1.27, 1 and 2.81, refused values), the composite at white 0.9 and 1 in test_world_lighting.c, the uplighter pool colour in tests/mm3_lamp_lighting_regression.py.
    - Highway lamps (user, 10-29: "on the highway there are other types of lamps as well. can you also do the same for them?"): the Peripherique's central barrier carries double lamps (type D326CD11: two FFCA85 bulbs 4.27 m up on arms 1.8 m to each side, and the fixture's one light, a 9 m point 2.11 m below the object's origin, at the foot of the post, beside the inner lane; found by matching the lamp survey's world positions against the circuit-29 route). With no street mounting it is a restored lamp: lit at every post since 10-21 (one in two on the Xbox), 11.7 m since 10-28, and a passing car drove through its core. Washington's 8 m sodium and white points at their objects' origins (E6D475B7, E6D43F69) are the same kind. Restored lamps with no street mounting (`lamp_spreads`: the light at the foot of a post, on a wall, in a tunnel, or a lamp head whose object is not on the road; not pool spots, not lanterns on 1-2 m posts, not street lamps) now spread the same light wider: `LAMP_SOFT_SPREAD` (1.41) times the reach at half the colour. The falloff's tail is the colour times the reach squared, so the road gets the same light and the far reach is kept, while the peak halves and neighbouring pools meet (the double lamp: 16.5 m at half the colour). Each kind is logged once: `[MM3_LAMPS] lamp FFCA85 (9 m all round, light 2.1 m below its object) spreads its light: 16.5 m at 50% of the colour`. Not measured in the game (the tester checks it). Test: `soft_spread` in tests/mm3_lamp_lighting_regression.py; 50 of the 157 city light descriptors spread when they have no street mounting.
  - **Middle and side street lamps matched** (user, 10-29: "decrease the normal road light brightness as well, like the highways" and "the lights in the middle and the lights at both extreme ends of the road, please match both of their light intensity on the road"): on the Xbox a middle double lamp (its authored 0.148 of the lamp colour at the foot of the post) and a side lantern's pool spot (0.148 near its pool's centre) lit the road alike. Here the middle ones gave about 0.09 after the spread above (1.27 at the falloff's centre, half the colour, net retail through the 1.3 composite gain), the side pool spots 0.39 (`LAMP_STREET_POOL` 0.30 of the lamp colour since 10-27, x1.3) and street-mounted lamps 0.12 (0.85 x 1.3). Pool spots now light their pool at 0.075 of the lamp colour (0.0975 after the gain; the share may now be below the authored intensity) and street-mounted lamps at `LAMP_STREET_DIM` 0.8 of their former strength (0.093). Short-post lanterns (E9006FA2: 0.098 x 0.88 at the road, about 0.086) already matched. Estimated from the fixtures' authored values and mounts (the pool spot's ellipsoid centre 1.6 m below the road, the road at 0.35 of its half-length), not measured in the game. Test: `street_match` in tests/mm3_lamp_lighting_regression.py (reset() keeps 1.0 for the older street tint checks).
  - **Lit paint keeps its colour** (user, 10-29: "Preserve the car's paint color at night, a bit of this, because the color can get too bright"): the composite adds 4 x albedo^2 x light, so a pale or polished car under a lamp took its brightest channel past white, where it clipped while the other channels kept rising: the paint went flat and pale. With the light sum on, the shader now eases the brightest channel of that light term above 0.6 toward 0.92, all channels by the same factor (`nv2a_d3d_set_local_light_exposure`, `light_tone.zw`, set in src/mm3_world_lighting.c; `MM3_LIGHT_EXPOSURE=0` turns it off; the `[MM3_LIGHTING]` line adds `exposure=0.60-0.92`). Surfaces up to about 0.4 albedo never reach the knee. GPU test (`check_exposure` in tools/xboxrecomp/tests/nv2a_world_lighting/test_world_lighting.c): a bright red material (E0/20/20) under a half buffer gives 255/13/13 without it (red clipped) and 234/5/5 with it (the light's red-to-green ratio kept); the 64/255 grey cases are unchanged.
  - **Softer car paint** (user, 10-29: "slightly increasing car-paint roughness, so the reflections are softer not just a bright blob"): car paint mirrors the display copy the title takes before drawing cars (the top half of the screen, flipped, in a 256x256 target), as sharply as glass, so a lamp, glow or bright sky above a car showed on its paint as a hard bright spot. Opaque draws that read that copy (`screen_copy`) in a 2D stage now take it blurred (`ps_flags` 0x10000 with the stage in bits 17-18; `soft2` in the pixel shader: 13 bilinear taps, the centre, six at half the radius and six at the radius, a Gaussian-like disc that keeps the light). The radius is `MM3_PAINT_SOFTNESS` display pixels (default 6, 0-32; 0 keeps the Xbox's sharp mirror, as the Original look does), round on screen: the copy spans the display's width across and half its height down (`paint_soft` = radius / 640, radius / 240). Translucent glass keeps its sharp reflection (or the night glass blank). Logs `[D3D11] car paint mirrors the display copy in stage N (mode M): softened over X display pixels` once. Test: tools/xboxrecomp/tests/nv2a_world_lighting/test_paint_softness.c (a 4-texel white band: sharp 0/255 edges off, a soft hump peaking near 190 with the same total light on, glass, other textures and softness 0 unchanged; MSAA 1/4, scale 1/3, generic and specialised shaders).
  - **The power source in the log** (`[MM3_POWER]`, src/mm3_direct_log.c, every launch): mains or battery with its charge, and battery saver, at start and whenever it changes (checked every 30 s). A tester's slow night run (10-29) was on battery, at 4x distances, beside a four-way offline test run: 9.2 frames over 25 ms per 10 s against 0.5-0.9 in their mains runs, 121 of the 170 slow frames with no renderer stall (the game thread late), file reads of 40-75 ms. The light volume watch, which worked on the game thread every frame, is now off unless asked for.
  - **Damage in the destroy-a-car jobs checked** (`MM3_DAMAGE_TRACE=1` logs each contact and damage step by game frame with the factor in force): Paris 05/01 and 06/02 and Washington 04/02 and 06/02 set their damage rules once; in self-play the Hot Shot Getaway's producer took up to +58% part damage per application from rams. Washington 05/01 is the one job that changes a factor on contact. Within a frame Stefano's car updates before the player's, so a crash the player drives into him is found after his damage steps and his factor is 0.0001 by his next ones (traced): the player's own rams barely hurt him, on the Xbox as here (same code, same car order); his own crashes (into Michael's limo, walls, the player when he is the one moving) count, now with the factor they were found with.
  - **F10 and the in-game Graphics menu follow the launcher's modes:** settings the launcher fixes for a run were still offered there: the minimap style (stock with the Original look or Xbox gameplay, `mm3_minimap_improved`), both distances (1x with the Original look or "Longer view distance" off) and the aspect ratio (4:3 with "Widescreen view and HUD" off). Changing them did nothing, and Apply saved the forced 1x/4:3 over the player's own stored choice. `mm3_display_setting_fixed` names each fixed setting and why: F10 greys it ("Greyed out: ..." in its status line), the Graphics menu marks it "(Fixed)", shows the reason as its help and ignores its choices, Restore defaults keeps it, and a commit keeps the live value while saving the stored one (`s_stored`, the settings file without the launcher's overrides). Tests: the `fixed` run of tests/mm3_display_ui_regression.py and the fixed block of tests/mm3_graphics_menu_contract.c.
  - **Loading screens with a route map for the DLC races** (user, 2026-10-28: "in DLC please when the race is loading, there should be a big map as well"): the DLC's Blitz and Checkpoint races 11-20 have no loading screens. The game asks for LoadingScreens/<Language>/<City>/<Mode>/Loading10-19.tga, finds none and shows the car's picture or Default.TGA, and the DLC itself holds only race scripts and copies of races 1-10's icons. Setup now draws them from the player's own files (`tools/races/dlc_loading.py`, run by prepare.py through `circuits.race_entries`):
    - Race NN takes the retail screen of race NN-10 in its city, mode and language (picture, frame, hints). Its name (Arial Bold Italic, as retail) and description (Tahoma Bold; the text of `src/mm3_dlc_races.c`) replace the retail ones, whose letters are painted over from the picture around them.
    - The map is the city map texture (Menu/Gfx/Maps/0.cdds and 1.cdds, stored upside down and stretched; the retail maps show it at one scale, 0.077-0.261 px/m). It is recoloured through a 17x17x17 colour table measured on 37 of the 40 retail maps, each placed by its checkpoint balls, whose positions the race scripts give (worst ball 1.5-12 px off). The map fits the whole route, as retail's do.
    - The route runs from the start through every checkpoint in turn along the street graph (tools/races/data). A road end the graph leaves alone joins road ends within 35 m (Paris road 32 by the Etoile). A leg cuts straight across parks and plazas, or bends once round a pond or corner, when the streets go more than twice as far and the map shows open ground (Constitution Gardens, the Etoile). Green ball at the start, red at each checkpoint, a bigger red one at the finish.
    - 200 screens (40 races x 5 languages, about 0.4 MB each) go into Data_dvd.zip as LoadingNN_mm3.tga, deflated as retail stores its 655 loading screens (prepare.py now deflates added .tga entries; everything else stays stored), and are listed in Data/mm3_dlc_loading.ini.
    - In the game, `sub_001E8184` writes the name to an output stream and finishes it with ".tga" (0x3AFFB4, returning to 0x1E82AC). The stream's buffer (vtable 0x384FD8; its write `sub_00018CA9` appends to a std::string at +4) holds the name, and `sub_002430FD` finishes a listed one with "_mm3.tga". `MM3_DLC_RACE_INFO=0` keeps retail.
    - The city maps are read with the new pure-Python `cdds_to_dds` (tools/car-models/mm3_textures.py): it matches decdds on all 2,119 2D textures in Data_dvd.zip except the last byte of 713 whose stream ends in a literal, which retail's decoder never writes. Setup bundles Pillow for the drawing; without it the races keep the car picture.
    - Data: `python tools/races/dlc_loading_data.py routes|colours` (dlc_loading.json, development only, numpy); previews: `python tools/races/dlc_loading.py preview <dir> [--language French]`. Tests: tests/mm3_dlc_loading_regression.py (text as the C table words it, every route through every checkpoint in order without long detours, and the screens: retail format, the picture and hints untouched), the loading cases of tests/mm3_dlc_races_contract.c, the prepare check of tests/mm3_circuit_races_regression.py and the decode cases of tests/test_mm3_textures.py.
  - **Slipstream never holds a car against the one in front** (Modded gameplay, `MM3_DRAFTING=1`): a tester's car "clipped to the back" of Olle's SUV after a side swipe in Paris 06/02 Desperate Hours. The wake began 1.5 m behind the car in front's centre, so with the bumpers touching (centres about 4.5 m apart) the follower still got the full push into it, and it kept pushing right after the crash. Now the wake starts once the centres are 6 m apart (full from 8 m), only adds to a car on the throttle or holding its speed (its own pull along its way, the slipstream left out, at least -0.25 m/s² over 0.1 s; lifting off measured -2.4 m/s² at 95 km/h), and stands down for a second after an impact, like the roll guard. With the Xbox physics (drafting off) the swipe was reproduced in self-play (`ambush.py`: the player's car teleported ahead of the SUV and across its path, full throttle): in 13 hits the cars parted within 0.1-1.6 s, and the tester's own logs show the same, the longest contact 1.6 s and almost all of it at zero impulse, a car resting against the SUV's back while it pulled away, which is the game's own contact physics. Test: tests/mm3_vehicle_dynamics_contract.c (touching, 7 m back, coasting, braking, just hit, under power; each guard mutation-checked).
  - **Peripherique barrier "ghost" (open, not reproduced):** a tester's F9 capture (10-27 morning build, Cruise at night, 4x distances) shows a lamp post and a round sign with a plate under it drawn half-transparent over the building above the noise barrier, the barrier, the grass in front of it and the road: geometry with alpha, not the glass (it also covers the wall above the glass) and not light (the wall is too dark for the composite to lift it). The barrier posts slide about 10 px a frame, the ghost 1-2 px, fading out and back in. Ruled out: the barrier glass (blend 302/303, combiner prog 08061) reads no screen copy, its cube map is a smooth 32x32 sky gradient, and the sky fog ramp's alpha is 0 below 80% of its range, so the native fog's ramp re-read cannot change the glass near the road; nothing reads the frame-start display copy at 1B0000; the distance multipliers keep the game's fade fractions. A night survey of the whole Peripherique at 4x (34 circuit-29 waypoints) and a slow approach to the round "70 RAPPEL" signs (solid from 70 m to 20 m) did not show it with the current build. Next capture: F9 also writes the frame's draw list (`[FTRACE]`), which names the draw.
  - **Launcher tabs easy to tell apart:** the classic tab control (no visual-styles manifest) barely raised the open tab. The headers are now owner-drawn (`TCS_OWNERDRAWFIXED`, 196x32 each): the open tab solid blue with white semibold text, the others grey, and a blue line (`ID_TAB_BAR`) joins the open tab to its page. The tab control has `WS_CLIPSIBLINGS` so it never paints over the page controls or the line. Page content starts below the line (`page_shift`, from the line's bottom at the window's scale): the mods tabs' first row (Original/Improved, Xbox/Modded) began on it and, drawn over it, broke the line under the open tab (user, 10-29). Test: `tab_bar_clear` in tests/mm3_launcher_ui_contract.c (no control of any tab covers the line; it fails without the shift).
  - **Playing sounds** (`src/mm3_sound_list.c`, issue #66): the game walks a list of playing sounds every frame. A sound destroyed during the walk, or freed without leaving the list, sent it into freed memory (crash in `sub_000CC34E`). Nodes now leave the walk safely; a sound that should not have been listed any more is taken off and logged with the game code that did it (`[MM3_SOUND_LIST]`). `tests/mm3_sound_list_regression.py` replays the game's own list code.
  - **Changed game archives survive an update** (`tools/car-mods/prepare.py`, issue #63): Setup used to stop when `Data_hd.zip` or `Data_dvd.zip` differed from what it had installed. It now compares them file by file with the original archive and its own record (`members` in `game_files/.mm3-car-mods/state.json`), carries the player's files over, and keeps a copy in `.mm3-car-mods/player-edits` of what it cannot carry over. `prepare.py --apply` does the same.
  - **Spanish Paris police as on the Xbox:** the 2.0 beta 0 swap to the French recordings is gone (`src/mm3_voice_fixes.c`, `tools/car-mods/voice_fixes.py`, `MM3_VOICE_FIXES`), so the Spanish game plays the disc's Italian lines again. Each other language recorded its own Paris police, and no Spanish recording exists in any bank or the DLC; README lists it under Official known issues. Setup deletes the `Voice/Spanish/Paris_mm3.xwb` an earlier Setup wrote, as it does any file it no longer writes.
  - **Opponents match your car** (`MM3_SAME_CAR`, Gameplay mods tab, off; Xbox gameplay keeps it off): in Checkpoint and circuit races every opponent drives the player's car. Only those races pick opponents' cars (`getRandomVehicleFromGroup`, handler `sub_001DE012`); Career jobs name theirs. `src/mm3_car_order.c` finds the player's car as `lobbyGetModel` does (lobby 0x407D38, list +0x380, player number +0x149, catalog ID +0x1AC or +0x1B0) and, for each pick, hides every other catalog car (+0x28) and shows the player's, then puts the flags back. A pick for a faster class finds nothing, so the circuit rival falls back to the player's class, and `mm3AiAllCars` answers 1 so circuits accept a DLC or extra car. Paris Checkpoint 06 re-rolls a Firetruck or Freightliner (they cannot pass under its bridge): more than 64 picks within a second get the game's own cars. Logs `[MM3_SAME_CAR]`.
  - **Opponents use full-detail cars** (`MM3_AI_FULL_DETAIL`, Gameplay mods tab, off; Xbox gameplay keeps it off; issue #51): the car init `sub_00220761` gives a computer-driven car (type 2 or 3 at car+0x488: opponents, police, mission cars) the `<car>_lod1` folder, both for its collision file `data.ccol` and for its model (`sub_002202EE`, `+Cars\<name>\body.cmp`). The two collision files differ for every one of the 108 `_lod1` models, so the full model is a gameplay change. `scripts/mm3_ai_detail_seam.cmake` jumps from `loc_0022085A` to `loc_00220885` when `mm3_ai_full_detail()` (`src/mm3_car_order.c`) says so: the car loads the full model and its own collision, as the player's car does. Physics wheel positions come from `Cars/Tweak/<car>.txt` (`WheelBasePos`), not from the model. Logs `[MM3_AI_DETAIL]` once.
- **New in 2.0 beta 2:**
  - **Look and gameplay tabs:** the launcher's Mods tab is now two tabs. **Visual + audio mods** starts with the Original look (`MM3_IMPROVED=0`: distances 1x, retail lighting, glows and night glass, no loading spinner, the game's north marker, no Graphics Settings menu, retail DLC race text, no exhaust, the retail minimap) or the Improved look; nothing on it changes the gameplay. **Gameplay mods** starts with Xbox gameplay (`MM3_GAMEPLAY_MODS=0`, the default) or Modded gameplay. Xbox gameplay turns off every gameplay mod (drafting, rollover assist, falling trees, circuits, extra cars, circuit AI cars, unlock all, developer tools, route line), shows the game's race arrow and keeps the retail minimap, whose improved framing shows more of the map at speed. `mm3_launcher_option_master()` says which switch each option belongs to; widescreen, skyline, native fog, the sound processor, keyboard and System Link stay the player's. The north-marker and race-arrow boxes read "Hide …" so a tick always means a change from the Xbox.
  - **Opponents drive Xbox cars:** retail Checkpoint races give the rival the last car of the player's class in catalog order (`getRandomVehicleFromGroup`, handler `sub_001DE012`), and the installer's cars share retail classes and load last, so a Koenigsegg race's rival drove a Regera. `src/mm3_car_order.c` hides them from that pick outside circuits, and no longer re-sorts the catalog itself, so DLC cars keep the game's own order.
  - **Driving assists off:** drafting and the rollover assist change the gameplay, so they are off by default (`launcher.ini` settings revision 2 turns them off once in files saved before it).
  - **Compass pins hidden together:** "Hide the minimap north marker" hid only the N, which left the round map's east, south and west pins (printed on its MapCircle ring texture) as three stray dashes. The option is now "Hide the minimap compass pins" and hides all four: just before the ring is drawn (`sub_0011D808` at 0x11DBB1, the map seam), `src/mm3_map_pins.c` copies the ring's pin-free north band over the other three, each DXT5 block turned a quarter or half turn (endpoints kept, texel indices permuted), once, and only on the retail data (CRC-32 6E109683). It cannot be done when the map node creates the texture (`sub_0011C742`): its pixels stream in later, and the native quad draw takes texture coordinates from the corners, so the texture is the only place for it. The texture's Data is a physical address, read at `0x80000000 + Data` as the native fog does; `[MM3_HUD] minimap compass pins hidden` is logged once.
  - **Quit in the main menu:** the Sign In row (Xbox Live, which the PC cannot use) becomes Quit, which closes the game (`mm3_close_game`, `[MM3_EXIT] close requested`). `tools/native-menu/generate.py` builds the main menu with and without it (`#noquit`, `#nographics#quit`) and `served_name` in `src/mm3_menu_resources.c` picks one; the row's action is `gameQuit` in `src/mm3_graphics_menu.c`. `MM3_MENU_QUIT` (Visual + audio mods tab, on; the Original look keeps Sign In).
  - **Xbox chase camera in the Original look:** the closest chase view's 0.25 m pull-back (`sub_001EEC53`) was on in every mode; it is now part of the Improved look.
  - **Wreck-job hits found between frames:** a hit already in the record at a frame's first step (another car's update meeting this one) is applied in all four steps of an Xbox frame. At 60 fps that only happened when it came before a console frame's first game frame; one before the second game frame was applied once too few. It now counts from the next console frame's first step. In the user's Paris van job, 16 of 61 hits were of this kind at a console frame's start.
  - **Exhaust smoke from the right car:** a drawn car's pipes went to the nearest simulated car body within 3.5 m, and traffic (drawn, but with no body there) next to the player gave the player's car a second, misplaced exhaust (448 times in one session). A drawn car now takes a body only when it sits on its centre line, facing its way (`body_for` in `src/mm3_exhaust.c`); the temporary `[EXH_DBG]` lines are gone.
- **New in 2.0 beta 1:**
  - **Exhaust smoke** replaces the triangle exhaust (`MM3_EXHAUST_TRIANGLES`, the name it shipped under, off by default): soft camera-facing puffs from each car's own pipes, a light haze at idle, denser and faster with throttle, carried in the wake, rising, swirling and growing. Each puff carries a share of the engine's smoke flow (idle, a little more with revs, most under hard throttle) and keeps it as it spreads, so its optical depth falls as it grows: densest at the pipe, a faint haze further off, and a far camera that sees more of the trail sees no more smoke. `tools/car-models/exhaust_points.py` writes `src/mm3_exhaust_models.h` from every installed model: its lamp nodes and its pipes (the artists' unused ExhaustSmoke emitter nodes, else its exhaust pipe parts, else the body's rear-bottom). A car is matched to its model by the lamps it draws (`[MM3_EXHAUST] car ... is <model>`), which also place the model in the world. The renderer pass now fades the smoke over its last 0.25 m in front of the scene and draws after the stencil quads that darken car shadows, so shadows are no longer painted onto it.
  - **Circuit races stay out of Checkpoint:** the race picture strip no longer draws the circuits' pictures after the downloadable races outside Circuit mode.
  - **Launcher:** in the Original game the distance and minimap settings are greyed out (the Xbox's are used).
- **New in 2.0 beta 0:**
  - **Original or Improved:** the launcher's Mods tab starts with a choice. The Original game (`MM3_IMPROVED=0`) keeps widescreen, the skyline, native fog, the sound processor and the player's extras (keyboard, unlocks, developer tools, System Link) and turns every mod off: distances 1x, retail car/lamp/world lighting, glows and night glass, no loading spinner, the game's own north marker and race arrow, no route line, no drafting or rollover assist, original opponents, no Graphics Settings menu, no circuits, no extra cars, retail DLC race text, no falling trees, no exhaust, and the retail minimap. Each mod of the Improved game has its own switch, laid out as Graphics and audio, Improved visuals and Improved gameplay.
  - **Spanish voices in the main missions:** the sound manager kept its voice language (`+0xB8`) at English unless the game started in Spanish; the chosen language is now applied after Game Setup and at every start, so Angelina and the others speak Spanish.
  - **Spanish Paris police:** on the original disc they spoke Italian. Setup builds `Voice/Spanish/Paris_mm3.xwb` from the Spanish bank with the 42 police lines taken from the French one, and the game opens it in place of `Paris.xwb` (`MM3_VOICE_FIXES=0` keeps the disc's bank).
  - **DLC race names and pictures:** the downloadable Blitz and Checkpoint races 11-20 get names, descriptions (season, time, weather, checkpoints and time limit) in five languages and their own course pictures (`MM3_DLC_RACE_INFO`). The DLC itself is not changed.
  - **Triangle exhaust (`MM3_EXHAUST_TRIANGLES`, off by default):** every car near the camera puffs small triangles from its exhaust, more and faster with speed; they move on their own in the world, spin, grow and fade. They are simulated with the car physics and drawn by a renderer pass over the finished 3D scene, behind anything nearer.
  - **Switches for the Graphics Settings menu and the circuits** (`MM3_GRAPHICS_MENU`, `MM3_EXTRA_CIRCUITS`), extra cars (`MM3_EXTRA_CARS`) and falling trees (`MM3_FALLING_TREES`).
  - **The version** shows in the launcher title and the first log line (`[MM3_VERSION]`).
  - **Rain you can see:** MM3 draws its rain as 16,384 line streaks a frame. Lines came out one screen pixel wide at the PC's higher resolution, so the rain was a few faint hairlines; they are now one Xbox pixel wide, as on the console (`RECOMP_LINE_WIDTH` scales it).
  - **Weather fog and white trees:** each sky has its own fog curve (dense in rain, a light mist on winter mornings). The native fog used one curve for every weather, so in rain the city lost its haze while the trees, which still used the sky's curve, turned pale white against clear buildings. The world fog now follows the sky's curve wherever it is denser, and trees take their fog from the same depth as the buildings around them.
  - **HUD shrinking and leaves jumping:** some full-screen effects during a race (a fade, a 128 px overlay, a sprite batch spread across the screen) were taken for menu artwork, which put the rest of that frame, HUD and trees included, on the smaller 4:3 menu canvas. Only real artwork (one quad of a 256 px or larger image) counts now, and dimmers and tints cover the whole wide screen. `[HUD]` lines name each full-screen draw once.
  - **Car damage at 60 fps everywhere:** the cars' physics runs in 1/120 s steps, four per frame on the Xbox, two at 60 fps. A crash's main impact is found once a game frame, and each later step of that frame applies it again: three times on the Xbox, once at 60 fps (the impact itself is the same at both rates: 77,000 at 30 fps, 79,000-85,000 at 60). Faster than 30 fps, game frames (told apart by the game's own frame clock, frame object +0x28) are grouped into four-step console frames: what the first game frame finds is applied in each later step of the console frame, what a later frame finds moves to the next console frame, so every hit, by any car into anything, in any job or race, is applied as on the Xbox. Measured with identical slow wall crashes: 80% / 300% part damage at 30 fps, 28% / 105% at 60 fps before, 78-82% / 300-313% now; 30 fps and slower are unchanged. Each hit that counts during a wreck job is logged as `[MM3_DAMAGE] hit ... part damage +N%`. `MM3_DAMAGE_FRAME_FIX=0` restores the old behaviour.
  - **Tunnel and underpass lighting:** their wall lamps are uplighters aimed at the ceiling, so the road under them stayed dark at night. Each such lamp now also lights a pool of its own colour down to the road (`[MM3_LAMPS] ... uplighter` names each kind once).
- **New in Setup 1.7:**
  - **Post-race menu fixed:** after some circuit and checkpoint races (for example losing to an opponent in the second race of a session) the results and the post-race menu never appeared, or the game crashed. A piece of the original game's text-drawing code had never been translated, so it returned with scrambled registers and wrecked the results screen. It is translated now, with guards that log `[MM3_UI_GUARD]` instead of crashing if anything similar happens.
  - **Controller vibration:** the game's own rumble now reaches the controller (XInput, and PlayStation pads through Steam Input). The game's vibration option turns it off.
  - **Circuit opponents:** one rival drives a car from a much faster class, opponents may use the DLC and extra cars (Mods tab), keep a 4 m margin to the container rows instead of braking at blocked junctions, and ease off their catch-up speed instead of braking on straights. A skipped gate now says "CHECKPOINT n MISSED - GO BACK".
  - **Driving:** slipstream behind other cars and a rollover assist for cars that flipped in hard corners (both on the Mods tab).
  - **Faster x87 maths:** about 2,000 maths-heavy game functions keep their floating-point state in locals, 1.4-1.8x faster, checked function by function against the original translation.
  - **Diagnostics:** `[MM3_UNRESOLVED]` names any untranslated game code the moment it runs; two such pieces found by playing (menu and race camera) are translated.
- **New in Setup 1.6:**
  - **Circuit races:** ten lapped circuit races in each city, with their own Circuit button. The last ones run around the city on the highways. Opponents follow Midtown Madness 1-style paths, and side roads are closed with single rows of containers.
  - **Faster game code:** every recompiled game function keeps its register addresses and the memory base in locals instead of re-reading them after each memory access. That is about a quarter fewer instructions in the game's own code, with identical results.
  - **Faster sound processor:** its programs run as compiled blocks with native loops, checked byte for byte against the interpreter.
  - **Cheaper texture and render-target checks:** a write watch skips re-hashing textures and render targets the game has not written to. `RECOMP_TEXTURE_WATCH=0` turns it off, and `RECOMP_TEXTURE_WATCH_VERIFY=1` checks it.
  - **Wreck jobs fixed at 60 fps:** collision hits used to count about half at 60 fps (Inga's escape and the other wreck jobs). In those jobs they now count as at the console's 30 fps. `MM3_DAMAGE_FRAME_FIX=0` restores the old behaviour.
  - **x87 maths:** single-precision rounding is inline instead of a call on every step, with bit-identical results.
  - **Fixes:**
    - Trees now follow the native distance fog instead of turning grey early.
    - The launcher hands controller focus to the game window.
    - The Mods tab can turn off the route line on the map.
  - **Save repair:** console saves that load as "damaged" can be re-signed with `tools\saves\resign_save.py`.
  - **Tools:** Car Workshop (`tools\car-mods`) edits the extra cars.
- **Visuals:** fixed refreshing of streamed textures and CPU-written swizzled
  surfaces, and prevented stale vertex programs/constants after failed GPU
  uploads. Building-detail fades scale with extended draw distance, and the car
  converter builds closed body and animated-wheel shadow proxies. Widescreen
  pause menus keep button caps, labels and controller prompts joined in one layout.
  Race maps and their checkpoint icons share one placement while expanding or turning.
  Blue guidance follows the cities' road curves and junctions, and updates
  the path to the next checkpoint or selected Undercover objective as the car moves.
  Floating mission and opponent names retain their projected positions even
  when their font texture is also used by the HUD.
  The improved minimap draws gray roads on a transparent, tilted plane.
  Ctrl expands it into a flat overview, retaining checkpoints around the car
  throughout the transition. Narrow streets have a wider visibility floor
  so small Washington DC roads remain readable after perspective scaling.
  Connected street segments share rounded joins at bends, right-angle turns
  and closed-loop seams, removing sharp bevels and small gaps between roads.
  Daylight retains its authored colors. Night ambient, diffuse and backlight
  use 25% of their authored strength, with no global brightness floor or added
  ambient lift. Vehicle lamps and world light effects illuminate nearby surfaces
  with source-specific reach and strength, while unlit streets stay dark.
  Player, opponent and traffic cars have warm-white, restrained road beams
  with a soft, elongated fill ahead of the bumper. Front lamps on the same
  vehicle share their beam and fill at their center, retaining both lamps'
  placement as their rendering order changes. Fading lamps smoothly reduce
  their strength and contribution to that center, avoiding an abrupt switch
  or sideways jump. Nearby cars keep independent lights. Beams use the car's
  current-frame straight-ahead axis, so steering and reappearing cars do not
  inherit an old direction. Ordinary vehicle lamps are collected from the live
  model hierarchy before the body's visibility rejection, so an overtaken
  car's headlights can keep illuminating the road after its body leaves the
  screen. This pass respects current lamp switches, broken/hidden groups and
  owner flags without drawing hidden meshes or flares. Whole light volumes
  are tested against the camera planes; a bulb behind the camera remains
  relevant when its beam reaches the visible road. Every beam follows its
  vehicle's axis, so models whose lamp nodes are authored toed-out (Audi TT,
  Escalade, Avalanche,
  ambulances, armoured cars) no longer throw their light sideways. A night
  driving beam also covers the Formula 1 model without adding bodywork lenses.
  Tail, brake, reversing and turn-signal lights cast smaller tinted pools,
  barely any in daylight; by day a reversing lamp's lens glow is dimmer too,
  a lit lens rather than a lamp's halo. The driver's headlights follow the game's own Light
  control (pad White, mapped to LB/L1 by default; keyboard Q): on at the
  start of evening/night races, off by day, and switchable either way at any
  time, in cruise as well as races. Switched off, the car is dark in every
  period: the tail lamps go off with the headlights; brake, reverse and signal lamps keep
  working. Each change is logged as `[MM3_CARLIGHT] driver headlights on/off`;
  with renderer profiling on, while the headlights are off in the evening or
  at night, `[MM3_LIGHTS] headlights off: ...` says which lights still cover
  the road 6 m ahead of the car (the driver's own, other cars', world lights).
  Other cars keep the time-of-day rule. Neutral street
  fixtures cast warm amber gradients with modest extra reach, and bulbs that
  previously supplied only a visible flare have bounded local pools. Colored
  fixtures and traffic signals retain their intended hues. Soft attenuation
  eases the edges and centers of street and vehicle light gradients without
  adding more lights to the queue. Street-lamp warmth comes from the fixture's
  authored color, keeping its fade monotonic through rounded brightness steps.
  Overlapping local lights use screen accumulation: each source adds a smaller
  share as that pixel brightens, preserving a lone beam while reducing washed-out
  intersections. Unrelated lights do not change a beam's brightness, and this
  uses the existing GPU blend unit without another pass or texture. The primary
  player's front beam and near field can reclaim dim non-player records when
  the shared queue fills, keeping traffic submission order from dropping them.
  Push-buffer kicks also synchronize when the producer is more than 256 KiB
  ahead, with host waits for the actual WBC acknowledgment rather than
  serializing every kick. After the producer wraps around the ring the
  distance is measured through the wrap ((end - GET) + (PUT - start)) instead
  of always draining the executor, which had happened about once a frame;
  `MM3_PRODUCER_WRAP_SYNC=1` restores that full drain. This targets a separate
  one-frame lighting race; driving validation remains necessary.
  Native time, breakage and authored flicker
  controls continue to govern world lights.
  Local illumination samples the native 3D attenuation textures and reconstructs
  surfaces from raw scene depth. The light shader receives the constant and
  separate high/low depth bytes its reconstruction rows require, so nearby
  roads and walls stay in the correct light volumes as the camera moves.
  Lamp glows use the scene depth buffer's encoding when testing occlusion,
  and are tested slightly nearer the camera so a lamp's own lens or housing
  cannot hide it. Every street lamp is lit at night (retail lit only one in N
  of each type), and so are the tunnel, underpass, wall and low road lamps
  retail thinned the same way, at their retail strength; in the evening lamp
  pools are smaller but still reach the road. The game's glow list holds 1024
  glows a frame instead of the Xbox's 256 (`MM3_GLOW_CAPACITY`): busy night
  scenes had filled it, so the last glows of a frame were dropped and lamps,
  even the player's tail lamps, blinked. Reversing lights cast a lane-wide
  pool behind the car in the evening and at night.
  Imported wheel references retain their opaque donor headers, and rear lamp
  effects sit outside the imported lens surfaces.
  Road spline addressing uses an unbiased floor, keeping its control-point
  index consistent with the fractional interpolation at road seams.
  The top HUD direction arrow is hidden unless Mods > "Show the race direction
  arrow" (`MM3_HUD_RACE_ARROW=1`) brings it back. Original cars retain their retail
  speedometers by default, including the numeric readout in numeric-only HUD layouts.
  Cubic B-spline sampling smooths the distant skyline, and corrected frame/depth
  alignment removes the sampling offsets that caused bright silhouette rims
  and uncovered top/left frame strips.
  Native GPU coverage for these changes lives in
  `tools/xboxrecomp/tests/nv2a_graphics_quality`: independent cubic RGBA samples,
  panorama selection exclusions, packed depth at four scales with/without MSAA,
  and actual vertex output for display/menu/offscreen placement.
  Balanced renders
  at 1536×960 and Quality at 2304×1440, both at 16:10, with
  configurable aspect, resolution, MSAA, anisotropic filtering and draw distance.
- **Efficiency:** persistent shader caching and startup prewarming, less repeated
  texture/shader lookup work, optimized texture conversion and audio processing,
  and GPU-completion waits that let waiting threads sleep.
- **Timing and runtime:** a 60 FPS maximum, presentation pacing immediately before
  Present, command/fence ordering repairs, safer guest-handle access, and save-root
  handling. Graphics memory is reused across scene loads without treating skipped
  heap addresses as occupied. Extended-distance particle overlap is bounded to
  reduce effects load. CPU-drawn loading prompts continue updating after a race,
  so choosing Next Race displays the A/Start prompt instead of a black screen.
  The CRT remainder helper completes independently of stale floating-point
  comparison flags, fixing the captured Undercover taxi pickup hang.
  Pedestrian paths use the recovered native point-count helper, preventing
  passengers from walking past their boarding path. The native arrival query
  also retains its zero-flag tests so completed walks can release mission waits.
- **Driving and selection:** arrow-key driving, camera and manual-shift controls,
  focus-aware keyboard input, and selection of all 35 supported-disc car models.
- **Car workshop:** nine extra tuned variants, optional prepared model
  packages, editable paint and driving stats, sourced specification references
  and a **Restore default driving** action. The presets retain the stock donor
  engine, gearbox and handling, adjusting only weight and power. Each extra
  car can select a native HUD family and custom dial maxima; those maxima also
  calibrate its interior speedometer needle.

The detailed settings and runtime notes below describe these changes and their
limits. See the [car-pack guide](tools/car-mods/README.md) for further tuning examples.

## Upstream comparison (2026-10-12)

Compared the actual local sources and generated Xbox C with
[MattSG/mm3-recomp at `a24b737`](https://github.com/MattSG/mm3-recomp/commit/a24b737)
and its runtime, [MattSG/xboxrecomp at `b666568`](https://github.com/MattSG/xboxrecomp/commit/b666568).
Upstream had 33 game-repository commits outside this fork's ancestry at audit time.
That count does not mean 33 missing fixes: some commits update documentation or
the runtime pointer, and some repairs already have independent implementations here.

**The latest upstream improvements have not been merged wholesale into this
fork.** Its toolkit remains pinned to `2a521ff`, with this fork's reproducible
runtime patch on top. Fetching upstream updates the comparison refs; it does
not change the translated game, the pinned toolkit or the working executable.
This publication preserves the current tested fork and records the remaining
integration work below.

The status notes include later integration work. The 18 October PC upgrades are
described under [PC runtime upgrades](#pc-runtime-upgrades).

The detailed future implementation checklist is saved in
[Next fixes to do.txt](Next%20fixes%20to%20do.txt), including root causes,
source locations, dependencies, integration steps and acceptance tests.

### Upstream comparison and later integration

| Upstream fix | Status in this fork | Code comparison and remaining work |
|---|---|---|
| [Collision-cell bounds](https://github.com/MattSG/mm3-recomp/commit/9ad1762): freezes, crashes and falling through roads | Implemented after this audit | `sub_0015A929` validates decoded grids/lists once with bounded linear work, repairs invalid indexes and retains valid cells/cache hits. Native contracts and a Paris driving smoke pass. |
| [Two unresolved functions](https://github.com/MattSG/mm3-recomp/commit/c91d8f1): corrupted guest registers | Partial | The graph epilogue at `0x144ED9` is repaired. The camera-related setter at `0x2534FF` is still an unresolved stub referenced by six generated thunk-tail sites. Direct unresolved-stub reporting is also absent. |
| [Bounded push-buffer run-ahead](https://github.com/MattSG/mm3-recomp/commit/fdc33ea): one-frame dark/tunnel-lighting flicker | Implemented after this audit | Kicks retain the store fence and guest register effects, synchronizing above 256 KiB or across a wrap. The host waiter observes the real WBC clear with shutdown/self-wait guards; threshold, ABI and acknowledgment regressions cover it. Cruise/mission visual acceptance remains open. |
| [White rims on silhouettes](https://github.com/MattSG/xboxrecomp/commit/d62ae29) | Implemented after this audit | Display passes use aligned translation; Y16 depth taps compensate their quarter-pixel offset. |
| [Bright top/left frame strip](https://github.com/MattSG/xboxrecomp/commit/4d9d178) | Implemented after this audit | Display-sized passes remove the Xbox screen offset while offscreen targets retain pixel-zero snapping. |
| [Extended-distance haze](https://github.com/MattSG/xboxrecomp/commit/d448358) and [distant-tree fade](https://github.com/MattSG/xboxrecomp/commit/060122c) | Implemented after this audit | Depth-as-Y16 uses the exponential haze tail. Eligible depth-writing foliage drawn after haze uses matching coverage fading with the final ordered 2×2 distribution. Gameplay motion and different scaling modes still need visual review. |
| [Smooth horizon panorama](https://github.com/MattSG/xboxrecomp/commit/0e63cf0) | Implemented after this audit | Four bilinear taps reconstruct the skyline with cubic B-spline weights; MM3 opts in its panorama blend and texture signature. |
| [Reset fade keeps the damage bar on the gauge](https://github.com/MattSG/xboxrecomp/commit/76192ee) | Implemented after this audit | HUD-atlas fades preserve edge anchors; fullscreen fade pieces stay separate and cover wide and tall displays. |
| [Pause/post-race button caps remain joined](https://github.com/MattSG/xboxrecomp/commit/7367dca) | Partial | Our pause-state callback preserves the pause layout. Upstream also detects missing minimap/start rectangles across current and previous frames; equivalent post-race coverage is not established here. |
| [Audio queue cushion](https://github.com/MattSG/xboxrecomp/commit/9b9a37c) and [audio producer priority](https://github.com/MattSG/xboxrecomp/commit/a4c2800) | Different policy | The upstream silent cushion and time-critical producer priority are not adopted. This fork now compiles known DSP programs and uses a bounded, sleeping DSP worker at normal Windows priority; existing PCM buffering remains in use. |
| [Device interrupts preempt DISPATCH](https://github.com/MattSG/xboxrecomp/commit/d359ee0): half-second freezes | Implemented after this audit | Known level-16 host ISRs can acknowledge completion while a guest holds DISPATCH. A separate device lock retains ISR/synchronization exclusion; nested DPCs still acquire DISPATCH before claiming work. Five new regressions cover completion, nesting, cancellation, restoration and device exclusion. |
| [Facade slabs and capacity](https://github.com/MattSG/mm3-recomp/commit/31451f6) | Partial | Facade zones and their fade widths now use `min(view_distance, 2)`. Actual buffer storage and limits grow by `ceil(facade_scale^2)`, capped at 4×, with failure rollback and custom capacities preserved. Upstream enlarges four fields by 5×; this fork retains its tested three-pool strategy. |
| [Quiet hot-path logging](https://github.com/MattSG/xboxrecomp/commit/4f4dbc6) | Partial | Summary, path, successful-read and push-buffer logs are reduced or opt-in here; empty or `0` wrap-trace settings now stay quiet. Loose asset search misses use bounded samples; actual file failures include host and guest context. Upstream's spike-stage split is absent. Focused building traces add work; disable them for performance comparisons. |

The main implementation evidence is in `src/recomp_manual.c`,
`src/mm3_widescreen.c`, `src/mm3_facade_capacity.c`,
`src/mm3_render_distance.c`, `mm3_runtime_entry_repairs.json` and the patched
runtime's `src/video/nv2a_d3d11.c`, `src/apu/apu_core.c`,
`src/apu/apu_xaudio2.c` and `src/kernel/kernel_hal.c`. Generated Xbox C is
rebuilt locally from the supported disc rather than bundled in this repository.

### Upstream fixes already covered independently

- **[80-bit `fld` throttle/gearing repair](https://github.com/MattSG/mm3-recomp/commit/fd112c6):**
  the affected math helper is recovered with `MEMFP80`, and same-chunk calls
  route to it. The functional fix is present, although upstream's generic
  lifter patch is absent and the bypassed original generated function still
  contains the old load. See `scripts/Generate-MM3RuntimeEntries.py`, the repair JSON
  and CMake's recovered-helper routing.
- **[DSP inlining](https://github.com/MattSG/xboxrecomp/commit/7d47dc8) and
  [idle interrupt-check/fetch optimization](https://github.com/MattSG/xboxrecomp/commit/9d8716e):**
  our optimized Windows build already applies `/Ob2` to the hot interpreter,
  forces instruction-fetch inlining and skips idle interrupt work. Upstream's
  explicit GNU `always_inline` path is not present.
- **Developer tools off by default:** local developer features already require
  opt-in flags. The public play script also leaves focused building traces off
  by default; use `-TraceBuildings` only for a diagnostic capture.
- **Separate object/detail and building/view distance:** `RECOMP_DRAW_DISTANCE`
  controls object LODs, pedestrians and blob shadows; `RECOMP_VIEW_DISTANCE`
  controls city visibility, camera far plane and haze. Existing preferences
  inherit the old combined setting when no separate view value is present.
  Balanced/Quality retain 2×/2× defaults, rather than adopting upstream's
  increased 4× object-detail default.

### Other upstream improvements still absent

- Hover/click navigation inside the retail game menus. Settings, saved key/mouse
  and controller bindings, and individually selectable enhancements are now
  available through the native Windows launcher.
- Spike screenshots, game-thread sampling, guest call chains and the new timing
  stage reports. Local hitch tracing and frame captures do not supply those features.
- Heading display/input in the teleport GUI. The pipe already accepts an
  optional heading in radians; the GUI still only edits position.
- The 240 FPS launch option and achieved-FPS race-test reporting. Upstream's
  `8cff2f2`/`965f6d0` report successful higher-rate tests and expand the launch
  range; they do not add a new AI algorithm. This fork retains its 60 FPS cap
  and has not reproduced those higher-rate tests.

Earlier publication validation: the `RelWithDebInfo` game build passes, along with 126
Python tests (two optional cases skipped), 25 standalone native regressions,
four additional factory-physics/gearing variants and 195 CTest cases across 19
suites. The runtime patch applies to a clean export of the pinned toolkit and
reproduces all 96 modified or added runtime files after Git newline normalization.
These checks verify the published changes; they do not establish that the
missing upstream fixes above are unnecessary or that every gameplay bug is fixed.

The subsequent visual upgrades pass four new native GPU cases and 38 existing
renderer cases, plus HUD/map/menu and profile/launcher contracts. Their runtime
patch reconstructs all 99 changed or added runtime files from the pinned
toolkit, with fresh apply/reverse checks. The internal resolutions remain the
same; the stronger MSAA settings have not been compared in a matched performance run.

## Building from a fresh clone

You need Windows 10/11 x64, Visual Studio 2022 or newer with **Desktop development with C++**
(it includes CMake), Python 3.12+ recommended (3.11.4+ supported), git,
and your own Midtown Madness 3 disc.
Most examples use PowerShell 7 (`pwsh`); the pinned-version commands below use
Windows' built-in `powershell` and also work with `pwsh`.

```powershell
git clone --recurse-submodules https://github.com/lakshya16157/midtown-madness-3-PC-Native.git
cd midtown-madness-3-PC-Native
pwsh scripts\setup.ps1 -Iso "D:\Games\Midtown Madness 3 (USA).iso"
pwsh scripts\play.ps1            # -Keyboard to drive with the keyboard
```

`setup.ps1` checks the toolchain, makes `tools\venv` (pinned capstone), verifies the disc and
extracts it to `game_files\`, generates the translated C into `src\recomp\gen\` (about six
minutes, deterministic) and builds `build\RelWithDebInfo\mm3_recomp.exe`. Re-running skips
finished steps; `-Force` redoes them. Nothing from the disc is committed.

This repository includes its runtime fixes in `patches/xboxrecomp-mm3.patch`.
Setup applies them to the pinned Xbox runtime submodule automatically and safely
skips an already applied patch. The upstream toolkit and its generator history
remain available through the submodule. Before building manually, run
`python scripts/apply_runtime_patch.py` once after initializing submodules.

For a checkout with local tools installed, activate them in the current PowerShell session:

```powershell
Set-ExecutionPolicy -Scope Process Bypass -Force
. .\scripts\enter-env.ps1
pwsh -NoProfile -ExecutionPolicy Bypass -File .\scripts\setup.ps1 -Iso "D:\Games\Midtown Madness 3 (USA).iso"
```

The local environment uses `tools\venv`, portable PowerShell at `tools\bin\powershell`,
and MSVC/Windows SDK at `tools\bin\msvc` (via `setup_x64.bat`). With local MSVC,
install CMake and Ninja in the venv (`python -m pip install "cmake>=3.20,<4" ninja`);
setup uses Ninja Multi-Config and keeps the same `build\<Config>` output paths.
Run these commands from the repository directory, not its parent folder.

### Android

The app is built on Linux from the same sources and the same generated code: [android/README.md](android/README.md).

### Current version on main

The default [main branch](https://github.com/lakshya16157/midtown-madness-3-PC-Native/tree/main)
contains the square bottom-left race map, aligned corner routes and markers,
useful file/crash diagnostics, desktop shortcuts and icons, native tree
physics/audio fixes, and car workshop improvements. The tested runtime remains
pinned, with this fork's changes carried in the runtime patch.

The October 14 update adds native graphics choice lists, original-first vehicle
ordering with speed-sorted DLC/custom cars, and live aspect changes that expand
the gameplay view while preserving menu proportions.

The normal clone and setup instructions above include these updates. Run
`scripts\setup.ps1 -Iso "<your supported disc image>"`, then
`scripts\play.ps1 -Keyboard`. Game files and build output are not included.

### Reproduce an earlier version (`v2026.10.12.3`)

The tag **[v2026.10.12.3](https://github.com/lakshya16157/midtown-madness-3-PC-Native/tree/v2026.10.12.3)**
pins this fork's gameplay improvements at that snapshot: race/menu loading and heap fixes, building
detail fades, visibility and rendering work, corrected imported-car shadow
generation, and the ten researched car presets with their gearing and gauges.
It also includes the joined pause-menu buttons, Space handbrake, the closest
chase camera's 0.25 m adjustment, adjustable driving FOV, aligned race-map
checkpoints and model credits. This snapshot adds map zoom and race guidance,
facade-capacity scaling, building/tree diagnostics, car light and reflection
repair tools, and restored factory driving defaults. The earlier `v2026.10.12`,
`v2026.10.12.1` and `v2026.10.12.2` tags remain available as previous snapshots.
Use this tag to reproduce that source and settings version after `main` moves on.
The minimal-logging launcher default and detailed future-fix checklist were
added later on `main`.

If you have already extracted or recompiled the game with upstream, the generated
Xbox C alone does not contain this fork's native hooks, runtime patch or car data.
Build this checkout in a separate directory, using your own supported disc image:

```powershell
git clone --branch v2026.10.12.3 --recurse-submodules https://github.com/lakshya16157/midtown-madness-3-PC-Native.git mm3-improved
cd mm3-improved
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\setup.ps1 -Iso "D:\Games\Midtown Madness 3 (USA).iso"
tools\venv\Scripts\python.exe tools\car-mods\prepare.py --config tools\car-mods\cars.json --apply
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\play.ps1 -Profile Balanced -Keyboard
```

Setup applies the committed runtime patch to the pinned submodule, generates the
supported translation, configures all native hooks and builds the game. Installing
the car preset is a separate step: setup alone does not install the ten extras.
The explicit `--config` selects the published settings even if a machine has a
different `cars.local.json`. `git describe --tags --exact-match` should report
`v2026.10.12.3`; `git submodule status` should show the pinned toolkit, without a
leading `+`. A dirty runtime submodule is expected after applying this fork's patch.

**To reproduce the imported car bodies and repaired shadows**, obtain the nine
original model archives listed in the [model guide](tools/car-models/README.md),
install its conversion dependencies and follow its import/preview/package recipes.
Then close the game and select the portable imported-model preset:

```powershell
tools\venv\Scripts\python.exe tools\car-mods\prepare.py --config tools\car-mods\cars.imported.json --apply
tools\car-mods\editor.cmd --config tools\car-mods\cars.imported.json
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\play.ps1 -Profile Balanced -Keyboard
```

The preset points at `out/car-models/packages/<alias>` for each imported car and
uses the same tuning as `cars.json`. Mini Rally keeps its native Mini body. Game
files, source-model downloads and prepared packages are not bundled in the tag;
without building those packages, use `cars.json` for the same car slots and tuning
with donor visuals. Keep the source authors' readmes and applicable usage terms.

For an existing checkout of **this tag** with extracted game files, run setup
again without `-Iso` to rebuild, then reapply your chosen preset. Setup always
reconfigures CMake; manual rebuilds should also configure before building:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\setup.ps1
tools\venv\Scripts\python.exe tools\car-mods\prepare.py --config tools\car-mods\cars.json --apply
```

To regenerate just the translated code without re-extracting your game data,
run these commands in the existing build environment, then reapply the preset:

```powershell
. .\scripts\enter-env.ps1
python scripts\generate_mm3.py
cmake -S . -B build
cmake --build build --config RelWithDebInfo --target mm3_recomp --parallel
```

Use a fresh checkout when moving from an older fork version whose runtime patch
is already applied. A plain pull does not replace that dirty runtime with the
new patch, and the patch helper intentionally rejects mixed versions. Keep old
local work and saves in the previous directory. `-Force -Iso <path>` re-extracts
and regenerates the game; reapply the car preset afterward.

The tag reproduces the published source, presets and conversion recipes. It does
not promise a byte-identical executable across compiler versions, identical
historical model-package packing, saved progression or identical FPS on another
computer. Unpublished race-car values and MM3's hybrid/handling approximations
remain identified in Workshop's **Car specs** tab and the specification catalog.

### Which disc

Any dump whose `default.xbe` carries the retail code: a redump `.iso` (video + game partitions)
or a bare XISO. `scripts\extract_disc.py` gates on a SHA-256 of the XBE's section data
(`9c437324…6bbf8ba4`) with the one byte XISO tools patch to skip the DVD media check
(VA `0x87226`, `jge` → `jmp`) normalised, so region/certificate differences and that patch do
not matter. USA and Europe/Australia share the same code. Extraction applies that same media
patch to `game_files\default.xbe` (the emulated drive can't authenticate a pressed disc), so every
supported disc translates identically. Images tested end to end:

| SHA-1 | Image |
|---|---|
| `52cd998731eb67477b44c49c4152f56c0fc58a56` | Midtown Madness 3 (USA) — redump `.iso`, 7.8 GB |
| `3411caf817c8d63bfbd582d9a347da81ef652cb5` | Midtown Madness 3 (Europe, Australia) (En,Fr,De,Es,It) — redump `.iso`, 7.8 GB |
| `8ed003adaf504883afc980d2888df6125496d044` | Midtown Madness 3 (Europe, Australia) (En,Fr,De,Es,It) — XISO, 3.6 GB |

An untested image with matching code is accepted with a note; anything else is refused with
this list.

### Regenerating

`scripts\generate_mm3.py` is the only generation entry point. It runs the recompiler pinned to
toolkit commit `967ec30` (extracted to `tools\.generator\`): its output is the translation the
game was proven on, and regenerating reproduces it function for function. The submodule's
newer recompiler (upstream v0.13.x) translates ~3.6k functions differently and has not been
through a play session yet; try it with `MM3_GENERATOR_DIR=tools\xboxrecomp`. The hooks in
`CMakeLists.txt` find each wrapped function's chunk themselves, so any regeneration builds
without edits.

### Faster game code (`MM3_GEN_FAST`)

The recompiled functions can pass the Xbox processor's registers to each other in the PC's own registers instead of
storing them in memory around every call (`scripts/mm3_gen_fast.py`, `src/mm3_gen_fast.h`). This needs clang.

- **Linux:** on by default when clang compiles the game.
- **Windows:** MSVC has no such calling convention, so clang compiles the recompiled code only and MSVC everything
  else. Fetch it once with `python -I scripts\get_clang.py` (Python 3.14; into `tools\bin\llvm`), or name another
  one with `-DMM3_GAME_CLANG=C:\path\clang.exe` (18 or newer). Without clang the build is the same as before.
- `-DMM3_GEN_FAST=OFF` turns it off. `tests/game_speed/` compares two builds: it calls the game's own functions with
  the same input in both, and reports every difference and the time.

### Linux (SDL3 GPU renderer, Vulkan)

The game also builds and runs as a native Linux program on the SDL3 GPU renderer
(Vulkan), without Wine. Tested on Ubuntu 24.04 (glibc 2.39) with Clang 20, CMake 3.28
and Ninja; the result also runs on newer distributions. Build dependencies (Ubuntu
package names): `clang cmake ninja-build python3 python3-venv pkg-config libssl-dev
libepoxy-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev
libxfixes-dev libxkbcommon-dev libwayland-dev wayland-protocols libdecor-0-dev libegl-dev
libvulkan-dev libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev`.
SDL3, SDL3_image, DXC, FreeType, RmlUi and ImGui are fetched by CMake as on Windows.

```sh
python3 scripts/setup.py --iso "/path/to/Midtown Madness 3 (USA).iso"
```

or, step by step: extract the disc (`scripts/extract_disc.py`), apply the runtime fixes
(`scripts/apply_runtime_patch.py`), generate (`scripts/generate_mm3.py`), then
`cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DXBOXRECOMP_RENDERER=SDL3_GPU
-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++` and build the `mm3_recomp` target.
Run `build/mm3_recomp` from the repository folder (it also finds `game_files/` above its
own folder). `tools/game_test/run.py` works on Linux too: the teleport pipe is a Unix socket
there (`$XDG_RUNTIME_DIR/MM3Teleport-<pid>.sock`).

The downloadable Linux installer, `MM3-Linux-x86_64.tar.gz`, is built by `installer/build_linux.py --binary build/mm3_recomp --libs DIR` (a stripped native build, plus `libcrypto.so.3` and `libepoxy.so.0` in DIR). Build it on an old enough distribution (Ubuntu 22.04, glibc 2.35) so it runs on newer ones. It packs `install.sh` and the same `installer/installer.py` as the Windows Setup (running on the system's Python 3, `NATIVE_LINUX` mode) with the payload.

On Linux the port's own sources see `<windows.h>` through `src/compat/posix/`, which maps
the Win32 calls they use onto the runtime's POSIX layer (`platform/win32_compat.h`). Not
available there yet: the Win32 settings window and updater (the RmlUi launcher is the
settings window), the F10 Display Settings dialog (use the in-game Graphics menu), the free
camera's mouse look and the power-source log. Photos are saved as PNG through SDL3_image
into `MM3_PHOTO_DIR` or `~/Pictures/Midtown Madness 3`.

The SDL3 GPU renderer has the runtime patch's Direct3D 11 additions that the game's look
depends on: live render scale, aspect, VSync and frame limit; photo-mode HUD hide and
screenshots; the local-light shaping (gain, softness, overlap, energy sum, falloff, shape,
exposure; the maths is in the shared combiner shader); the skyline blend; night glass and
car-paint softness over the display copy; the frame hold; the improved map's square mask;
and the exhaust smoke (`src/mods/world_tris_sdlgpu.c`, drawn through the host-draw hook when
its packet arrives). Still Direct3D 11 only (`src/compat/sdlgpu_d3d11_only.c`): the sky fog
ramp and tree fog (the distance fog itself draws through `src/mods/render_fog.c`), the
read-back fence, and the renderer's own HUD placement (the improved map's window, its
motion and expansion, vertical placement on tall windows); SDL3 GPU places the HUD through
`src/mods/widescreen_hud.c`.

## Running

Create a **Midtown Madness 3** desktop shortcut with the game icon:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\create-shortcut.ps1
```

Double-click it to launch with keyboard controls and the normal play settings.
Run the command again after moving the game folder to update the shortcut.
Windows builds also embed the game icon in the executable and use it for the
game window and taskbar.

`scripts\play.ps1` sets the defaults below and runs the build from the repository root (the
game reads `game_files\`). By hand:

```powershell
$env:RECOMP_PB_EXEC='1'; $env:RECOMP_FB_WINDOW='1'; $env:RECOMP_USB='1'
$env:RECOMP_APU_DSP_ACK='0x80458810'
build\RelWithDebInfo\mm3_recomp.exe
```

Use `scripts\play.ps1 -Keyboard -NoLightDiagnostics -NoConsoleLog` for ordinary
play after a lighting investigation. `-NoLightDiagnostics` clears inherited
`MM3_LIGHT_DUMP` and `MM3_LIGHT_DEBUG` for that launch and restores the shell's
settings afterwards. Lighting captures synchronously read GPU textures and
write images at three intervals, then keep checking for capture requests; they
can cause brief frame-time spikes even with console output hidden.

Car-light caches now expire once at the native light-queue reset, including
frames with no car callbacks. Each lamp's frame check uses constant time;
masked lamps no longer rescan every cached light record as traffic grows.
Same-frame beam alignment, source fades and warm colors are retained.

Front lenses, headlight beams and their road fill now activate only in the
native evening/night periods. Morning/noon rear-light illumination is faint
and close to the lamps: tail lights use a 0.35 m radius and brake lights
0.5 m, with 93% and 90% less intensity respectively. Visible lenses retain
their authored appearance; evening/night retain the wider, brighter gradient.

Post-race dialogue and result panels retain one centred canvas after the race
HUD disappears, keeping separately drawn caps, blue fill and text together.
The renderer recognizes stock, expanded and masked map windows, and preserves
explicit world-name/route placement. The preceding frame's HUD evidence is
retained for one transition frame; this fallback does not eliminate a possible
first-frame seam. `python tools/xboxrecomp/tests/test_menu_placement.py` checks
subsequent dialogue frames, HUD restoration and the existing map layouts.

Audio output keeps exact 48 kHz scheduling instead of discarding fractional
microseconds per buffer. Voice playback preserves inclusive loop/stream end
samples and mixes cached one-shot tails before completion. Renderer/DSP
profiling flags set to empty or `0` now disable their timing work. These fixes
pass focused native contracts; they are not a measured whole-game frame-time
improvement. `python tests/mm3_renderer_profile_contract.py` verifies the
renderer makes no profiling clock calls while disabled.

The 18 October 2026 release-mode car-light replay measured 20 cars at
0.091 to 0.028 ms/frame and 80 cars at 1.097 to 0.130 ms/frame, before/after
the reset-hook change. Each car had eight additional masked lamp callbacks;
51 native fixture records shared the queue. The crowded case eliminates
155,629 whole-record comparisons (13,072,836 bytes) per replayed frame.
This measures producer CPU cost, not complete gameplay frame times. Run
`python tests/mm3_car_lighting_performance.py --variants baseline current`
after `scripts/enter-env.ps1` to repeat the native producer replay. The
car-light regression separately checks native reset ABI, skipped-frame reuse,
paired fades and current-frame alignment.

Crowded-source lookup uses a bounded hash table and cached native record
positions, with pointer/image validation when the queue changes. Failed
allocations do not create repeated empty groups, and unchanged source callbacks
reuse their records. The native 256-light limit remains enforced. Run
`python tests/mm3_car_lighting_performance.py --variants current --stress --prepass`
to measure source emission with both light-only and visible callbacks; this
excludes hierarchy traversal and GPU time. The visibility regression
`python tests/mm3_car_light_visibility_regression.py` replays both native
rejected-body entries, live motion and lamp controls, all installed lamp
ancestries, conservative volume culling and 320-model queue pressure.
Add `--benchmark` to that visibility regression to time the complete source
hierarchy walk and emission in `/O2`, using installed retail hierarchy shapes,
transforms and lamp parameters. The 18 October run measured medians of
0.168 ms/frame for 80 visible models and 0.171 ms with their bodies behind the
camera; 320 models measured 0.748 and 0.719 ms respectively. Seven samples
include the native queue reset and 51 scene slots, but exclude body drawing
and GPU work. Fully rejected models leave those 51 slots and no car groups.

The player-priority regression in `tests/mm3_car_lighting_regression.py` also
fills every native slot, varies traffic order over 24 frames, and checks that
the player's beam/fill survive subsequent paired, environment and displaced
traffic callbacks without aliasing records. Native queue order and all reusable
record pointers stay intact. `python tests/mm3_pushbuffer_run_ahead_regression.py`
checks the conditional 256 KiB/wrap handshake and guest ABI at `/Od` and `/O2`;
the runtime `nv2a-wbc-wait` test exercises the actual acknowledgment and host
wait, including completion races and shutdown. GPU local-light fixtures cover
bounded overlap with 1 through 32 sources in both shader paths and MSAA/scales.

Read-only light draws now reuse the converted scene depth until a submitted
depth/stencil write or clear changes it. Previously, merely binding a depth
target invalidated the view, so repeated lighting batches could repeat the
fullscreen conversion. A GPU regression replays 16 native LightDraw submissions:
the conversion count falls from 16 to 1 with the same illuminated output.
It also checks depth/stencil writes, clears and projection metadata changes
across both shader paths, 1x/4x MSAA and 1x/3x rendering scale. With
`RECOMP_D3D_PROFILE=1`, the per-frame light-draw, depth-view conversion and
depth-target alias counts show whether a gameplay scene can reuse these views.
The optimization removes verified redundant GPU work; the synthetic conversion
ratio is not a whole-game speedup. Audio producer shortfalls in existing logs
remain a separate observation, without an established link to driving hitches.

Ordinary roadside-object draws and collision updates also avoid unnecessary
Windows memory reads in the tree hooks. Native stack arguments and the title's
contact counter are read directly; indirect model/body metadata still uses
checked reads. An optimized replay of 100,000 calls reduced ordinary draw
overhead from 0.3540 to 0.0093 microseconds and collision-hook overhead from
1.4271 to 0.0155 microseconds, removing one and four OS reads respectively.
These are hook timings, not whole-game frame times. Run
`python tests/mm3_tree_hotpath_regression.py --benchmark` to repeat the checks;
the existing native tree contact, body, renderer and audio regressions also pass.

The game enforces a maximum of **60 FPS** for presentation and emulated vblank.
`RECOMP_FPS_LIMIT` may select an integer limit from 1 to 60. When unset, it uses
saved setting, or the selected profile's cap when no setting has been saved:
60 for Balanced/Quality or 30 for LowPower. Invalid, uncapped (`0`), or higher
values use the saved setting or profile default, including direct executable launches.

If driving motion is uneven, compare VSync on and off at the same FPS cap using
Display Settings or the temporary `RECOMP_VSYNC=0` environment override. An
evening Paris Cruise investigation with maximum traffic on a hybrid NVIDIA/AMD
laptop isolated a presentation wait: the same frontend ran at about 50 FPS with
VSync and a steady 60 FPS without it. The VSync-off driving capture held 60 FPS,
with a 16.92 ms p99 guest-flip interval and a 19.13 ms maximum; actual host
Present intervals remained less regular (22.49 ms p99, 25.69 ms maximum).
That driving capture used the post-Present pacing override. A final frontend
check with normal before-Present pacing and profiling off held 60 FPS, with
17.32 ms p99 and 17.95 ms maximum host Present intervals. Lighting stayed enabled.
Driving routes diverged, so these are observations
from that machine, not a general performance guarantee. Moving the limiter
after Present and reducing the DXGI queue did not resolve the VSync-on cadence;
neither experiment changes the normal renderer defaults.

Choose **Graphics Settings** below **Options** and above **Profile** in the
main menu. Select a setting to open its choice list, move to the exact value,
and press **A/Enter** once to select it. The current choice is marked.
**Advanced Graphics** contains aspect ratio,
anti-aliasing, texture filtering, **Object Detail Distance** and **Building View
Distance**. **Apply** saves both pages;
**Restore Defaults** changes the pending choices, and **B/Back** from the main
graphics page discards changes made since the last Apply. Restart requirements
appear in the help text. These pages use the game's original layout, font,
sounds and navigation; the retail archives are left intact.

Press **F10** to open **Display Settings** while the game is running. The same
command appears in the game window's title-bar menu (Alt+Space). Choose the
window resolution, windowed or borderless fullscreen mode, maximum FPS, VSync,
an FPS counter and rendering quality, then click **Apply**. These changes take
effect immediately. Window resolution controls the window size; rendering
quality controls the internal image resolution.

Aspect ratio takes effect immediately. **Automatic** follows the window's
shape: wider views reveal more scenery horizontally, while taller views reveal
more sky and road vertically. Frontend and pause menus keep their original
proportions, and the gameplay HUD stays proportionate. An explicit aspect ratio
fits inside the window with bars where needed. Saved explicit ratios remain
available; choose Automatic to follow resolution changes.

MSAA, anisotropic filtering and both distance controls are also available in the dialog.
These changes are saved for the next launch, and the dialog shows when a
restart is required. Settings are stored per Windows user in
`%LOCALAPPDATA%\MM3Recomp\display.ini`. Set `MM3_DISPLAY_CONFIG` to use another
settings file, for example for a separate benchmark configuration. At launch,
saved settings override profile defaults; explicit environment settings take
priority over saved settings.

Object Detail Distance changes object and pedestrian LOD ranges and blob
shadows. Building View Distance changes city visibility and the camera far
plane. Both accept 1×–4× and require a restart. Existing `draw_distance`
preferences also supply the building value until a separate `view_distance`
is saved. Facade detail zones stay capped at 2× to match their allocated
buffers, even when the city view is farther away; different asset types still
retain their authored visibility and LOD thresholds.

F11 or Alt+Enter toggles fullscreen on the screen the window is on; the launcher's
**Screen** (saved as `monitor` in `display.ini`) chooses where the game opens. The
default **Balanced** profile renders at
960 vertical pixels and an automatic aspect ratio that follows the window or
fullscreen size. The internal height stays fixed when you maximize the window. Profiles
provide these initial defaults when no display preferences have been saved.
Choose a profile when launching:

```powershell
pwsh scripts\play.ps1 -Profile Balanced
pwsh scripts\play.ps1 -Profile Quality
pwsh scripts\play.ps1 -Profile LowPower
```

| Profile | Internal height | MSAA | Object detail | Building view | FPS cap |
|---|---|---|---|---|---|
| Balanced (default) | 960 | 4× | 2× Xbox | 2× Xbox | 60 |
| Quality | 1440 | 8× | 2× Xbox | 2× Xbox | 60 |
| LowPower | 720 | Off | Xbox | Xbox | 30 |

All three retain 16× anisotropic filtering. LowPower reduces resolution, edge
smoothing and view distance and caps motion at 30 FPS. Balanced and Quality
now increase edge and cutout smoothing without increasing their resolution.
Unsupported MSAA counts fall back to the highest supported count.
Direct executable launches use the same profiles
through `MM3_PERFORMANCE_PROFILE=Balanced`, `Quality` or `LowPower`; unset or
unrecognized values select Balanced. Individual `RECOMP_*` environment settings
take priority. `-FpsLimit 45` selects a different cap when `RECOMP_FPS_LIMIT` is
unset. The launcher restores environment defaults it added when the game exits.

Matched stationary runs on 2026-10-11 used a Ryzen 9 PRO 7940HS (8 cores,
16 threads), an RTX 2000 Ada Generation Laptop GPU with 8 GB VRAM (8,188 MiB
reported by `nvidia-smi`), and 32 GB system RAM. Each profile used Senna GTR in
Paris at the same position, about 132 draws per frame, and approximately 31.8
seconds. These historical runs used the earlier Balanced 2× / Quality 4× MSAA
defaults; they do not measure the current stronger MSAA settings:

| Profile | Mean FPS | 99th-percentile frame interval | Process CPU | NVIDIA GPU | GPU power |
|---|---|---|---|---|---|
| Quality | 59.97 | 19.62 ms | 11.39% | 43.37% | 28.18 W |
| Balanced | 60.00 | 17.34 ms | 11.20% | 31.30% | 14.37 W |
| LowPower | 30.00 | 33.85 ms | 8.70% | 18.73% | 10.56 W |

CPU percentages use all 16 logical processors as 100%. GPU utilization and
power are device-wide samples, so they include other activity. These short,
stationary measurements support Balanced's lower GPU demand while retaining
60 FPS; they do not establish a renderer CPU improvement or predict busy
driving scenes on other machines. No recorded frame interval exceeded 50 ms.
LowPower's approximately 33.33 ms intervals follow its 30 FPS cap.

Four native scene loads also completed with no detected guest-heap overlap.
That checks the repaired allocation path within those runs; it does not prove
that every possible crash or menu stall is fixed.

A separate 45-second Balanced driving run averaged 57.80 FPS, with a
99th-percentile interval of 22.86 ms and one 506.39 ms hitch. Its busier scene
is not comparable with the stationary table. An intermittent intro-video
decoder crash was also observed; additional instrumented runs did not
reproduce it. These two issues remain unresolved.

Set `RECOMP_RENDER_SCALE=auto` to follow the window resolution instead;
`RECOMP_SUPERSAMPLE` applies in that mode. Set `RECOMP_ASPECT=auto` to follow the
window's aspect, or select another aspect explicitly.

With `scripts\play.ps1 -Keyboard`, hold **Up** to accelerate, **Down** to brake/reverse,
and **Left/Right** to steer. Arrows also navigate menus. **Z** confirms, **X** goes back,
and **Escape** also goes back. **Enter** pauses/resumes. **C** changes the camera
view while driving. Hold **Space** for the handbrake (the game's default Xbox A
control); **Z** still works for A. Space is active only while driving with the
MM3 keyboard layout. The original
**3** accelerator, **1** brake and numpad **4/6** steering keys still work. Keyboard input
releases when the game loses focus.
Close the focused game with **Alt+F4**, or click the window's **X**. Closing
the display ends the process and releases the game archives. The launcher
captures output without attaching the game to the terminal, so terminal
**Ctrl+C** is not the game-close shortcut.
Hold **Ctrl** to enlarge the race map; its checkpoint icons stay aligned with the roads.
Choose **Pause → Options → HUD Settings → Minimap: Stock / Improved**.
The choice saves immediately and takes effect when driving resumes. It is also
available in **Graphics Settings → Advanced Graphics → Minimap Style**, and
**F10 → HUD → Minimap style**, where **Apply** saves the selection.
Improved is the default. Set `MM3_MINIMAP_IMPROVED=0` or `1` to override the
saved selection at startup.

The improved minimap shows only gray streets, blue race guidance and native
markers over the game. Roads, route and markers share a tilted perspective,
with distant roads narrowing and the player positioned below the center.
The driving frame is 37.5% larger than the previous improved map, with the
car around 70% down the visible road plane. The stopped view shows nearby
streets with an additional 10% zoom, while the player marker keeps its original size.
It stays in the bottom-left corner. Holding Ctrl opens a flat, centered
overview; its roads and checkpoints share the same expanded window.
The compass pins are hidden in both map styles unless "Hide the minimap compass
pins" is unticked (`MM3_HUD_NORTH_MARKER=1`): the N letter sprite, and on the
round map the east, south and west pins printed on its ring texture
(`src/mm3_map_pins.c` turns the ring's pin-free north section over them).
The map rotates with your heading. Cruise also shows roads without race data.
Washington's park, plaza and block paths use thin, subdued strokes underneath
the streets. Fine path details fade as the map zooms out, keeping dense areas
readable; zooming back in restores them from the complete native networks.
Paris roundabouts include their native traffic lanes and street entrances,
while pedestrian paths through their center islands stay clear.
Both cities use narrower minor streets and a limit on avenue thickness so
overlapping roads stay clearer. Street weight still follows the lane layout
and map zoom, while blue race guidance remains prominent.
Stock restores the native city artwork, circular border, marker sizes and zoom,
and retains the existing amber race guidance.
The driving map smoothly shows more road as speed rises above 20 km/h, reaching
60% more visible distance at 120 km/h. The frame, perspective and marker
sizes stay fixed while the contents zoom out. Holding Ctrl expands the visible
area at the same world scale and speed zoom, so roads and checkpoints stay in
range throughout expansion and release. Driving-map framing stays stable as
you approach checkpoints.
Both map sizes draw the ordered checkpoint course along actual streets with
a blue path. The brighter leg updates from the car to the next checkpoint,
including after a wrong turn. The remaining course stays visible through the final checkpoint. Checkpoint
icons use 75% of their original width and height at every speed, retaining
their colors and pulsing. World hoops retain their original size.
Undercover jobs also route to the currently selected pickup, drop-off or other
visible objective. The path updates when the mission selects its next stop and
clears when the mission hides that objective. Jobs that show all their zones at
once, such as the paper routes, draw the whole remaining course: the bright leg
from the car to the selected zone, then the dimmer path through every later
zone the mission is showing. Visited zones drop off the front of the course.
Both Blitz and Checkpoint races end at their final gate. Return legs only appear
when the ordered checkpoints explicitly revisit a road.
Choose **Manual** transmission in car setup, then tap **R** to shift up and **F** to shift down
(the default Xbox B/X gear controls). These aliases operate only while driving.
Set `RECOMP_KEYBOARD_LAYOUT=legacy` to use only the original runtime bindings.

With the Improved look, the closest rear chase camera sits 0.25 m farther back.
Its original smoothing and collision adjustment still apply; the other camera
views retain their original distances. The Original look (`MM3_IMPROVED=0`)
keeps the Xbox distance.

Choose a wider driving field of view when launching, for example:

```powershell
pwsh scripts\play.ps1 -Profile Balanced -Keyboard -Fullscreen -Fov 100
```

`-Fov` accepts 60–110 degrees of horizontal FOV at your display aspect, including
decimal values. Omit it to retain the existing widescreen FOV. The setting
applies to driving views, with matching city visibility; menus and mirrors use
their original projection. Restart the game to change it. An existing
`MM3_FOV_DEGREES` environment setting takes priority over the launch argument.

The 35 original cars follow the game's earned availability rules, including hidden bonus
cars. Optional custom cars remain available as configured by their installer.
Set `MM3_UNLOCK_ALL_CARS=1` to make every installed car selectable; unset, `0` and
other values preserve the original rules. Event-specific vehicle classes, bonus paints
and career statistics still follow the game and profile. The override does not write
unlock keys to your save.

## Added cars and editing stats

The optional [extra-car pack](tools/car-mods/README.md) adds nine separately
selectable slots alongside the 35 original cars:
Panoz GTR-1, McLaren F1, Formula 1, Ford GT,
McLaren Senna, McLaren Senna GTR, Ferrari FXX K, Koenigsegg Regera and Lamborghini
Aventador. Each has its own name, paint settings, menu ratings and driving setup.
The [model names, download sources and creator credits](tools/car-models/README.md#extra-car-names-and-model-credits)
identify each imported exterior and its original conversion pack.
The remaining slots retain their IDs. Profiles that remember a removed custom
car use its original donor vehicle, without restoring the removed menu entry.

Original cars appear first in their retail order. Added and DLC cars follow
together, ordered from slowest to fastest by the game's top-speed rating;
equal ratings use vehicle ID to keep the order consistent. This also applies
to existing car-pack installations without reinstalling them.

The supplied defaults use stock donor visuals. Workshop's **Model** tab can
select prepared imported body, wheel, texture and menu-icon packages; reapplying
stats preserves that selection. The [model workflow](tools/car-models/README.md)
documents the verified Panoz, F1 GTR, Ferrari F2007, Ford GT, Senna, Senna GTR,
FXX K, Regera and Aventador conversions. Downloaded models and generated packages
are not distributed in this repository. Imported initial liveries remain fixed,
glass is opaque, and interior, sounds and collision remain based on the donor.
Roadside trees detach at or above 18 km/h into the game's native movable-prop
physics, keeping collision with cars after breaking. Tree impacts use the
original sound bank, with a guarded fallback for missed collision audio.
Defaults retain the donor's engine curve, automatic shifting, gearbox and
handling. Only mass and native torque scale are tuned for arcade driving.
Manufacturer specifications remain available as references in Workshop.

### Visual editor

1. Close the game, then double-click [tools/car-mods/editor.cmd](tools/car-mods/editor.cmd)
   or run `tools\car-mods\editor.cmd` from the repository root.
2. Select an added car. **Car specs** shows its reference variant, source links
   and calibration notes. Edit its paint, menu ratings, physics, gearing, RPM
   settings and speedometer dial ranges. Every value shows its **Base** value,
   a **Compare** car's value, the **Max allowed** by the installer and the **Game
   max** among the original and DLC cars. Blank values use the **Base stats** car:
   the body donor by default, or any original car you pick for its engine, gearbox,
   weight, brakes, grip and drag. **Compare with** picks any added, original or DLC
   car. **Restore shipped tuning** on the Driving tab restores the weight/power
   preset and the donor's driving values while retaining paint, ratings, gauges
   and model choices.
   For speedometers, open **Appearance → On-screen speedometer (HUD)**, choose
   **HUD style**, then enter both **Dial max km/h** and **Dial max mph**. Leave
   both blank for the selected style's native artwork and range. The previews
   show the dial that will be used.
3. Choose **Save** to write the selected manifest, or **Save & Apply**
   to save and install the changes into your extracted `game_files` data.
   Invalid values are marked in red as you type, and unsaved cars show a dot.
4. Restart the game and select the car to load the changes.

The paint view is a schematic color preview; it does not display or edit the 3D
car mesh. The editor is a small Python/Tkinter desktop app with no web server or
extra GUI packages. Its source is [editor.py](tools/car-mods/editor.py). The
[car-pack guide](tools/car-mods/README.md#visual-editor) explains each column and
the optional `driving_base` manifest field behind **Base stats**.

### JSON and command-line editing

The editor and installer select `tools/car-mods/cars.local.json` when present,
otherwise [tools/car-mods/cars.json](tools/car-mods/cars.json). The local file is
ignored by Git and keeps machine-specific model selections and tuning. Copy the
tracked defaults to `cars.local.json` to start local settings on a fresh checkout.
You can edit the selected file directly with a text editor. From the repository
root, run the preview first, then apply with
the game closed:

```powershell
tools\venv\Scripts\python.exe tools\car-mods\prepare.py
tools\venv\Scripts\python.exe tools\car-mods\prepare.py --apply
pwsh scripts\play.ps1 -Keyboard
```

Both the editor and installer accept `--config <path>` and `--game-dir <path>`
for another manifest or extracted game directory. For example:

```powershell
tools\venv\Scripts\python.exe tools\car-mods\editor.py --config tools\car-mods\cars.json --game-dir game_files
tools\venv\Scripts\python.exe tools\car-mods\prepare.py --config tools\car-mods\cars.json --game-dir game_files --apply
```

Keep `id`, `alias`, `donor` and `display_name` unchanged: these identities are
registered by the runtime. Adding a new identity or donor body requires code
changes as well as a manifest entry. The supplied editor and manifest tune the
added variants; they do not provide a general editor for every original car.

### What each setting changes

Menu ratings are integers from 0 to 9: `TOPSPEED`, `ACCELERATION`, `MASS`,
`HANDLING` and `DURABILITY`. They control the menu bars. Actual driving behavior
comes from the separate `physics` settings, and `colors` contains one to three
paint colors in `#rrggbb` format.

| Physics setting | Effect |
|---|---|
| `TorqueScale`, `TorqueScaleFactor` | Peak torque in Nm with a factory profile, or donor torque scale; its multiplier. |
| `Mass` | Physical weight. |
| `BrakeTorque`, `HandBrakeTorque` | Braking and handbrake strength. |
| `LatFrictionFactor` | Cornering grip. |
| `AirKZZ`, `AirKZY` | Aerodynamic coefficients. |
| `WheelDrive` | 0: front wheels; 1: rear wheels; 2: all wheels. |
| `SteeringEndSpeed` | Speed-dependent steering setting. |
| `WheelRadius` | Wheel radius, also used in automatic shift-speed calculations. |
| `GearRatioVector` | Reverse ratio followed by one through seven forward ratios. |
| `WheelRatio` | Final drive multiplier; a smaller value makes gears longer. |
| `TimeChangeGear`, `TimeChangeGearFR` | Forward shifting and forward/reverse transition times, in seconds. |
| `MinRPM`, `MinRPMGearChange`, `CutRPM`, `MaxRPM` | Idle, minimum shift, cutoff and redline settings. |
| `MaxTorqueRPM`, `MaxTurboTorqueRPM` | Peak torque RPM references; automatic shift target in donor mode. |
| `GearStatusDownGearFactor` | Automatic downshift factor. |

For example, changing Panoz's `physics.TorqueScale` from `750` to `800`
increases engine torque. Changing `ratings.ACCELERATION` changes only its menu bar.
The installer validates supported value ranges before applying changes.

### Gearing and speedometers

Use a negative reverse ratio followed by positive, decreasing forward ratios,
for example `[-3.3, 2.5, 1.72, 1.28, 1.0, 0.82, 0.7]`. Gear count is derived
from this array; do not add `NGears`. Keep
`MinRPM < MinRPMGearChange < CutRPM <= MaxRPM`, and keep both peak-torque RPM
settings above idle and below cutoff. Donor mode retains the stock torque curve's
8,000 RPM peak limit. The supplied presets leave the donor's gear ratios,
final drive, RPM limits and shift times unchanged. Formula 1 uses the Lotus
five-speed gearbox; McLaren F1 and Regera use the Koenigsegg six-speed gearbox.
The optional advanced `engine_profile: "factory"` mode remains available for
experiments with researched curves and transmissions; it is disabled in the
default and imported presets.

Automatic upshifts depend on road speed calculated from gear ratios, final drive,
wheel radius and the factory profile's shift target, or peak torque RPM in donor
mode (the turbo peak for a turbo-equipped donor).
Wheelspin can raise RPM before the car reaches its shift speed. Lowering
`MinRPMGearChange` alone does not make automatic upshifts happen earlier.
The default presets restore the stock shifting behavior, and the installer
rejects conflicting thresholds in custom edits. Select **Automatic** or **Manual**
in the game's car setup; Manual uses **R/F** on the MM3 keyboard layout or Xbox
**B/X** to shift up/down while driving.

For added cars, optional `hud_style` selects an original car's native HUD family
and needle arc; omitting it uses the fixed MM3 donor's family. This selection is
independent of **Base stats**, which changes driving physics.

The optional `speedometer.max_kmh` and `speedometer.max_mph` values set both the
on-screen dial range and interior needle calibration. Enter both limits, or
leave both blank for the selected HUD style's native artwork and range. Custom
maxima render a new dial with matching markings and needle calibration. Each
unit retains its native artwork when its maximum equals the selected family's
native printed maximum. Formula 1's current Koenigsegg style at **380 km/h /
240 mph**, for example, uses the native metric dial and a custom mph dial;
Koenigsegg's native mph maximum is 280. Changing a dial limit does not boost
performance, and Workshop does not infer dial maxima from physics or the
`TOPSPEED` menu rating. Choose **Save & Apply**, then restart MM3 to load changes.

**Original HUD speedometers...** independently changes original sport and
Koenigsegg HUDs. Original cars default to their complete retail gauges, artwork,
scales, needles and numeric-only readouts; blank original limits restore that
HUD. Their physics and interior gauges stay unchanged. Added cars retain their
existing hidden numeric-only readout.

The installer backs up affected game archives and reuses those originals when
reapplying, so edits do not accumulate. It does not edit saved profiles. To
remove the pack and restore the original game data, close the game and run:

```powershell
tools\venv\Scripts\python.exe tools\car-mods\prepare.py --restore
```

## Options

| Variable | Default | Effect |
|---|---|---|
| `RECOMP_PB_EXEC` | off | Execute the push buffer on the D3D11 renderer. **Required** for the game to draw. |
| `RECOMP_FB_WINDOW` | off | Open the game window. **Required.** |
| `RECOMP_USB` | off | Emulate the USB controller ports so pads (XInput) reach the game. **Required** for input. |
| `RECOMP_USB_PADS` | saved setting or `1` | Number of controllers in game (1-4), selected in launcher Controls. Keyboard input shares player 1. |
| `RECOMP_APU_DSP_ACK` | unset | DSP acknowledgement address(es) the audio needs; use `0x80458810`. |
| `RECOMP_APU_IRQ_HOLDOFF` | `0` | Diagnostic: delay the audio interrupt up to this many frames while a guest thread runs at DISPATCH_LEVEL or above (0 = never delay). The interrupt routine itself never runs beside DISPATCH_LEVEL code except where that code stalls, as on the console's one processor. |
| `MM3_DISPLAY_CONFIG` | `%LOCALAPPDATA%\MM3Recomp\display.ini` | Override the saved display-settings file. F10 opens the settings dialog. |
| `MM3_LAUNCHER` | automatic | On Windows, `auto` uses the saved startup preference. `1` opens the window and `0` skips it. Launch arguments `--settings` and `--play` take precedence. For `scripts/play.ps1`, `-NoLauncher` selects direct launch. |
| `MM3_LAUNCHER_CONFIG` | beside `display.ini` | Override `launcher.ini`, which stores bindings, Mods and network settings. |
| `RECOMP_KEYMAP` / `MM3_DRIVE_KEYMAP` | saved bindings | Keyboard/mouse bindings and driving actions, edited through Controls. Explicit environment maps use `ACTION:VK` pairs with hexadecimal Win32 key codes. |
| `RECOMP_PADMAP` | saved bindings | Controller button/trigger bindings, edited through Controls; maps use `DESTINATION:SOURCE` pairs such as `A:RB`. Applies to all four XInput ports. |
| `RECOMP_LOADING_SPINNER` | saved setting or `1` | Show the native loading animation during long gaps between game flips. |
| `MM3_NATIVE_FOG` | saved setting or `1` | Enable native depth fog, skyline masking and camera-aware sky blending. |
| `MM3_HUD_NORTH_MARKER` | saved setting or `0` | `1` shows the minimap's compass pins, the N letter and the ring's E/S/W pins (Visual + audio mods tab, "Hide the minimap compass pins" unticked; the Original look sets `1`). |
| `MM3_HUD_RACE_ARROW` | saved setting or `0` | `1` shows the game's top-screen arrow toward the next race checkpoint (Gameplay mods tab, "Hide the race direction arrow" unticked; Xbox gameplay sets `1`). |
| `MM3_DRAFTING` | saved setting or `0` | Gameplay change. `1`: slipstream, a car close behind another pulls a little harder on the throttle, for players and opponents alike (Gameplay mods tab); none while touching the car in front, coasting or for a second after a crash. Off drives as the Xbox game. |
| `MM3_ROLL_GUARD` | saved setting or `0` | Gameplay change. `1`: rollover assist, damps a car's roll once it leans past 20 degrees in a hard corner; crashes and jumps are left alone (Gameplay mods tab). |
| `MM3_AI_ALL_CARS` | saved setting or `1` | Circuit-race opponents may drive DLC and extra cars; the rival takes the best car of a faster class (Gameplay mods tab). `0` keeps them to the original cars. Retail races always give opponents the Xbox cars (retail and downloadable): `src/mm3_car_order.c` hides the installer's cars from `getRandomVehicleFromGroup` outside circuits. |
| `MM3_IMPROVED` | saved setting or `1` | `0` is the Original look: the launcher turns every visual mod off (Visual + audio mods tab). |
| `MM3_GAMEPLAY_MODS` | saved setting or `0` | `0` is Xbox gameplay: the launcher turns every gameplay mod off, shows the race arrow, and the retail minimap is kept (Gameplay mods tab). `1` uses the gameplay mods as ticked. |
| `MM3_GRAPHICS_MENU` / `MM3_EXTRA_CIRCUITS` | saved setting or `1` | The in-game Graphics Settings menu and the Circuit mode with its 20 races; `0` leaves the game's own menus. |
| `MM3_MENU_QUIT` | saved setting or `1` | Quit in place of the main menu's Sign In row; `0` keeps Sign In (the Original look sets `0`). |
| `MM3_DAMAGE_PERCENT` | saved setting or `100` | Gameplay change. Crash damage to every car in percent of the Xbox's, 0 (no damage) to 400 (Gameplay mods tab, "Car damage"; Xbox gameplay sets `100`). |
| `MM3_SAME_CAR` | saved setting or `0` | `1`: Checkpoint and circuit opponents drive the player's car (Gameplay mods tab, "Opponents match your car"; Xbox gameplay sets `0`). |
| `MM3_AI_FULL_DETAIL` | saved setting or `0` | `1`: computer-driven cars load the full-detail model and its own collision instead of the `_lod1` pair (Gameplay mods tab, "Opponents use full-detail cars"; Xbox gameplay sets `0`). |
| `MM3_EXTRA_CARS` | saved setting or `1` | `0` leaves cars added by Setup (IDs from 9000) out of the vehicle menus. |
| `MM3_DLC_RACE_INFO` | saved setting or `1` | Names, descriptions, pictures and loading screens with a route map for the downloadable races 11-20; `0` shows them as the Xbox did. |
| `MM3_FALLING_TREES` | saved setting or `1` | `0` keeps the original tree collisions. |
| `MM3_EXHAUST_TRIANGLES` | saved setting or `0` | `1`: exhaust smoke from each car's own pipes (Visual + audio mods tab, "Exhaust smoke"). |
| `RECOMP_LINE_WIDTH` | `1` | Width of line and point lists (MM3's rain streaks) in guest pixels at the raised internal resolution; `2` doubles it, `0` keeps them one screen pixel (the old, nearly invisible rain). |
| `RECOMP_RUMBLE` | `1` | Controller vibration: the game's own rumble goes to the XInput pad (Steam Input passes it on to PlayStation pads). The game's vibration option turns it off in play; `0` keeps the controller still. |
| `RECOMP_WHEEL` | `0` | `1` opts player 1 into the first SDL racing wheel. A four-digit hex `VID:PID` selects a specific raw joystick. |
| `RECOMP_WHEEL_AXES` | `1,-2,-3` | One-based raw joystick axes for steering, accelerator and brake. A negative index reverses the axis. The two pedals each use the full signed SDL axis range. |
| `RECOMP_WHEEL_ROTATION` | `0` | The wheel's lock-to-lock rotation in degrees (launcher Rotation, `MM3_WHEEL_ROTATION`). Above 180 the steering axis is scaled so the game steers fully at 90 degrees each way and holds full lock beyond; 0 steers across the whole axis (issue #53). |
| `RECOMP_WHEEL_FFB` | `0` | Wheel haptic gain from 0 to 25 percent. A supported steering motor gets a centring spring while the player drives (25 = full coefficient at half torque), plus brief sine effects driven by the title's controller vibration output. `RECOMP_RUMBLE=0` disables the vibration part. |
| `RECOMP_WHEEL_BUTTONS` | `A:1,B:2,X:3,Y:4,BLACK:5,WHITE:6,START:7,BACK:8,LS:9,RS:10` | Wheel buttons (one-based) for Xbox buttons; listed names override the default, `0` unbinds. The first hat is the d-pad. Steering and pedals are sent through the inverse of MM3's 20% stick/trigger dead zone (`sub_001A61C0`), and each pedal rests at the end of its axis it first reads near (within a quarter of the range) after the wheel connects; until then it is released, because SDL reads a DirectInput wheel's axes as 0 before its first report (Saitek R660, issue #53). The launcher saves these as `MM3_WHEEL_BUTTONS` and captures them in Controls → Racing wheel buttons. |
| `RECOMP_NET` | saved setting or `0` | `nat` or `1` enables the System Link adapter and UDP peer transport. |
| `RECOMP_NET_PORT` / `RECOMP_NET_PEERS` | `3075` / empty | Local UDP tunnel port and up to eight comma-separated peer `host:port` entries. |
| `RECOMP_DSP_PROGRAM_DIR` | `game_files/dsp` | Runtime DSP capture cache. Native compilation uses CMake's `XBOXRECOMP_DSP_PROGRAM_DIR`, with the same default. |
| `RECOMP_DSP_INTERPRETER` | `0` | `1` uses the DSP interpreter for reference comparisons, even when native programs are compiled in. |
| `MM3_SHOW_FPS` | saved setting or `1` | Show the FPS counter in the window title; `0` hides it. Can also change live in Display Settings. |
| `RECOMP_KEYBOARD` | off | `1`: keyboard as a pad (arrows drive/navigate, Z X A S = A B X Y, Enter = Start, Backspace = Back; MM3 layout also maps Escape to B/menu back). |
| `RECOMP_KEYBOARD_LAYOUT` | `mm3` | Arrow driving controls; `legacy` restores the original D-pad-only arrows and 1/3 trigger keys. |
| `MM3_PERFORMANCE_PROFILE` | `Balanced` | Shared rendering defaults for launcher and direct executable; `Quality` uses 1440 lines and 8× MSAA, `LowPower` uses 720 lines and a 30 FPS cap. Individual settings override it. |
| `RECOMP_FPS_LIMIT` | saved setting or profile: `60` or `30` | Presentation and emulated-vblank cap, 1–60. Uncapped, invalid, or higher values use the saved setting or profile default. |
| `RECOMP_VSYNC` | `0` | Present sync interval passed to DXGI. |
| `RECOMP_FULLSCREEN` | off | Start fullscreen. |
| `RECOMP_WINDOW_SIZE` | auto | Initial window client size, `WxH`. |
| `RECOMP_MONITOR` | saved setting or `primary` | Display to open on, by its Windows name (`\\.\DISPLAY2`), chosen with the launcher's **Screen**. The window opens centred on it and fullscreen fills it; a display that is not connected falls back to the primary one. |
| `RECOMP_ASPECT` | `auto` | Follow the window, or pin `16:10`, `16:9`, `4:3`, or a numeric ratio (0.5–4). Gameplay adapts its view; menus retain their proportions. |
| `MM3_NIGHT_WORLD_LIGHT` | `25` | Night-only world fill, as an integer percentage of authored ambient, diffuse and backlight colors (0-100). Daytime and emissive materials retain their normal strength; source-specific local illumination is independent of this setting. Set `100` with both boosts below at `0` for retail world fill. Requires restart. |
| `MM3_EVEN_LIGHTING` | `0` | Optional readability boost: `1` imposes a 48/255 minimum on world ambient, diffuse and backlight colors (75% unlit texture brightness). Default `0` lets night lighting come mainly from local sources. Native local lights, material alpha, UI and emissive lamps are preserved. Requires restart. |
| `MM3_AMBIENT_LIFT` | `0` | Optional added packed-RGB ambient lift, integer 0-16. Default `0` adds no artificial ambient light. Both lighting boosts are disabled by default. Requires restart. |
| `MM3_LOCAL_LIGHT_GAIN` | `1.3` | Strength of the local-light buffer (headlights, street lamps, tail lights, signals), 1-8; `1` uses the retail composite gain. Overlap uses bounded screen accumulation per pixel, so intersections brighten progressively without changing isolated beams or adding render passes. Daylight, night world fill and emissive lamps are unaffected. Requires restart. |
| `MM3_GLOW_LIFT` | `1` | Lamp glows (car lenses, street lamps) are tested a little nearer the camera, along the line of sight: 12 cm plus 0.3% of the distance, at most 3 m. Their screen position is unchanged, but a glow no longer blinks out behind its own lens rim or lamp housing; buildings and hills still hide it. `0` keeps the retail glow positions. |
| `MM3_NIGHT_GLASS` | `1` | Glass (bus shelters, car windows) fakes its reflection from a copy of the screen the game takes before night lighting is applied, so at night that copy is the daylight-bright scene and nearby pedestrians and facades show through the glass as light, see-through ghosts. With this on, glass drawn while the scene is lit (night lighting this frame or the last, before or after it) reads a blank copy instead and keeps only its sky reflection; daytime and car paint are unchanged. `0` keeps the retail glass (the Original game sets `0`). |
| `MM3_CAMERA_CUT_HOLD` | `1` | With the car lighting on, the first frame after a camera cut (look left, right or back; replay and intro cameras) is held back and the old view stays up one refresh longer. MM3 draws that frame with the old view's lights and objects, which flashed in tunnels. `0` shows it. `MM3_CAMERA_CUT_LOG=1` logs every cut, held or not, with its `qpc_ms` (the clock of `[ODD_FRAME]`). |
| `MM3_GLOW_CAPACITY` | `1024` | Lamp glows (car lenses, street lamps, signals, signs) the game's glow list holds a frame, 256-4096; `256` is the Xbox size, which busy night scenes filled so later glows were dropped. With renderer profiling on, `[MM3_GLOWS]` reports the mean and peak per frame and any refused, once a second. Requires restart. |
| `MM3_ALL_STREET_LAMPS` | `1` | Retail lights only one in N street lamps of a type (half of most Paris and Washington lamps stay dark). With this on, every lamp is lit, glow and pool. The added lamps' pools are chosen by distance from the camera (full within 70 m, easing out by 100 m) and only while fewer than 144 of the shared 256 light records are queued, so at least 112 stay free for car lights; beyond that they still glow. Every lamp of the driver's own car can reclaim a record when the queue is full. With renderer profiling on, `[MM3_LAMPS]` reports added lamps lit/glow-only once a second. `0` restores the retail pattern. Requires the street-lamp lighting option. |
| `MM3_FOV_DEGREES` | unset | Driving horizontal FOV at the display aspect, 60–110 degrees; unset or invalid values retain the existing widescreen FOV. Set with `scripts\play.ps1 -Fov 100`. |
| `RECOMP_SUPERSAMPLE` | `2` | In auto resolution mode, render N×N pixels per window pixel (1–4). |
| `RECOMP_RENDER_SCALE` | profile: `2.0` | Internal height as a multiple of 480 lines (0.5–8): Balanced 960, Quality 1440, LowPower 720; `2.25` = 1080. `auto` follows the window and uses supersampling. |
| `RECOMP_MSAA` | profile: `4` | MSAA sample count (1/2/4/8); 1 disables it. Quality uses 8; LowPower uses 1. Unsupported counts fall back. |
| `RECOMP_ANISO` | `16` | Anisotropic filtering (1–16). |
| `RECOMP_DRAW_DISTANCE` | profile: `2` | Object/pedestrian LOD and blob-shadow distance multiplier, 1–4. LowPower uses 1. Requires restart. |
| `RECOMP_VIEW_DISTANCE` | saved setting or resolved draw distance | Requested city/building visibility and camera far-plane multiplier, 1–4, bounded by the native resident-cell range. Unset values inherit the legacy draw setting; Balanced/Quality start at 2, LowPower at 1. Facade detail zones are capped at 2. Requires restart. |
| `MM3_PARTICLE_MAX_OVERDRAW` | `24` | Particle overlap budget at extended draw distances, 1–255. The Xbox distance retains its original budget of 12. |
| `RECOMP_BUFFERED_ASSET_READS` | `1` | Allow Windows file caching for existing read-only assets on `d:`/`z:` that deny write/delete sharing. All writable, device and other opens keep their original flags. `0` restores unbuffered asset reads; requires restart. Generic runtime default is off. |
| `RECOMP_SHARP_POINT` | `1` | `0`: plain point filtering for fonts and menu art instead of sharp outlines. |
| `RECOMP_PS_SPEC` | `1` | `0`: skip specialised pixel shaders (slow; for debugging). |
| `RECOMP_PS_PREWARM` | `1` | Prepare previously used pixel shader states during startup; `0` disables learning and prewarming. |
| `RECOMP_SHADER_CACHE` | `1` | Save compiled shaders between launches; `0` disables the cache. |
| `RECOMP_SHADER_CACHE_DIR` | built-in | Shader cache folder (D3D11 shaders and the SDL GPU pipeline list). MM3 sets `<game folder>\cache\ShaderCache` (`mm3_portable_folders` in `src/main.c`); the toolkit default is `%LOCALAPPDATA%\xboxrecomp\ShaderCache`. |
| `RECOMP_DATA_DIR` | built-in | Folder for the disposable Xbox data: partition images, the Z: cache, `NonVolatileSettings.bin`. Saves stay where they were. MM3 sets `<game folder>\cache`, so an install keeps everything in its own folder (issue #38); the toolkit default is `%LOCALAPPDATA%\xboxrecomp` (`$XDG_DATA_HOME/xboxrecomp`). MM3 also points `MM3_DISPLAY_CONFIG` at `<game folder>\display.ini` (so `launcher.ini` and `language.ini` sit beside it) and copies the old `%LOCALAPPDATA%\MM3Recomp` files there once. |
| `RECOMP_TEXTURE_PACK_DIR` | unset | Folder of higher-resolution replacements for guest DXT textures, named `<w>x<h>_<fnv1a64 of the guest bytes>.dds` (BC3 or BGRA8, same aspect, optional mips); see `nv2a_texture_pack.h`. MM3 sets `hd_textures` (made by Setup with `tools/hud/hd_hud.py` from the player's disc, issue #33) unless the launcher's Original look is on. `RECOMP_TEXTURE_PACK_LOG=1` also logs candidate textures without a replacement. Test: `tests/texture_pack_regression.py`. |
| `MM3_SAVE_DIR` | built-in | Explicit save root for UDATA/TDATA, including mounted U:/T: and direct HDD paths. |
| `MM3_UNLOCK_ALL_CARS` | off | Exactly `1` makes every installed car selectable; otherwise earned availability applies to original cars. |
| `MM3_DEBUG_TELEPORT` | off | Enable the teleport pipe (`tools\powershell\Send-MM3Teleport.ps1`). |

Player 1 uses the original Xbox **Configuration C** automatically when the enabled wheel
is connected at driving-input setup. The generated seam at `sub_001F47E4` replaces only
the layout value passed to the original binding selector, so Controller Setup still shows
the saved gamepad preset. The two pedals send separate Xbox trigger inputs, like the
period hardware. [Mad Catz MC2 manual](https://m.media-amazon.com/images/I/71R612w5VdL.pdf)

### Automation and measurement

| Variable | Effect |
|---|---|
| `RECOMP_PAD_LIVE=<file>` | Read pad input appended to a file, one `button:hold_ms` per line (e.g. `a:150`). |
| `RECOMP_PAD_SCRIPT=<spec>` | Timed scripted pad input (format in `src/usb/usb_gamepad.c`). |
| `RECOMP_PAD_PRESS=<mask>[,period,hold]` | Pulse digital buttons (`0x10` = Start) periodically. |
| `RECOMP_FRAME_CSV=<file>` | One row per flip: QPC time, frame time, pacing time, and successful DXGI Present return time/interval. Summarise flip intervals with `tools\xboxrecomp\tools\bench\frames.py`. |
| `RECOMP_BLACK_FRAME` | On by default; `0` disables. Samples every flip at 64x40 and logs `[BLACK_FRAME]` short dark runs and `[ODD_FRAME]` frames unlike both neighbours, (nearly) unchanged pictures held while the scene moves, and parts of the picture that change for one frame only, plus `[LIGHT_FRAME]` flips whose street-lamp and car-light pass differed from the flips either side (lights missing or extra, the light buffer laid over the frame a different number of times, the blend changed, or the light volumes elsewhere), each with its time, per-frame renderer activity and pictures next to the frame CSV; flashes and light changes are logged a few a minute, and a per-minute count of everything follows even when nothing was found. **F9** on the game window saves the last 2.5 s as one `-black-capture-HHMMSS.bmp` sheet (16 frames a row), a `.csv` with each flip's numbers, light pass and what the screen did with it, then the next 6 flips at 1280x800 as `-black-capture-HHMMSS-sharp.bmp` (up to 12 per run, the first 6 with the sharp pictures; the renderer pauses briefly while it saves). |
| `RECOMP_DISPLAY_STATS` | On by default; `0` disables. Reads the swap chain's frame statistics after every present, plus one GPU event query per present (sent at once) checked at the next one: `[DISPLAY]` logs every hold of two or more refreshes at once and a per-minute summary of refreshes repeated (for flips the title held back on purpose, after a late frame, after an on-time frame the GPU had not finished a refresh later, or after an on-time finished frame, which points at the compositor or display), frames replaced before reaching the screen, the panel's measured refresh rate and where paced presents land in the refresh. |
| `RECOMP_PACE_AFTER_PRESENT` | `1`: restore the previous wait-after-submission order for timing comparisons. |
| `RECOMP_D3D_PROFILE` | Print per-second fps, worst frame and renderer stage costs to stderr. |
| `RECOMP_KERNEL_SUMMARY` | `1`: collect and print periodic kernel-call totals (off during normal play). |
| `RECOMP_CS_COUNTERS` | `1`: count critical-section entries/exits for contention diagnostics (off during normal play). |
| `RECOMP_CS_TRACE_CONTENTION` | `1`: print the first 16 contended lock waits, holder sites, guest stacks and matching acquisitions. Off during normal play to avoid synchronous logging around allocator/audio locks. |
| `RECOMP_HITCH_TRACE` | `1`: report slow command submissions, shader compilation, GPU waits, and file reads with QPC timestamps (off during normal play). `light`: the same with one clock read per 64 command packets; the default on Linux and Android with the log on and more than 4 processors. |
| `RECOMP_AUDIO_PROFILE` | `1`: bounded one-second audio processing, deadline, condition-wait and output-queue observations, with QPC timestamps; stops after 600 reports. Queue observations are not an underrun counter. Off during normal play. |
| `RECOMP_AUDIO_HIRES_WAIT` | MM3 game profiles default to `1`: use a native Windows high-resolution timer and wake event for audio deadlines. Ordinary commands wake the idle producer without interrupting an unchanged native deadline; pause, exit and backend changes remain urgent. Falls back to the existing condition wait if unavailable. Set `0` to use the condition wait. |
| `RECOMP_AUDIO_PACING` | Default: a steady 5.333 ms clock (exact 48 kHz carry) for the sound frame thread, whose schedule a gentle correction nudges to hold the XAudio2 queue at `RECOMP_XA2_TARGET_BUFFERS` (default 8 periods, 43 ms; 250 us per buffer off target, at most 1 ms a period); a hitch is made up by rendering the owed periods back to back only while the queue is under its band, a stall over 250 ms restarts the clock, and a queue more than four periods short refills in a short burst. A dry-out raises the target by 2 (up to 16), one buffer goes back per clean minute. `queue`: the earlier queue-mark pacing (render to a high mark when the queue reaches a low mark). The one-minute `[APU] output last 60 s` line reports the pacing counters; `RECOMP_AUDIO_HOST=1` adds `q_min`, `q_max` and `burst` (periods submitted under 3 ms after the previous one) to its per-second line. |
| `RECOMP_PRECISE_DELAY` | Default `1`: the game's own delays (`KeDelayExecutionThread`) wait the requested time on a per-thread high-resolution timer, at least the Xbox's 1 ms tick, instead of Win32 `Sleep`, which rounds up to the 15.6 ms system tick (a 1 ms delay measured 7-18 ms). Loading polls with short delays, so loads waited on every poll. The system-wide timer resolution is unchanged. With renderer profiling on, `[KERNEL] guest delays last 30 s: ...` reports them. `0` uses `Sleep`. |
| `MM3_NATIVE_APU_MMIO` | Default `1`: route checked constant-register sound updates directly to the same native APU register backend, avoiding Windows access-violation dispatch. `0` retains the original exception path for comparisons. Explicit `RECOMP_APU_TRACE` also retains the original path. |
| `RECOMP_XA2_STARTUP_BUFFERS` | Default `5`: queue five immutable 256-frame silence buffers immediately before the first sound, adding 26.667 ms of startup headroom against scheduler jitter. `0` disables this padding for comparison. Subsequent sound samples and submission cadence are unchanged. |
| `RECOMP_AUDIO_DSP_HANDOFF` | MM3 game profiles default to `1`: hand the DSP lock to pending control requests at existing execution-quantum boundaries, avoiding unconditional OS yields when no control request is pending. Set `0` to retain the original yield path for comparisons. |
| `RECOMP_COLLISION_PROFILE` | `1`: time native contact processing and count contact-producing calls and collision-kind effects. Reports do not classify wall versus vehicle impacts. Off during normal play. |
| `RECOMP_READBACK_POLL_US` | Default `250`: minimum microseconds between repeated pending GPU-completion queries, `1`–`1000`. `0` disables the interval; invalid values also disable it. The first query and blocking staging-buffer reuse remain immediate. |
| `RECOMP_READBACK_FENCE` | MM3 game profiles default to `1`: prefer native D3D11 fences for GPU readback readiness at the same polling cadence. Unsupported adapters or failed fences use the existing EVENT query. Pixel copying and guest completion ordering are preserved. Set `0` to use EVENT queries. |
| `MM3_SETTINGS_OVERLAY` | `0`/`1`: the in-game ImGui Settings window on F10 (src/mods/debug_overlay.cpp), default on for Linux and off on Windows, where F10 is the Win32 dialog; `1` makes the Windows Vulkan build use it (Play with Vulkan (test).cmd does). `MM3_SETTINGS_OVERLAY_SHOW=1` keeps it open when the window loses focus and lets a harness open it by creating `<RECOMP_PRESENT_CAPTURE>.settings`. It draws no ImGui frame while closed. Test: tests/mm3_settings_window_regression.py. |
| `RECOMP_SDLGPU_PRELOAD` | `1` (the launcher's "Load all shaders before playing", `MM3_PRELOAD_SHADERS`, default on) makes the Vulkan renderer build every pipeline in its warm-up list (`sdlgpu-pipelines-seed.bin` next to the exe plus `%LOCALAPPDATA%\XboxRecomp\ShaderCache\sdlgpu-pipelines.bin`) on up to 4 threads inside `pipe_async_init`, waiting at most 90 s; prints `[SDLGPU] shaders preloaded: N of M pipelines built in X ms`. `0`: one low-priority thread does it in the background. No effect with DirectX 11. |
| `RECOMP_READBACK_HOLD` | `1` (default; the launcher's "Don't wait for the GPU", `MM3_NO_GPU_WAIT=1`, sets `0`, and an explicit value is kept while that box is off): the title is told a frame is finished only once the GPU has finished it and its render targets are copied back to guest memory. `0` lets the title go on at once; the copies arrive a frame or two later and the renderer no longer waits at flips. A Steam Deck log spent 65-77% of the game thread in that wait. Prints `[NV2A] read-back hold off` when `0`. The title reads some of those copies (lamp glow visibility, the sun flare mask), so with `0` lamp glows flash on building windows (2026-11-11). |
| `RECOMP_READBACK_IDLE_WAIT` | Experimental `1`: when the trapped-MMIO renderer is idle with unchanged PUT and GET held on a valid native readback fence, wait on its completion event and a short high-resolution timer. Wakeups never publish guest completion before the normal copy checks. Unsupported or failed waits retain yielding/polling. Default off. |
| `RECOMP_FILE_READ_CPU_TRACE` | `1`: add thread CPU-cycle samples around file reads when hitch tracing is enabled. Full diagnostics enables it; light diagnostics clears it. Slow reads include their actual path and native caching mode after timing ends. CPU cycles are not elapsed milliseconds. |
| `RECOMP_PB_CAPTURE=<prefix>` | Diagnose the first bounded-parser limit by saving fetched command words, parser state, and guest RAM; disabled during normal play. |
| `RECOMP_PRESENT_CAPTURE=<prefix>` | With `<prefix>.flag` containing N, save the next N frames as `<prefix>-*.bmp`. |
| `RECOMP_CAPTURE_SURFACE` | Capture at internal resolution instead of the window. |
| `RECOMP_XA2_PCM_DUMP=<file>` | Dump the mixed audio (s16 stereo 48 kHz). |
| `RECOMP_WATCHDOG_SECS=<n>` | After n seconds of running, report where the game thread is (for hangs). |

`tools\bench\run.ps1 -Exe <exe> -Save <save template> -Profile Balanced -Tag <unique-name>`
runs a frontend and stationary gameplay benchmark. It copies the save, pins the
profile settings, creates a separate shader cache, and records the executable
hash, effective settings, player positions, frame intervals and process CPU.
`tools\bench\summarize.py` reports guest-flip and host Present submission intervals
separately; neither measures when a frame reaches the display. The run rejects
startup/scene failures and waits for complete CSV persistence before stopping.
Omit `-Exe` to use the current build. Optional `-X <x> -Z <z>` requests a verified
teleport; otherwise it measures the saved scene's spawn. Use the same save,
settings and coordinates for comparisons. `-ShaderCacheSeed <directory>` copies
an identical cache snapshot into each run; without it, each cache starts empty.
The frontend scene is selected by timed input and is not verified as a specific
menu. Traffic, scene timing and other system activity still affect comparisons.
`tools\powershell\Test-MM3AiStart.ps1 -Exe <exe> -Save <save template> [-FpsLimit 60]` takes the
same path into the first race and checks every AI car leaves the line forwards (exit 0 = pass).

Compiled shaders are cached automatically. New specialised gameplay shaders
compile in the background. The runtime remembers up to 512 exact shader states
and prepares them during later startups using the existing two background
workers; shaders requested by current draws take priority. The first visit to
a new state still uses the generic shader while compilation finishes. Changes
to shader source or compiler settings invalidate the matching cache entries.
Disabling the shader cache also disables state learning and prewarming.

The renderer selects the high-performance GPU on laptops with integrated and
dedicated graphics. Guest workers and shader compilation run on separate host
threads; rendering keeps the ordering that the game expects. Texture conversion
uses contiguous tile/block copies, and repeated guest locks reuse a thread-local
lookup. Audio DMA also reuses successful address lookups per thread, avoiding
allocator locks while preserving gaps and newly allocated ranges. Optimized
MSVC builds allow automatic inlining in the DSP interpreter; positional-audio
filtering reuses ring indices while retaining the same floating-point operations.
Audio processing skips idle interrupt handling and selects the fractional-delay
tap loop once per channel, preserving exact filter state and output samples.
Optimized MSVC builds request inlining for the checked DSP instruction fetch helper; debug
builds retain its function boundary and memory checks.
`MM3_DSP_AUTO_INLINE=OFF` restores the compiler's default inlining setting for
build comparisons. Normal play skips shared diagnostic counters and redundant
GPU flushes.
Draws retain fixed vertex resources and update vertex shader bindings only when
the pass changes. Repeated texture stages reuse validated sampler-table entries
and use the mip count already computed during texture lookup.
Pending native PCM uses a bounded circular queue instead of shifting the backlog
on every consumption. Its storage remains capped at 64 KiB; geometric growth
preserves queued frames through wrapping and allocation failures. Custom HUD
dials cache their fixed background/tick directions per guest thread and reuse
the needle's trigonometric results without changing geometry or guest state.
Large texture-content buffers use native vector integer arithmetic when both
the CPU and Windows support it. Hash values and byte coverage match the scalar
implementation exactly; small shader keys retain their scalar path.
Specialized shader lookup reuses the previous exact key and hashes changing keys
in four lanes; full key comparisons still resolve collisions and pending shaders
keep their compilation priority. Vertex program and constant versions advance
only after successful GPU uploads. Failed uploads skip the draw and retry, so
unchanged versions cannot leave stale shader data in subsequent frames.
Pixel shader constants reuse their last successful upload only when all bytes,
including dynamic lighting, fog, alpha and texture scales, are identical.
GPU readbacks use one completion query per copy batch before mapping the pixels;
pending queries are spaced by 250 microseconds to reduce repeated driver calls.
The first query in each batch is immediate, and blocking staging-buffer reuse
bypasses the interval. Clock failures fall back to immediate polling; query
failures retain the original per-surface polling path. Guest completion still
waits for the real pixel copies. Pushbuffer packets
and called command lists pause at the published PUT position and resume with
their packet and return state intact. A bounded parser pass cannot acknowledge
commands it has not consumed.
MM3 fences complete from executed semaphore-release commands after pending
readbacks finish. Advancing the game's next-fence counter does not complete
an unsubmitted command.
Both queue-pointer views follow actual command consumption. GPU notifications
become visible after their matching consumed position and readbacks, so a ring
wrap cannot wake the producer with a read pointer from the previous lap.
Native waits retain the game's final queue and GPU-idle checks.
Deferred callbacks and due timers acquire the runtime's DISPATCH exclusion
before being removed from their queues. Cancellation while a guest thread
holds DISPATCH can therefore still find the pending work; the worker cannot
retain a canceled callback while waiting for permission to execute it.
Interrupt synchronization callbacks in the kernel bridge use the same modeled
ISR exclusion and IRQL as interrupt delivery, restoring the caller's IRQL afterward.
Concurrent guest workers publish and remove native handle tokens under a short
table lock, with pointer-sized acquire/release access for resolution. Native
file operations and waits run outside that lock.
Guest CRT reservations and ordinary heap blocks now retain exact,
non-overlapping ownership, including addresses above Xbox RAM. Allocations
skip occupied ranges without claiming alignment gaps or overwriting another
allocator's data.
MM3 enables NT heap reclamation before startup so scene destruction returns
large car-model buffers to the guest heap. Repeated race/menu changes reuse
those buffers instead of exhausting the heap. Facade detail fades also retain
their retail proportions when building view distance is extended.
Facade zones use the city view multiplier capped at 2×, independently of
object detail. Their vertex buffers grow at allocation time with that same scale,
using the same increased counts for their real storage and allocation limits.
The default 2x distance receives four times the original capacity; growth is
capped at four times to preserve the guest's 16-bit vertex offsets. The Xbox
distance and custom buffer capacities retain their original sizes.
The native depth view uses an exponential haze tail above the original knee.
Later eligible depth-tested, depth-writing w-buffer draws use matching foliage
coverage fading after the real depth-as-Y16 haze view was sampled. The final
ordered 2×2 coverage distribution preserves existing alpha-test cutouts and
excludes sky draws without depth writes. Its appearance in motion still needs
manual review across MSAA, fixed render scales and window sizes.
The `nv2a_graphics_quality` GPU cases `haze_depth`, `haze_gates` and
`haze_coverage` pass on the updated renderer and fail on the preserved old
renderer. They check 6,144 depth-view pixels, 1,200 exact sky-depth pixels and
2,592 coverage pixels, including the title's 0.78 knee; these are isolated
rendering checks rather than gameplay motion tests.
The hot city visibility test uses native scratch variables while preserving
the original floating-point operations and guest state. Its differential
regression compares 200,000 complete state and memory cases with the generated
Xbox function: `python tests/mm3_visibility_regression.py` after entering the
build environment. Independent distance ownership, original PAL setters,
the original city-loader clamp, temporary restores, matching facade capacities and the custom-pedestrian
initialization order are checked with
`python tests/mm3_render_distance_regression.py`. A successful custom pedestrian
setting is marked initialized so later object-manager construction cannot scale
it twice. City visibility and camera range retain the native limit of 95% of
one streaming cell: loading and drawing still visit only the camera cell and
its eight neighbors. Extending this limit made distant rows of buildings appear
at cell crossings. Haze now uses the effective far plane relative to the native
range, including cities whose requested range fits without clamping. The default
object detail and 560 m facade detail remain unchanged. The facade fade contract is checked with
`python tests/mm3_facade_fade_regression.py`.
The buffer creation and allocation contract is checked with
`python tests/mm3_facade_capacity_regression.py`.

At startup, the game cache helper compares `Data_hd.zip` contents and retail
creation-time metadata with the disc source. A mismatch invalidates the cached
archive so the game rebuilds it, including a byte-identical copy whose creation
time fails the retail check. Fully matching archives are retained. The helper
does not rewrite archive timestamps. Native file opens preserve the guest's
access and sharing flags and report failures without retrying or closing
another owner's handle. Optional file diagnostics can record sharing-conflict
evidence; an external lock can still cause a disc-error screen.

Collision-call fallbacks preserve the argument block reused by the following
helper, preventing a second stack cleanup from consuming saved registers.
Supported DXT textures upload their original compressed blocks for GPU decoding,
reducing upload traffic and texture memory. Short mip chains retain CPU conversion
and generated mip levels. Native BC decoding follows Direct3D's precision rules
and can differ slightly from the integer CPU decoder.
GPU completion wakes waiting guest threads instead of keeping a CPU core busy;
the same command, notification, and fence completion checks still apply.
Display pacing keeps its one-millisecond spin tail. If the high-resolution
timer fails, it falls back to an ordinary timer or short sleeps; these fallbacks
can wake late on a coarse-resolution system, but avoid a full-frame busy spin.
These reduce CPU work without lowering resolution, filtering, or draw distance.
Frame-time benchmarks exclude screenshot capture, which adds a GPU readback and
disk writes that can create spikes of its own.
Extended draw distance uses a particle overlap budget of 24, instead of raising
the Xbox's 12 to the maximum 255. This bounds smoke, spray and collision effects;
the title's explicit particle settings still take priority. Use
`MM3_PARTICLE_MAX_OVERDRAW=255` to restore the previous effects budget.
Frame pacing waits after composition and immediately before DXGI Present, so
variable game and rendering work does not shift each submission within the
frame interval. Each guest flip waits once, including missing-surface and failed
presentation paths; CPU scanout and movie-only ticks remain unpaced.
CSV `present_ms` records intervals between successful DXGI Present returns for
guest flips, excluding movie-only ticks and failed submissions.
Compare it with `frame_ms` when investigating uneven presentation. Neither
column measures when the monitor actually displays a frame.

### Performance review (2026-10-11)

The first code-review assessment in this audit was **7/10 for implementation, 7/10 for
efficiency and 6/10 for maintainability**. These are engineering judgments,
not benchmark-derived scores. Native recompilation, bounded caches, asynchronous
shader compilation, sleeping GPU waits and focused guest-ABI tests are strengths.
The large compatibility/renderer modules and unresolved gameplay hitches limit
the assessment; this pass does not establish a broad FPS increase.

| Improvement | Verified result | Scope of evidence |
|---|---|---|
| Circular pending PCM queue | 64 to 7 growth allocations; no backlog shifts | 100,000 saturated consume/refill operations: median 61.689 to 3.820 ms over five runs; maximum queue remains 64 KiB |
| Cached custom-dial geometry | 198 to 2 trigonometric calls per warm dial | Bit-identical 2,260,900-byte quad streams across 82 scenarios; guest state preserved |
| Deferred-work claim ordering | Canceled DPCs/timers cannot escape a raised-IRQL owner's cancellation | Both tests fail before and pass after the fix; uncanceled callback arguments and stack recovery preserved |
| Interrupt synchronization | Callback excludes modeled ISRs and restores IRQL | Both regressions fail before and pass after; callback context, Boolean result and guest stack preserved |
| Benchmark runner | Isolated saves/caches, pinned settings, validated gameplay and complete CSV | Launch-failure environment restoration, safe copy boundaries and summary interval checks |

Validation passed 32 renderer tests, 16 DSP tests, 22 kernel-dispatch tests,
four benchmark tests, and the custom-dial/readout regressions. The production
RelWithDebInfo build succeeds. The packaged runtime patch applies to the pinned
toolkit and reproduces the working source after Git newline normalization.

The delivered build completed a 30-second Balanced stationary gameplay window
at the same saved spawn, with isolated empty shader caches in both runs:

| Build | FPS | Frame p99 | Maximum interval | Process CPU | Hitches over 2x median |
|---|---|---|---|---|---|
| Preserved baseline | 59.97 | 17.41 ms | 20.65 ms | 13.66% | 0 |
| Delivered build | 60.00 | 17.39 ms | 21.59 ms | 13.41% | 0 |

These are single capped windows with changing traffic, not proof of a general
FPS or CPU improvement. Three additional baseline startup checks and three
checks with the PCM/HUD/DPC changes, without the graphics experiment, completed
successfully. The delivered build also includes the interrupt synchronization
fix. This limited validation cannot establish that every startup failure is fixed.

A fixed graphics-state retention experiment passed pixel/state regressions and
reduced unchanged-draw calls from 12.59 to 3.32 ns in a microbenchmark, only about
0.0074 ms per 800 draws. Builds containing it repeatedly failed startup in deferred
DirectSound voice work, despite one completed gameplay run. No cache defect was
identified, and its connection to the failure remains uncertain. The experiment
is excluded from the delivered source and build while that issue is investigated.
Its completed gameplay run averaged 59.71 FPS, with a 160.82 ms hitch; the initial
matched baseline averaged 59.97 FPS without that hitch. This is not evidence of
a whole-game performance increase.

The synchronization races above are independently proven; neither establishes
the cause of the DirectSound voice-lifecycle failure. Startup reliability and
gameplay hitches remain priorities. Further performance work should measure draw
setup, uploads and submission separately, then examine surface synchronization,
texture hashing and the GPU vertex-program interpreter in busy driving scenes.
Texture eviction rescans and quadratic HUD grouping remain lower-priority
candidates until profiles show a cost. The follow-up below addresses temporary
mip buffers and the surface synchronization upload-failure path.

Local measurements, preserved before sources/executable, geometry streams and
regression logs are retained under `conformance_tmp/performance-audit-20261011`;
full-game run evidence is under `conformance_tmp/bench`. These generated artifacts
are excluded from source control.

### Performance follow-up (2026-10-11)

The revised code-review assessment is **7.5/10 for implementation, 7.5/10 for
code efficiency and 6/10 for maintainability**. These provisional judgments
credit the verified local changes and failure handling; they are not a measured
whole-game speedup.

This pass preserves the earlier changes and improves three specific paths:

| Weak point | Change | Verified result |
|---|---|---|
| Repeated audio volume exponentiation | Reuse a 4,096-entry attenuation table per APU; rebuild if the audio thread's rounding mode changes | 8,388,608 conversions: median 53.435 to 5.627 ms over five trials (9.5x for this operation); exact float and PCM comparisons for all 65,536 input encodings under all four rounding modes |
| Temporary generated-mip buffers | Reduce each mip in place in the existing decode buffer | Two temporary allocations and a copy removed per applicable upload; 1,400 to zero temporary allocations across 700 updates; isolated 128x128 mip generation 0.0603 to 0.0296 ms |
| Surface shadow committed before upload success | Stage guest bytes and commit them only after successful submission; retry failed resources and constants | 38 surface regressions cover exact pixels, injected failures, same-epoch retry, writes during submission, multiple surface sizes and release, and 1x/4x MSAA |

The audio table adds 16 KiB per APU. Surface synchronization retains one reusable
raw snapshot for changed surfaces, with extra copying on that path; unchanged
surfaces allocate, copy and upload nothing. This is a correctness improvement,
not a claimed synchronization speedup. Full texture-upload timings overlapped
between builds, so the mip microbenchmark does not establish a general upload
or FPS gain. Ten surface failure regressions fail against the preserved original
renderer and pass with the fix.

The benchmark runner now accepts `-Scenario Driving`, which holds the throttle
for the measurement window and verifies that the car moved. It retains the input
script, scenario, executable hash, copied-save identity and start/end positions.
The default remains `Stationary`. Driving uses repeatable inputs, but traffic
and collisions can change the route; compare its results separately from the
stationary window.

Validation passes 72 renderer tests, 17 DSP tests and four benchmark tests. The
RelWithDebInfo game build succeeds, and the refreshed runtime patch reproduces
the working runtime from its pinned toolkit revision. Local source snapshots,
microbenchmarks and test evidence are under
`conformance_tmp/performance-followup-20261011`; gameplay runs use the
`followup-*` directories under `conformance_tmp/bench`.

Matched 30-second Balanced stationary windows used the same saved spawn and
isolated empty shader caches:

| Build | FPS | Frame p99 | Maximum interval | Process CPU | Hitches over 2x median |
|---|---|---|---|---|---|
| Preserved follow-up baseline | 60.00 | 17.53 ms | 17.94 ms | 13.22% | 0 |
| Optimized build | 60.00 | 17.41 ms | 20.70 ms | 13.32% | 0 |

Separate 30-second driving windows used the same save, spawn, profile and
throttle input, again with isolated empty shader caches:

| Build | FPS | Frame p99 | Maximum interval | Process CPU | Hitches over 2x median |
|---|---|---|---|---|---|
| Preserved follow-up baseline | 60.00 | 17.29 ms | 20.28 ms | 12.74% | 0 |
| Optimized build | 59.99 | 17.51 ms | 23.94 ms | 12.77% | 0 |

These single capped windows do not establish an overall FPS, CPU or frame-pacing
improvement. The remaining priorities are the intermittent deferred-voice
startup crash, reproducible long driving hitches, and profiling of draw setup,
surface synchronization, texture hashing and vertex interpretation in busier
scenes. Large renderer and compatibility modules still limit maintainability.
Texture eviction restructuring is deferred until measurements show that the
768 MiB texture budget is exceeded; avoiding scans would otherwise add
bookkeeping to ordinary cache hits without demonstrated benefit.

### Stutter and crash investigation (2026-10-11)

This pass prioritizes deferred callbacks, timer scheduling and thread memory.
These are correctness faults that can create extra work or corrupt state; they
are more urgent than small renderer optimizations.

| Weak point | Repair | Evidence |
|---|---|---|
| Pending DPC completions could outlive the protected object's cleanup | Drain queued completions when a guest lowers IRQL below DISPATCH, while retaining processor exclusion | Lifetime, ordering, nested-callback and boundary regressions fail before and pass after |
| Positive absolute timer deadlines fired immediately | Convert against guest system time; round relative deadlines up safely | A synthetic audio rearm scenario falls from 200 callbacks to one for the same action over two seconds |
| Timer signaling happened after callbacks | Publish the signal before the callback; clear it before publishing a rearmed timer | Rearm and retired-storage regressions pass |
| Canceled DPC entries kept consuming queue slots | Compact the pending FIFO when removing work | 1,000 insert/cancel cycles preserve capacity and callback order |
| The 0x40-byte thread header overlapped guest TLS | Reserve the full 0x280-byte KPCR and initialize each thread's IRQL/DPC state independently | Layout and inherited-state regressions fail before and pass after |

Synchronous callback execution preserves general registers, x87/MMX/XMM state,
direction flags and the host floating-point environment. It leases an independent
guest stack for each batch, with an owned allocation if the worker pool is full.
An initial implementation reused the interrupted stack and caused two startup
timeouts in three trials. A trace identified a USB request callback overwritten
by the return address `0035FBD3`; the regression reproduces that overwrite, and
the isolated-stack version passes three out of three startup trials. Concurrent
pool-exhaustion coverage also rejects sharing a fallback stack between batches.
The normal path performs no guest heap allocation, and an empty queue skips the
stack lease and state snapshot.

The historical DirectSound failure is consistent with completion work observing
a voice after its destruction changed its vtable. The repaired ordering prevents
that tested lifecycle pattern, but the exact intermittent crash was not reproduced
in this pass. Existing skipped USB/null indirect-call warnings occur in both
baseline and repaired runs; their original cause remains unresolved. This is
still a multithreaded approximation of the guest processor, not a complete
single-CPU scheduler.

The final kernel suite passes **43/43** tests; the memory suite passes **5/5**.
The RelWithDebInfo game builds successfully. Evidence, preserved executable/PDB
pairs and unsuccessful diagnostic variants are under
`conformance_tmp/stability-20261011`, `conformance_tmp/dpc-lower-20261011`,
`conformance_tmp/kernel-lifecycle-20261011` and `conformance_tmp/bench`.

Both 90-second Balanced driving runs completed startup and loading from the
same copied save and spawn, using isolated empty shader caches and the same
throttle input:

| Build | FPS | Frame p99 | Maximum interval | Process CPU | Hitches over 2x median |
|---|---|---|---|---|---|
| Preserved stability baseline | 59.80 | 17.76 ms | 68.26 ms | 12.10% | 4 |
| Repaired build | 59.95 | 17.69 ms | 30.79 ms | 15.16% | 0 |

The final run had fewer large spikes, but this single comparison does not
establish causation. Traffic/collisions produced different routes: the baseline
ended around 212 draws per frame and the repaired run around 1,435. The higher
CPU figure therefore cannot isolate callback overhead or establish a CPU
efficiency improvement. The baseline's longest gap included 41 ms between
readback polls, without a correspondingly slow individual readback call.
The repaired run's longest frame includes 16.48 ms inside readback processing;
the existing probe does not separate query, map, pixel copying and unmap costs.
A 56.17 ms menu-to-race transition gap also remains outside the driving window.
These residual stalls need more precise attribution before changing GPU
completion behavior.

A second final-build run, with extra hitch tracing disabled, completed startup,
loading and 120 seconds of driving without an observed crash: **59.96 FPS**,
**17.53 ms p99**, **26.76 ms maximum**, and **zero intervals over twice the
median**, at 14.29% process CPU. Both final-build runs verified movement of the
live player car. These are bounded checks of one saved scene, not exhaustive
coverage of every vehicle, map, mode or intermittent failure.

`tools/bench/run.ps1 -HitchTrace` enables optional renderer, readback, submission,
ACK-worker and DXGI Present timing. Normal runs leave these extra timing probes
disabled. Background shader compilation and a pending readback's elapsed time
must not be mistaken for time actively spent blocking the render thread.

### File and graph-call repairs

The original graph-edge lookup ends through shared tail `0x00144ED9` with
`POP EDI; POP ESI; RET 4`. Its unresolved fallback omitted both pops, which
corrupted the outer route helper's saved registers even though `LEAVE` restored
the final stack pointer. `mm3_runtime_entry_repairs.json` now recovers this exact
tail through the pinned translator. The graph regression compares the real
lifted lookup and its caller with the original XBE instructions.

Non-code indirect-call diagnostics now decode the actual call operand and
record its object/register state. A null target previously matched the first
zero in an unrelated startup table, falsely naming `0x00392834` as its slot.
Diagnostic reads tolerate inaccessible memory, and normal logging remains
limited to 50 reports.

File diagnostics distinguish `NOT_FOUND` and `EOF` from other errors. Host
open errors belong to the calling thread and successful opens clear old errors.
The guest still receives the original NTSTATUS and byte counts. The car cache
and platform-directory misses in the supplied log precede the Shared fallback;
missing `rats.dps` and `ScoreImage.xbx` were also absent from the retail disc.
These probes do not require replacement game assets.

After entering `scripts/enter-env.ps1`, run
`python tests/mm3_graph_edge_regression.py` and
`python tests/mm3_icall_diagnostics_regression.py`. The toolkit's
`kernel-file-sharing` regression checks concurrent error provenance, malformed
open requests, genuine absence and EOF.

### Race map guidance

The blue route in Improved (amber in Stock) follows the native Paris and Washington street splines and
their connected junctions. The brighter leg leads from the car's current road
position to the next checkpoint and recalculates after moving four metres,
changing checkpoints or turning thirty degrees, including after a missed turn.
The route tracks the car's heading independently of the expanded map's orientation.
It prefers forward travel through junctions; checkpoints behind on the same native
street can require a reversal, and dead ends permit recovery when no forward route
exists. Future legs carry their incoming direction through each checkpoint.
Height helps distinguish bridges and roads below them. Both native race scripts
remove passed gates and finish at the final checkpoint; a single remaining gate
still receives guidance, without an invented return to the first gate.

Undercover Work also publishes objectives through the native HUD's two other
marker collections. Guidance copies the live position of every visible stop
after its native getter runs, including taxi pickup and drop-off zones, and
clears hidden or unavailable targets. Hidden stops never join a route, so taxi
jobs, which enable one zone at a time, keep a single leg to the selected stop.
Paper-route style jobs enable every zone together and bind the arrow to the
lowest unvisited one while hiding visited zones. When the selected stop is the
first of the stops visible in its collection, the collection is in mission order
and the course runs through all of them; when it is the last, the collection
is exactly reversed and the course runs from the end back to the front. A
selected stop in the middle of the list gives no sign of the ordering, so it
keeps the single leg rather than an invented course. Only stops of the
selected stop's own collection and native class join the course, and a stop
listed twice counts once. Both map sizes share this behavior. `[RACE_ROUTE]`
logs objective changes with the number of stops and the order used
(`forward`, `reverse` or `single`).

Mission zones (Undercover pickups such as Paris "Go for the gold") count when any
of the car's seven reference points comes within a zone's radius, and only while
the vehicle is placed (player `+0x14A`). `[MM3_ZONE]` lines record how many zones
the player has enabled (a pickup that counts lowers it), each time the car is
inside one, whether the zone check was on, and a zone still enabled 2 s after the
car entered it (`src/mm3_zone_diagnostics.c`, read-only, at most 200 lines a run).

Road geometry is copied after native city loading and cleared on unload.
Unavailable or disconnected paths are omitted. The line uses the same map
projection, rotation, zoom and viewport clipping as the checkpoint markers.
Drawing retains bends within a quarter pixel while combining straight samples,
so expanded maps avoid a native draw submission for every six metres of road.
Improved reuses that graph for gray roads, caching connected street chains and
culling distant chains before drawing. The renderer suppresses only the
title-owned city map base and applies one perspective transform to roads,
guidance and map icons. Speed zoom is smoothed in simulation time. Camera
metadata travels with each queued native city vertex, so later Ctrl updates
cannot change the projection of an older map frame. Packed mask UVs retain
the full map window for the roads, guidance and checkpoints.
After entering `scripts/enter-env.ps1`, run
`python tests/mm3_race_guidance_regression.py` for routing, city-asset, native
spline, projection and submission checks.

### Tree contact response

Tree contacts use the original solid-contact and penetration correction path
for the initial impact. At or above 18 km/h, the struck piece's authored geometry
and transform create a native movable prop with a rigid collision body. The
standing instance is removed only after that body is ready. The detached tree
uses the same physics controller and lifecycle as other moving street props,
so cars can push it and collide with it while it falls and after it lands.
Its initial linear and angular velocity follows the impact; later motion comes
from native gravity and contact impulses. Breaking also removes a little
forward car speed once (up to 8%, capped at 1.5 m/s), preserving the native
lateral and vertical response. Slower contacts remain solid. Invalid or stale
instances and failed body creation keep the standing collision intact.
The retail upward-hop response is bypassed for trees. Native metadata identifies
the selected tree contact; other roadside props retain their original response.
Leaf effects retain their native path. The existing tree sound bank handles
both cities' impact definitions; a positional fallback restores sounds skipped
by the shared collision cooldown, and successful native playback prevents a
duplicate. Repeated contact substeps have a 400 ms per-instance sound cooldown.
Detached trees use their original full mesh and physics transform: the native
upright sprite shortcut is bypassed for these draws. Static trees and unrelated
street props retain their normal detail levels.

The build applies a checked seam at the selected-contact decision in `0x001D137B`;
regeneration that changes or duplicates that boundary fails configuration.
After entering `scripts/enter-env.ps1`, run
`python tests/mm3_tree_contact_regression.py` for native/original-XBE contact
and object-removal comparisons, and
`python tests/mm3_tree_diagnostics_regression.py` for guarded trace contracts.
`python tests/mm3_tree_body_regression.py` executes the native prop constructor,
string handling, authored collider handoff, pose/velocity setters, registration
and failure cleanup. `python tests/mm3_tree_native_render_regression.py` exercises
the native renderer and both mesh queues with tilted transforms, including a
billboard negative control and unchanged nearby props.
`python tests/mm3_tree_audio_regression.py` and
`python tests/mm3_tree_audio_contact_regression.py` check native playback tracking,
both cities' tree metadata, positional fallback, sound cooldowns and guest-state
preservation. These fixtures isolate backend leaves; audible gameplay playback
is checked separately.
`MM3_TREE_TRACE=1` adds bounded object-render, collision-event and tree-contact
reports. Tree-contact reports have their own budget so frequent rendering cannot
hide a physical impact.
`MM3_TREE_TRACE=contacts` skips object-render tracing while keeping physical
contact and collision-event reports for lighter driving captures.

### Building pop-in capture

Every `scripts/play.ps1` launch now writes a unique `logs/play-*.log` and a
matching `.json`. Both output streams are captured concurrently with UTC line
timestamps. Pipe callbacks enqueue records; a dedicated writer batches output
and flushes every 100 ms, keeping the log readable during play. The bounded
queue applies backpressure at capacity and never drops records; exit waits for
the final batch. `-NoConsoleLog` saves every record without echoing it to the
console. The JSON records
the executable hash, launch options, runtime environment, profile defaults,
installed car configuration and exit status. Existing environment overrides
still take priority.

`Play with full diagnostics.cmd` starts an interactive keyboard session with
frame CSV, hitch/parser capture, file probes, texture/building traces and lock
diagnostics. It uses `-NoConsoleLog` and saves a separate
`logs/full-diagnostics-*` folder. After rendering has begun, its observer captures
a dump, bounded guest RAM, registers and matching symbols if frame progress
stops for 15 seconds. This can also trigger during a long loading transition;
the capture is evidence, not proof of a deadlock. It does not close the game.
Full tracing still adds work; use normal `scripts/play.ps1` for ordinary play
and lighter frame/hitch tracing for performance comparisons.

`python tools/diagnostics/analyze_hang.py <capture-directory>` inspects a saved
AMD64 dump with its matching local symbols and writes `native-threads.json`.
It resolves guest registers and x87 state from captured thread-local storage;
stack scans are labeled as candidate return addresses. It never attaches to or
changes a running process.

For the next manual driving check, use **Play with performance diagnostics.cmd**.
It selects `play-diagnostics.ps1 -Light`, retains frame/hitch measurements,
producer-gap timings and the passive hang observer, and removes high-volume tracing. Results go to
`logs/diagnostics-*`. Change one distance control at a time, restart, and compare
the same approach to objects and buildings. Use the full-diagnostics shortcut
when detailed command, texture or building evidence is needed.

After an interactive capture, correlate slow frames with its Play log:

```powershell
tools\venv\Scripts\python.exe tools\diagnostics\analyze_stutter.py logs\full-diagnostics-<run>\frames.csv logs\play-<run>.log --top 5
```

The report separates guest flips from host Present intervals and lists overlapping
hitch phases with log line references. Use `--start-ms` and `--end-ms` with QPC
timestamps to select a known driving segment; the complete capture also includes
menus and loading. Overlapping phases are evidence of timing, not proof of cause.
Use `--json` for a machine-readable report.

For repeated traffic, steering, collision and police stress tests, use the
[native stress harness](tools/bench/STRESS.md). It validates native scene values,
resets an explicit car pose for each window, and records actual actor IDs and
body positions when testing nearby active police. Shader preparation, captures,
spawning and resets occur outside the measured windows.

The D3D11 renderer retains unchanged topology, rasterizer, scissor, blend and
depth/stencil bindings across draws, including auxiliary passes. Its one-second
profile reports issued and avoided pipeline setters. Presentation reuses the
swap-chain buffer/view until a resize or window replacement; allocation failures
retry on a later frame. The DSP worker notifies queue-drain waiters only when
the queue becomes empty. These changes preserve rendering and audio output.
Opt-in hitch traces distinguish presentation resource acquisition, compositing,
capture probing, pacing, CSV writing and housekeeping from the Present call.

The later `play-20261015-182224-716-2bc3afaa.log` capture contains seven
post-load frames above 40 ms, with a maximum of 121.98 ms. The corresponding
game-thread submission gaps last 46–120 ms; the following renderer submissions
take less than 0.6 ms. Five gaps contain no main-thread file reads, and the
other two spend about 0.05 ms reading. These records locate the delay before
submission but do not identify every remaining cause. Full building tracing
performed 283,058 deep samples and roughly two million sampled allocation
observations. Building-cache lookups now examine at most 32 entries, and a
renewable deep-sample budget limits this diagnostic work. Gaps also occur with
little building activity, so these changes are not evidence that every hitch
is eliminated. The log review is saved in
`logs/stutter-log-review-20261015-182224.json`. These are log/source findings;
the performance effect of these changes has not been measured in gameplay.

The 2026-10-15 diagnostic drive confirmed gameplay spikes up to 97.77 ms.
All 18 texture records above 8 ms immediately followed a summary flush: the
old duration calculation included that output. Upload duration now ends before
any diagnostic output; a slow-sink regression reports 1.5 ms instead of the
old 301.5 ms for the same synthetic upload. This corrects attribution, while
broader draw timings still include tracing overhead. The earlier permanent
pushbuffer/CALL hang did not recur in this drive and remains unproven as fixed.

The later intended light-mode manual capture, `logs/play-20261015-152930-318-6e4d70f2.log`,
recorded 12,615 gameplay frames over 218.8 seconds: 57.66 FPS, p99 24.66 ms,
maximum 80.23 ms, with five frames above 50 ms. Those five gaps occurred between
submissions; this does not identify their remaining cause. This capture predates
the separate-distance, haze/foliage and explicit-zero wrap-logging changes.
PowerShell 7 left disabled diagnostic variables present but empty, which the
old presence-only wrap check treated as enabled, producing 20,525 unwanted wrap
records. Light mode now removes those variables, and the native wrap check
rejects empty and `0` values. That capture is therefore not a fully quiet
benchmark or a before/after result for these changes. The earlier permanent
hang remains open pending a reproduction with command/RAM capture.

Loose asset searches log `[FILE_PROBE]` with one example per logical asset
(up to 256 assets) and a count every 1024 misses. A missing cache, platform or
DLC candidate can still resolve from another directory or a ZIP archive;
it does not establish a missing game asset. `RECOMP_FILE_PROBE_TRACE=1`
records every candidate when the full search history is needed. Required
archive failures, failed writes, sharing conflicts and access errors remain
`[FILE_ERROR]` records, with the host path, exact status, thread and time.
`[FILE_CALLER]` adds the issuing guest path, return address and stack pointer.
Crash reports safely capture guest frames, stack words and pause/race context,
including when the memory being inspected is inaccessible.

To check the available fallback locations for a captured or pasted log:

```powershell
tools\venv\Scripts\python.exe tools\diagnostics\summarize_log.py logs\play-<run>.log
```

The audit reads existing files and archive indexes. It reports inaccessible
or locked archives as not verified, and does not count installer backups as
runtime fallbacks. `--json` includes all paths and `--limit` controls examples.
Launch metadata also records explicit error-line counts, the most recent
error and the exit code in hexadecimal. The default launcher picks the newest
executable from the normal build locations and `build/current/RelWithDebInfo`,
so an update can be built separately while a game session remains open.

Normal launches use minimal logging: focused building, texture-stream and
asynchronous-wait tracing is off by default. Use `-TraceBuildings` to opt in
when investigating pop-in; `-NoTraceBuildings` remains available to explicitly
disable that switch. Existing environment overrides still take priority.
Normal launches prevent concurrent use of the same writable saves and cache.
System Link launches can use distinct `-Instance` names, each with separate
saves and preferences. Read-only game archives are shared between instances.

For the repeatable upper-building gap in Paris, Blitz **Sacré Leap**, approaching
**Boulevard Malesherbes**, close the current game when convenient and launch:

```powershell
tools\bin\powershell\pwsh.exe -NoProfile -ExecutionPolicy Bypass -File scripts\play.ps1 -TraceBuildings -Exe out\building-diagnostics\RelWithDebInfo\mm3_recomp.exe
```

`Play with building logs.cmd` prefers this separate diagnostic build when present
and otherwise uses the normal setup build. It uses local portable PowerShell when
installed, with Windows PowerShell as a fallback for a fresh checkout.
Add `-Keyboard` when using the keyboard. Reproduce the approach, drive back and
approach again, then quit normally and keep both files from that run. This build
adds evidence; the cause of this specific gap has not yet been confirmed.

`-TraceBuildings` sets three switches only where they are unset, and prints
their actual values at launch:

- `MM3_BUILDING_TRACE=1`: actual near/mid/far render paths, early visibility and
  auxiliary rejection, camera and facade coordinates, closest distance, floor
  cap, per-cell visibility rejection, and geometry queue/counter changes.
  Both 28-byte vertex streams report their native head, tail and capacity,
  before/after read validity, and middle-detail/upper-floor allocation attempts,
  successes, failures and requested quad totals. Checked guest reads are sampled at
  most ten times per second per facade, with a default limit of 256 deep
  samples per second per render thread. `MM3_BUILDING_SAMPLE_BUDGET=0` restores
  unlimited deep sampling; a positive integer sets the per-second limit.
  Summaries report samples skipped because of this budget, so unobserved
  allocations must not be interpreted as successful or absent. Output retains
  64 change events per second per render thread and summaries each second.
  Allocation failures observed in sampled facades have a separate
  eight-event-per-second budget and suppressed-failure counts. Counter deltas do not prove that
  an asset is loaded or absent.
- `RECOMP_TEXTURE_STREAM_TRACE=1`: real uploads, changed texture content, upload
  duration, mip counts, cache occupancy, eviction totals and creation failures.
  Cache hits stay quiet; an 80-event-per-second budget bounds output.
- `RECOMP_ASYNC_WAIT_TRACE=1`: wait status, handle resolution, caller, stack and
  relevant USB request snapshots. Each wait kind has separate bounded budgets
  for ordinary results and failures, so early polling cannot hide invalid
  handles. It leaves `RECOMP_TITLE_KEVENTS` unchanged; an explicit trace value
  of `0` disables it even when building tracing is enabled.

Diagnostic summaries flush buffered runtime output each second while active;
wait failures and non-code indirect-call reports flush immediately. The default
launcher keeps normal buffering. Focused tracing adds work and is intended for
these reproduction runs, rather than performance comparisons.

The building and indirect-call contracts run with
`python tests/mm3_building_diagnostics_regression.py` and
`python tests/mm3_icall_diagnostics_regression.py` after entering the local build
environment. Launcher coverage is in `tests/test_play_profiles.py`. The toolkit's
`kernel-async-wait-trace-*` cases verify real HLE wait outcomes and unchanged
guest state, memory and host errors with tracing off/on. Its `nv2a_textures`
suite compares actual D3D11 texture pixels and upload retry behavior with
tracing off/on.

The 2026-10-12 12:00 UTC capture contains a confirmed USB request lifetime
failure: XPP's stack event reaches `KeWaitForSingleObject` as an invalid native
handle, the wait returns immediately, and a later USB completion reads reused
request memory. MM3 registers four verified XPP setter/wait return addresses
for inline event handling. This leaves unrelated title-built GPU events on
their existing default path. The focused native USB event fixture covers both
completion orders, timeout/cancel follow-up, reused event storage and invalid
headers. This startup issue has not been linked to the building gap.

That capture's original `zero_queue_delta` values omit the two 28-byte streams
used by middle detail and the near renderer's upper-floor fallback. They cannot
establish missing geometry. The revised trace measures those streams directly;
invalid reads produce an unknown result. Raw-XBE comparisons of middle-detail
and near/fallback geometry, including capacity exhaustion, match the generated
code.

The 12:26 UTC capture confirms buffer exhaustion behind the upper-building gap.
Facade `04AE20F0` passes all 30 cell visibility tests and renders its bottom ten
cells, while all 20 upper cells fail allocation at the opaque stream's 12,288
vertex limit. Later, the same facade remains in the near path and draws those
20 upper cells when space is available. The capture contains 4,263 sampled
allocation failures, and all 40 priority failure events concern that full
opaque stream. The constructor now increases actual buffer storage and its
matching limits before allocation at extended draw distances. A focused native
regression checks the real guest creation path, byte counts, allocation failure
rollback, unchanged stock/custom sizes and successful allocation of the logged
upper-floor workload. The repaired USB waits also complete successfully in this
capture with intact request callbacks.

The fourth pool, the 32-byte facade detail stream (+0x48, taken by
`sub_00162EBA`), had kept its Xbox 1,536 vertices while the doubled facade
zones cover four times the area. Requests past it are refused, so the
buildings whose detail came last lost it, and which ones changed with the
camera. Every stream is drawn as a quad list from its own VB, so the detail
stream now grows with the other three. Every 30 s while buildings are drawn,
`[MM3_DISTANCE] facade streams last 30 s: ...` gives each stream's highest use
in a frame, the detail and far streams' demand (use plus refused vertices) and
their refused requests (`src/mm3_facade_streams.c`). The one-frame flicker of
distant buildings seen at midday (F9 captures, 2026-10-21) was the native fog
falling back to the retail fog for single frames; see below.

### Diagnostics

A launch that bypasses `scripts/play.ps1` (a Steam shortcut, or opening the exe) writes
its log to `logs/direct-<UTC time>.log` with a per-frame CSV and once-a-second renderer
timing; the newest five are kept and `MM3_DIRECT_LOG=0` keeps the console instead.
To see where an already running game spends CPU time, run
**Profile the running game (CPU).cmd** while driving: it samples for a minute and
writes `logs/cpu-profile-<time>`. Read that profile against the same exe build.

The settings below are off unless set; they are for debugging the runtime, not for play.
See the source named for each.

- **Renderer** (`nv2a_d3d11.c`, `nv2a_pb_exec.c`): `RECOMP_D3D_TRACE`, `RECOMP_D3D_DEBUG`,
  `RECOMP_D3D_NO_WRITEBACK`, `RECOMP_D3D_SHARED_UPLOAD`, `RECOMP_D3D_DEPTH_LAST_BOUND`, `RECOMP_D3D_SKIP_CMASK`, `RECOMP_D3D_SKIP_SFACTOR`,
  `RECOMP_PB_SCAN`, `RECOMP_PB_EXEC_VERBOSE`, `RECOMP_PB_REPORT_MS`, `RECOMP_PB_UNHANDLED_ALL`,
  `RECOMP_PB_WRAP_TRACE`, `RECOMP_NV2A_TRACE`, `RECOMP_FRAME_TRACE`, `RECOMP_F9_FRAME_TRACE` (0 stops F9 tracing the next frame), `RECOMP_FRAME_TRACE_METHODS`,
  `RECOMP_FRAME_TRACE_CONSTANTS`, `RECOMP_TEX_DUMP`, `RECOMP_TEX_DUMP_EVERY`, `RECOMP_TEX_STATE`,
  `RECOMP_TEX_GENERIC`, `RECOMP_DXT_VALIDATE`, `RECOMP_FB_DUMP`, `RECOMP_FB_DUMP_FLIPS`, `RECOMP_FB_VA`,
  `RECOMP_FIND_NAN`, `RECOMP_FIND_QUAD`, `RECOMP_VSH_TRACE`, `RECOMP_VSH_DUMP`, `RECOMP_NO_VSH`,
  `RECOMP_NO_COMBINERS`, `RECOMP_RC_TRACE`, `RECOMP_RC_GENERIC`, `RECOMP_BLEND_GENERIC`,
  `RECOMP_SOFT_RASTER`, `RECOMP_RASTER_TEST`, `RECOMP_RASTER_THREADS`, `RECOMP_PEEK`,
  `RECOMP_PEEK_CHAIN`, `RECOMP_POKE`, `RECOMP_VBLANK`, `RECOMP_VIDEO_FLAGS`
- **Video/movies** (`fb_present.c`, `video_pump.c`): `RECOMP_PVIDEO_TRACE`, `RECOMP_PVIDEO_DUMP`,
  `RECOMP_PVIDEO_FRAME_AUDIT`, `RECOMP_FMV_DUMP`, `RECOMP_FMV_HOST`, `RECOMP_KEY_TRACE`
- **Audio** (`apu_*.c`): `RECOMP_APU_TRACE`, `RECOMP_APU_MIXDOWN_ALL`, `RECOMP_DSP_ACK`, `RECOMP_AC97_READY`
- **USB/input** (`ohci.c`, `usb_gamepad.c`): `RECOMP_USB_HC`, `RECOMP_USB_NDP`, `RECOMP_USB_PADS`,
  `RECOMP_USB_PORT`, `RECOMP_USB_STATS`, `RECOMP_USB_TRACE`, `RECOMP_INPUT_DIAG`
- **Kernel/memory/threads** (`kernel_*.c`, `xbox_memory_layout.c`): `XBOX_LOG_LEVEL`,
  `RECOMP_KERNEL_WATCH`, `RECOMP_KERNEL_WATCH_ALL`, `RECOMP_KERNEL_LOG_BUDGET`, `RECOMP_IRQL_TRACE`,
  `RECOMP_CS_MODE`, `RECOMP_CS_WATCH`, `RECOMP_CS_TRACE_CRT`, `RECOMP_WORKERS`, `RECOMP_ASYNC_IO`,
  `RECOMP_CMDLINE`, `RECOMP_CONTIG_TRACE`, `RECOMP_HEAP_WATCH`, `RECOMP_HEAP_LARGE_BREAK`,
  `RECOMP_WATCH`, `RECOMP_WATCH_RAW`, `RECOMP_TRAP_NULL`, `RECOMP_FORCE_RETURN`,
  `RECOMP_THREAD_TLS_TRACE`, `RECOMP_TRACE_ARGS`, `RECOMP_TRACE_BUDGET`,
  `RECOMP_TRACE_DEREF`, `RECOMP_TRACE_PROFILE`
- **Game layer** (`src/`): `MM3_THREAD_MODE=inline`, `MM3_LOG_UNBUFFERED`, `MM3_TRACE_BOOT_STATE`,
  `MM3_ASSET_TRACE`, `MM3_STREAM_TRACE`, `MM3_POST_MOVIE_WATCHDOG`, `MM3_FRONTEND_ICALL_TRACE`,
  `MM3_FRONTEND_WRITE_WATCH`, `MM3_HEAP_FRONTIER`, `MM3_HEAP_FREE_TRACE`, `MM3_HEAP_RETURN_TRACE`,
  `RECOMP_HEAP_LINK_BREAK`, `RECOMP_HEAP_RETURN_BREAK`, `RECOMP_BINK_ALLOC_BREAK`,
  `RECOMP_STREAM_COPY_ORIGINAL`, `RECOMP_UNIMPL_TRAP`, `RECOMP_TRACE_EFD85`

### Build options

CMake options default to a clean build. `MM3_FRONTEND_WATCH`, `MM3_MOVIE_INPUT_TRACE`,
`MM3_TRACY` and `MM3_RECOMP_ABI_CHECK` add diagnostics that cost performance (the first
roughly halves menu frame rate); leave them off for play.

`MM3_PGO` (`GEN` or `USE`, MSVC) builds the game with profile-guided
optimisation in a folder of its own (`build-pgo`). Every game and toolkit source is
compiled with `/GL`, an instrumented build records which code a real play session
runs, and the final link lays out and inlines the code for those paths. Results are
unchanged; only speed differs. `scripts\pgo.ps1 train` builds the instrumented game
and installs it where Steam and the `.cmd` start the game, keeping the normal one as
`mm3_recomp.normal.exe`. Play it for a while, preferably day and night with traffic,
quit normally, then run `scripts\pgo.ps1 optimise`; `restore` puts the normal build
back. The instrumented build runs slower (its audio could not keep up, which
delayed race intros), so use it only for training. On 2026-10-21 the optimised
build held 59.5-60 fps in the densest Washington scenes (250-300K+ vertices a
frame) where the normal build had dropped to 47-55. After code changes, `optimise`
reuses the recorded profile; functions that changed are compiled without it.

### PC runtime upgrades

The requested collision repair, native launcher with keyboard/controller
bindings and individual Mods, loading animation, eight-region clipping,
camera-aware depth fog, native DSP worker and System Link integration are
implemented. These changes retain the pinned toolkit and are distributed in
`patches/xboxrecomp-mm3.patch` rather than changing its Git revision.
Controls includes saved keyboard/mouse and controller button/trigger bindings,
plus a **Controllers in game** choice from one to four for local split screen.

Paris collision cells are validated once when decoded, with bounded linear work
even when many grid entries share a list. Invalid indexes are repaired before
native road queries use them. Valid cells and cache hits keep their normal path.

The loading animation runs at a limited cadence during long gaps between game
flips and stays out of movies and guest-surface captures. Window clipping implements all eight
inclusive/exclusive regions, including split-screen and scaled views.

Native depth fog replaces the low-resolution fog overlay and horizon strip while
retaining the skyline alpha mask. Its sky blend follows each camera; fog uses
the existing depth samples without changing them. Shaders are prepared during
startup. Failed preparation or an invalid guest submission retains the original
fog/horizon path. Switch it in Mods or use `MM3_NATIVE_FOG=0` for comparisons.
When the fog packet does not fit before the push-buffer threshold, the hook
asks the title's own MakeSpace (0x344770) for room, as the title's command
writers do. It used to fall back to the retail fog for that one frame, so
distant buildings lost their haze and the horizon brightened for a frame, a
flicker in the distance. Every 30 s in a race,
`[MM3_FOG] last 30 s: N native fog passes, M after asking the title for
push-buffer space, F retail fog fallbacks` shows how often that happens; F
should stay 0 (`src/mm3_native_fog.c`).

Audio uses a bounded eight-frame DSP worker queue. The worker sleeps when idle,
uses normal Windows thread priority, and discards obsolete queued work after a
reset. A failed worker creation retains synchronous processing. Existing PCM
buffering, HRTF, resampling and fractional 48 kHz scheduling remain in use.

The audio path was made cheaper without changing a single output sample
(2026-10-21; every change is checked byte for byte against the old code):
- The voice processor, which runs with the sound processor on or off, takes
  about half its former time on an MM3-like load: the HRTF filter computes
  four samples per SSE instruction and stops smoothing settled coefficients,
  ADPCM decoding has no data-dependent branches, voice registers and sample
  pages are translated once instead of per read, pitch and low-pass constants
  are reused while their inputs stay put, and silent bins are not mixed.
- The accurate sound processor replays MM3's race frame about 17% faster
  (the GP; the EP 24%): one 64-bit multiply instead of 12-bit partial
  products, the hot arithmetic helpers inlined, and the mix buffer copied
  directly instead of one memory call per word.
`tests/dsp/vp_frame_bench.c` replays the voice processor (`--emit` for a
byte comparison of two builds, `--bench` for timing); the GP/EP captures under
`conformance_tmp/audio-live-replay` time the sound processor with
`dsp_frame_replay <capture> <repeats>`.

Finished voices are freed by DirectSound's interrupt handler, which hears about
each idle voice through a front-end trap. On the console every idle voice the
voice processor passes raises its own trap; the port used to raise one per frame,
so a voice DirectSound kept declining (a stream meant to persist, or one whose
buffer was busy) hid every other finished voice behind it. Those were never
freed: after a crash the engine went quiet first, then every sound, and a mission
whose end waits for its last line (Washington pizza job 1) never reached its
results. Every idle voice is now reported after each frame, one trap and
interrupt each, in list order; one declined 16 times in a row is offered every
8th frame. The handler also no longer runs beside DISPATCH_LEVEL game code: it
checks a busy count that code holds while it edits the same voice lists, which
only works when nothing else runs, as on the console's one processor
(`xbox_IsrGateEnter`; it still runs during the game's `KeStallExecutionProcessor`
waits). Two `[APU]` lines, which never show in a healthy run, name voices that
will never finish: `voice N ... finished but has stayed in its list for 2 s` and
`voice N is playing but is in no voice list`. The per-minute `[APU] output` line
also counts the finished voices reported and any interrupt that ran unguarded
after waiting 4 ms.

`scripts\setup.ps1` captures the supplied game's GP/EP programs with isolated
saves and muted device output, then compiles their executed instructions to
native C. The interpreter handles unknown or changed instructions. Gameplay can
teach the local `game_files\dsp` cache additional effects paths; run the normal
incremental CMake build again to compile those too. Captures and generated DSP
code are derived game data and are not stored in Git. To refresh them manually:

```powershell
pwsh scripts\capture_mm3_dsp.ps1 -Executable build\RelWithDebInfo\mm3_recomp.exe
cmake --build build --config RelWithDebInfo --target mm3_recomp --parallel 4
```

The capture helper does not change the user's saves or preferences. It validates
complete programs before replacing existing files. Native instruction contracts
include loops, DMA, interrupts and self-modifying code; captured MM3 frames also
replay against the interpreter with exact transfer payloads and final DSP state.

System Link can be enabled in the launcher. Each instance needs its own UDP
port and writable save root. For two copies on this PC, run these commands in
separate terminals, then use Multiplayer > System Link inside the game:

```powershell
pwsh scripts\play.ps1 -Instance Host -Network -NetworkPort 3075 -NetPeers '127.0.0.1:3076'
pwsh scripts\play.ps1 -Instance Client -Network -NetworkPort 3076 -NetPeers '127.0.0.1:3075'
```

Named instances store their saves and preferences under
`%LOCALAPPDATA%\MM3Recomp\instances\<name>`; they start with a separate profile.
For separate PCs, internet connection options and the in-game host/join steps,
see [Play online (System Link)](docs/MULTIPLAYER.md). Packet queues and descriptor walks are
bounded, sockets are nonblocking, and idle workers sleep. Shutdown wakes and
joins the workers before releasing their guest memory.
Stable MAC-derived guest addresses use 24 host bits in the private `10/8`
subnet, reducing duplicate-address risk in larger lobbies compared with the
upstream 200-address pool.

The final build passed a two-instance System Link Paris Cruise on this Windows
PC: discovery, joining, Ready propagation, race start and moving vehicle state
in both directions. The host moved 100.74 metres and the client 73.65 metres;
their settled remote replicas matched at the probe's reported precision.
Evidence is in `logs/pc-upgrades-20261018-systemlink.json`. Separate physical
PCs and network latency/loss conditions were not tested. The live test used
owned process termination; lifecycle contracts separately verify bounded
worker shutdown and handle cleanup.

The captured gameplay DSP replay has 106 transfers. Native execution matches
the current interpreter's transfer payloads and complete final state; payloads
also match the pinned xemu reference. The latter has documented pre-existing
register-state differences, so it is not a full-state match. Three alternating
2,000-repeat trials measured median replay time of 270.754 microseconds native
versus 394.866 interpreted for this GP frame (31.4% less time), and 111.563
versus 151.704 microseconds for the intro EP frame (26.5% less). These are DSP
replay measurements, not whole-game FPS or power measurements.

The 18 October Windows smoke comparison used 30-second stationary Paris Cruise
windows: Clear, Noon, Summer, no cops, Medium traffic/pedestrians, a Lotus
Esprit V8 with Automatic transmission, Balanced rendering and a 60 FPS cap.
Both runs used X=698.755981, Z=1346.96997 and a requested heading of 1.5707963
radians. Captures were taken outside the measured windows.

| Observed result | Before upgrades | Final build |
|---|---:|---:|
| FPS | 60.0 | 60.0 |
| Presentation interval, 99th percentile | 17.81 ms | 17.12 ms |
| Maximum presentation interval | 19.81 ms | 18.86 ms |
| Hitches over twice the median interval | 0 / 1,801 frames | 0 / 1,804 frames |
| Process CPU, normalized across 16 logical processors | 15.04% | 13.48% |

Traffic, pedestrians and settled camera framing differed between runs; these
are observations under the same configured scene, not a causal CPU speedup or
a guarantee for every route. The earlier Career-based driving captures are
streaming/functionality smokes rather than matched performance comparisons.
The final executable's SHA-256 is
`49AF9102B9A20966D060B507F35347332F1D0C3362C9D34654F52A83E9D4D0CF`.

The focused contracts are `tests/mm3_collision_cells_regression.py`,
`tests/mm3_launcher_regression.py`, `tests/mm3_window_clip_regression.py`,
`tests/mm3_native_fog_regression.py` and
`tests/mm3_native_fog_decoder_regression.py`. Renderer GPU fixtures live under
`tools/xboxrecomp/tests/nv2a_loading`, `nv2a_window_clip` and `nv2a_native_fog`.

Controller mapping, capture and configuration contracts use synthetic input;
physical XInput controllers were not attached during validation. An existing
optional car-lighting asset audit still reports missing front-light data in
car 213's `body.cmp`; that asset issue is separate from these runtime upgrades.

## Ownership, disc images and DLC

**Already owning the original Xbox disc is a requirement of this project.** The preferred
route is to make an image from your own disc using compatible Xbox dumping hardware and
tools, where local law permits, and select that image in Setup. Keep your original disc.
Supply DLC from your own backup or another source that you have permission to use.

Owning a disc does **not** automatically authorize downloading somebody else's copy,
redistributing the game or DLC, or bypassing copy protection. An old game or a file hosted
on an archive is not automatically public domain or authorized. Backup and copy-protection
rules depend on your country and licence. See the
[U.S. Copyright Office's software backup FAQ](https://www.copyright.gov/help/faq/faq-digital.html)
and, for France, [Code de la propriété intellectuelle, Article L122-6-1](https://www.legifrance.gouv.fr/codes/section_lc/LEGITEXT000006069414/LEGISCTA000006161637/).
This project cannot grant rights to Microsoft's game, DLC or community car assets.

The following third-party links are supplied at the maintainer's request for identifying
the tested image and the optional DLC package. Their availability is not proof of a licence;
use downloads only when the rights holder permits your use:

- [Europe/Australia multilingual Xbox image — Internet Archive](https://archive.org/details/midtown-madness-3-europe-australia-en-fr-de-es-it)
  (open **Download options** on the item page).
- [Offline Xbox Live DLC installers — Digiex](https://digiex.net/threads/xbox-offline-xbox-live-downloadable-content-dlc-installers.675/),
  including the [Midtown Madness 3 DLC ZIP](https://download.digiex.net/Consoles/Xbox/DLC/MidtownMadness3DLC.zip).
  Setup reads the data packs from this ZIP or an extracted copy; do not run its Xbox
  installer on Windows. Console title-update executables are excluded because this
  native build requires the supported retail code.
- [Midtown Madness 3 DLC installers — Xbox-Scene](https://www.xbox-scene.info/files/file/167-midtown-madness-3/)
  hosts the same community installer pack (four car packs with 14 cars and two track
  packs, credited to NemVitzh and InsaneNutter). Setup was tested with the Digiex ZIP.

DLC is optional and separate from the nine community cars. Setup imports local packs
only when you select a source; it does not download or bundle the game or official DLC.
It preserves existing DLC and saves. A complete official set contains six packs: four
car packs (14 cars total) and two track packs. Run Setup again with your DLC source to
add missing packs. Installed data lives under `game_files\TDATA\4d53002a\$C`.
