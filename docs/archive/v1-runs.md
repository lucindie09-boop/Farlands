# V1's recorded runs

> Archived 21 December 2026: the run log is history, so it lives under `docs/archive/`.
> New runs still append here, at the bottom, under the next run number.

A claim that a thing works is worth what the run behind it is worth. This page is the record:
one line per run that was actually made on a machine, with the command, the commit it ran on
and what the log said. A row in `docs/archive/migration-checklist.md` may say `[run: ...]` only when
its command appears here.

- **Machine**: the Windows development machine -- AMD Ryzen 7 5700X3D, NVIDIA
  GeForce RTX 5060 Ti (the `[v1] device` line every run prints carries both) --
  one GPU run at a time (two V1 processes at once distort the frame timings they
  report). Timings are this machine's; the far-merge tuning (`--region-size`,
  `--lod0-distance`) is the knob for checking them on other CPUs.
- **Commit**: `e9192cf3` unless a run says otherwise.
- **Logs**: `/tmp/<name>.log` at the time of the run; the first and last lines are copied here
  so the record survives the temporary file.
- **What a run proves**: that the command exits 0 and that the lines quoted are what it printed.
  It does not prove that a picture looks right -- a run with a window is still needed for that,
  and a run with no line about a bar or a bar's pixels proves nothing about the bar.

The seed-grid far field (`src/lod`, the `--far` flag, `--set far_field=1`,
`lod_grid_*` and the `lod_grid` shader) was removed after these runs; every `far`
row below -- the `[v1] far:` lines, `--far`, `--far-hole` beside it, the
`lod_grid_*` settings -- is the record of what the commands printed then, not a
flag the tool still has ([lod-modes.md](../lod-modes.md)).

| # | run | needs | exit | log lines |
|---|-----|-------|------|-----------|
| 1 | `scons test` | build only | 0 | -- |
| 2 | `bin/run_tests.exe` | build only | 0 | 1087 cases, 2,251,656 assertions |
| 3 | `scons v1release` | build only | 0 | -- |
| 4 | `bin/vulkan_v1.exe --ui-demo` | no window | 0 | 16 |
| 5 | `bin/vulkan_v1.exe --launcher-demo` | no window | 0 | 17 |
| 6 | `bin/vulkan_v1.exe --mine-demo stone,cactus_pickaxe,120` | no window | 0 | 33 |
| 7 | `bin/vulkan_v1.exe --mob-demo` | no window | 0 | 210 |
| 8 | `bin/vulkan_v1_release.exe --stream --frames 60 --shot v1shot.bmp` | GPU | 0 | -- |
| 9 | `python tools/v1_cull_sweep.py` | GPU | 0 | 20 poses, 0 px |
| 10 | `python tools/v1_cull_sweep.py --self-test` | GPU | 0 | 313661 px differ |
| 11 | `python tools/save_cross_check.py` | GPU | 0 | 3 of 3 checks |
| 12 | `bin/vulkan_v1_release.exe --stream --player --player-demo --frames 240` | GPU | 0 | walked 5.74 blocks |
| 13 | `bin/vulkan_v1_release.exe --stream --fly --frames 120` | GPU | 0 | flew 24.7 blocks |
| 14 | `bin/vulkan_v1_release.exe --stream --hurt 25 --frames 60` | GPU | 0 | no bar line |
| 15 | `bin/vulkan_v1_release.exe --stream --air 120 --frames 60` | GPU | 0 | no bubble line |

## The headless runs

**1. `scons test`** -- builds the test binary and every target it needs. Last line:
`scons: done building targets.` Exit 0.

**2. `bin/run_tests.exe`** -- the whole suite. First line:
`[doctest] doctest version is "2.5.0"`; last:
`[doctest] test cases: 1087 | 1087 passed | 0 failed | 0 skipped` and
`[doctest] Status: SUCCESS!`. Exit 0.

**3. `scons v1release`** -- the release build of V1. Last line:
`scons: done building targets.` Exit 0.

**4. `bin/vulkan_v1.exe --ui-demo`** -- the script through V1's merged Settings page, no window.
First: `[v1] ui-demo: 1152x648, the merged Settings page`. The second line is the hand-worked
prediction: `[v1] ui-demo: prediction page=1/4 categories=7 rows=56 lines=36 active=0`.
Last: `[v1] ui-demo: 29 checks, 0 failed`. Exit 0.
What it checks: a rail click lighting `Lighting` and selecting row 37, `fog` filtering 56 rows
to 1, a reset arrow putting `outline_opacity` back to `1.00`, Back to the pause column and Done
closing the screen. A step that does not match prints FAIL and makes the run exit 1.

**5. `bin/vulkan_v1.exe --launcher-demo`** -- the title screen's own script over a save.
First: `[v1] launcher: title over the live world, one save, seed 12345, 2 h ago`.
Last: `[v1] launcher-demo: done, 5 rows on the title`. Exit 0.

**6. `bin/vulkan_v1.exe --mine-demo stone,cactus_pickaxe,120`** -- hold-to-break against a named
block with a named tool, 120 ticks. First:
`[v1] blocks: 177 from data/block_definitions.json`. Last:
`[v1] mine-demo: BROKE after 30 ticks (0.500 s), expected 0.500 s; drop 116 x1`. Exit 0.

**7. `bin/vulkan_v1.exe --mob-demo`** -- one goblin's loop on a scripted player. First:
`[v1] mob-demo: goblin (health 12.0, blow 2.0, speed 0.30 -> 2.86 blocks/s, reach 1.45, aggro 16.0), bare-hand swing 1.0, 240 ticks at 20 Hz`.
Last: `[v1] mob-demo: hash 0xecd99fac0ff5cbb3`. Exit 0. Two runs of it produced the same bytes.
The trace in the same log: notice at tick 1, five blows that take the player 20.0 to 10.0, twelve
swings from tick 150, death at tick 205, loot `[silver_coin x2, pebble x4]`.

## The GPU runs

**8. one frame with a shot** -- `--stream --frames 60 --shot v1shot.bmp`: a 2.9 MB BMP was
written and the run ended with `vulkan_v1: device destroyed with 91 live meshes and 91 live
drawables`. Exit 0. The line `[v1] cull: 63 of 92 chunk surfaces culled (68.5%), 29 drawn`
is the frame's own count.

**9. the full cull sweep** -- `python tools/v1_cull_sweep.py`, all twenty poses. First:
`pose  0  horizon, looking ahead       cam 0,0                    ok  0 px differ, control 0`.
Last: `v1_cull_sweep: 20 poses, 0 with a pixel difference, 0 where culling skipped nothing`.
Exit 0. This is the acceptance's "the full cull sweep": every pose's culled frame is identical
to its unculled twin, and the control pair is identical too.

**10. the sweep's own self-test** -- `python tools/v1_cull_sweep.py --self-test`: the device's
cull test is made wrong on purpose and the sweep must see it. First:
`self-test pose  0  horizon, looking ahead       cam 0,0                    313661 px differ, control 0`.
Last: `v1_cull_sweep: self-test OK -- pose 0 reports 313661 differing pixels, so the sweep
detects a broken cull test`. Exit 0.

**11. `python tools/save_cross_check.py`** -- checks a, b and c on a save fixture. First:
`save_cross_check: building save_dump with clang++.exe`. Last:
`save_cross_check: 3 of 3 checks passed`. Exit 0. (a) two dumps of one fixture are identical;
(b) V1's round trip on a copy is the same digest; (c) V1's own pond edit changes exactly the
pond's cells. Checks b and c ran V1 (`--stream --chunks 8 --frames 900`) on the copies.

**12. the player body** -- `--stream --player --player-demo --frames 240`. The only line about
the body: `[v1] player: walked 5.74 blocks, jump from y 0.00 rising 0.00`, and
`[v1] player: walking at 0.50,243.00,-5.24, on_floor=1 in_water=0 sneaking=0`. Exit 0.

**13. free fly** -- `--stream --fly --frames 120`:
`[v1] flew 24.7 blocks in 0.77 s (32.0 blocks/s), 130 frames flown, 120 measured, x -> 24.7`.
Exit 0.

**14. `--stream --hurt 25 --frames 60`** -- exit 0, and **no line about the health bar**: this
run shows the bar on a screen nobody looked at. That is why the health-bar row stays `[present]`
and does not claim a run.

**15. `--stream --air 120 --frames 60`** -- exit 0, and no line about the bubbles. Same reason.

## The claims re-run (second pass)

These are the checklist's older `[run: ...]` commands, re-run on `e9192cf3` (release build, one GPU
run at a time). All eight exit 0.

| # | run | exit | the line it printed |
|---|-----|------|---------------------|
| 16 | `bin/vulkan_v1_release.exe --stream --mob goblin --mob-walk 1,0 --frames 150` | 0 | `[v1] mob: goblin at 3.50,245.02,0.50 -- height 1.44, speed 0.30 (2.86 blocks/s, 0.66 of the player's walk), health 12.0, damage 2.0`, then `goblin landed on the ground at 3.51,245.02,0.50` |
| 17 | `bin/vulkan_v1_release.exe --stream --set distance=3 --frames 60` | 0 | `[v1] settings: render distance 3 chunks` and `[v1] stream: filled 366 chunks ... at render distance 3` |
| 18 | `bin/vulkan_v1_release.exe --stream --set render_distance=3 --frames 60` | 0 | **failed to do what its row claimed**: `[v1] settings: no row 'render_distance'`, and the distance stayed 4. The key is `distance`; run 17 is the one that moves it |
| 19 | `bin/vulkan_v1_release.exe --stream --set far_field=1 --set culling --frames 90` | 0 | `[v1] far: 289 tiles, 3028 quads, 4 draw calls, 18330 vertices; reach 2048 blocks at 32 blocks a sample` |
| 20 | `bin/vulkan_v1_release.exe --stream --menu --frames 60` | 0 | no line about the screen: it draws and prints nothing about itself |
| 21 | `bin/vulkan_v1_release.exe --stream --inventory --frames 60` | 0 | no line about the screen, same reason |
| 22 | `bin/vulkan_v1_release.exe --stream --table --frames 60` | 0 | `[v1] table: the 3x1 pattern makes 6 x 21 in the 3x3 grid` |
| 23 | `bin/vulkan_v1_release.exe --stream --far --frames 90` | 0 | `[v1] far: 289 tiles, 3028 quads, 4 draw calls, 18330 vertices` |
| 24 | `bin/vulkan_v1_release.exe --stream --pond 2 --frames 120` | 0 | `[v1] pond: 41 cells of surface water at y=250 in a 5-block square` |

## The Wave 1 briefs (18, 19 and 20)

Made on `9777d90b` plus the working tree of 10 December, release build, one GPU run at a time.

| # | run | exit | the line it printed |
|---|-----|------|---------------------|
| 25 | `bin/vulkan_v1.exe --launcher-demo` | 0 | `[v1] launcher: reveal 1.00 0.50 0.00` |
| 26 | `bin/vulkan_v1_release.exe --stream --launcher --cam 0,700,0 --clock 1 --frames 8 --shot title.bmp` | 0 | `[v1] changelog: 5 entries, v0.1`; two runs wrote the same bytes |
| 27 | `bin/vulkan_v1_release.exe --stream --player --player-demo --edit --frames 420` | 0 | `[v1] edit: placed ... wrote 1` |
| 28 | `bin/vulkan_v1_release.exe --stream --player --third-person --frames 30` | 0 | `[v1] camera: third person, up to 4 blocks back` |
| 29 | `bin/vulkan_v1_release.exe --stream --player --press Q --frames 60` | 0 | `[v1] drop: slot 0 x1 (block 1)`; `[v1] drops: 1 in the world` |
| 30 | `bin/vulkan_v1_release.exe --stream --user <dir> --texturepack demo --frames 8` | 0 | `[v1] texturepack: demo, 1 faces resolved` |
| 31 | `bin/vulkan_v1_release.exe --stream --launcher --cam 0,700,0 --clock 1 --frames 90` | 0 | `[v1] boot: GENERATING TERRAIN 3/5` through `[v1] boot: READY 5/5` |

Run 31 printed its phases before the one-based count was fixed, so its generate line read
`2/5`; the same phase now reads `3/5`, and run 26's shot is the one in the gallery.

Run 18 is the one finding of this pass: a row's command named a settings key that does not
exist. The checklist row now names the key that works, and run 17 backs it. Runs 20 and 21 exit 0
but print no line about the screen they open, so a row backed by them is backed by a picture
(`docs/v1-shots/menu.png`, `inventory-crafting.png`), not by this log.

## What these runs do not prove

- No run here was watched with eyes on the window: the picture, the cracked block's look, the
  goblin's walk and the fight's feel are not measured by any line above.
- A line about a body's position proves the body moved, not that it moved well.
- The cull sweep proves two frames drawn from one process agree; it does not prove the world
  drawn is the world a person would expect.

## The Wave 2 briefs (21, 22 and 24)

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 32 | `MSYS2_ARG_CONV_EXCL='*' bin/vulkan_v1_release.exe --stream --frames 20 --chat-line /help --chat-line /coords --chat-line "/tp 8 90 8 45 10" --chat-line /fly --chat-line "/summon goblin 2" --chat-line "/give stone 3"` | 0 | nine commands listed; `0.00,300.00,0.00 (yaw 0.0, pitch -20.0)`; `Teleported to 8.00,91.62,8.00 (yaw 45.0, pitch 10.0)`; `Walking`; `Summoned 2 goblin` with two `[v1] mob: goblin turns up at ...` lines; `Gave 3 stone` |
| 33 | `bin/vulkan_v1_release.exe --biome 100,200` | 0 | `[v1] biome: plains at 100,200` |
| 34 | `bin/vulkan_v1_release.exe --biome 0,0 --nearest-biome desert` and `--nearest-biome plains` | 0 | `no desert within 864 blocks of 0,0 (0 probes)`; `nearest plains at -164,-160, 164 blocks (1035 probes)` |
| 35 | `bin/vulkan_v1_release.exe --stream --frames 60 --debug-screen --shot debug-screen.bmp` | 0 | `Chunks: 9 chunks, 35 surfaces`, `Frame: 33.33 ms`, `Draws: 35`; shot in `docs/v1-shots/debug-screen.png` |
| 36 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1133 cases, 2,251,656 assertions, all pass |

Run 32 is the chat acceptance: each line goes through the box's own input and submit, and
the four hooks the driver fills answer it. The window still opens, so the lines arrive before
the world settles -- `/summon` puts both goblins at the camera's feet, which is y = 90 there.
`--press F3` did not open the panel: the injected key never reaches the GLFW key state the
screen reads, so run 35 opens it with `--debug-screen` and the F3 path itself is not proved by
a run. The panel's top-right SPECS heading and the FPS counter draw at the same corner; the
counter is meant to be hidden while the panel is open, and in run 35's shot the two overlap.

## Briefs 17, 23 and 26: the mobs, the settings file and the hurt edge

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 37 | `bin/vulkan_v1_release.exe --settings-demo --user <fresh dir>` | 0 | `wrote user_settings_demo/settings.cfg, ok`; `settings.cfg read back 3 rows, 0 message(s), not imported`; `v1_settings.cfg written ok, imported 3 rows`; `second open read settings.cfg (the import happens once)` |
| 38 | `bin/vulkan_v1_release.exe --stream --mob goblin --frames 25` and the same with `--mob-spawn` | 0 | `timed spawn off -- one body from --mob, none arrives by itself`; `on -- one every 200 ticks, 4 at most` |
| 39 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1158 cases, 2,251,656 assertions, all pass |

Run 38 is D3's settlement: the timed spawn is off unless a run asks for it, so the game's own
world is what V1 draws by default. The idle stroll and the swim stroke are code plus their two
tests; no run has raised a stroll (one roll in 120 ticks) or put a body in water, so their rows
are marked done on the tests and say so.

Brief 26's hurt edge is drawn as flat bands and its crosshair colour is picked but never fed:
the shot from `--stream --player --hurt 6` has no red edge, because the hurt window closed before
the frame the shot reads. Run 48 below is the later fix: the overlay prints the strength it draws
and the shot is taken while the edge is up. The registry and its API are covered by
test_screen_effects.

## Briefs 23, 25 and 26, continued

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 40 | `bin/vulkan_v1_release.exe --stream --player --cam 0,-60,0,0,260 --edit --frames 120` | 0 | `[v1] crosshair: leaves rgb 0.79 0.35 0.22, 0.43 luminance` -- the reticle's colour follows the block under it |
| 41 | `bin/vulkan_v1_release.exe --stream --menu --frames 40 --shot menu.bmp` | 0 | the settings page: `Settings . 1/8 General`, a framed body, `< 2 / 4 >`, sliders, the footer hints; `docs/v1-shots/menu.png` |
| 42 | `bin/vulkan_v1_release.exe --stream --mob goblin --frames 25` | 0 | `[v1] mob: goblin offhand roll 0.454 of 0.25 for torch -- empty hand` -- the roll resolves the item now; this seed loses |

Run 42 shows the roll resolving `torch` through `data/items.json`; a body only carries it when
the dice win, and no run has one that wins. The looting run (`--mob goblin --drop 1`) printed no
take: the body stands 3.5 blocks off and its take reach is 1.3, so nothing closed that gap.

## Brief 25: the kit, the loot and the death

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 43 | `bin/vulkan_v1_release.exe --stream --mob goblin --mob-roll 0.1 --frames 25` | 0 | `[v1] mob: goblin offhand roll 0.100 (forced) of 0.25 for torch -- carries it` |
| 44 | `bin/vulkan_v1_release.exe --stream --mob goblin --mob-kill --frames 40` | 0 | `goblin died at 3.50,245.02,0.50 -- 2 loot drops`; `leaves silver_coin x2 (id 1056)`; `leaves pebble x4 (id 1055)` |
| 45 | `bin/vulkan_v1_release.exe --mob-loot-demo` | 0 | `mob-loot: goblin at 0.50,250.00,0.50, one stone at 0.90,250.20,0.50`; `pickup: 1 of block 1`; `looted 1 stone`; `throws the stone back`; `taken 1, main hand 0, offhand 0 -- the pile was reached` |

Run 45 first printed `taken 0 -- no take`: the pickup rule waits for a pile to settle, and the
demo had no world to age it. Aging the pile by hand (`drops.set_age(1.0)`) made the take land, so
the rule was right and the demo was wrong.

## Brief 23: the UI art and the toggle box

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 46 | `bin/vulkan_v1.exe --stream --menu --frames 40 --shot docs/v1-shots/menu.png` | 0 | the panel is the game's own `effect_background.png` stretched by the nine-slice rule, not flat colour; `Settings 1/8 General`; `docs/v1-shots/menu.png` |
| 47 | `bin/vulkan_v1.exe --stream --menu --menu-page 6 --frames 40 --shot docs/v1-shots/menu-toggle.png` | 0 | the Vulkan page's two toggles are boxes with a knob: Frustum Culling on (knob right, bright), Far Field off (knob left, dim), no word on either row; `docs/v1-shots/menu-toggle.png` |

Run 47 needed `--menu-page`, a new flag: `--menu` always opened General, and a toggle row only
lives on the Vulkan page. The flag walks the same `]` the keys use.

## Briefs 26, 27 and 28: the hurt edge, the post chain and the effect shaders

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 48 | `bin/vulkan_v1.exe --stream --player --hurt 16 --frames 40 --shot docs/v1-shots/hurt.png` | 0 | `[v1] hurt: edge on, strength 0.55 (flash 0.70, beat 0.00), 5 bands a side`; the shot shows the red edge on all four sides at two hearts |
| 49 | `bin/vulkan_v1.exe --stream --frames 30 --effect grain --shot docs/v1-shots/effect-grain.png` | 0 | `[v1] post: 1 passes -- grain`; the picture is grained all over |
| 50 | `bin/vulkan_v1.exe --stream --frames 30 --effect crt --shot docs/v1-shots/effect-crt.png` | 0 | `[v1] post: 1 passes -- crt`; the picture is coarsened to the tube's raster with its scanlines |
| 51 | `bin/vulkan_v1.exe --stream --frames 30 --effect blur --shot docs/v1-shots/effect-blur.png` | 0 | `[v1] post: 6 passes -- blur_downsample@1 blur_downsample@2 blur_downsample@4 blur@4 blur@2 blur`; the picture is blurred |
| 52 | `bin/vulkan_v1.exe --stream --fly --frames 40 --effect phosphor --shot docs/v1-shots/effect-phosphor.png` | 0 | `[v1] post: 1 passes -- phosphor`; the moving terrain leaves a fading trail |
| 53 | `bin/vulkan_v1.exe --stream --frames 30 --effect godrays --cam 90,36 --shot docs/v1-shots/effect-godrays.png` | 0 | `[v1] godrays: sun at 0.500,0.500, visibility 0.77, direction 0.81,0.59,0.00, 26 taps`; the sky shows radial shafts from the sun |
| 54 | `bin/vulkan_v1.exe --stream --inventory --frames 30 --shot docs/v1-shots/inventory-shadow.png` | 0 | the panel has a shadow behind it and the frame is darkened at its edges |
| 55 | `bin/vulkan_v1.exe --stream --frames 10 --effect camera_jitter` | 0 | `[v1] camera jitter: 0.02 m at 24 Hz, offset 0.001,-0.007 m`; `[v1] post: 0 passes` -- a camera effect draws nothing |
| 56 | `bin/vulkan_v1.exe --far-hole-demo` | 0 | `[v1] far-hole camera: eye 0.00,300.00,0.00, viewport 1152x648, projection*inverse within 1.19e-07, round trip within 9.54e-07, clip 0.000,0.000,0.990` |
| 57 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1177 cases, 2,251,656 assertions, all pass |

Runs 49 to 54 are one effect each, so a picture shows what that pass does and nothing else. The
chain's own order is the registry's file order; `--effect` names the ids, and `blur` expands to
its six passes. Run 52 needs the flight: a still frame is bit-for-bit itself under the phosphor
pass, which is the effect's own rule and not a missing trail.

The effect shots are the frame the run ended on, read back from the swapchain image after the
composite. Nothing here was watched in a window: the pictures are the evidence, and how the
effects feel at frame rate is not measured.

## Briefs 29, 30 and 31: the hand, the strike and the body

Made on the working tree of 11 December, debug build (`bin/vulkan_v1.exe`), one GPU run at a
time. Every command exits 0.

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 58 | `bin/vulkan_v1.exe --stream --player --frames 60` | 0 | `[v1] viewmodel: 14 item poses from data/items.json`; `[v1] viewmodel: holding 1, layers top 33 side 33 bottom 33`; `[v1] viewmodel: pose none`; `[v1] hand: body 1 free_fly 0 view 0` |
| 59 | `bin/vulkan_v1.exe --stream --player --hurt 16 --frames 40 --shot docs/v1-shots/hurt.png` | 0 | `[v1] event: damaged`; `[v1] viewmodel: hurt shake 0.70, arm tilt 7.0 degrees`; `[v1] hurt: edge on, strength 0.55 (flash 0.70, beat 0.00), 5 bands a side` |
| 60 | `bin/vulkan_v1.exe --stream --player --press Q --frames 60` | 0 | `[v1] icon throw: layer 33 from slot 0, 1 piece(s) in the air`; `[v1] drop: slot 0 x1 (block 1)`; `[v1] drops: 1 in the world` |
| 61 | `bin/vulkan_v1.exe --stream --player --player-demo --edit --frames 700` | 0 | `[v1] viewmodel: swing 1.00, arm 10.0,-16.0,0.0, hand 1.41,-0.10,-1.59`; `[v1] event: swung`; `[v1] chips: 16 at 0,241,-15, 16 in the air`; `[v1] event: block_broken`; `[v1] event: block_placed` |
| 62 | `bin/vulkan_v1.exe --stream --player --third-person --frames 30` | 0 | `[v1] camera: third person, up to 4 blocks back`; `[v1] body: box rig, walk 0.00, phase 0.00, punch 0.00, held 2` |
| 63 | `bin/vulkan_v1.exe --stream --player --hurt 25 --respawn-after 10 --frames 200` | 0 | `[v1] event: died`; `[v1] viewmodel: hurt shake 1.00, arm tilt 10.0 degrees`; `[v1] player: respawned at 0.50,251.02,0.50, 20 of 20 half-hearts, 1 respawn`; `[v1] event: respawned` |
| 64 | `bin/vulkan_v1.exe --kit-demo water_bucket` | 0 | `[v1] kit: use pour, carried out by V1`; `[v1] kit: pours water`; `[v1] kit: pose ITEM2` |
| 65 | `bin/vulkan_v1.exe --kit-demo cactus_pickaxe` | 0 | `[v1] kit: no use action`; `[v1] kit: tool pickaxe, tier 1, speed 3.0`; `[v1] kit: pose none` |
| 66 | `bin/vulkan_v1.exe --kit-demo torch` | 0 | `[v1] kit: tool torch, tier 0, speed 1.0`; `[v1] kit: pose ITEM2` |
| 67 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1206 cases, 2,251,656 assertions, all pass |

Run 61 is the one that found a real fault rather than proving a row: the aim-colour rule wrote
`seen[layer]` into a six-entry array, so the first frame the aim swept over a block whose face
layer was 6 or above wrote past the end of the stack. It crashed `--player-demo --edit` after
1.3 s, and only that pair (a moving aim plus the crosshair's colour) reached it. The array is now
one flag a layer; the same command runs the whole 700 frames.

What these runs do not prove: the thrown icon follows the arc and fades but does not turn (the UI
batch has no rotated quad); the third-person body is boxes, not `player.glb`, and the run's body
line is taken before the body has walked a step; the held item's own light has no run, because no
run has held a block that emits; `item_swapped` has no run either, since the injected keys never
reach the hotbar's digit handling. Those rows say `[present]`, not `[run: ...]`.

## Briefs 36, 37 and 38: block files, liquid art and the world's commands

Made on the working tree of 11 December, release build (`bin/vulkan_v1_release.exe`), one GPU
run at a time. Every command exits 0.

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 68 | `bin/vulkan_v1_release.exe --schematic schematics/church.schematic` | 0 | `[v1] schematics/church.schematic: classic schematic (numeric ids) 28x36x32, gzip, 61 states, 3478 non-air; 3189 cells planned (2500 exact, 689 stand-in, 0 stilled, 289 skipped, 0 unknown), 28778 air ignored, box (0,0,0)-(25,25,29)` |
| 69 | `bin/vulkan_v1_release.exe --stream --paste schematics/church.schematic --paste-at 0,300,-24 --paste-undo --frames 120` | 0 | `[v1] paste preview: schematics/church.schematic: ... box (0,300,-24)-(25,325,5)`; `[v1] paste: wrote 3189 cells in 3 chunks (0 covered, 0 unchanged, 0 unloaded, 0 out of bounds); undo holds 3189 cells`; `[v1] paste: Undid the paste: 3189 of 3189 cells put back, 0 still waiting for their chunk; 0 cells of paste left` |
| 70 | `bin/vulkan_v1_release.exe --user user/b37 --stream --novsync --chunks 4 --frames 70 --cam 0,-89,0,0,254 --chat-after 15 --chat-line "/paste schematics/church.schematic" --chat-line "/paste undo" --chat-line "/paste list"` | 0 | the chat prints the preview, then `wrote 3188 cells in 4 chunks (0 covered, 1 unchanged, 0 unloaded, 0 out of bounds); undo holds 3188 cells`; `/paste undo` prints `Undid the paste: 3188 of 3188 cells put back`; `/paste list` names the eight `.schematic` files in `schematics/` |
| 71 | `bin/vulkan_v1_release.exe --liquid-demo water` | 0 | `[v1] liquid water: 16x16, 32 frames, looped, hold 2 ticks, seed 5eed1234`; `strip 32768 bytes, digest 9aa749ea72cf2b6a`; `frames over 128 ticks: 0,1,...,31,1,... (63 changes)`; `saved user://liquids/water.rgba (32800 bytes)` |
| 72 | `bin/vulkan_v1_release.exe --liquid-demo acid` | 0 | `[v1] liquid acid: 16x16, 32 frames, looped, hold 3 ticks, seed ac1d0007`; `digest 435b081c69fd8e96`; `saved user://liquids/acid.rgba (32800 bytes)` |
| 73 | `bin/vulkan_v1_release.exe --stream --novsync --chunks 4 --frames 60 --cam 0,-89,0,0,254 --fill-demo` | 0 | `[v1] fill demo: poured water at 0,251,-1`; `[v1] fill demo: emptied water at 0,251,-1, water_bucket in hand` |
| 74 | `bin/vulkan_v1_release.exe --user user/b38 --stream --player --novsync --chunks 4 --frames 100 --chat-after 25 --chat-line "/genstats" --chat-line "/locatebiome plains" --chat-line "/time set noon" --chat-line "/time speed 2" --chat-line "/up 3" --chat-line "/summon goblin 2" --chat-line "/clearmobs" --chat-line "/locatebiome swamp"` | 0 | `614 chunks resident, 16 surfaces, fill 63 ms over 614 chunks, settled; 71 ms elapsed`; `Nearest plains at -164,-160, 164 blocks away.`; `Time set to noon (day_time 0.50)`; `Day speed 2.00x: a full day takes 600.0s (was 1200.0s).`; `Rose 3.0 blocks, glass at (0, 253, 0)`; `Summoned 2 goblin`; `Cleared 2 mobs`; `Unknown biome: swamp (ocean, hills, plains)` |
| 75 | `bin/vulkan_v1_release.exe --user user/b38 --stream --player --novsync --chunks 4 --frames 80 --chat-after 25 --chat-line "/texturepack demo"` | 0 | `Texture pack activated: demo`; `[v1] textures: the array was loaded again from the active pack` (the pack is a folder with a one-line `pack.json`, `{"name":"demo","schema":1}`, copied into `user/b38/packs`) |
| 76 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1211 cases, 2,251,656 assertions, all pass |

The paste's preview is the plan's counters and box, printed before the write; V1 draws no ghost
mesh, so a player sees the numbers rather than a picture. Run 70 anchors at the crosshair, which
is what `/paste` does; runs 69 and 73 pass a fixed aim (`--paste-at`, `--cam`) because a scripted
camera does not know where the ground is.

`--liquid-demo` saves each strip under `user://liquids` as a small header (magic, width, frames,
looped, hold, frame time) and the RGBA rows. The world's liquid faces are still the static atlas
layer: the strip is generated, saved and played by the animator, but not uploaded to them yet.

The fill in run 73 is the demo's own sequence -- pour at the aim, then fill that cell -- rather
than a right click with an empty bucket; the write and the item pairing are the same
`fill_bucket` the press path calls. The chat lines of runs 74 and 75 run after 25 frames
(`--chat-after`) because a command that reads a body or a settled ring needs one.

The `/time` line's speed comes from the cycle's own length: V1's day is 1200 s, so 2x is 600 s.
Neither run watched the sun move: the clock was set and read back, and the sky's response is
the environment's own, already covered by its rows.
| 77 | `bin/vulkan_v1_release.exe --skin-demo` | 0 | `[v1] skin: skin 64x64, head 140,167,49, body 129,129,26, arm 127,156,40, leg 148,135,51`; `[v1] skin-demo: layout 64x64, face decoded` |
| 78 | `bin/vulkan_v1_release.exe --user user/b33 --stream --player --third-person --skin-preview --novsync --chunks 4 --frames 80 --shot docs/v1-shots/b33_skin.png --cam 0,-20,0,0,70` | 0 | the same `[v1] skin:` line; `[v1] body: box rig, walk 0.00, phase 0.00, punch 0.00, held 1, at 0.00,0.00,0.00`; `[v1] shot: docs/v1-shots/b33_skin.png 1152x648 B8G8R8A8_SRGB`, and the picture shows the head's 8x8 face at the top-left and an olive body, which is the palette the line printed |
| 79 | `bin/vulkan_v1_release.exe --clips-demo` | 0 | `[v1] clips: 32 steps a table, walk leg 0.500 rad arm -0.400, run leg 0.750 arm -0.600`; `[v1] retarget: 6 of 6 tracks kept, Hips x1.111, LeftUpLeg x1.333, RightUpLeg x1.333, LeftArm x1.667, RightArm x1.667, Head x2.222`; five `[v1] blend:` lines from 0 to 10 blocks/s (idle 1.00 -> walk 1.00 -> run 1.00, time scale 0.25 -> 2.00) |
| 80 | `MSYS2_ARG_CONV_EXCL='*' bin/vulkan_v1_release.exe --user user/b34 --stream --player --novsync --chunks 4 --frames 90 --chat-after 40 --chat-line "/summon goblin 8"` | 0 | eight `[v1] mob: goblin turns up at ...` lines, and the frame line reads the same 32 draw calls as the same run without the summon, so the eight bodies added no draw |
| 81 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1228 cases, 2,251,656 assertions, all pass |

The skin runs read the shipped `assets/textures/skin.png` (64x64). The preview is the head's
front face painted from that file's texels; it is not the maker's portrait, and no paint pass
ran. The two `/skin` runs did not watch a user skin: `user/skins` holds no PNG in this
install, so the choice rule's first branch is covered by its test and not by a file.

Run 79's numbers are the rules, not a playing clip: V1 has no Animation resource loader, so
the retargeted angles come from `mob_rig`'s own cycle. Run 80's draw-call count is the frame
line's, which counts the world's chunk draws; the bodies are in the overlay's single indexed
draw, and that draw is one call by construction (`vk_overlay.cpp`), not a thing this run
counted separately. No run watched a body's stride change: the retargeted swing is the leg
angle in the body's own line, and that line reports the walk amount, not the angle.

## Briefs 40, 35 and 39: the UI rules, the crowd and the debug screens

Made on the working tree of 11 December, release build (`bin/vulkan_v1_release.exe`), one GPU
run at a time. Every command exits 0.

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 82 | `bin/vulkan_v1_release.exe --ui-rules-demo` | 0 | `[v1] compass: W at 270.0 degrees`; `NW at 315.0 degrees`; `poll every 0.10 s, hidden by chat 1, pack 1, settings 1, table 1`; `[v1] tooltip: one line 92x28 at 128,172; at the corner 708,0; two lines 44 tall, alpha 0.90`; `[v1] curtain: 12 x 7 lattice, 84 squares of 96 px, top row waits 0.270 s, bottom row 0.000 s`; `[v1] shatter: 64 texels -> 64 shards, first lift -48.1, in the air for 56 frames of 1/60 s`; `[v1] reticle: 3 spans, 2 px arms, 0 px gap, signature 14180323539`; `[v1] title: scrim 72 x 41 squares at 16 px, 1 lift, from 224,256 at 109 px/s` |
| 83 | `bin/vulkan_v1_release.exe --stream --frames 8 --shot /tmp/b40a.bmp` | 0 | `[v1] compass: N at 0.0 degrees`; the report block `[v1] report:` with `Frame: 8.35 ms`, `GPU: 0.07 ms`, `Draws: 35`, `Chunks: 614`, `Locks: -` |
| 84 | `bin/vulkan_v1_release.exe --stream --player --hurt 25 --respawn-after 10 --frames 200` | 0 | `[v1] shatter: 512 shards from 10 hearts, 9 px texels`; `[v1] player: respawned at 0.50,257.02,0.50, 20 of 20 half-hearts, 1 respawn`; `[v1] event: respawned` |
| 85 | `bin/vulkan_v1_release.exe --stream --launcher --frames 60` | 0 | `[v1] title: scrim 72 x 41 squares at 16 px, wind every 0.09 s`; `[v1] curtain: 12 x 7 lattice, 84 squares, row stagger 0.045 s` |
| 86 | `bin/vulkan_v1_release.exe --stream --mob goblin --frames 200` | 0 | `[v1] crowd: 1 bodies, awake budget 12, cutoff inf blocks, wake budget 8, 0 torches, 2 routes a frame`; `[v1] crowd: 0 of 1 asleep, 0 torches carried, 0 routes drained this frame`; the goblin's own spawn and landing lines |
| 87 | `bin/vulkan_v1_release.exe --stream --mob goblin --fly --frames 400` | 0 | `[v1] crowd: 1 of 1 asleep, 0 torches carried, 0 routes drained this frame` -- the body parks once the camera has flown out of its reach |
| 88 | `bin/vulkan_v1_release.exe --stream --mob goblin --frames 320` | 0 | `[v1] tick: 200 ticks, 0.001 ms avg, 0.006 ms worst` |
| 89 | `bin/vulkan_v1_release.exe --stream --mob goblin --hitboxes --chunk-borders --frames 120 --shot /tmp/b39c.bmp` | 0 | `[v1] marks: 81 chunk boxes (radius 4), 1 hitboxes (player and 0 body of 0 alive)` on the first frame, then `[v1] marks: 81 chunk boxes (radius 4), 2 hitboxes (player and 1 body of 1 alive)` once the goblin is up |
| 90 | `bin/vulkan_v1_release.exe --seam-probe` | 0 | `[v1] seam: 5448 vertices, 8172 indices, hash f59fbfdd55ac67c1, second build hash f59fbfdd55ac67c1, identical`; `per-face fallback 6008 vertices, 9012 indices, hash fd68ad5d7372c14d, differs from the greedy build`; `compared the mesher's CPU output for one 32x32x32 chunk; the GPU's buffers are not read back` |
| 91 | `MSYS2_ARG_CONV_EXCL='*' bin/vulkan_v1_release.exe --stream --frames 400 --chat-after 40 --chat-line "/spikes on" --chat-line "/spikes off"` | 0 | `[v1] spikes: on, threshold 1.6x median and +1.0 ms, user/spikes.log`; `Spike logging on: ... into user://spikes.log (0 bodies).`; `[v1] spikes: off, 0 spike(s), too few for a pattern. Log: user/spikes.log`; `user/spikes.log` holds the two header lines and the summary |
| 92 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1262 cases, 2,251,656 assertions, all pass; `scons gates` green |

The UI lines of run 82 are the rules' own numbers, printed without a window; run 83 is the same
compass drawn in a real frame, and its report block is the P page's readings. The compass prints
its first letter even when it is north, so a run that never turns still says what the readout
shows.

The shatter of run 84 is the death burst: ten hearts, each one colour, into 512 shards (the
cap). No run watched a single icon break: the burst is the only caller, and it takes the whole
row of hearts at once.

Run 85's curtain line is printed when the lattice is built with the window, not when the cover
rises: the `--launcher` run never covers the world, and the line says what the cover is made of.
No run watched the reveal itself.

Run 87 is the only run that shows a body asleep, and it needed the camera to leave: a goblin
with the player in sight is busy every frame. Run 86's `0 routes drained` is the same fact from
the other side -- the body had no route to drain.

Run 89's first line is the truth about the first frame: no chunk is resident yet and no body is
up. The second line is the same marks once both exist. The hitbox row is still the player and
the first body only: the mobs hand out one body's feet, not the list.

Run 90 compares the mesher's CPU output for one chunk, built twice and built the other way. It
does not read the GPU's buffers back, and it does not compare a surface the device drew.

Run 91 wrote a real file with no spike in it: the run is smooth (8 ms frames against a 30 ms
median from the boot), so the summary is the "too few for a pattern" sentence. The line format
itself is pinned by `tests/test_spike_log.cpp`, not by this run.

### The torch, the crosshair rows and every body's box

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 93 | `bin/vulkan_v1_release.exe --stream --mob goblin --mob-roll 0 --frames 120 --shot /tmp/b35_torch.bmp` | 0 | `[v1] mob: goblin offhand roll 0.000 (forced) of 0.25 for torch -- carries it`; `[v1] lights: 1 entity light(s), first at 3.50,253.02,0.50 radius 7.0`; `[v1] crowd: 1 bodies, ..., 1 torches, 2 routes a frame` |
| 94 | the same run twice, `--mob-roll 0` and `--mob-roll 1`, `--cam 90,-25,-2,0,254`, `--frames 90`, `--shot` each | 0 | the torch run prints the light line and the other prints `[v1] lights: no entity light this frame`; the same 360x260 crop of the two pictures averages 134.0 against 128.9, and the picture shows the pool around the body |
| 95 | `bin/vulkan_v1_release.exe --stream --frames 8 --set cross_length=20 --set cross_thickness=4`, then the same with `9` and `2` | 0 | `[v1] crosshair: cross 20 px long, 4 thick, 0 gap, 0.0 deg; dot off 3 px; contrast on`, then `cross 9 px long, 2 thick` -- the mark's own numbers follow the settings row |
| 96 | `MSYS2_ARG_CONV_EXCL='*' bin/vulkan_v1_release.exe --stream --player --hitboxes --frames 200 --chat-after 40 --chat-line "/summon goblin 4"` | 0 | `[v1] marks: 0 chunk boxes (radius 4), 1 hitboxes (player and 0 of 0 bodies alive)`, then `5 hitboxes (player and 4 of 4 bodies alive)` after the summon |
| 97 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1262 cases, 2,251,656 assertions, all pass; `scons gates` green |

Run 93's light is the crowd's own gather: the body carries a torch, `Mobs::carried_lights` hands
the nearest four to the environment, and the chunk shader adds them to the block and sky terms
(`entity_light` in `environment.glslinc`). Run 94 is the picture: the same frame with and without
the torch, and the ground around the body is brighter with it.

Run 95 is the binding: the Gui page's `cross_length` and `cross_thickness` rows reach the mark
that is drawn, and the line prints the numbers the mark was built from. The preview card is the
same rule in `src/render/crosshair_preview.hpp`; no run opened the Gui page to look at the card.

Run 96 is every live body's box, not only the first: the overlay walks `Mobs::body_feet(i)` for
the crowd's own count.

What these runs do not show: two bodies pushing each other. The solve runs every frame from the
crowd step, but a body stops at the player before it touches another body, and `/summon` spaces
its bodies 0.8 blocks apart, so no run has produced the `pushed apart` line. Row 216 says
`partial` for that reason.

## Briefs 41, 42 and 43: the settings pages, the last-tier shaders and the block tools

Made on the working tree of 11 December, release build (`bin/vulkan_v1_release.exe`), one GPU
run at a time. Every command exits 0.

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 98 | `bin/vulkan_v1_release.exe --brief41-demo` | 0 | `[v1] shaders page: 6 kinds, 11 shaders, 52 rows in 6 sections`; one line a section (`Screen Shaders` from row 0, 28 rows, ... `Camera Effects` from row 49, 3 rows); the first four rows (`CRT Screen` key `shader_crt_on` toggle, `Tube Curvature` key `curvature` slider, ...); `[v1] search: '  FOG ' shows 1 of 6 rows on 'Render'`; `[v1] search: 'zzz' shows 0 rows, no-matches plate on`; `[v1] rail: 2 sections, rail hidden`; `[v1] rail: lit at the top 0, lit at row 9 1, jump to section 1 13.0 px` |
| 99 | `bin/vulkan_v1_release.exe --brief42-demo` | 0 | `[v1] passes: 3 -- invert, sepia, anime (the file's order)`; `[v1] invert: amount 1.00, a channel is mix(here, 1 - here, amount)`; `[v1] sepia: amount 1.00, tone chroma 1.5, weights 0.393/0.686/0.131`; `[v1] anime: flatten 0.80, window 2 px, 5 bands, shading 1.00, outline 0.55 at 1 px, punch 1.15`; `[v1] worked: 0.20,0.60,0.40 -> invert 0.80,0.40,0.60; sepia 0.65,0.55,0.36; anime 0.10,0.39,0.25`; four `[v1] sheen:` lines (0.35, 1.00, 0.00, 0.00 light at 0, 0.5, 1.0, 1.5 s); `[v1] shadow: section 320x180 at 40,120 -> panel 360x224 at 20,100, alpha 0.3375 inside, 0 at 20 px out`; four `[v1] bend:` lines (8 blocks out -> 8.0 out, 0.1 up; 1024 -> 544.8 out, 135.7 up) |
| 100 | `bin/vulkan_v1_release.exe --stream --effect sepia --frames 8 --shot /tmp/sepia.bmp` | 0 | `[v1] post: 1 passes -- sepia`; the picture is the world graded to brown (the same crop averages 188.9 against the plain frame's 134.0) |
| 101 | `bin/vulkan_v1_release.exe --stream --effect anime --frames 8` and `--effect invert` | 0 | `[v1] post: 1 passes -- anime` and `[v1] post: 1 passes -- invert`: both passes load their own `.spv` and run |
| 102 | `MSYS2_ARG_CONV_EXCL='*' bin/vulkan_v1_release.exe --stream --frames 90 --chat-after 20 --chat-line "/squish 0.8" --chat-line "/testicons" --shot /tmp/bend.bmp` | 0 | `World bend 0.80 (on)`; `Wrote 219 block icon(s) to user://icons/`; the picture's horizon curves down at both edges, which the same frame without the squish does not |
| 103 | `bin/vulkan_v1_release.exe --brief43-demo` | 0 | `[v1] wand: a hit on 3,65,7 from below anchors the ghost at 3,64,7`; `[v1] wand: outline 3,64,7 to 10,71,12 for 245 cells`; `[v1] wand: middle opens the menu, right anchors, right again moves, left places, Escape drops the ghost`; `[v1] gallery: 11 columns of 24-unit tiles; cell 5 is at 28,28; a 100,40 drag turns the cube to 40.0,16.0`; `[v1] icons: 192 px each, 12 icons on a 4 x 3 sheet of 768 x 576`; `[v1] icons: wrote user://icons/sheet.bmp (768 x 576); icon 0's top face at 96,64 is 217,98,217` |
| 104 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1314 cases, 2,251,656 assertions, all pass; `scons gates` green |

Run 98's search is the game's own rule, not a ranking: `settings_menu_frame_search.cpp` is a
lowercased `contains`, so a hit is a hit and there is no order to it. The rail's jump is the first
row's pitch less the plate's halo, and a page with one section draws no rail.

Run 99's numbers are the rules, and runs 100 and 101 are the passes on the GPU: each new `.frag`
is compiled by the build and found by `--effect`. The anime's ink is the picture's own edges, not
geometry, because the frame walk has no depth buffer to draw a line from.

Run 102 is the bend in the world: the amount rides in the environment block's spare component, so
`/squish` reaches the next frame rather than the next run. `/testicons` wrote 219 PNGs, one a
block, into `user/icons`.

Run 103's icons are flat faces from the block's name-hash colour, not a lit render through the
device: a headless run has no texture array to sample. The ghost is one wire box, not the plan's
cells, and the gallery is wire cubes. The maker's painting is not there: save and load answer, and
no painter is behind them.

## Brief 44: the skin, liquid and pose tools

Made on the working tree of 11 December, release build (`bin/vulkan_v1_release.exe`), one GPU
run at a time. Every command exits 0.

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 105 | `bin/vulkan_v1_release.exe --skin-tools-demo` | 0 | `[v1] skin overlay: 64 cells a side, 65 lines, 1.5 px thick, colour 0,0,0,0.90`; `uv 0.125,0.125 is cell 8,8 'head'; 0.500,0.500 is cell 32,32 'unpainted'`; `on a line 0.00 (alpha 1.00); mid-texel 0.50 (alpha 0.26 at 0.75 texels wide)`; `the head's front runs 0.125,0.125 to 0.250,0.250`; `[v1] skin page: 7 rows -- Colour, Show grid, Dark mode, Undo, Save, Load, Done`; `8 swatches, first 'white' 255,255,255; 'skin' is 188,152,120`; `gallery 11 columns of 24-unit tiles; 'skin' loads, 'nope' is missing`; `the paint pass is not in this build` |
| 106 | `bin/vulkan_v1_release.exe --liquid-lab-demo` | 0 | `[v1] liquid lab: 21 sliders in 3 sections, 3 checks, 4 kernels, 3 styles, 3 targets`; the three sections' row ranges; the rows with their ranges (`Resolution` 4..256 step 1, `Hold (ticks)` 1..40, `Neighbour divisor` 1..16 step 0.05); the layout, the strip's digest, the seam and both live answers |
| 107 | `bin/vulkan_v1_release.exe --pose-tools-demo` | 0 | `[v1] pivots: 5 markers, 0.1125 blocks a side, colour 1.00,0.15,0.15`; five `[v1] pivot:` lines; `a quarter turn puts LeftArm at 10.00,65.30,-3.34`; `[v1] clone: frozen, 5 markers, the box rig`; `[v1] dummy: a punch from 0,64,0 on 2,64,0 -> motion 0.40,0.40,0.00, window 20`; `the next punch 11 ticks in is resisted`; `one tick on the ground -> 0.218,0.314,0.000; in the air -> 0.364,0.314,0.000`; `a sprinting hit launches 0.50 up and 0.50 along the facing`; `[v1] path: P plans 40 nodes; L switches to 9 waypoints; P again clears (off)` |
| 108 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1344 cases, 2,251,656 assertions, all pass; `scons gates` green |

The skin's paint pass is not there: V1 draws the skin file's own texels and does not edit them, so
the page's save and load answer and no painter is behind them. The colour row is eight swatches,
not the game's colour wheel.

The liquid lab's strip file is `--liquid-demo`'s (runs 71 and 72); the lab writes the settings
sidecar `user://liquids/water_anim.json`, because the strip writer is private to `vk_liquid.cpp`.

No clone body stands in V1, so the pose tool's markers are drawn for a body the caller names and
the demo prints the numbers; the route trace is not fed by a live plan.

## Brief 45: the cut-over

Made on the working tree of 11 December, release build (`bin/vulkan_v1_release.exe`).

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 109 | `scons` with no arguments | 0 | `scons: done building targets.` and no `libgdextension` line: the default build is V1, and the extension is built only by `scons extension` |
| 110 | `rm user://settings.cfg`, write `user://v1_settings.cfg` with `look_sensitivity=0.35`, then `bin/vulkan_v1_release.exe --stream --frames 8`; then the same with `--set look_sensitivity=0.4` | 0 | `[v1] settings: 1 of V1's own rows read from user://settings.cfg` -- the old file was read once; the run with `--set` wrote `user://settings.cfg`, whose header now says it is the game's file (D6) |
| 111 | `scons gates` and `bin/run_tests.exe` | 0 | gates green; 1344 cases, 2,251,656 assertions, all pass |

The nine rows that describe the extension's own plumbing now say `retired with the extension`
(D1): the checklist's fourth state, which `check_checklist.py` accepts. Nothing is dropped: the
rows stay, and the state says why they are not ported.

The settings import is one read: a run that has only `v1_settings.cfg` reads it and reports the new
path, and the next save writes `settings.cfg`. The old file is not deleted, and it is never written
again.

## Brief 46: Windows packaging

Made on the working tree of 11 December (decision D7: Windows only).

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 112 | `py -3 tools/package_v1.py --out dist/v1` | 0 | `[v1] package: dist/v1 -- vulkan_v1_release.exe, data/, assets/, schematics/, version.txt, logs/`; `[v1] package: commit 3d3df3b3, 3184128 bytes of executable`; `version.txt` names the commit, the day and the executable's size |
| 113 | from `dist/v1`, `./vulkan_v1_release.exe --stream --frames 4` | 0 | `[v1] blocks: 177 from data/block_definitions.json`: the packaged client reads its own `data/` and runs |

The package is a folder, not an installer: nothing is compressed and nothing is signed, because a
zip and a signature belong to the release job. `logs/` holds a note that says what it is for, so
the empty folder survives a copy.

## Brief 47: the cut-over verification

| # | Command | Exit | Proves |
|---|---------|------|--------|
| 114 | `py -3 tools/save_cross_check.py` | 0 | `check a PASS: two dumps of the fixture are identical (14 lines)`; `check c PASS: 47 cells changed, all within |x|,|z| <= 3 of the camera column`; `check b FAIL: V1 changed the save it did not edit`. The only difference is the summary line `settings=no` to `settings=yes` |
| 115 | Five runs of the check-b command by hand, each on a fresh copy of the fixture in its own folder, with check c not run first | 0 | Every run: `diff -r` of the fixture and the copy names `settings.cfg` and nothing else; the edit files, `inventory.bin` and `world.meta` are identical. The liquid simulation writes nothing in a run with no input |
| 116 | `py -3 tools/save_cross_check.py`, after check b's contract became the edits, the inventory and the metadata | 0 | `check a PASS`; `check b PASS: V1 read the save and wrote it back with no change (14 lines)`; `check c PASS: 47 cells changed`; `save_cross_check: 3 of 3 checks passed` |

Run 114's one differing line is the settings file. V1 has written it on quit since `8f59c870`
(brief 39, then `v1_settings.cfg`); `3d3df3b3` (brief 45) moved it to the game's own
`settings.cfg`, which is the name the dump counts. The Godot game writes that file on quit too
(`SettingsMenu::_exit_tree`), so the behaviour matches. The owner settled it: check b's
contract is the edits, the inventory and the metadata, so run 116 passes 3 of 3.
`docs/archive/cutover-verification.md` has the detail.

## Brief 14's leftovers: the title shot and the gallery page

| # | Command | Exit | Proves |
|---|---|---|---|
| 117 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --launcher --cam 0,700,0 --clock 1 --frames 8 --user <dir> --shot <dir>/title.bmp`, after one warm `--stream --chunks 8 --frames 120` in the same `--user` dir | 0 | `[v1] launcher: title over the live world, one save, seed 12345, just now`; `[v1] shot: ... 1152x648 B8G8R8A8_SRGB`. The picture in `docs/v1-shots/title.png` is this run's: the wordmark, five rows (Continue first), `v0.1 seed 12345`, and the three right-hand cards, all inside 1152x648 |
| 118 | `py -3 tools/v1_gallery.py`, then `py -3 tools/v1_gallery.py --check` | 0 | `v1_gallery: wrote docs/v1-gallery.md from 36 pictures (15 uncited)`, and `v1_gallery: docs/v1-gallery.md matches the checklist (36 pictures)` |
| 119 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --set distance=8 --frames 8 --user <empty dir>` | 0 | `[v1] settings: render distance 8 chunks`, then on quit `[v1] settings: saved look 0.0030, culling 1, noise 25, far field 0, 1 stored rows`, and `settings.cfg` in the dir: a `--set` run still saves the row it set |
| 120 | `bin/vulkan_v1.exe --stream --menu --frames 60 --set fps_cap=2`, then the same command without `--menu` | GPU | 0 / stopped at 295 s | the menu run took 7.0 s for its 60 frames (the 60-fps floor held); without a menu the cap held, and the same 60 frames at 2 fps had not finished when the run was stopped at 295 s |

Run 117 also shows two things in the title picture that a window session should judge: the chat
line (`v1 chat: /help lists the commands; ...`) sits across the SETTINGS and QUIT rows, and the
held block and the arm are drawn over the rail's lower half. The game's title has neither.

## The Godot re-take, 11 December

| # | Command | Exit | Proves |
|---|---|---|---|
| 120 | `scons timings` (the owner's window), release extension `bin/libgdextension.windows.template_release.x86_64.dll`, built 2026-12-09 15:58 | 0 | `boot_engine_ms: 1013.50`, `boot_title_ms: 1109.50`, `boot_world_ms: 1764.50`; `fill: 20230 chunks by 1.833 s (11038 chunks/s)`; `fps_settle_s: 4.00`; `flew 640.1 blocks in 20.00 s (32.0 blocks/s): 68 of 5080 frames over 16.7 ms = 1.34%, 0 over 33.3 ms, mean 3.93 ms, worst 31.58 ms, 23068 chunks loaded`. `All timings within baseline`, so the build is in band; the numbers are in `docs/archive/godot-baseline.md`'s 11 December take |
| 121 | `bin/vulkan_v1_release.exe --launcher --player --edit` (the owner's window) | 0 | The title comes up over the live world and Play opens it; the body stands on the ground (G4 step 2, `fine`). Steps 3 to 8 were not reported. A first run without `--player` and `--edit` had no body and no editing: F toggled nothing and a click did nothing |

## Brief 48: nearest filtering for the block array

V1 filtered the block texture array linearly; the game asks for `filter_nearest_mipmap` on
terrain, water and LOD and `filter_nearest` on item albedo. The array's sampler is nearest on both
filters now, the post chain keeps one linear sampler for the passes the game declares linear and a
nearest twin for `anime` and `grain`, and every sampler prints its own line at start.

| # | Command | Exit | Proves |
|---|---|---|---|
| 122 | `bin/vulkan_v1_release.exe --stream --chunks 8 --cam 0,-85,0,0,251.5 --novsync --novalidation --user <dir> --clock 1 --frames 120 --shot <bmp>` on the build before and after the change | 0 | `[v1] sampler: blocks mag=nearest min=nearest`, `[v1] sampler: ui mag=nearest min=nearest`, `[v1] sampler: post mag=linear min=linear`, `[v1] sampler: post_nearest mag=nearest min=nearest`. Distinct colours in one 80x80 face region: **1183 before, 12 after**, against the 221 colours in `assets/textures/blocks/grass_top.png`. The crop at 4x is `docs/v1-shots/grass-face-linear.png` and `grass-face-nearest.png` |
| 123 | The same four fixed-camera shots from the same script, one fresh `--user` dir per scene, both builds: `grass` (`--cam 0,-85,0,0,251.5`), `water` (`--pond 2 --cam 0,-45,0,0,252`), `lod` (`--far --cam 0,-10,0,0,300`), `title` (`--launcher --cam 0,700,0`) | 0 | Pixels that changed: grass 685,457 of 746,496 (91.8%), water 642,124 (86.0%), LOD 333,644 (44.7%), title 134,504 (18.0%). The title's change is its see-through world: the rail's cards changed 29 pixels and the sky 0. `tools/v1_gallery.py --check` still matches the checklist; the gallery page lists pictures, it does not render scenes, so this diff is the shot set above |
| 124 | `scons test`, `bin/run_tests.exe`, `py -3 tools/quick_check.py` | 0 | Suite `1344 of 1344 passed, 2,251,656 assertions`. `quick_check: 198 passed, 3 failed`: `test_mining`, `test_terrain_cache_writer` and `test_worldgen_loader` fail alone and pass in the suite, which is the state dependency the tool's own note names |
| 125 | `grep -rin glfw src/client src SConstruct` | 0 | No match: nothing V1 builds or links mentions GLFW. The only `glfw` in the tree is `tools/check_headers.py`'s include path for the Godot extension's headers |

## The title's chat line and the hand

The title picture showed the world's own two overlays on top of it: the chat log across the
SETTINGS and QUIT rows, and the first-person hand -- the arm and the held block -- across the
right-hand cards. Neither is on the game's title. `Hud::title_up()` now answers one question for
both callers: the log is skipped in `vk_hud.cpp`, and `draw_world_passes` skips the hand in
`vk_frame_passes.cpp` while the title is up.

| # | Command | Exit | Proves |
|---|---|---|---|
| 126 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --launcher --cam 0,700,0 --clock 1 --frames 8 --user <dir> --set scale=0 --shot <png>`, after one warm `--stream --chunks 8 --frames 120 --user <dir>` | 0 | `[v1] launcher: title over the live world, one save, seed 12345, just now`; `[v1] settings: gui scale 1x`; `[v1] shot: ... 1152x648 B8G8R8A8_UNORM`. The picture shows the wordmark, five rows and the three right-hand cards, with no chat line over SETTINGS and QUIT and no arm or held block over the cards |

| 127 | the same command without `--launcher` | 0 | The control: the log's line `v1 chat: /help lists the commands; anything else is said in the log` draws at the bottom left, and the arm and the held block draw at the bottom right, beside the hotbar. So the two are still drawn in the world; only the title hides them |

The shot is at `--set scale=0` (1x) on purpose: at the default 2x on a 648-pixel-tall window the
rail is dropped whole, which is the game's own "dropped rather than clipped" rule in
`src/ui/launcher_cards.hpp`, so the cards cannot be seen at that scale. A run at 2x is the same
fix and no cards to check. What no run shows: the title in a window, and the reveal after PLAY;
both are still the owner's session.

The suite was red before this brief and nobody had seen it: `bin/run_tests.exe` was built at 21:16
and `src/ui/v1_settings_file.hpp` changed at 21:30 (brief 45's settings path), so the binary was
stale and the old run passed. A fresh `scons test` found two assertions still expecting
`user://v1_settings.cfg` and the old header line. `tests/test_v1_settings_file.cpp` now asserts the
adopted path (`user://settings.cfg`), the legacy name as the one-time import, and the new header
text; the header comment in `src/ui/v1_settings_file.hpp` says the same.

## P1: the one-frame defects

Six rows of `docs/archive/v1-gaps.md`'s P1 list, one run each. The F3 row needed no code change: `Hud`
already draws the panel or the counter and never both, so the run is the proof. The rest are new
code: the reticle samples the scene image one frame late, the paste ghost draws its plan's cells,
both Sky-page god-ray rows drive the post chain, and the liquid layers take their preset's first
frame.

| # | Command | Exit | Proves |
|---|---|---|---|
| 128 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --debug-screen --frames 60 --user <dir> --shot <png>` | 0 | One readout at the top left: `GENERAL`, `FPS: 0`, the XYZ line, `Time`, `Biome`, `RD: 4 chunks (128 blocks)`, `Chunks: 9 chunks, 29 surfaces`, then `PERFORMANCE`. No second heading and no counter over the panel's rows, which is `Hud`'s `debug_open_ ? panel : counter` |
| 129 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --effect godrays --cam 90,36 --clock 1 --set godrays=1 --set godrays_quality=50 --frames 8 --user <dir>` | 0 | `[v1] post: 1 passes -- godrays`, `[v1] settings: god rays on`, `[v1] settings: god ray quality 50%`, `[v1] godrays: sun at 0.500,0.500, visibility 0.77, direction 0.81,0.59,0.00, 13 taps`. The default is 26 taps at this height, so the quality row reaches `ray_samples`; before this change both rows printed "not applied in V1" |
| 130 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --paste schematics/church.schematic --paste-at 0,268,-12 --cam 0,-8,0,70,300 --frames 120 --user <dir> --shot <png>` | 0 | The cyan wire box stands around the written church: `draw_paste_ghost` draws the plan's box cell by cell (one thin box per cell up to 512 cells, else the volume box) through `draw_cell_ghost`, the same helper the wand uses. The plan's own line says `box (0,268,-12)-(25,293,17)` |
| 131 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --player --cam 0,-60,0,0,260 --edit --frames 120 --user <dir>` | 0 | `[v1] reticle: frame rgb 0.50 0.71 0.85` (sky), then `0.40 0.59 0.33` (grass), then `0.00 0.18 0.00` (dark leaves): the colour is one pixel of the previous frame's scene image, 18 px right of centre, not the aimed block's face. The read is a 4-byte copy the scene image already allows, so no stall |
| 132 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --pond 2 --frames 120 --user <fresh dir> --shot <png>`, then `--cam 0,-60,0,0,256 --frames 60 --user <same dir>` | 0 | `[v1] pond: 41 cells of surface water at y=250 in a 5-block square`; `[v1] liquid: layer 35 for 'water' shows its preset's first frame`, `layer 20 for 'lava'`, `[v1] liquid: 2 layer(s) from their presets`, `[v1] liquid: 'surface_water' draws layers 35 35 35 35 35 35`. The pond in the second shot has mean colour `77,96,238` -- the water preset's blue, not the shipped still. Acid keeps layer 0 because that layer is the array's shared fallback (18 unnamed faces draw it too), so it is named and skipped rather than painted |

What these runs do not show: the wand's ghost. `draw_wand_ghost` now draws one box a cell through
the same helper, but no V1 input path picks the wand up, so nothing calls it -- `docs/archive/v1-gaps.md`
keeps that in its "rules with no caller" table, and the tool is P4's work.

| # | Check | Exit | Result |
|---|---|---|---|
| 133 | `scons v1 v1release`, `scons gates`, `bin/run_tests.exe`, `scons docscheck` | 0 | `scons gates` was red on a file that arrived at 501 lines (`src/client/render/vk_ui_device.cpp`); one `std::printf` was re-wrapped and it is 500. Then the size, portability, engine-free, res-path and docs checks pass, and the suite passes |

## P2: one model pipeline

Two halves, one build. The mob half reads the OBJ's `vt` and the model's own PNG; the player half
bakes `player.glb` into a table at build time and draws the body from it.

| # | Command | Exit | Proves |
|---|---|---|---|
| 134 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --mob goblin --cam 90,40,0,0,70 --frames 60 --user <dir> --shot <png>` | 0 | `[v1] mob: Goblin.obj -- 11 parts, 180 triangles ...` then `[v1] mob: Goblin.png 64x64, 180 of 180 triangles take its texel`: every triangle's uvs resolved and its colour is the PNG texel under the triangle's centre. The crop at 4x shows the goblin's greens, olive and brown together, where the old draw was one flat tint a part. One texel a triangle, not per-pixel sampling: the overlay's triangle path takes one colour |
| 135 | `py -3 tools/bake_player_model.py` twice, then `bin/vulkan_v1_release.exe --stream --novsync --novalidation --player --third-person --cam 0,-5,0,9,2 --frames 60 --user <dir> --shot <png>` | 0 | The tool writes `src/render/player_model.hpp` from `assets/models/player.glb` and prints one line a part; two runs gave the same file (`md5 73502fd8...`). The run prints `[v1] body: player.glb's 6 parts, walk 0.00, phase 0.00, punch 0.00, held 1, at 0.00,0.00,0.00`, and the picture shows head, torso, two arms and two legs at the model's own boxes -- 2.0 blocks tall, head 0.5, torso 0.5 wide, arms and legs 0.25 -- instead of the hand-typed 1.8-block rig |
| 136 | `scons v1 v1release`, `scons test`, `bin/run_tests.exe`, `scons gates` | 0 | The build links the new `src/client/mobs/vk_mobs_skin.cpp` and the generated header with no new warning. Suite `1354 of 1354 passed, 2,251,656 assertions` -- three more cases, the OBJ's `vt` ones. The gates pass |

What P2 does not close: the two clips. `Idle.anim` and `Run.anim` are Godot binary resources, so the
pose is still `mob_rig`'s cosine and `walk_swing`'s blend, not a sample of the clips' keys; the
goblin's colour is one texel a triangle, not a textured triangle path; and the `.mtl` files are
still not read.

## P3: the rotated UI quad and depth in the post chain

The scene pass now ends with its depth image in `DEPTH_STENCIL_READ_ONLY_OPTIMAL` and sampled, the
post chain binds it at `scene_depth` (binding 3), and `anime.frag` inks a depth jump across a
silhouette as well as a colour band. The UI batch gained `add_icon_quad`: a textured quad at four
given corners, which the thrown icon turns about its middle.

| # | Command | Exit | Proves |
|---|---|---|---|
| 137 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --effect anime --player --third-person --cam 0,-5,0,9,2 --frames 60 --user <dir> --shot <png>` | 0 | `[v1] post: 1 passes -- anime` and `[v1] anime: depth ink on, near 0.10 far 2000.00, edge 0.080`: the chain has a real depth view, not the 1x1 blank, and validation reports nothing. The crop shows the body's silhouette and the terrain's block edges carrying dark ink lines |
| 138 | 600 frames of the same view with and without `--effect anime`, then `bin/vulkan_v1_release.exe --stream --novsync --novalidation --player --press Q --frames 300 --user <dir> --shot <png>` | 0 | Cost, from the run's own report: `gpu 0.11 ms avg` without the pass, `gpu 0.16 ms avg` with it, same view and frame count. The throw run prints `[v1] icon throw: layer 33 from slot 0, 1 piece(s) in the air` and then `[v1] icon throw: piece at -0.03 rad, 32.0 px` -- a turn reached the batch through `add_icon_quad`. A still has not caught the piece at a large angle: its arc is about 0.2 s and a `--fps-cap` run with `--shot` exits 4 with no message |
| 139 | `scons v1 v1release`, `scons gates`, `scons test`, `bin/run_tests.exe` | 0 | The build links the new depth path with no new warning; the five gates pass; the suite is `1354 of 1354 passed, 2,251,656 assertions` (no test covers the Vulkan pass, so the runs above are its evidence) |

## P4: the rest of the behaviour

Six rows from `docs/archive/v1-gaps.md`'s P4 list, one build, one run a row: the far-hole fill, the route's
give-up, the loot errand, the footfall and positional audio, the debug readouts, and the navigation
trace that was the tree's one `not started` row.

| # | Command | Exit | Proves |
|---|---|---|---|
| 140 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --far-hole --far --cam 0,-20,0,0,70 --frames 60 --user <dir> --shot <png>` | 0 | `[v1] far hole: 493 px band filled, far plane 2304.00, fog 0.15 0.32 0.65`; a run without the flag prints `[v1] far hole: off`. The fill is one world quad at 0.9 of the far plane, hinged at the eye's height from the horizon down, drawn into the overlay's world batch after the sky. The same camera without it reads as sky continuing under the terrain strip; with it the band is a darker slab, so the pass is asked for by `--far-hole` alone and the row stays open on its colour |
| 141 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --player --press W --cam 270,0,0,0,0 --mob goblin --frames 60000 --user <dir>` | 0 | `[v1] route: goblin gave up after 3.0 s, 7.6 blocks gained, reason 'no progress in 3 s' (1 this run)`: the give-up clock is `RouteGiveup` in `src/engine/mobs/mob_route.cpp`, three seconds without closing the gap drops the route and refuses the same head for two. No give-up in a 400-frame run: the clock counts 20 Hz ticks |
| 142 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --player --mob goblin --mob-kill --mob-spawn --frames 90000 --user <dir>` | 0 | `[v1] mob: goblin died at 3.50,245.02,0.50 -- 2 loot drops`; `[v1] loot: goblin walks 1.00 blocks by its route to the pile at 3.84,245.59,0.48`; `[v1] loot: goblin walked 0.66 blocks to the pile and took 4 item(s)`; `[v1] mob: goblin looted 4 pebble`; `[v1] mob: goblin throws the pebble back`. The walk is a route from the shared field, and the take still goes through `core/mob_loot`'s two reaches. A pile more than 2.0 blocks away is ignored (`goblin_config.hpp`'s `kLootIgnoreReach`), so a drop beside the body is the case a run shows |
| 143 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --player --press W --cam 270,0,0,0,0 --mob goblin --frames 40000 --user <dir>` | 0 | `[v1] audio: 1 steps, 0 sounds played, clop at 0.35 of full`: the footfall clock fires on each leg's plant, and `sounds played` is 0 only because no run opens the device (`--audio`). The sound goes out through `play_at` from the feet, and the edit path's own sounds now do the same from the cell they changed. This run is also what found the body's walk: `body->velocity()` reads 0 while the sim walks, so the pose and the footfall read the ground the feet cover over a quarter second |
| 144 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --frames 60 --debug-screen --user <dir> --shot <png>` | 0 | `[v1] locks: 139 waits, 7244 us worst` in the run log, and the P page's `Locks:` row reads `128 waits, 8121 us worst` in the picture instead of `-`. `[v1] monitors: Proc and Mem print a dash -- debug/system_stats* is not in V1's link (SConstruct shared_sources); the page says so` is the other two rows' reason |
| 145 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --mob goblin --chunk-borders --frames 120 --user <dir> --shot <png>` | 0 | `[v1] nav trace: goblin mode 'wandering', 0 cells left, head 0,0,0, still 0.1 s in 3,245,0`: the trace is `src/client/mobs/vk_nav_trace.*`, a breadcrumb a frame off the crowd's own feet plus the route's cells left and its head. The amber wire boxes draw through the marks path, capped at 64 cells |
| 146 | `scons v1 v1release`, `scons gates`, `scons test`, `bin/run_tests.exe` | 0 | One build for the whole batch, after five agents wrote to disjoint files; the five gates pass; the suite is `1355 of 1355 passed, 2,251,656 assertions` |

What P4 does not close: the far-hole fill's colour (the slab of run 140), the `Proc` and `Mem` rows
(their reader is `src/debug/system_stats.hpp` and the platform twin is not in V1's link), a body's
name and state on its F3 row (the crowd keeps them private, so the rows say the index and the
distance), and the trace's `replans` and reason words (V1's `Body` has neither). The items were
written by five agents in parallel and the build found no error in any of them.

## P5: the first move, the cloud mask

The phase's first step is the one that does not need the Godot build shut: the last file V1 linked
from the Godot directory moves out of it. The Godot directory's `cloud_layer_generation.cpp` is now
`src/render/cloud_layer_generation.cpp`, with its constants in
`src/render/cloud_layer_generation.hpp`; the half that speaks in Godot vectors
(`MeshData`, `GeneratedLayer`, `build_cloud_mesh`) stays where the extension uses it.

The one change inside the file is the hash. It used to include godot-cpp's header of template
hashes for `HashMapHasherDefault::hash(Vector3i)`; that function (three
`hash_murmur3_one_32` rounds and one `hash_fmix32`) is now copied into the file, verbatim, so the
bytes of the mask cannot move.

| # | Command | Exit | Proves |
|---|---|---|---|
| 147 | `scons v1 v1release`, then `bin/vulkan_v1_release.exe --stream --novsync --novalidation --frames 30 --user <dir>` | 0 | `[v1] clouds: 80196 of 262144 texels covered at 512 px, height 408, span 3072` and `[v1] clouds: 80196 covered, 57192 quads (41336 walls), 228768 vertices` -- the same three numbers the record has from before the move, so the copied hash is the engine's |
| 148 | `scons extension`, `scons gates`, `scons test`, `bin/run_tests.exe` | 0 | The extension still builds with the moved header: `cloud_layer.cpp` and `cloud_layer_mesh.cpp` recompile against `src/render/cloud_layer_generation.hpp` and the debug DLL links. The five gates pass, the suite is `1355 of 1355 passed, 2,251,656 assertions` |

Not done, and it is the rest of P5: deleting the scenes, `project.godot`, the adapter tree and the
`scons extension` target. That waits on the two checks the phase is gated on -- P0's step 8 at the
keyboard and a save written by the last Godot build opening in V1 -- because both need the build
this move has just kept alive.

### The two checks P5 was gated on

P5's deletion waits on two facts: a save the last Godot build wrote opens in V1, and a session in
V1 survives a quit and a reload. Both are file-level facts, so both were checked with runs rather
than with the keyboard.

| # | Command | Exit | Proves |
|---|---|---|---|
| 149 | `bin/vulkan_v1_release.exe --stream --novsync --novalidation --frames 200 --user <copy of %APPDATA%/Godot/app_userdata/Farlands/chunks> --genstats` | 0 | `[v1] save: opened world.meta version 3` and `[v1] save: 5 edit maps, 11 files in user://chunks`: the world metadata the Godot build wrote parses in V1, and five of the six saved chunk edit maps were in memory. The blocks in those maps were not looked at, and the sixth chunk's map was not streamed in 200 frames |
| 150 | `--pond 2` on a fresh `--user` dir, then the same dir twice more without it | 0 | Run 1: `[v1] pond: 41 cells of surface water at y=250 in a 5-block square`, `[v1] save: 4 edit maps, 6 files in user://chunks`, `flushed to <dir>/chunks`. Run 2: `[v1] save: opened world.meta version 3`, `4 edit maps`. Run 3: `[v1] pond: 0 cells of surface water` -- the cells run 1 wrote are already water, so the quit kept them and the reload found them. Runs 1 and 2 at one camera differ in 1542 of 746496 pixels, the same mean colour |

## The Continue crash: a stale scene pass after a resize

The owner's window crashed when CONTINUE was pressed, and only after maximizing the window. Eight
minidumps in `%LOCALAPPDATA%\CrashDumps` (11 December 23:40 to 12 December 16:10) are the same
fault: an access violation in `nvoglv64.dll` at the same instruction, reading through a null
pointer. The stack, read out of the dump with `dbghelp` against the release build's own `.pdb`, is
`vk1::run` -> `draw_full_frame` -> `draw_world_passes` -> `Viewmodel::draw` ->
`vk1::detail::viewmodel::create_pipeline` -> `vkCreateGraphicsPipelines`.

The cause: `FramePasses::scene_pass` was captured once, at startup, from `Context::scene_pass()`.
A resize -- maximizing the window is one -- rebuilds the swapchain and the scene render pass, so
that captured handle names a destroyed pass. The hand is the only pass whose pipeline is built
lazily, on its first draw, which is the frame after CONTINUE; every other pass builds its pipeline
at startup. So the hand was the first pipeline created against the destroyed pass, and the driver
faulted reading it.

The fix: `draw_world_passes` reads `context.scene_pass()` at draw time (the field is gone), and
`Viewmodel::draw` rebuilds its pipeline when the pass it was built against changes.

A second bug on the same path: `Viewmodel::create` destroyed the descriptor set layout right after
creating the pipeline layout, with a comment claiming the set keeps its own reference. It does not;
the set layout must live as long as the layout. It is now a member and is destroyed with the layout.

`--resize-after N` is new: it asks the window for 1600x900 after N presented frames, so a run can
take the swapchain rebuild a person takes by maximizing.

| # | Command | Exit | Proves |
|---|---|---|---|
| 154 | `bin/vulkan_v1_release.exe --launcher --launcher-start 30 --player --edit --resize-after 5 --frames 60`, with a temporary print of the pass handle | 0 | `[v1] window: asked for 1600x900 at frame 5`, then `[test] scene pass changed: 000001DAB60E6B50 -> 000001DAB60E5F50`: a resize replaces the scene pass, so a handle captured at startup is stale |
| 155 | `bin/vulkan_v1_release.exe --launcher --launcher-start 30 --player --edit --resize-after 5 --frames 200` | 0 | The resize happens before CONTINUE, the hand's pipeline is built after it, and the run reaches 200 frames |
| 156 | `bin/vulkan_v1_release.exe --launcher --launcher-start 1 --player --edit --resize-after 5 --frames 200` | 0 | The hand's pipeline exists before the resize and is rebuilt after it; the run reaches 200 frames |

What these runs do not prove: the crash itself did not reproduce on this machine, before or after
the fix -- the freed pass's memory stayed readable here. The fix is the dump's stack plus the
handle change run 154 prints.

Closed on 14 December: every pass that draws into the scene target now follows the pass, and a resize
no longer moves it at all -- a render pass names attachment formats and a sample count, not a size,
so the scene pass and the present pass are kept across a resize and rebuilt only when the format or
the sample count changes. Each of sky, clouds, overlay, chunk, water and the far field keeps the pass
it was built against plus a `Context::scene_pass_generation()`, and `draw_world_passes` calls
`sync_scene_pass` on each before it draws; a stale handle is therefore impossible rather than
tolerated. The runs that moved the pass on purpose are 177 (MSAA) and 180 (a resize).

## The chunk LOD: four runs

| # | Command | Exit | Proves |
|---|---|---|---|
| 157 | `bin/vulkan_v1_release.exe --novsync --novalidation --stream --chunks 32 --frames 4000` | 0 | `1,291 -> 171 draw calls` and `2.86 M -> 0.93 M triangles` at rd 32; `1.19 -> 0.63 ms` mean and `gpu 0.55 -> 0.29 ms`, against the game's 229, 1.40 M and 0.83 |
| 158 | the same at `--chunks 8` and `--chunks 16` | 0 | rd 8 `0.36 -> 0.55 ms` (106 draws) and rd 16 `0.54 -> 0.59 ms` (128): the manager's LOD sweeps cost 0.19 ms where there is little geometry to save |
| 159 | `--novsync --novalidation --stream --chunks 32 --fly --frames 20000` | 0 | flight `1.46 -> 0.82 ms` mean, worst `75.04 -> 35.03 ms`, frames over 33.3 `5 -> 2`; a per-second worst of 15 to 37 ms says the upload hitches are smaller, not gone |
| 160 | `--novsync --novalidation --stream --chunks 32 --clock 1 --frames 30 --shot lod.bmp` | 0 | `[v1] shot: ... 1152x648`; the picture shows terrain, trees, clouds and the hand with no gap at a tier boundary (one still is not a seam test) |
| 161 | `--novsync --novalidation --stream --chunks 32 --nocull --frames 900` | 0 | `482 surfaces, 482 draw calls, 2,388,424 triangles` and no `cull:` line: the A/B pair works. Before the fix the same run drew 171 |
| 162 | the same without `--nocull` | 0 | `171 draw calls, 932,734 triangles`, `cull: 311 of 482 (64.5%)`; the two runs are now different pictures of the same world |
| 163 | `--novsync --novalidation --stream --chunks 16 --frames 1200` | 0 | `cull: 223 of 351 (63.5%), 128 drawn`, `0.47 ms`: the bend's wiring costs nothing when it is off |
| 164 | the same with `--chat-line "/squish 0.7" --chat-after 120` | 0 | `World bend 0.70 (on)` then `cull: 193 of 351 (55%), 158 drawn`, `0.56 ms`: 30 surfaces the curve pulls into view are no longer culled |
| 165 | `--stream --chunks 16 --chat-line "/squish 0.7" --chat-after 60 --clock 1 --frames 90 --shot bend.bmp` | 0 | the picture shows the ground curving to the horizon with no sky gap at the ring's edge; one still is not a full sweep of the effect |
| 166 | `--stream --chunks 8 --nocull --frames 200`, then the same `--user` dir without the flag | 0 | `saved look ..., culling 1` and `313 draw calls`; then `106 draw calls`, `cull: 207 of 313`. The flag changes its own run only and is not written back as a setting |
| 167 | `--novsync --novalidation --stream --chunks 16 --frames 600` | 0 | `128 draw calls`, `cull: 223 of 351`, `0.89 ms`: the water now records in its own second pass, after every opaque surface and back to front from the eye. The geometry and the counts are the same as before the change, and no picture yet shows the blend itself |
| 168 | `--stream --chunks 16 --find-water --cam 0,-20,396,152,206 --clock 1 --frames 60 --shot water.bmp` | 0 | `[v1] shot: ... 1152x648` and `[v1] water: surface at 396,200,152`: the shot missed the lake (the camera ends up above it), so the water's blend is still unconfirmed by an eye |
| 169 | `--novsync --novalidation --stream --chunks 32 --frames 4000` | 0 | `171 draw calls, 932,734 triangles` (the same geometry as before the upload change, so the arena is correct) at `0.58 ms`, and `filled 23968 chunks in 2045 ms (11722 chunks/s)` against the game's 11,517 |
| 170 | `--novsync --novalidation --stream --chunks 32 --fly --frames 20000` | 0 | `0.60 ms` mean (was 0.82), `11 of 20000` frames over 16.7 ms (was 42), `0` over 33.3 (was 2), worst 32.65 ms: the staging allocation and copy are off the frame thread's path |
| 171 | `bin/vulkan_v1_release.exe --export-codes` | 0 | `crosshair FC-AETYI-A6IAB-SAAAA-AAAAC-YALEA-AAAB7-77777-77777-74 (26 bytes)`; `outline FO-AEAQU-ADEAA-KAAHQ-AMQAB-4AAUA-AFAAM-QAGIA-AAAAA-74AAA-AH7 (30 bytes)`; `crosshair imported, 16 rows`; `outline imported, 16 rows`; `cross length back at 9 yes, outline thickness back at 0.10 yes`; `round trip -- matches` |
| 172 | `bin/vulkan_v1_release.exe --shift-demo` | 0 | `177 from data/block_definitions.json`, then `shift-move: stone x64 slot 0 -> pack, 0 left`, dirt 32, grass 12, sand 6 the same way, and `shift-drag: 3 slot(s)`. The names are the registry's, so the table has to be read before the pack is moved |
| 173 | `bin/vulkan_v1_release.exe --skin-tools-demo` | 0 | `skin paint: canvas head front 8x8 at 8,8 of a 64x64 image, tools draw, fill and box`; `draw radius 0 painted 2 texels in 1 stroke`; `box 3x2 painted 6 texels`; `fill painted 62 texels of the face, corner now 188,152,120,255`; `undo restored the fill, corner back to 135,182,16,255`; `palette head 135,156,47 after the edits, 2 strokes held` |
| 174 | `bin/vulkan_v1_release.exe --brief43-demo` | 0 | `gallery cards: 12 cards on 3 columns of 96-unit cards, each a lit cube; card 1 at 100,0; a click at 98,2 picks -1 (the gap), at 102,2 card 1 (block 2)`. The cards' pixels are unproven: no page calls `draw_gallery` |
| 175 | `--novsync --novalidation --stream --frames 60 --menu --shot settings_page.bmp` | 0 | `Proc: 82 %`, `Mem: 607 MB`, `monitors: proc 82 %, mem 607 MB (this process, over 100 ms)`; the picture is the Settings page with each category over its plate, and the heading's export and import icons drawn like reset. The plate's own edge is hard to see against the panel in the shot |

## Phase 2: the Render page's rows, the pass rebuild and the mob light (14 December)

The Render page's three texture rows and MSAA now reach the live objects, the scene pass follows a
sample-count change, and a mob's parts take the light of their own cells. Each run is
`--novalidation --stream` with its own `--user` directory unless the row says otherwise.

| # | Command | Exit | Proves |
|---|---|---|---|
| 176 | `--frames 60` | 0 | `[v1] mipmaps: on, bias 0.10 (chain 5 levels)`: the block array carries a full chain (16, 8, 4, 2, 1) and the sampler reads it |
| 177 | `--frames 40 --set msaa_3d=2` | 0 | `[v1] msaa: 4 samples`, then one `[v1] pass: rebuilt after the scene pass changed (...)` each for sky, clouds, overlay, chunk and water, and 40 frames presented: the scene pass is the multisampled one with a resolve into the post chain's source |
| 178 | `--frames 40 --set compression_enabled=1` | 0 | `[v1] compression: on (BC1, 3 levels)` with the chain on; a run with Mipmaps off reports `BC1, 1 levels`, because a block-compressed image may not have a level under its 4x4 block |
| 179 | `--frames 40 --set mipmaps_enabled=0 --set mipmap_bias=2` | 0 | `[v1] mipmaps: off, bias 0.00 (chain 3 levels)`: the sampler's `maxLod` is the level that makes the bias unread, and the slider's value is stored for the next toggle |
| 180 | `--launcher --launcher-start 1 --player --edit --resize-after 5 --frames 200` | 0 | `[v1] window: asked for 1600x900 at frame 5` and `ran 200 frames ... 6.04 ms avg`: a resize keeps the pass, so there is no rebuild line after it and no stale handle (run 156's crash shape) |
| 181 | `--pond 4 --frames 400` | 0 | `[v1] pond: 209 cells of live water at y=250`, `[v1] liquid: layer 35 frame 1 of 32, 2 copy, 0.667 ms`, and the sim's `48 ticks, 2216 cells ticked`: the strip steps through the array's own layer write, so its mips move with it |
| 182 | `--player --mob goblin --frames 300` | 0 | `[v1] mobs: per-part cell light + face shade (11 parts, 2 cells)`: a body's parts read their own cells' light instead of one light for the whole body. The picture was not looked at |
| 183 | `--far --frames 120`, then `--far-hole --frames 60` | 0 | `[v1] far: 289 tiles ... 4 draw calls`; `[v1] far hole: off` with the mode alone. `--far-hole` prints `far hole colour: far tier fog 0.70 0.80 0.95 -> screen 0.86 0.88 0.90 (ACES tonemap, sRGB encode); frame fog 0.15 0.32 0.65` and `493 px band filled`. A `--shot` of `--far` WITH the fill on shows a pale band across ground the tiles draw green, so the fill stays opt-in |

## Phase 4: the makers on screen (14 December)

The Tools page and the three makers it opens are screens now: the Skin Maker paints and saves a
PNG, the block maker paints a block face and saves a texture pack, and the Liquid Lab draws,
regenerates and saves its strip. Each run is `--novalidation` with its own `--user` directory
unless the row says otherwise. The headless demos are the proofs of the files; the pictures are
the proofs of the pages.

| # | Command | Exit | Proves |
|---|---|---|---|
| 184 | `--skin-maker-demo` | 0 | `[v1] skin maker demo: painted 1 texel(s), 1 stroke(s), tool 'draw'`; `wrote user/skins/v1_maker_demo.png, read back 64x64, texel 9,9 188,152,120,255 against 188,152,120,255`. The new PNG writer's file is a skin the reader opens |
| 185 | `--block-painter-demo` | 0 | `canvas 16x16 'painter_demo', tool draw, 8 swatches`; `draw painted 2 texels in 1 stroke, undo depth 1`; `box 3x2 painted 6 texels, undo depth 2`; `fill painted 254 texels ... depth 3`; `undo restored the fill ... depth 2`; `saved user://packs/v1paint/assets/textures/painter_demo.png (W16 x H16) and user://packs/v1paint/pack.json`; `reloaded 16x16 ... same: yes` |
| 186 | `--liquid-lab-screen-demo` | 0 | `31 rows, panel 1060x596 at 46,26, rows column 305x517, pitch 40`; the three previews at their `layout_of` placements; `strip 16x16, 32 frames, digest 9aa749ea72cf2b6a`; `after frame 31 comes 1`; `saved user://liquids/water_anim.rgba (32800 bytes) and user://liquids/water_anim.json (533 bytes)`; `Live: the strip's 16 px goes into the world's 16 px layer` |
| 187 | `--stream --chunks 4 --skin-maker --shot p4-skin.bmp --frames 90` | 0 | the picture: the head's front face as a 16x16 texel canvas with its grid, the eight swatches, the seven rows (`Colour: skin`, `Show grid: On`, `Dark mode: Off`, `Undo: 0 steps`, `Save`, `Load`, `Done`), and the gallery's two cards, each a saved skin drawn as the game's player body (`v1_maker_demo`, `skin`) |
| 188 | `--stream --chunks 4 --block-maker --shot p4-block.bmp --frames 90` | 0 | the picture: the block cards with the picked one in white, the painted cube, the 16x16 face canvas with its texel grid, the eight swatches, `Tool: draw`, the noise slider, and Undo / Grid / Save / Load. `[v1] block painter: block 1 'stone' seeded 16x16 from assets/textures/blocks/stone.png` in the log |
| 189 | `--stream --chunks 4 --liquid-lab --shot p4-liquid.bmp --frames 90` | 0 | the picture: the panel's 21 slider rows with their knobs, the LIVE and TILED 3x3 previews of the generated water strip, the SHEET, and the eight thumbnails. The first attempt sampled every 2 px and only the LIVE preview survived: the batch holds 8,192 quads and the later previews fell past the cap. The sample is 5 px now, with a budget guard |
| 190 | `--stream --chunks 4 --tools-page --shot p4-tools.bmp --frames 90` | 0 | the picture: the Tools page's four rows -- Block Maker, Skin Maker, Liquid Lab, Spawn a Goblin -- with `Escape closes` under them. The first block-maker shot was also a lesson: the page is taller than 648 px at the HUD's scale, so it now shrinks to fit instead of standing off the screen's top edge |

## Phase 5: the settings file and the panel (14 December)

The shader stack's rows are in `user://settings.cfg` now, in the game's own `[shaders]` shape, and
`--press F3` opens the panel. Each run is `--novalidation` with a `--user` directory of its own
unless the row says otherwise.

| # | Command | Exit | Proves |
|---|---|---|---|
| 191 | `--stream --chunks 2 --frames 60 --press F3 --shot <bmp>` | 0 | `[v1] press: F3 held` then `[v1] debug: panel open`, and the picture shows the panel's GENERAL, PERFORMANCE, SPECS and MOBS columns over the world: F3's read of the window now also reads a virtual key, so an injected press reaches it |
| 192 | `--stream --chunks 2 --frames 10 --set fps_cap=2 --shot <bmp>` | 0 | `[v1] settings: fps cap 2` and `[v1] shot: <bmp> 1152x648 B8G8R8A8_UNORM`: a capped run still writes its picture, so the gap page's exit 4 is gone (it was recorded before the shot path paced through the cap) |
| 193 | `--stream --chunks 2 --frames 30 --set anime_flatten=0.5` | 0 | `[v1] settings: anime_flatten = 0.50 saved for the shader stack`; the file's block holds `anime_anime_flatten=0.5` beside `shader_anime_on=0`. `--set` reaches a shader's own param now, which it could not before: the param lives on that shader's detail page, outside the page loop `set_number` and `set_value_from_text` walked |
| 194 | the same directory, `--frames 20 --set shader_anime_on=1` | 0 | `[v1] settings: 52 shader rows restored, 0 unknown`, and the file still says `anime_anime_flatten=0.5`: what was written back is the restored row, not the 0.8 default |
| 195 | the same file hand-edited to `anime_anime_flatten=0.9`, `--frames 25 --set shader_anime_on=0` | 0 | `52 shader rows restored, 0 unknown`, and after the save the line reads `anime_anime_flatten=0.9`: the value came from the block, through `clamp_to_row` |
| 196 | `--shot a.bmp --shot-alt b.bmp`, one process, one world | 0 | `tools/bmp_diff.py` over the pair: 0 of 746,496 pixels differ, so the shot and the alternate shot describe the same frame |
| 197 | `scons test`, then `bin/run_tests.exe` | 0 | 1,369 cases, 2,251,656 assertions, 0 failed: the block's codec round-trip, the file's section skip and the tools page's four answers |
| 198 | `--settings-demo` | 0 | `prediction 3 rows, 3 applied, 0 not applied` and `measured 3 rows, 3 applied, 0 not applied -- matches`; then `skin_noise (gui/skin_noise) is not applied in V1` and `53 of 54 stored rows have a hook in V1` -- the three makers' rows are in the store and two of them have a hook |
| 199 | `--stream --chunks 2 --frames 20 --set distance=12` in a fresh `--user <dir>` | 0 | `[v1] settings: saved look 0.0030, culling 1, noise 25, far field 0, 3 stored rows`, and the file holds `gui/skin_dark_mode=0` and `gui/block_noise=0`: a save reads the makers' screens into the store before it writes |
| 200 | the same file hand-edited to `gui/skin_dark_mode=1` and `gui/block_noise=40`, `--frames 25` | 0 | `[v1] settings: skin maker dark mode on`, `[v1] settings: block maker noise 40`, `3 of 3 saved rows applied at startup`: the two hooks put the file's values into the screens |
| 201 | the same directory, `--frames 60 --skin-maker --shot <bmp>` | 0 | `[v1] settings: skin maker dark mode on`, and the picture shows the maker's panel black with `Dark mode: On` on its third row: the stored value reached the screen, not only the log. A later save (`--set distance=13`) keeps `gui/skin_dark_mode=1` and `gui/block_noise=40` |

## Phase 6: evidence (14 December)

The launch loop's by-hand walk and the two Godot-side checks (a V1 save opened in Godot, and a
fresh A/B baseline) have not run: the Godot build is not on this machine, and a walk through the
game needs a person at the mouse. What V1 itself can show is below.

| # | Command | Exit | Proves |
|---|---|---|---|
| 202 | `--stream --chunks 4 --pond 2 --frames 3000` started in the background, with `user://chunks` counted once a second | 0 | the play-time flush writes while the run is alive: the chunk files went 1, 5, 6 in the first seconds and `[v1] save:` had not printed yet, then the exit save left 10. The interval is `WorldUpdater::flush_dirty`'s (`core/frame_budgets.hpp:364`, 5 s), reached from `update` every frame |

## The pose adjuster (14 December)

| # | Command | Exit | Proves |
|---|---|---|---|
| 203 | `--stream --chunks 2 --frames 40 --press F12` | 0 | `[v1] viewmodel: pose adjuster up, mode ARM -- ARM: rot 10.0,-16.0,0.0 \| scale 1.17 \| pos 1.41,-0.10,-1.59`: F12 reaches the adjuster through the HUD's virtual key, the panel's own readout is the line it draws |
| 204 | the same with `--press 2 --press Up --frames 60 --shot`, and the picture opened | 0 | `field 2 of 7`, then the readout's Y rotation moving from -16.0 to -15.0 -- one press is one degree -- and the shot shows the two lines under the FPS counter: `Pose adjuster (F12 closes): 1-7 field, Up/Down change, B mode` and `ARM: rot 10.0,-15.0,0.0 \| scale 1.17 \| pos 1.41,-0.10,-1.59` |

## The body at the game's own scale (14 December)

| # | Command | Exit | Proves |
|---|---|---|---|
| 205 | `py -3 tools/bake_player_model.py`, then `--stream --chunks 4 --player --third-person --frames 60 --shot` | 0 | The bake prints `pivot (-0.309375, 1.35, 0.084375) box (-0.084375, -0.675, -0.1125) .. (0.084375, 0, 0.1125) blocks` for an arm and `1.800 blocks tall (0.0..1.8)`: the glb read at the game's 0.05625 blocks a unit, so the neck and both shoulders are at 1.35 and the shoulders 0.309375 out, where Godot draws them. The run still prints `[v1] body: player.glb's 6 parts ...` and the shot shows the body standing on the ground at its new height. `run_tests.exe` 1,370 cases, 2,251,656 assertions, 0 failed, with the marker table now read off the body's own pivots |

## The head's look and the slim arm (14 December)

Three things the body got wrong, all in the boxes rather than in the numbers they come from:

- The yaw. `vk_player_body_geometry.cpp` turned a box about +Y the way Godot's own basis does, so a
  positive yaw moved the model's front toward -X while V1's camera yaw -- and `mob_head.hpp`'s
  `turn_yaw`, and `render/pose_marker.hpp`'s `world_pivot` -- move it toward +X. The head looked one
  way and the player the other, and the markers sat on the mirror side of the shoulders. `place` now
  turns the way V1 measures yaw, and the two angles that come from the game's own code (the chest's
  twist and the strike's lateral yaw) are subtracted instead of added.
- The head's `Turn` was written with four numbers where the struct has five, so the hit's lean landed
  in the body-turn slot and the head never leaned: a hit twisted the head off its shoulders.
- The arms' skin islands were the CLASSIC ones, 4 texels square. `player.glb`'s arms are 3 wide
  (a slim body), so a slim skin's front and back islands are 3 wide and its sides 4: the four islands
  run 4+3+4+3 from 40, not 4+4+4+4 to 55, and the left arm's live at 32..45 rather than in the empty
  48..63 block.
- The head did not ride the body. Its box-turn was 0, so the head stayed at the body's UNTURNED
  spot and swung there while the torso and arms turned under it -- a head turning about its own
  point instead of about the neck it shares with the torso. The game is the hierarchy: the
  controller turns the model's pivot by the body's yaw (`player_controller_input.cpp`) and the head
  is outside `ChestTwist`, so the head now rides the body's turn and its own yaw is only the gap to
  the look (`vk_player_body.cpp`).

| # | Command | Exit | Proves |
|---|---|---|---|
| 206 | `--stream --chunks 4 --novsync --novalidation --player --third-person --press F5 --cam 90,0 --frames 50 --shot <bmp>`, and the same at `--cam 0,25` in both views | 0 | The front view at a quarter turn still shows the head's face and the torso's front, which the mirrored turn cannot: the body and the head now face where the look ray points. The zoom shows the arms' sleeves reading one island a face with no bleed from the next, and the head sitting on its neck. `assets/textures/skin.png` was measured first: its arm tops are 3+3 painted texels at 44 and 47 and its arm sides end at 53 |
| 207 | `--stream --chunks 4 --novsync --novalidation --player --third-person --cam 0,-8 --frames 60 --shot <bmp>`, and the same run without `--third-person` at `--cam 0,-3` | 0 | The projection is the game's own field of view now. `Main.tscn` gives its `Camera3D` `fov = 81.7`, and with Godot's default `keep_aspect` (KEEP_HEIGHT) the docs measure that angle VERTICALLY; V1 drew a vertical 70. The third-person shot shows the body four blocks back smaller in the frame and the horizon lower in the picture than the 70-degree run, and the first-person shot still draws sky, terrain and the hand with no seam |
| 208 | `--stream --chunks 16 --novsync --novalidation --player --third-person --cam 0,-8 --frames 200 --shot <bmp>`, and the same at `--chunks 4` and `--chunks 32 --frames 400` | 0, 0, 139 | The other third-person difference is how far the world is DRAWN, not the camera. V1's `--stream` default is 4 chunks (`world_session_internal.hpp`: `render_distance = 4`), and the game ships Render Distance 32 (`src/ui/settings_table_general.hpp`), so the 4-chunk picture stops at a hard pale edge about 40 blocks out -- the bound the view seems to have. The 16-chunk run prints `filled 6612 chunks ... 5099 resident now` and its shot has the far hills and the fog band in it, which is the game's own third-person depth. 32 chunks printed its lines and ran 30 frames, but the 400-frame run segfaulted (139) after 426,140 `GLFW error 65539: Invalid key -1` lines, so 16 is the distance to recommend until that is looked at |
| 209 | `bin/vulkan_v1.exe --look-demo 0,-10000` and `0,10000`, then `--stream --chunks 4 --novsync --novalidation --player --third-person --cam 0,90 --frames 40 --shot <bmp>`; `bin/run_tests.exe -tc="look*"` | 0 | The only rotation limits the camera had were 89.9 degrees for the mouse (`core/look.hpp`) and 89 for the arrow keys, and the game's own is 90 (`kMaxLookPitch`). The right vector was normalised from the forward one, which is degenerate at the pole and is why the mouse stopped 0.1 early; `camera_axes_raw` now takes it from the yaw (`right = (cos yaw, 0, sin yaw)`, the same direction, already unit), so the clamp is the game's number: the two `--look-demo` runs print `pitch 1.5708 rad (90.00 deg)` and `-90.00 deg`. The `--cam 0,90` shot shows the body from below against the sky, not a black frame, and the five look cases in `bin/run_tests.exe -tc="look*"` pass with no failure |

## Synthetic input (18 December)

`--input seconds,Name[,hold]` and `--pointer seconds,x,y` inject timed key, mouse-button and pointer
state through `Window` (`src/client/platform/vk_input_script.*`); the backends OR it with the device's own
state, so every reader sees it, including the HUD and menus, not only `ActionMap`. The script runs
on the raw platform clock, so it also fires under a pinned `--clock`.

| # | Command | Exit | Proves |
|---|---|---|---|
| 210 | `--stream --chunks 4 --player --validate-strict --input 0.05,F3,0.05 --frames 120` | 0 | `[v1] input: down F3`, `[v1] debug: panel open`, `[v1] input: up F3`: a timed edge reaches the debug key's window read, with strict validation on |
| 211 | `--stream --chunks 8 --player --frames 180 --input 0,W,1.5 --input 0.3,Space,0.2` | 0 | `down W`, `down Space`, `walked 0.38 blocks` and `airborne at 0.00,252.02,-0.38, on_floor=0`: the scripted keys move and jump the body through the same action path as the device |
| 212 | `--pause --vsync --frames 40 --pointer 0.02,576,420 --input 0.05,Mouse:Left,0.05` | 0 | `pointer 576,420`, `down/up Mouse:Left`, then `[v1] tools: the Tools page`: a timed pointer and button click reaches the pause menu's hit test and runs its action |
| 213 | `bin/run_tests.exe --test-case="input script*"` | 0 | 2 cases pass, 31 checks: the CLI parsers accept keys, mouse buttons and pointer moves and refuse malformed specs |

## Flight timing (18 December)

`--fly` now starts its clock only once the run begins measuring -- the streamed world has settled
(or the fixed region has done its two warm-up frames) -- and `--fly-seconds <s>` implies `--fly`,
flies that many seconds of frame time at 32 blocks/s and then closes the run. Both tests below
passed `--validate-strict`.

| # | Command | Exit | Proves |
|---|---|---|---|
| 214 | `bin/run_tests.exe --test-case="flight run*"` | 0 | 1 case, 16 checks pass: the flight waits for readiness, moves 32 blocks a second, stops after the requested seconds and does not move when off |
| 215 | `--stream --chunks 8 --fly-seconds 1 --novsync --validate-strict` | 0 | `[v1] flew 32.1 blocks in 1.00 s (32.0 blocks/s), 458 frames flown, 459 measured, x -> 32.1`: the fixed-duration flight covers 32 blocks and starts only after the fill settled |
| 216 | `--stream --chunks 8 --fly --frames 100 --novsync --validate-strict` | 0 | `[v1] flew 8.6 blocks in 0.27 s (32.0 blocks/s), 99 frames flown, 100 measured, x -> 8.6`: a frame-count flight also begins when measuring starts, so it is no longer diluted by pre-settle travel |

## Scripted menu interaction (batch 12)

`--ui-demo` grew from 29 to 73 checks: the pause column's five entries and their answers, the
Shaders entry and its own per-shader page, the Controls page's armed binding capture, the footer's
focus order and Tab/Space edges, and the menu's frame-cap floor -- all through `Menu`'s own entry
points, no window. The stale predictions it was carrying (4 pages, 71 rows) were corrected to the
merged Settings page's own numbers (3 pages, 80 rows, 49 lines, 5 pause rows).

The pixel goldens below are repeat-run diffs on this machine's GPU, kept local for the reason the
rest of the golden shots are: lavapipe's pixels are not a real GPU's. `--clock 2.5` pins the frame
dt, so a run that starts on a screen (`--pause`, `--menu`) is bit-identical run to run; a run that
opens the menu mid-world is not, because the edge lands on a different frame of world history each
time -- that is the tolerance the budgets are for.

| # | Command | Exit | Proves |
|---|---|---|---|
| 217 | `bin/vulkan_v1.exe --ui-demo` | 0 | `73 checks, 0 failed`: every got/expect pair passes, from the open page's rows and lines through the pause column, both shader pages, the binding arm, the footer edges and the 60 fps floor |
| 218 | `--stream --chunks 4 --player --pause --frames 2000 --novsync --clock 2.5 --validate-strict --shot <bmp> --input 0.5,Down,0.3 --input 0.9,Enter,0.3`, twice | 0 | Down to the pause column's Settings row and Enter opens the page from pause: the two shots are `0 differ (0.00%)`, and against the `--menu` Settings shot the same page reads `14396 differ (1.93%), max channel delta 5` -- the same screen, the run-history noise floor |
| 219 | the same with `--input 0.5,Down,0.3 --input 0.9,Down,0.3 --input 1.3,Enter,0.3`, twice | 0 | Down twice to Shaders and Enter lands on the file's page: `0 differ` run to run, and `28861 differ (3.87%), max delta 30` against `--menu --menu-page 2` -- the shaders page reached by keys is the one the flag opens |
| 220 | `--stream --chunks 4 --player --pause --frames 2000 --novsync --clock 2.5 --validate-strict --shot <bmp> --pointer 1.0,576,420 --input 1.2,Mouse:Left,0.4`, twice | 0 | The pointer path end to end: `pointer 576,420`, `down/up Mouse:Left`, `[v1] tools: the Tools page`, and the two shots are `0 differ` -- a timed click hits the pause column's Tools row and runs its action |
| 221 | `--stream --chunks 4 --player --frames 3000 --novsync --clock 2.5 --validate-strict --shot <bmp> --input 2.0,Escape,0.3 --input 2.6,Down,0.3 --input 3.2,Down,0.3 --input 3.8,Enter,0.3`, twice | 0 | The real path, Escape from the world: all eight key edges print and the run ends on the shaders page, but the two shots differ `19959 pixels (2.67%), max channel delta 5` -- the menu opened on a different frame of world history each run. The tolerant budget for this shape is `bmp_diff.py --max-diff 30000`; the `--pause` runs above are the tight goldens |

CI runs the deterministic halves on lavapipe: `--ui-demo` (run 217) plus a wider strict-validated
smoke -- a mob, the player body, a `--fill-demo` water pour the sim ticks, the HUD and the post
chain (`--cam 0,-89,0,0,254` so the crosshair finds ground) -- and a `--menu --menu-page` frame, in
`.github/workflows/build.yml`'s `v1-linux` job. The pixel diffs stay local, as before.

## Mob crowd cost

The mob system's frame cost, measured on the release build (`scons v1release`) at `--novsync`
throughput in the same streamed scene (`--stream --player --chunks 4`), with `/summon goblin N`
dropped in at frame 60 of 300. The crowd line reports the awake budget the sim actually runs:
24 bodies awake at once regardless of headcount, the rest parked.

| # | Command | Exit | Proves |
|---|---|---|---|
| 222 | `--stream --player --novsync --chunks 4 --frames 300` | 0 | Baseline, no summons: `0.62 ms avg, 13.47 ms worst`, gpu `0.13 ms avg`; `Frame: 0.62 ms` |
| 223 | the same `+ --chat-after 60 --chat-line "/summon goblin 50"` | 0 | 50 bodies: `0.55 ms avg`, mob posing `0.009 ms avg, 0.706 ms worst`, tick `0.006 ms avg`; `crowd: 50 bodies, awake budget 24 ... 0 of 50 asleep` |
| 224 | the same `+ --chat-after 60 --chat-line "/summon goblin 200"` and `"/summon goblin 500"` | 0 | 200 bodies: `0.62 ms avg`, posing `0.020 ms`, tick `0.024 ms`; 500 bodies: `0.75 ms avg`, posing `0.072 ms avg, 6.661 ms worst` (the summon frame's spike), tick `0.054 ms`; one 16.7 ms hitch in 300 frames at 500, none at 200 |

The answer the numbers give: the mob sim is not the frame budget's problem. Five hundred goblins
-- ten times any plausible play scene -- cost about 0.13 ms a frame over an empty world, because
the awake budget holds the sim at 24 bodies and the rest sleep. The 6.7 ms posing worst at 500 is
the summon itself landing in one frame, not steady state.

## Indirect chunk and water draws

The chunk and water passes no longer issue one `vkCmdDrawIndexed` and one 16-byte push per
surface: each visible surface becomes a `VkDrawIndirectCommand` plus a 64-byte parameter entry
(`src/client/render/vk_indirect.hpp`), and one `vkCmdDrawIndirect` per pass draws them all. The vertex
shader has no vertex input state at all -- it reads the surface's slab buffer through the
`slabs[]` descriptor array (set 2 binding 1) and decodes the four streams itself
(`vertex_fetch.glslinc`), which is also the groundwork for GPU-driven culling. The far field
keeps its own pipeline, push block and vertex buffers.

The first version of this fetched through buffer device addresses (`buffer_reference` in the
shader, `vkGetBufferDeviceAddress` on the CPU). Both are legal Vulkan, but the validation
layers crash on them under synchronization validation -- the layer bug is upstream
(KhronosGroup/Vulkan-ValidationLayers#6056, sporadic asserts and segfaults around
`vkGetBufferDeviceAddress`, and gpu_validation.cpp crashes on physical-storage-buffer reads).
Since `--validate-strict` is a CI gate, the pull fetch was rewritten to plain storage-buffer
reads: the device enables Vulkan 1.2 plus `shaderStorageBufferArrayDynamicIndexing`,
`shaderStorageBufferArrayNonUniformIndexing` and `robustBufferAccess`, and needs no
buffer-device-address feature at all.

| # | Command | Exit | Proves |
|---|---|---|---|
| 225 | `--stream --chunks 8 --clock 1 --frames 30 --validate-strict` | 0 | The streamed world under strict validation with the indirect path: no layer errors, 127 surfaces drawn through `vkCmdDrawIndirect` |
| 226 | `--stream --chunks 8 --clock 1 --frames 120 --validate-strict` | 0 | Same, longer: slabs created and retired mid-run while sync validation watched |
| 227 | `--stream --chunks 4 --player --mob goblin --cam 0,-89,0,0,254 --fill-demo --window 320x180 --frames 60 --novsync --validate-strict --shot <bmp>` | 0 | The CI wide smoke's shape locally: water pour through the water pass's own indirect call, mob, HUD and post chain, zero validation errors |
| 228 | `--stream --chunks 8 --clock 1 --frames 90 --novsync --shot <bmp>` vs the same run on the device-address build | 0 | `bmp_diff`: 69 pixels differ (0.01%), max channel delta 11 -- the two fetch paths rasterise the same frame |

## Two frames in flight: investigated, deferred

The frame-object half of the change was built and strict-validated: per-slot command
buffers, fences, acquire semaphores, swapchain image tracking, timestamp ranges,
capture and tile buffers, indirect param/command regions (four descriptor sets), and
retired slab ranges released by frame serial. It compiled clean and the semaphore
graph was correct.

What strict validation then named is the real cost: with two frames in flight the CPU
records frame N+1 while the GPU still executes frame N, so EVERY host-written buffer
the GPU reads becomes a race, not just the frame objects. The per-frame `memcpy`s into
mapped buffers -- the frame environment UBO, the post chain's `params_buffer_[12]`,
skin vertices, mob instances, the overlay's vertex/index pairs, the viewmodel, the UI
batch -- all assume the "one frame in flight" invariant the code comments state, and
the post chain's history ping-pong assumes serial frames outright. Doing it correctly
means duplicating all of that per slot plus `UPDATE_UNUSED_WHILE_PENDING` on every
updatable set and a depth-image layout fix: several hundred lines across ~10
subsystems.

The payoff does not cover it today. GPU frame time is ~0.15-0.2 ms against a ~0.6 ms
CPU frame, and under FIFO present both finish inside one display period anyway -- the
overlap only matters once the GPU is the bottleneck, which is what GPU-driven culling
on the indirect path is for. The frame-object work was reverted rather than shipped
half-correct; the design sketched above is the checklist for when it is worth doing.

## Frame cost vs. render distance (release build)

The CPU-bound claim above was measured at render distance 8; these runs scale it. `--chunks N`
on `--stream` IS the render distance (vk_scene.cpp: `stream_rd = options.columns > 0 ?
options.columns : 32`).

| # | Command | Exit | Proves |
|---|---|---|---|
| 229 | `--stream --frames 90 --novsync --clock 1 --window 1280x720` (rd 32) | 0 | 2.08 ms avg frame, gpu 0.30 ms avg / 0.54 worst; 61% of chunk surfaces culled |
| 230 | `--stream --chunks 48 --frames 90 --novsync --clock 1 --window 1920x1080` | 0 | 12.44 ms avg frame while the mesh queue digests the fill, gpu 0.46 ms avg / 0.86 worst; 67% culled |
| 231 | same, `--frames 400` | 0 | 3.77 ms avg -- **mostly fill samples**, the run ended before steady state; gpu 0.63 ms avg |
| 232 | same, `--frames 2000` | 0 | **Steady state: 912 frames at 1.10 ms avg, gpu 0.68 ms, p95 1.16 ms, 5 hitches**; fill second ran 87 frames at 11.59 ms; whole run 1.45 ms avg |
| 233 | same, `--frames 2000`, in-pass GPU marks | 0 | Settled GPU split: `scene:opaque` 0.47 ms = 71% of the 0.66 ms frame GPU |
| 234 | same at `--window 1280x720` | 0 | `scene:opaque` 0.41 ms at 44% of the pixels -- vertex-bound, not fill-bound |

GPU time grows sub-linearly (0.19 -> 0.68 ms) because culling rejects ~2/3 of surfaces and
only the visible ones draw. The CPU/GPU split is phase-dependent: during the fill the
frame is ~11.6 ms of CPU mesh-queue work with GPU at ~0.44 ms; once settled the frame is
~1.1 ms of which GPU is ~0.68 ms -- the GPU is the majority of a settled rd-48 frame.
Even so the absolute GPU cost stays small: a hypothetical 4x MSAA (~2.7 ms GPU) would
finally make the GPU the bottleneck, but nothing tried so far does.

**Caveat on the timer:** `PerformanceTimer` is cumulative and never resets, so `timings
after the fill` covers the fill alone while `timings for the run` is fill + everything
after -- in a short run the latter is still mostly fill samples. The per-second `1s:`
lines are the clean steady-state signal.

### Where the fill's CPU milliseconds go (run 231's `timings for the run` -- fill-dominated)

Everything except the mesh queue is noise at this scale:

| Section | avg ms | max ms | What it is |
|---|---|---|---|
| `MeshQueueChunks` | 0.07 | 15.2 | `mesh_queue.process` -- the whole chunk rebuild pass; the `MeshPop*` sub-brackets below split it |
| `MeshPopCallback` | 0.006 | 4.44 | Sum of rebuild callbacks in the pass (rebuild_chunk_mesh itself) |
| `MeshQueueOverhead` | 0.007 | 0.39 | Queue bookkeeping around the callbacks |
| `MeshQueueBuilds` / `MeshQueuePops` | -- | 384 | **Counts, not ms**: rebuilds processed and queue pops per frame (avg ~10.5) |
| `ProcessCompletedMeshes` | 0.28 | 47.9 | Completed-mesh processing tail; the 48 ms max is the worst single frame |
| `ProcessCompletedChunks` | 0.60 | 18.5 | Completed-chunk processing |
| `ChunkLoadUnload` | 0.16 | 11.9 | Chunk load/unload bookkeeping |
| `DirtyMeshQueue` / `MeshQueueFar` | 0.07 / 0.003 | 15.2 / 0.7 | Dirty-queue bookkeeping and the far-region scheduler share of the budget |
| `MeshPopLookup` | 0.002 | 4.44 | Shard-lock waits inside a rebuild (`wait_kind=keys-exclusive`/`insert` in `[slow-rebuild]` lines) |
| everything else | < 0.05 | -- | fluid, far region, uploads, reprioritize |

The fill's frame time is bimodal: frames with no mesh work are fast, and frames draining
the queue spend ~10-15 ms rebuilding (up to 384 rebuilds in one frame, ~0.03 ms each --
the `[slow-queue]` lines). `locks: 13423 waits, 9370 us worst` and `keys-exclusive:
15023 holds, 700 ms total` say the rebuilds also contend with the streaming workers for
the shard locks -- a single rebuild once waited 4.4 ms on `keys-exclusive`.

Steady state is a different picture: ~0.9-1.1 ms wall of which ~0.66 ms is GPU, with only
occasional mesh-queue spikes (p99 ~9-26 ms, the residual hitches). Two levers remain,
for two different problems: mesh-queue rebuilds + lock contention cause the fill cost
and the hitch tail; GPU work addresses the settled frame, where the GPU is already the
majority of the ~1 ms.

### Settled GPU cost, split by pass (in-pass timestamp marks, runs 233-234)

`record_gpu_pass` now also fires inside the scene pass, so `gpu passes:` splits the world
draw into `scene:sky` (fullscreen gradient), `scene:far` (far-field tiles + upload
copies), `scene:opaque` / `scene:water` (the two indirect draws), `scene:bodies` (mobs,
drops, viewmodel skins) and `scene:tail` (aim marks, clouds, hand), alongside the post
chain and `present`.

rd=48, 1920x1080, settled (run 233, `--frames 2000`): gpu 0.66 ms avg =

| Pass | avg ms | share |
|---|---|---|
| `scene:opaque` | 0.47 | 71% |
| `scene:tail` | 0.07 | 11% |
| `scene:sky` | 0.05 | 8% |
| `godrays` | 0.05 | 8% |
| `present` | 0.03 | 5% |
| `scene:water` | 0.01 | 2% |
| `scene:far`, `scene:bodies` | ~0.00 | empty frustum / no mobs |

Opaque is vertex-bound, not fill-bound (run 234, same scene at 1280x720 -- 44% of the
pixels): `scene:opaque` only drops 0.47 -> 0.41 ms. With 299 indirect draws and ~1.58M
triangles, the ~0.45 ms is ~4.7M vertex-shader invocations -- the pull model runs the
shader once per index (no post-transform reuse) and each invocation reads four slab
streams, so vertex fetch is the likely bottleneck inside that pass. Consequences:
MSAA would be nearly free on this scene (fill is not the cost), and the two real GPU
levers are fewer vertex invocations (occlusion culling, LOD) or cheaper fetches.

### What is worth exploring next, in payoff order

The settled rd-48 frame is ~0.9-1.1 ms wall / ~0.66 ms GPU, and 71% of the GPU is
`scene:opaque`. Fill-period CPU (mesh queue + shard locks, ~10-15 ms frames) is a
separate problem with its own lever.

1. **Cheaper vertex fetch inside `scene:opaque`.** The pull shader issues four slab
   reads per invocation and runs once per index. Options: pack the streams an
   invocation needs into fewer transactions, fetch position only in the vertex stage
   and defer light/material/uv, or go back to vertex buffers for the hot stream while
   keeping indirect draws. A quick probe: comment out attributes in
   `vertex_fetch.glslinc` and re-measure `scene:opaque` to price each read.
2. **Occlusion culling (Hi-Z).** Frustum culling already rejects ~61%; the remaining
   cost is visible-and-occluded triangles. A depth pyramid from last frame's depth +
   a compute cull pass zeroing indirect counts would cut vertex invocations directly.
   The indirect layout (DrawParams SSBO + command buffer) is already the right shape.
3. **Test MSAA before dismissing it.** Fill is not the bottleneck on this scene, so
   `msaa_3d` may cost far less than the earlier fill-bound estimate. One run with the
   setting on answers it.
4. **Frame-in-flight, revisited.** Now that the GPU is the majority of the settled
   frame, the ~0.15-0.2 ms overlap is ~20% of it -- but the audit stands: it needs
   per-slot duplication of every per-frame host-written buffer plus post-chain state.
   Do it only if 1-3 land and GPU time still dominates.
5. **Mesh-queue lock contention (fill/hitch tail).** `keys-exclusive` holds totalled
   ~700 ms across a run and single rebuilds waited up to 4.4 ms; `ProcessCompletedMeshes`
   spiked to 48-53 ms once. Shrinking shard-lock hold times or moving rebuilds off the
   frame thread attacks the fill cost and the p99 hitches, not the settled frame.
6. **`scene:tail` at 0.07 ms.** Clouds + marks + viewmodel is 11% of GPU for overlay
   work -- worth a look only after the opaque pass.

### Measurement batch (runs 235-238): what the probes answered

Four cheap probes ran before committing to any of the levers above, on the same rd=48
1080p settled scene (RTX 5060 Ti, driver 2604679168 -- now printed at startup and in
the run tables). Two caveats found along the way: `.glslinc` includes are NOT SCons
dependencies (`vk_shader_sources` globs only `*.vert`/`*.frag`), so shader edits need
a forced `.spv` rebuild to take effect -- the first attribute probe read a stale
shader; and occlusion queries index draws by `gl_InstanceIndex`, not `gl_DrawID`,
because a per-draw `vkCmdDrawIndirect` call restarts `DrawIndex` at 0.

1. **Attribute probe -- attributes are NOT free.** Stubbing light/material/uv in
   `vertex_fetch.glslinc` (3 of the slab reads per invocation) dropped `scene:opaque`
   from ~0.49 to ~0.34 ms settled: the attribute streams cost ~0.15 ms, about 30% of
   the opaque pass. The remaining ~0.34 ms is position/index fetch, vertex math and
   triangle setup across 4.7M invocations. Cheaper fetches are a real lever, but the
   invocation count is still the bigger half.
2. **Occlusion probe (`--occlusion`).** Per-draw occlusion queries over the visible
   set: ~30% of draws produced zero samples and ~15.4% of drawn triangles were fully
   occluded. That is well below the 30-50% assumed for the Hi-Z estimate, so Hi-Z's
   realistic saving is ~0.07 ms of `scene:opaque` -- worth less than the fetch work.
   (The probe inflates `scene:opaque` to ~0.5-1.0 ms while active; treat its numbers
   as fractions, not timings.)
3. **Distance histogram (`tris by dist:`).** Drawn triangles by distance from the
   camera: ~34% are >=1280 blocks out (540k of 1.58M), and the >=1024 buckets hold
   ~45%. The far tiers are generous -- a coarser far LOD could remove a third of the
   triangle load without touching near geometry, which may beat both fetch and
   occlusion work.
4. **`--draw-tiny` A/B (re-confirmed).** Same 299 draw calls with ~3 indices each:
   `scene:opaque` ~0.00 ms, GPU total 0.66 -> 0.16 ms. Per-draw overhead is nil;
   100% of the opaque cost is per-vertex/per-triangle work.

**Verdicts after the batch:** indexed-draw reuse (6 -> ~4 invocations per quad) and
the far-LOD tier are the two levers with the largest measured headroom (~1/3 fewer
invocations each); attribute packing is worth ~0.15 ms; Hi-Z is demoted to ~0.07 ms
and only makes sense after the cheaper levers land; MSAA and frame-in-flight stay
behind all of them.

### Hardware-indexed indirect draws (run 239): the vertex cache pays

The opaque pass now issues `vkCmdDrawIndexedIndirect` instead of pull-fetching
each index in the shader. The slab buffers already carried
`VK_BUFFER_USAGE_INDEX_BUFFER_BIT` and each surface's index range sits inside its
slab, so no upload path changed: `indirect_append` writes the same 64-byte params
entry (pad.x = 1 marks the hardware-indexed draw) and holds the draw CPU-side;
`indirect_emit` stable-sorts the pass by (slab, index type) -- reordering is safe,
opaque is depth-tested -- writes `VkDrawIndexedIndirectCommand`s into a second
command region, and issues one `vkCmdBindIndexBuffer` + `vkCmdDrawIndexedIndirect`
per group. `firstInstance` still carries the params slot, so the shader's
`gl_InstanceIndex` fetch is unchanged; `gl_VertexIndex` is now the resolved local
vertex and the manual index read is skipped. Water stays on the pull path (its
back-to-front order cannot survive the slab sort), as does `--pull-index`, the A/B
flag, and `--occlusion`, which keeps the probe comparable to run 238.

Same rd=48 1080p settled scene, 299 draws / 1.58M tris / 4.74M indices:

| Path | `scene:opaque` | GPU total |
|---|---|---|
| `--pull-index` (old) | 0.48-0.49 ms | 0.65 ms |
| indexed (default) | **0.33-0.34 ms** | **0.50 ms** |

~0.15 ms off the opaque pass (~30%), matching the predicted one-third fewer vertex
invocations -- post-transform reuse does kick in on this GPU. The settled GPU frame
dropped from ~0.66 to ~0.50 ms. Strict validation clean. Remaining `scene:opaque`
is now ~0.34 ms of position/attribute fetch + vertex math + triangle setup over
~3.2M effective invocations; the attribute streams are still ~0.15 ms of that
(probe from run 237), so packing them is the next lever, then the far-LOD tier for
the >=1280-block third of the triangles.

### Far-LOD sensitivity (runs 240-241): the biggest remaining lever is a setting

The distance histogram's >=1280-block third is the far LOD tier, and it turns out
the tier's aggressiveness -- not the renderer -- sets most of the remaining
triangle load. The saved settings row (`lod_distance 6 / detail 0.5 /
far 16 / far detail 0.25` in `settings.cfg`), applied AFTER
`apply_game_lod`'s defaults, so probes must edit the cfg, not the tool's
constants (two earlier probes that only touched `world_session_lod.cpp` measured
nothing). Same rd=48 1080p settled scene:

| LOD row | tris drawn | `scene:opaque` | GPU total |
|---|---|---|---|
| 6 / 0.5 / 16 / 0.25 (shipped) | 1,578,808 | 0.33 ms | 0.50 ms |
| 6 / 0.5 / 10 / 0.25 | 1,379,038 | 0.28-0.30 ms | 0.46 ms |
| 6 / 0.5 / 10 / 0.125 | 784,222 | **0.21 ms** | **0.38 ms** |

`far_lod_detail_level` is the dominant term (0.25 -> 0.125 halves far-tier
triangles); `far_lod_distance` 16 -> 10 pulls the tier boundary in and saves
~200k more. Halving far detail costs visible coarseness at distance -- a user
setting, not a code change -- but it is worth ~0.12 ms of GPU and ~0.5 ms of
settled frame, more than every renderer lever combined. Settings restored to the
shipped row after measuring.

### Packed vertex streams (run 242): measured, reverted

Following the attribute probe's ~0.15 ms, the four streams were interleaved into
one six-word record per vertex at upload (position xyz + light/material/uv words,
stride-6 fetch in the shader, `pad.y` flag, `--separate-streams` A/B). Result:
`scene:opaque` 0.33 ms -- identical to the SoA layout. The explanation is in the
probe itself: the attribute streams are per-vertex-index arrays, so consecutive
vertices already read consecutive words -- perfectly coalesced before packing
existed. What the stub actually removed was the unpack ALU and three load
instructions per vertex, not locality, and packing keeps both. Reverted; the
remaining attribute cost is per-invocation instruction work, not fetch layout.

### MSAA 4x (run 243): cheaper than the fill-bound estimate, not free

The vertex-bound result implied MSAA should cost little; measured at rd=48
1080p settled (`msaa_3d` 0 -> 2 in `settings.cfg`, restored after):

| | 1x | 4x |
|---|---|---|
| `scene:opaque` | 0.33 ms | 0.44 ms |
| `scene:tail` | 0.04 ms | 0.09 ms |
| GPU total | 0.50 ms | 0.66 ms |
| settled frame | ~0.9-1.1 ms | ~1.0 ms |

+0.16 ms GPU (~32%) -- real but far below the old fill-bound estimate of ~1.3 ms.
The cost concentrates where fragments actually cover pixels (opaque +0.11, tail
+0.05); vertex work is sample-independent as predicted. MSAA is a legitimate
visual upgrade at roughly a third more GPU time, not a free one.

### Two frames in flight (run 244): the settled wall frame halves

`kFrameSlots = 2` in `vk_context`: per-slot command buffer, fence, acquire
semaphore, timestamp/occlusion query ranges and tile buffer; every
host-written GPU resource duplicated the same way (environment UBO + sets,
post params + pass/composite sets, indirect params/commands + sets, skin
vertex/instance buffers + sets, overlay vertex/path buffers, viewmodel
frame/mesh buffers + sets, UI vertex buffer). Same-queue submissions are
implicitly ordered, so only host writes needed slots -- with each slot's
fence waited in `begin_frame`, every write to that slot's resources is safe
two frames later; no update-after-bind features.

Two validator findings shaped the design:

- **Shared targets.** Both in-flight submissions write the same scene/post
  images; sync validation flags the pair WRITE_AFTER_WRITE even though queue
  order executes them serially. Fixed with a ping-pong ordering semaphore:
  each submit waits the semaphore the previous submit signalled and signals
  its own slot's. On a single queue the executions were already serial, so
  it costs nothing and covers every shared GPU resource at once.
- **Lazy descriptor repair.** `IndirectParams::sync_slabs` is event-driven
  (slab serial), so the non-recording slot's binding-1 list went stale --
  first as "never updated" errors, then, once repaired lazily at bind time,
  as a worse bug: the *current* slot's write early-returned on a clean dirty
  flag, so every slab change left the recording slot naming dead slab
  buffers. Alternating frames drew chunks from stale slabs -- visible as
  chunks popping at hundreds of Hz during streaming. Marking all slots dirty
  before the immediate write fixed it; the other slot repairs at its next
  `params_set`. Skin and viewmodel use the same per-slot bound-view
  bookkeeping pattern and audited clean.

Settled rd=48 1080p (`--stream --chunks 48 --frames 20000 --novsync --clock 1
--window 1920x1080`, RTX 5060 Ti): the last full seconds ran **0.52-0.54 ms
avg wall, gpu 0.48 ms, scene:opaque 0.33-0.34 ms** vs run 232's 1.10 ms wall /
0.68 ms GPU and the post-indexed ~0.50 ms GPU. Wall nearly halved -- the CPU
had been the serial bottleneck and now records a frame ahead; GPU pass times
are unchanged. Strict validation (`--stream --chunks 4 --player --mob goblin
--fill-demo --frames 300 --validate-strict`): 0 errors. Uploads needed no
changes: per-batch fences already cover each staging submit.

### Cardinal face-group culling (runs 245-246): pays at every rd tested, kept behind `--face-cull`

Bucketed each surface's triangles by dominant cardinal facing (+x/-x/+y/-y/+z/-z,
non-cardinal or degenerate -> a seventh always-drawn bucket), applied the
camera-vs-AABB backface test per bucket, and split the indirect submission into
one draw per contiguous visible run sharing a params entry. Histogram and a
stable index reorder happen once at upload (`vk_render_device_upload.cpp`),
gated on the flag so a default run uploads byte-for-byte what it did before; the
draw path (`vk_render_device_indirect.cpp`) emits the runs. Params entries are
monotonic per frame (runs share one through `firstInstance`); plain-command and
pending-indexed cursors reset per emit batch, so a full region emits mid-pass
without touching params.

The first implementation (run 245) measured a small regression at rd=48 and was
reverted; the rewrite -- per-emit command cursors instead of one shared count,
empty buckets skipped, `firstVertex` carrying pull-path sub-ranges -- flipped
the sign. Culled fractions run 23-33% of drawn tris (`+y` tops dominate;
`-y`/`-z` buckets empty out entirely when the camera faces away; cross-quads
land in "other" at ~250 tris).

Settled rd sweep, `--stream --novsync --clock 1 --window 1920x1080`, A/B in one
binary via `--face-cull` (RTX 5060 Ti):

| rd | OFF gpu / opaque | ON gpu / opaque | tris | cmds |
|----|------------------|-----------------|------|------|
| 32 | 0.42-0.43 / 0.25-0.26 | 0.39-0.40 / 0.23 | -23.3% | 207 -> 573 |
| 48 | 0.52-0.54 / ~0.35 | 0.45-0.47 / ~0.30 | -30.0% | 299 -> 797 |
| 64 | 0.66-0.68 / 0.49-0.52 | 0.56-0.59 / 0.39-0.42 | -33.4% | 438 -> 1142 |

The win grows with rd: bigger merged surfaces mean more vertex savings per
extra command, and more of the frame sits behind the camera. ~0.03-0.09 ms GPU
(5-15% of the frame) at 1080p. Strict validation (`--stream --chunks 8 --frames
300 --validate-strict --face-cull`): 0 errors. Screenshot A/B at rd32
(`--shot` pair, pinned clock): 221 of 2.04M pixels differ (0.011%), one thin
band consistent with a shoreline row between two streamed runs -- no missing
faces. Correctness rests on `kCavesEnabled = false` (solid columns make the
AABB test sound) and on cross-quads/diagonals landing in the always-drawn
"other" bucket.

On by default after a manual fly-through at rd48 reported no popping; the A/B
is `--no-face-cull`. The histogram costs a per-triangle classify plus an index
reorder per upload. The far field is unaffected either way -- its surfaces are
non-indexed and never take the indirect path.

### Region blend lattice for the far sampler (run 247): ~19x cheaper columns, far mode smoke-tested

`sample_shaped_column`'s ~0.33 ms was ~97% `blend_amplification_at`, which
evaluates each 4-block lattice node's (2R+1)^2 biome window from scratch per
column. `BlendLattice` (`src/worldgen/blend_lattice.*`) is
`ChunkGeneratorLattice::build_amplification`'s separable prefix-sum pass
generalized to an arbitrary node rectangle, friended like the chunk lattice so
node means come from the same private samplers and agree to float rounding.
`lod_grid_build.cpp` builds one per tile over tile + occlusion ring and calls
the new `sample_shaped_column(x, z, blend)` overload; the spacing-256 horizon
tiles (one quad, ~16 columns) keep the exact path.

`tools/lod_sample_bench 512` (seed 4242, band +/-30, 2048^2 area):

| path | us/column | mismatches vs find_surface_y |
|------|-----------|------------------------------|
| exact stack + march step 2 | 371.5 | 0 / 512 |
| lattice stack + march step 2 | 19.9 | 0 / 512 |
| BlendLattice::build, 513x513 nodes | 27.0 ms total (~0.4 us/column amortised at 8-block spacing) | -- |

In-game: the settings file's far-mode rows set to seed grid at spacing 32,
`--stream --frames 2400 --novsync` -- 48,832 tiles, 67,479 quads, reach 28,160
blocks, no errors; frame avg 3.48 ms is fill-dominated early streaming, gpu
0.32 ms avg. Settings restored afterwards.

### Per-cluster far-field merge (run 248): draw calls up, re-uploads and culling fixed

The level-wide merge had two costs the tile count hid: any arriving tile
re-uploaded the level's whole mesh, and the single bounds box per level was
the size of the horizon so the device culled nothing. `Bucket` is now a map of
merge clusters (`lod_cluster_key`, span 4/8/16/32 tiles by level), each with
its own mesh, instance and bounds; a per-frame budget of
`kMergeClustersPerFrame` (8) merges dirty clusters nearest-first, and a
cluster emptied of tiles is destroyed outright.

In-game, column-field on, `--stream --set lod_grid_enabled=1
--set lod_grid_spacing=32 --frames 1500 --chunks 48`: 23,976 tiles, 76 draw
calls (was 4, none culled), 1,046,268 vertices merged, reach 19,712 blocks,
merge 48.19 ms a frame while the fill ran — the budget spreads it, and the
cluster boxes are what `scene:far`'s 0.20 ms avg now culls against. Note the
printed `quads` counts tops+water cells only; column-field skirts add
vertices without incrementing it.

### GPU cull experiment (runs 249-251): three architectures measured, all reverted

`--gpu-cull` moved the opaque pass's frustum/facing cull and indirect emit into
a compute shader (`vk_gpu_cull.*`, `cull.comp`) writing into the indirect
buffer's params/command regions, drawn by `vkCmdDrawIndirectCount`. Three
command-layout designs were built and measured on the rd-96 fly and a settled
static run (`--stream --chunks 96 --frames 6000`):

| design | hw-indexed draws | result |
|--------|------------------|--------|
| v1 pull-only | none -- every surface through the shader's manual index fetch | GPU ~2.0-2.3 vs CPU ~1.3; the pull vertex fetch alone costs ~+0.8 ms |
| v2 fixed slots | `vkCmdDrawIndexedIndirect` at entry-indexed command slots, whole-surface (no facing split) | sparse slots made drawCount ~20k mostly-zero commands; whole-surface draws lost the facing split |
| v3 dense + mega | per-frame atomic-reserved dense slots (exact `run_total`, facing split kept), counts read back two frames late; indices duplicated into per-type "mega" buffers so one `vkCmdBindIndexBuffer` covers all surfaces | settled A/B below |

Settled A/B (run 251, identical scene both sides -- 2,178 surfaces, 6,011,932
tris, static camera, rd 96):

| | CPU cull | `--gpu-cull` |
|---|---|---|
| wall avg | ~1.85 ms | ~2.55 ms |
| gpu avg | ~1.77 ms | ~2.50 ms |
| `scene:opaque` | ~1.47 | ~2.04 |
| `cull+emit` | ~0.4-0.5 | ~0.3-0.4 |

During flight the gap widened (GPU climbed to ~5 ms): the mega buffer must hold
index bytes for every table entry -- all ~26k live drawables' surfaces, visible
or not (~500 MB at rd 96). Sized to cover them, the index-fetch span wrecked
vertex-fetch locality (monotonic 1.4 -> 5.2 ms degradation as it filled);
sized smaller, alloc failures pushed surfaces onto the +0.8 ms pull path. No
mega size won, because the CPU path never pays the duplication: it binds each
slab's own index buffer and groups draws per slab.

The CPU walk the experiment tried to replace costs only ~0.5 ms AND produces
optimal draws; every GPU variant paid more on the draw side than it saved on
the cull side. Reverted in full: the vk_gpu_cull files, cull.comp,
vk_render_device_gpu.cpp, the `VK_KHR_draw_indirect_count` device
requirement, the mega/stage/types/options wiring, and the
vk_context_device.cpp 500-line split it forced. The one piece kept is
`Context`'s memory-budget query, which predates the experiment.

### Vertex welding probe: ~12% duplicates, not worth the pass

`scene:opaque` is vertex-bound (~3 verts per tri: every face emits 4 fresh
vertices, greedy merging minimizes quads but never shares corner verts), so a
weld pass looked like the remaining GPU lever. A temporary byte-exact hash
count over `MeshBuilder`'s emitted solid+water streams (rd-96 fly, ~63M verts
across ~16k builds) converged at **87.9% unique** -- greedy merging already
captures the sharing that exists, because vertices only dedup where light, AO,
UV and texture all match, which is exactly where quads merge anyway. A weld
would save ~12% of vertex shader invocations (~0.1-0.2 ms GPU at best) against
a per-build hash cost on every streamed mesh plus index-remap complexity in
the CachedQuad partial-rebuild path. Measured, not built; probe reverted.

### Remesh churn: requeue backoff (run 252)

A temporary dirty-source probe (queue-insert counters split by cause, rd-64
fly + fill, ~127.6k scheduled rebuilds) attributed the churn: ~61% other
(first-time meshes plus misc marks -- mostly irreducible), ~29% the
below-neighbor remesh that deletes interior top faces once the chunk above
completes, ~8% LOD-tier crossings, ~2% light propagation. LOD hysteresis was
ruled out -- crossings are too rare to matter. The bigger find was queue
overhead, not rebuilds: ~203k immediate-queue requeues, one per frame per
in-flight build, from the pop path's pending_mesh_builds check.

The fix parks the chunk key in a per-manager wait set instead of re-pushing
it every frame; a drain at the top of process_queue requeues each waiter
once when its pending count reaches zero (decremented on both completion and
epoch discard, so live keys always resolve; unloaded chunks drop out). The
same fly measured ~1.2k immediate inserts total -- a ~99% cut in queue
traffic. DirtyMeshQueue's frame cost fell ~0.42 -> ~0.30 ms average; the
remainder is real rebuild dispatch. The probe counters were reverted with
the measurement; the queue-entry wrappers moved to
mesh_manager_lifecycle.cpp verbatim to keep mesh_manager.cpp under the
500-line cap.

### Below-neighbor mark gated on the +Y version (run 253)

The ~29% below-neighbor share from run 252's breakdown was measured further:
a temporary probe at the completion site compared the chunk below's recorded
+Y neighbor version against the completing chunk's live mesh_version. Only
~14-21% of marks were stale -- the rest popped clean at the version gate, so
~85% of the queue inserts, pops and six-neighbor version reads were churn.
Chunk install already dirties all six neighbors (chunk_world.cpp), so the
completion-time mark's only unique information is +Y version currency; the
mark now fires only when the recorded version differs (or the below chunk is
missing/never built). Same fly: queue pops down ~28% in the settled tail,
scheduled builds down ~24% -- consistent with the mark also having pended
chunks early, whose rebuilds then recorded still-stale neighbor versions and
rebuilt again when those neighbors landed. Wall-time effect is inside run
noise (DirtyMeshQueue ~0.27 ms either way; it is dominated by real build
dispatch), but the change strictly removes work the version gate would
discard.

### Hi-Z occlusion culling (run 254): ~11% of tris culled, GPU-neutral, kept behind `--nohiz`

The 42%-of-tris occlusion probe (run ~250's occ_frame numbers) motivated a
hierarchical-Z pass: the scene depth (D32, MSAA via a 4-sample max resolve)
feeds an R32F max-depth mip pyramid, a compute test projects every drawable's
world AABB and proves occlusion only when every covered pyramid texel's
farthest surface is nearer than the box's nearest corner -- conservative in
both directions, fail-open everywhere (no bounds, behind camera, <128 blocks,
off-screen all draw). Verdicts land in a coherent SSBO the draw walk reads
1-2 frames later; water is never Hi-Z culled. On by default, `--nohiz` is the
A/B.

Two bugs cost the debugging time: a bound descriptor set cannot be retargeted
between dispatches in one command buffer, so the mip chain needed one set per
level (the first build wrote every mip into mip 0); and the near-field
exemption's sign was inverted, which skipped the test for every front-facing
box. Both found by float-bits probes through the verdict buffer.

Measured (rd-64 fly, settled tails): ~450 surfaces / ~0.6M tris occlusion-
culled per frame (~11% of drawn tris) for a 0.04 ms `hiz` pass -- but gpu avg
and scene:opaque per-tri cost are unchanged (~0.25 ns/tri either way), and
wall is streaming-bound. The drawable-AABB granularity cannot see the
intra-chunk occlusion the 42% probe counted; what it catches is whole hidden
chunks. Kept because it is correct, validated (`--validate-strict` clean) and
cheap, and it should pay on GPU-bound scenes; the one-frame-stale verdicts
have no hysteresis, so borderline boxes can pop for a frame or two -- the
known cost of any lagged occlusion test.

Tuning pass (same run shape): two conservative tightenings, both kept. The mip
pick went one level finer (`span/8` -> `span/4`, ~4x texel fetches, quarter
merged area per texel): ~530 culled. Then the rect coverage became per-ray:
each covered texel's centre ray is slab-tested against the box (eye pushed
through push constants, inverse VP unprojects near/far plane points), so only
texels the box actually covers count -- ~590-650 culled in settled tails,
roughly +30% over the committed version, hiz still 0.04 ms. The depth bound
stays the box's global nearest corner (`znear`): a per-ray entry depth was
measured and rejected -- it only added ~7% more culling while no longer being
provably conservative at texel granularity (entry depth varies across a texel,
so a centre ray can overestimate and wrongly cull a box visible at its edge).

Strict validation then caught a third lifetime bug in the slot buffers:
`rebuild_slot_buffers` destroyed the old SSBO and rewrote its descriptor set
while the other frame slot's submission could still reference them. Both now
defer to the slot's next `begin_frame` -- which runs after that slot's fence
waits -- with `record()` flushing the pending write for the slot being
recorded. `write_slot_descriptors`/`rebuild_slot_buffers` moved to
vk_hiz_frame.cpp for the file cap.

### Per-facing-run Hi-Z (run 255): captures the probe ceiling, 26.5% of tris

Run 254's "intra-chunk occlusion is invisible to a drawable AABB" hypothesis
was confirmed and then closed. The settled static A/B first (`--stream
--chunks 96 --frames 6000`, identical scene): drawable-level Hi-Z drew 4.62M
of 6.01M tris (23% culled) for `scene:opaque` ~1.21 vs `--nohiz` 1.46 -- the
pipeline does pay ~0.25 ms when the camera is static; the earlier "GPU
unchanged" was flight-phase noise.

The `--occlusion` probe gained a breakdown (facing bucket | distance band,
packed into each query's meta): settled occlusion is 26.4% of tris, almost
entirely far-field -- <1024 blocks bands sit at 1-9%, the two farthest bands
at 35%/46%. By facing, +x runs occlude 40%, +y 26%, +z 24%, -x 15%.

Hi-Z now tests per facing run instead of per drawable: the facing histogram
at upload already walks every triangle, so each bucket's AABB accumulates
into `MeshSlot::bucket_bounds` for ~free, and the draw walk lists one entry
per (drawable_slot * 8 + bucket) -- bucket 7 covers unbucketed/unsplit
surfaces with the whole-mesh bound. `indirect_append` consults the same key
per emitted run. Measured: 4.43M tris drawn = **26.5% culled, matching the
probe's 26.4% run-granularity ceiling** -- the remaining 42%-vs-26% gap from
the flight probe was intra-run occlusion no AABB granularity can see.

Two costs showed up and were fixed: the test pass went 0.04 -> 0.2-0.4 ms at
~30k entries because the walk listed every live drawable, including the ~67%
the frustum culls before `record_drawable` ever runs -- gating the list on
the same box test dropped entries to 9.6k and `hiz` back to 0.05 ms with
identical culling. Verdict-key coverage was verified exact: `bucket_mask` is
the union of non-empty `facing_tris`, so every consulted key is listed or
`note_visible`'d the same frame, and fresh buffers init verdicts to 1.
`--validate-strict` clean, gates green.

Hysteresis then landed on the consult side: a per-key streak
(`hiz_streak_`, one byte per verdict key, grown with the drawable table)
counts consecutive occluded verdicts -- the first only starts the streak
and the run still draws, the second culls, and any visible verdict resets
and re-shows the same frame. Same settled run: ~2,207 runs culled, 4.35M
tris, `hiz` 0.02 ms -- statistically identical culling for the pop
protection. One adjacent fix rode along: frustum-culled drawables now
`note_visible` their keys instead of leaving stale verdicts, so a chunk
re-entering view cannot inherit an old "occluded" and pop for the frame or
two the pyramid needs to re-answer.

### LOD / merge / CPU measurements (run 256): far-field tris, merge ceiling, cull-walk cost

Three probes priced the next round of candidates (`--stream --fly
--chunks 96 --frames 6000`, 1152x648, fov 81.7 -- px/block at distance d is
~374/d, so a stride-s cell covers s * 374/d px):

- **tris by dist**: 0-255:160k, 256-511:475k, 512-767:750k, 768-1023:910k,
  1024-1279:830k, >=1280:1,470k of ~4.6M -- half the frame's triangles sit
  past 1024 blocks. Tier map (Chebyshev chunks): full <=7 (224 blk), mid
  stride-2 at 8-17 (256-544 blk), far stride-4 at >=18 (576+ blk). Far cells
  are ~2.6 px at the tier start, ~1.5 px at 1024, ~0.5 px at the rd-96 rim --
  already sub-pixel-ish for the outer third, so a stride-8 tier beyond
  ~1792 blocks is the geometric-LOD candidate with real headroom.
- **Merge ceiling (`--merge-probe`, new flag)**: the greedy merge ignoring
  light AND AO in its run key (both horizontal and vertical paths, plus the
  occlusion split) produced 4,554,830 tris vs 4,567,184 baseline -- **0.27%
  fewer**. Light/AO similarity almost never blocks a merge in open terrain;
  the weld-probe intuition was about vertex welding, not quad runs. Option
  "lighting-independent merging" is dead for quads.
- **CPU breakdown**: `flush cpu` cull+emit walk = ~0.85-1.05 ms of the
  ~3.44 ms wall (~25-30%, the largest single main-thread item); upload
  ~0.03 ms. `stream 1s` settled: ProcessCompletedMeshes ~125 ms/s,
  DirtyMeshQueue ~105, ProcessCompletedChunks ~100, FarRegionVisibility ~82,
  MeshQueueFar ~65 -- worker-side, spread across threads. gpu ~1.07 ms vs
  wall ~2.3-3.4 ms confirms the moving case is CPU-bound.

### Fourth LOD tier (run 257): stride-8 far field at 1080p

`compute_chunk_detail_level` gained a fourth tier (`src/mesh/far2_lod.hpp`,
process-wide config like the merge probe because `mesh_manager.hpp` sits at
the file cap): render start `far2_lod_distance` chunks, detail
`far2_lod_detail_level` (0.125 -> stride 8). The far sweep now rebuilds on
`target != last_built_detail_level` instead of the upgrade-only skip, so
far->far2 demotions and far2->anything upgrades both flow; the rebuild path
needed no change (detail <1.0 and != mid already lands in the far set, and
far-region caches carry per-chunk detail, so stride-8 members merge into
regions for free). `--far2-distance N` / `--far2-detail F`; default on at
50 chunks / 0.125 in stream mode, off in the game (default distance 0).

Measured `--stream --fly --chunks 96 --frames 6000 --window 1920x1080`
(settled 1s windows, RTX 5060 Ti):

| | far2 off | far2 @50 |
|---|---|---|
| total tris | ~4.57-4.67M | ~4.49-4.53M (-2 to -3%) |
| tris >=1280 blk | ~1.50M | ~1.22M (-18%) |
| scene:opaque avg | ~0.85-0.87 | ~0.82-0.84 |
| gpu avg | ~1.23-1.26 | ~1.21-1.22 |
| wall avg (1s) | ~2.53-2.56 ms | ~1.98-2.29 ms |

Read: the tier works -- the >=1280 band drops ~18% consistently and gpu/
opaque improve a few percent -- but the total-tri win is only ~3% because
(a) the boundary at 52 chunks leaves the 1280-1664 blk annulus at stride 4,
and (b) stride 8 -> ~4x fewer samples buys far less than 4x fewer tris on
rough terrain (~25-30% inside the far2 zone, not 4x). Wall improvement is
within fly noise. A `--far2-distance 32` probe (boundary at 34 chunks,
inside the densest part of the ring) cut total tris ~8.5% but wall went to
~5 ms -- the deeper boundary churns remeshes as chunks cross it, a bad
trade. 50 chunks is the measured sweet spot so far; the honest ceiling of
this tier on this terrain is low-single-digit percent of the frame.
`--validate-strict` clean, `scons gates` green.

### Parallel cull walk (run 258): built, deadlock fixed, null perf result

`flush()`'s drawable walk (~0.5-1.5 ms of the ~1-2 ms cull+emit, the largest
single main-thread item from run 256's breakdown) was split into 32 index
slices walked by a small persistent pool (`src/client/render/vk_walk_pool.hpp`,
mutex+cv+atomics, the caller participates too). The split is safe because
every decision is per drawable: params/command regions are append-only with
atomic cursors whose reserved slots each owner writes before the join,
pending-indexed draws and counters live in a per-slice `WalkScratch` merged
serially in slice order, and the Hi-Z list entries are order-independent
(`frame_draws_` is now a CAS cursor). The water pass stays serial -- its
back-to-front sort is the one place order is the point. `plan_drawable`
hoists the frustum/facing/distance work the serial walk redid per surface.
`--walk-threads N` sets the pool width including the frame thread.

**The bug that ate a day**: intermittent freezes with CPU ~0. Not
starvation -- a lost wakeup. `done_cv_.notify_all()` (and `wake_cv_`'s)
fired *without* holding `mutex_`, so a notify could land in the gap between
the waiter's predicate check and its block, where no one is listening. Main
slept on `done_cv_` forever with `idle_ == workers_ + 1` already true --
confirmed by heartbeat instrumentation showing every worker's gen done and
no `run()` return. Fix: notify under the mutex (and in the destructor).
Classic condition-variable rule; worth remembering the pool shape made it
non-obvious because the predicate was correct and the count was right.

**Measured**: null on this machine. `--stream --fly --chunks 96
--frames 2000 --window 1920x1080`, settled windows:

| | serial (`--walk-threads 1`) | parallel (auto/7w, then 3) |
|---|---|---|
| total runtime | 25.68 s | 25.36 s (7w), 25.19 s (3w) |
| cull+emit avg tail | ~1.1-2.0 ms | ~0.9-2.1 ms |
| Frame avg | 4.36 ms | 4.18-4.37 ms |

Static 300-frame A/B was also a wash (15.4 vs 15.5 s). The 8-core box runs
~15 stream workers already; walk threads queue behind mesh work and the
critical path stays ~serial. The walk is also partly bound by what does not
split (the serial merge, the water sort, the emits). Default is therefore
serial (`walk_threads = 1`); `--walk-threads N > 1` keeps the split for
hardware with cores to spare. `--validate-strict` clean, `scons gates`
green. Candidate-list item 3 closes as measured-not-worth-it *here*; the
infrastructure is the part that might pay elsewhere.

### Mesh shaders v0 (run 259): plumbing proven, vertex-duplication regression, removed

`VK_EXT_mesh_shader` was attempted as the candidate list's long shot. Phase A
(device detection + feature chain + limits + proc loading, `.mesh`/`.task`
glslc under `--target-env=vulkan1.2`) and a correctness-first Phase C landed:
`chunk.mesh` replicates `vertex_fetch`'s pull decode with `gl_DrawIDARB`
indexing a per-run `MeshDraw` params entry (same 64-byte layout, `range`
replacing `pad`), and each run becomes one
`VkDrawMeshTasksIndirectCommandEXT` in the same 16-byte command slots -- so
facing split, Hi-Z consult, frustum cull and distance buckets all carried
over unchanged. Water stays on the vertex path; `--draw-tiny` and the
occlusion probe exclude the mesh path. `--validate-strict` clean; a BMP A/B
showed only the usual run-to-run animation noise.

**Measured**: decisively slower. `--stream --fly --chunks 96 --frames 2000
--window 1920x1080 --mesh-shaders`: 34.0 s vs ~25.4 s vertex baseline, and
`scene:opaque` gpu 4.0-4.6 ms avg vs ~0.85 -- about 5x. With no meshlets each
of 64 threads per workgroup fetches 3 vertices independently: ~3x the vertex
invocations and SSBO fetches, and the post-transform vertex cache that
amortises shared corners does not apply. The workload is CPU-bound anyway
(wall ~4.2 ms vs gpu ~1.2 ms), so even a meshlet build restoring vertex reuse
would at best reach parity on this machine.

**Verdict**: recorded and removed -- the flag never shipped, the code is
reverted. What was learned and is worth keeping in mind: the indirect
command/params regions are already per-run, which is exactly the granularity
a task shader's per-meshlet cull would want; `gl_DrawIDARB` (not
`gl_DrawIndex`) is the mesh-stage builtin; and descriptor `stageFlags` must
name MESH|TASK or pipeline creation fails validation. If a GPU-bound
workload ever appears, the path is a meshlet builder at surface upload plus
the task stage -- the draw-side plumbing designed here was the easy half.

### Settled-wall regression hunt (run 260): the cost is the cull walk's drawable count

Run 244 recorded 0.52-0.54 ms settled wall at rd=48 1080p; HEAD measures
~1.1-1.2 ms on the same recipe (`--stream --chunks 48 --frames 8000 --novsync
--clock 1 --window 1920x1080`), ~900 fps vs ~1,900. Both CPU and GPU roughly
doubled. The hunt, in order:

- **Not the triangle count.** Pinning LOD to defaults via `--set` dropped
  tris 2.21M -> 836K and gpu 0.86 -> 0.65 ms; an extreme coarse pin
  (`lod_distance=2 far_lod_distance=4 detail 0.25/0.125`) reached 213K tris,
  gpu 0.51 -- and wall stayed ~1.2 ms either way.
- **Not rasterisation.** `--draw-tiny` drops gpu to 0.17 ms while wall stays
  ~1.0 ms: the frame is CPU-bound outside the draws.
- **Not Hi-Z, face-cull, LOD merging, walk threads, stream workers, or build
  type.** `--nohiz` gates all `add_draw`/`note_visible` bookkeeping and still
  doesn't move wall; `vulkan_v1_release.exe` (/O2, rebuilt at HEAD) measures
  the same ~1.23 ms as the debug binary; `FARLANDS_WORKER_COUNT=2` and
  `--walk-threads 1` are both neutral.
- **The run-244 commit itself cannot reproduce its number.** `d229cc75`
  checked out and built today measures ~1.2 ms wall / ~1.2 ms gpu -- but
  GPU-bound, drawing 4.05M tris (the old LOD path ignores the settings rows
  the current binary applies). Doc-244's 0.52 ms wall was a GPU-bound frame;
  on today's settings the same binary is GPU-bound at 1.2 ms. The CPU side
  was never the 244 bottleneck -- it was hidden.

**The scaling law.** `--chunks 16` (7,273 loaded) settles at 0.56 ms wall
with cull+emit 0.12 ms; `--chunks 48` (48,163 loaded) at ~1.2 ms wall with
cull+emit 0.62-0.70 ms. The `flush cpu` split puts the cost exactly: upload
~0.01 ms, cull+emit ~0.65 ms -- over half the frame, ~190 ns per drawable,
proportional to the drawable population (475 tested at chunks 16, 3,457 at
chunks 48).

**Why it grew.** The drawable set scales with *loaded chunks*, not render
distance: the far-field system landed after run 244 (`88a66f66` region
merge, `af2ebac9` far2 tier, column-field work) and creates per-chunk LOD
instances across the whole streamed world. Run 244 predates it; its walk
covered roughly a third of today's drawables, which is what let a ~0.5 ms
CPU hide under a ~0.5 ms GPU.

**Verdict**: real regression, CPU-side, in the cull walk -- not the machine,
not the drivers, not the flags. The fixes in order of leverage: (a) stop
making far member chunks individual drawables -- the region machinery
(`region-cull`: 2,801 active regions, 3,196 member chunks) already exists to
walk them as region instances; (b) the static-camera command-list reuse
hedge -- at ~800 fps the camera barely moves, and a padded-frustum reuse of
last frame's emits would hide most of the 0.65 ms; (c) per-drawable cost
itself (~190 ns of frustum/facing/distance/emit work even when culled).

### Cull-walk cost attack (run 261): hot records cut cull+emit ~18%, item (a) is moot

Run 260's fix order was (c) per-drawable cost first, (a) member-vs-region
check second, (b) static-camera reuse last. This is (c), measured.

**Instrumentation first.** `--walk-profile` (plumbed options -> configure ->
`set_walk_profile`) splits flush cpu into walk vs merge+emit+water and buckets
the walk by rdtsc: fetch+mesh, box+frustum, hiz, facing+dist, plan-culled,
plan-emit. At chunks 48 the walk was ~0.75 ms profiled with plan-emit ~40%
and a hidden cost the buckets never saw: 13,221 drawable slots scanned for
~3,457 live ones.

**Item (a) answered with counts.** The 3,457 tested drawables are ~2,801
region instances plus ~650 near-field chunks; the 9,851 "far" member chunks
live *inside* region meshes and are culled by the region-cull path, never
walked. There are no per-member drawables to eliminate -- (a) is moot.

**What shipped.**
- `DrawableSlot` slimmed: `transform[16]` -> `origin[3]` + `is_translation`
  (every caller sets a pure translation; the matrix was write-only).
- `MeshSlot::pass_surfaces[2]` maintained at every surface mutation, so the
  culled path counts without touching `surfaces`.
- `cull_order_`: a compact index list of live+visible+mesh-bound slots with
  lazy tombstones and flush-time compaction -- the walk scans ~3.5K indices
  instead of 13.2K slots.
- Hi-Z: untestable drawables take one `hiz_forced_` stamp store instead of up
  to 8 verdict-key writes; distance buckets compare squared distances (no
  sqrt); facing mask and distance bucket compute only for box survivors.
- `CullHot`: a 32-byte record parallel to `cull_order_` holding the world
  AABB, the opaque surface count and box/water/skip flags, rebuilt wholesale
  when `cull_hot_dirty_` (any bound-mesh surface/pass/bounds mutation, any
  drawable box/origin change, or order-length change). A frustum-culled
  drawable now answers entirely from its record -- no slot or mesh fetch --
  and only pays the forced stamp, the counters, and (rarely) a water-list
  resolve.

**Measured** (same recipe both sides, LOD pinned `lod_distance=24
far_lod_distance=32`, `--stream --chunks 48 --frames 12000 --novsync --clock
1 --window 1920x1080`; identical 2.41M tris / 931 draw calls):

| build | cull+emit | settled wall | gpu |
|---|---|---|---|
| run-260 code | 0.56-0.59 ms | ~1.19 ms | ~1.11 |
| this change | 0.46-0.49 ms | ~1.12 ms | ~1.05 |

Cull+emit -18%, wall -6%. Phase shares after (profiled, inflated):
fetch+mesh 4%, box+frustum 16%, hiz 32%, facing+dist 9%, plan-culled 7%,
plan-emit 32%.

**Correctness**: `--validate-strict` clean; BMP shot diff vs the pre-change
binary is 0.15% of bytes at max delta 23 -- the same scene-noise signature as
the vertex-path baseline, no localized corruption. `scons gates`: sizecheck,
portability, enginefree, docscheck pass; rescheck fails on pre-existing
`assets/textures/Archive (Unused)/*.png.import` entries pointing at files
not in the tree -- unrelated to this change (HEAD fails identically).

**What remains**: hiz verdict writes and plan-emit are ~2/3 of the walk
(~0.3 ms combined) and are per-*visible*-drawable work -- the next levers
are batching the Hi-Z `add_draw` reservations (one CAS per drawable instead
of per bucket) and item (b), the static-camera command-list reuse, which is
the only change that removes the walk entirely on settled frames.

### GPU trace attempt + LOD seam investigation + Hi-Z batch (run 262)

**Nsight Graphics is not installed** on this machine (only the NVIDIA App,
FrameView SDK and PresentMon under `Program Files\NVIDIA Corporation`).
FrameView captures frames but has no per-unit pipeline breakdown, so the
vertex-ALU-vs-fetch question stays unanswered until Nsight is installed;
the engine's per-pass GPU timers remain the granularity available.

**LOD seam study** (`--shot` at `lod_distance=6 far=16` vs `24/32`, details
pinned 0.5/0.25, chunks 48, 1080p, `--clock 1`): 17.4% of pixels differ,
max delta 242, concentrated in the mid-field horizon band -- the annulus
the closer seam reduces. Attribution, in order:

- **Shading/AO/smooth-light eliminated.** Re-shot both configs with
  `smooth_lighting=off`: the LOD-vs-LOD diff is identical (17.41% vs
  17.43%). Per-corner light/AO sampling at stride is not the driver.
- **Sparse vegetation -> cubes: real, fixed.** The stride-footprint scan
  kept ANY non-air sample as the cell's representative, and at stride>1
  every block draws as a full cube -- one leaf or flower in a 2x2 footprint
  became a solid leaf cube. `mesh_builder_solid.cpp` now requires a
  non-opaque, non-liquid winner to cover at least half the footprint;
  opaque terrain keeps any-hit so no surface is ever dropped.
- **Representative texture: first-max-priority -> mode.** A lone odd block
  could texture a whole cell; candidates now resolve by majority. Changed
  ~3% of pixels but did NOT shrink the diff vs the far config (mean |RGB
  delta| 9.61 -> 9.76, noise-level): color accuracy was never the dominant
  term.
- **What remains is geometry itself.** Terrain quantizes to the stride
  (intended), coverage differs cell-by-cell, and neither fix moves the
  pixel diff -- LOD is different geometry by definition. The acceptance
  test for "does the seam look right" is a human eyeball on
  `bin/lod_a_fix2.bmp` vs `bin/lod_a.bmp`, not the diff count.

**Hi-Z batch reservations.** `HizOcclusion::add_draws` reserves a whole
drawable's facing-run entries with one compare-exchange instead of one per
bucket; the walk builds the batch on stack. cull+emit 0.46-0.49 ->
0.42-0.45 ms settled (chunks 48, same recipe family; note settings.cfg LOD
rows moved again mid-session so tris differ run to run -- the walk metric
is drawable-count-driven and comparable). `--validate-strict` clean, Hi-Z
still culls (93 runs in the check run).

### GPU Trace: no unit is the limiter (run 263)

**Capture.** Nsight Graphics 2026.4.1 `GPU Trace Profiler` on
`--stream --chunks 48 --frames 800 --novsync --clock 1 --window 1920x1080`,
trace started after 400 presents, 5 frames / ~15.3 ms traced
(`bin/ngfx/vulkan_v1_2026_12_21_03_03_36.ngfx-gputrace`, gitignored).
GPU performance counters needed the NVCP "Allow access to GPU performance
counters to all users" setting (Developer section) once.

**Analysis path.** `ngfx-mcp.exe` (same install dir) is an MCP server that
reads `.ngfx-gputrace` files: JSON-RPC `server/discover` (protocol
2026-07-28, `_meta` carries protocolVersion/clientCapabilities), then
`gpu_trace.open_trace` -> `get_metric_catalog` (347 metrics) ->
`get_metric_data query=value` per metric over a frame `time_range`.
Scripted via `tools/call` on `ngfx_mcp.call_tool`; worked first try and is
reusable for future traces.

**Result (frame 4, 1.71 ms traced window, GPU ~50-60% busy):**

- 3D engine activity 14.2% of peak; SM issue stage 7.3%; SM ALU 1.1%,
  FMA 3.2%, FMAHeavy 4.1%, XU 2.9%.
- **Vertex stage is essentially free**: VTG warps 21.6K at 0.47%
  occupancy, Vertex Shader Warps 0.23 avg / 0.47%; vertex/tess/geom warps
  0.50%. VAF (vertex attribute fetch) throughput 1.16%.
- Pixel stage dominates warp count 14:1 (300K pixel warps vs 21.6K VTG)
  but only reaches 7.2% occupancy -- pixel register allocation averages
  3621 regs/SM. Top stalls: long scoreboard 1.6%, wait 0.9% (memory
  latency at low occupancy, not throughput).
- VRAM 7.1% / 31.7 GB/s, VidL2 6.7%, L1TEX 2.4%, TSL1 texture pipes ~1.4-1.6%,
  CROP/PROP ~6%, ZCULL 1.2%. Nothing above ~15% anywhere.
- ~216 draw calls/frame, ~2.4M primitives in (342K/GPC).

**Verdict.** No GPU unit is throughput-limited; the frame is
latency/underfeed-bound -- consistent with wall ~1.0 ms vs gpu ~0.5-0.9 ms.
This closes the mesh-shader question at the hardware level: vertex fetch
and vertex ALU have ~98% headroom, so meshlets/task shaders have nothing
to win (run 259's 5x vertex-stage loss was duplication, but even a perfect
vertex path saves <1% of GPU time). GPU-side levers left are pixel-shader
cost (the dominant warp source) and per-draw fixed overhead, both small.
The CPU walk remains the wall.

### Overshading confirmed + present cost found (run 264)

Follow-up to run 263's "no unit is the limiter" -- the front-end metrics
tell a different story than the throughput percentages suggested.

**Fragment overshading is ~4.65x.** On the settled frame: CROP input
9.64M pixels for a 2.07M-pixel frame; pixel warps launched 300,652 x 32
lanes = 9.6M fragment slots, matching CROP input almost exactly. Only
325,888 threads (3.4%) had coverage; pixel-warp coherence 64% vs 94% for
other stages. ZCULL processes 38.4M pixels (~18x screen) and rejects only
1.6M. With ~2.4M triangles over ~2M pixels (~1.16 tri/pixel), quads are
split across many triangles -- the classic small-triangle signature.
"Vertex stage free" and "triangles cheap" are both true of ALU/fetch;
the cost lands in the front end and in overshaded fragments, which is
why tri-count LOD changes still move GPU time.

**vkQueuePresentKHR costs ~0.2 ms/frame.** Nsight Systems capture
(`bin/nsys_v1.nsys-rep`, needs admin for wddm/vulkan layer registration)
shows the main thread spends a median 174 us / mean 205 us inside
vkQueuePresentKHR -- ~18% of the ~1.13 ms frame, p99 645 us. Frame
decomposes roughly: present 0.20 + submits ~0.08 + fence waits ~0.04 +
flush cpu ~0.55 + misc ~0.25. Windowed + mailbox means every present goes
through DWM composition; the vk tool has no fullscreen/borderless mode
(SDL window, resizable). An independent-flip path is untested and is the
cheapest remaining fixed-cost win.

**LOD A/B, pinned** (`--set lod_distance=16/24 --set lod_far_distance=32`,
chunks 48, 20k frames): 16/32 -> 1.96M tris, gpu 0.82, wall 0.99;
24/32 -> 2.72M tris, gpu 0.93, wall 1.07. GPU -12%, wall -8% for -28%
tris. Confirms triangle count is a real GPU lever via overshading, and
supports the pixel-size LOD direction (fewer, larger far triangles cut
fragment amplification directly).

**Revised ranking:** (1) cull+emit ~0.45 ms CPU, (2) fragment
over shading ~4.65x on ~2M pixels, (3) present ~0.2 ms fixed,
(4) mesh/task shaders still dead -- vertex side has no work to remove.

### Presenter thread + present-mode probes (run 265)

Run 264's follow-ups, all measured on the same recipe (chunks 48,
1920x1080, novsync, ~20k frames, debug build):

**Borderless is a null result.** `--borderless` (new; GLFW borderless
window + SDL fallback) gives wall ~1.00 ms vs ~0.98-1.12 windowed --
inside run noise -- and the present pass stays ~0.03 ms. DWM composition
is not a measurable cost at this frame rate on this machine, so
independent flip buys nothing here.

**Presenter thread shipped.** `vkQueuePresentKHR` now runs on a worker
(`src/client/render/vk_presenter.*`): `end_frame` posts (swapchain, semaphore,
image) and the VkResult is polled one frame later in `begin_frame`,
where OUT_OF_DATE/SUBOPTIMAL still set the rebuild flag before that
frame's acquire. Every swapchain-touching call is serialized on one
mutex: acquire, all six external `vkQueueSubmit` sites (routed through
`Context::submit`), and the whole swapchain teardown/rebuild after
flushing pending posts. `post` blocks past kMaxPending queued presents,
which is the backpressure the per-slot semaphores need. Strict
validation clean over 3000 frames. Settled wall ~0.98-1.12 ms vs
~1.17-1.19 before -- about 0.06-0.09 ms, less than the full ~0.2 ms
present cost because the frame is now bound closer to the GPU/fence
side.

**CPU sampling names the misc.** nsys `--sample=process-tree` (admin)
exported to sqlite; symbols resolved offline against `vulkan_v1.pdb`
with llvm-symbolizer (`--relative-address`, image base recovered from
the sampled IP range). Main thread, innermost app frame, ~61k attributed
samples: begin_frame 18.9% (mostly fence/acquire waits inside the
frame), `_Cnd_signal` 17.3%, `_glfwPollEventsWin32` 13.7%, end_frame
6.6%, `_Mtx_lock` 5.0%, chunk-map locking ~6.8%, malloc/free ~5%. The
sync-primitive callers: `Presenter::post` notify ~7.8%, stream-worker
wakes (`generate_chunk`, `process_completed_chunks`, far-region queue,
prefetch) ~9%, `begin_frame`'s call mutex ~4.9%. The cull walk itself is
only ~3% of samples -- flush's 0.44 ms is mostly *not* walk math at this
attribution granularity; the walk phases measured separately still hold.

**Presenter notify trimmed.** `post` now notifies only when the worker
is actually asleep on `work_cv_` (`waiting_` flag under the same
mutex): a worker inside `vkQueuePresentKHR` picks the request up on its
next loop, so the per-frame syscall is skipped whenever the presenter
keeps up.

**Inter-pass gaps are noise.** GPU Trace queue ranges for two settled
frames: 21 actions each, ~45 us total inter-action gap, one ~33 us
bubble before the final draws (swapchain/present transition). Merging
sky/post passes would recover <0.05 ms -- not worth it.

**Flat-colour fragment probe: vis buffer fails its own bar.** Early
`return` at the top of `chunk.frag` (texture, noise, lights, fog,
emissive all skipped), rebuilt and re-measured, then reverted:
scene:opaque 0.45 -> 0.29 ms, godrays 0.22 -> 0.19, total gpu
0.83 -> ~0.65 ms. Fragment shading is ~0.16 ms -- ~19% of GPU, ~36% of
the opaque pass. Under the agreed ~25%-of-GPU bar for a visibility
buffer, and the wall is CPU-bound anyway (~1.0 ms vs 0.65-0.83 gpu), so
a vis buffer is skipped. The cheaper far-fragment variant stays on the
table: it attacks the same 0.16 ms without a new pass.

**Where the frame sits now:** wall ~1.0 ms = flush cpu ~0.45 (walk
~0.33 + merge/emit/water ~0.10) + begin/end_frame sync ~0.25 (fence
waits, call mutex, glfw poll) + present now async + misc ~0.2. GPU
~0.65-0.83, no longer co-limiting. Remaining levers by size: the
walk's Hi-Z/plan-emit tail, glfw event polling cadence, and the
stream-worker wake traffic on the frame thread.

### Hi-Z auto-gate + region-size A/B (run 266)

The `40e762af` A/B isolated the post-arc regression: at rd 32 / LOD 6/16
the old build ran wall 0.50 / gpu 0.43 / cull+emit 0.07 vs HEAD's
~0.74 / 0.63 / 0.21 at default tuning. Two structural causes, both now
measured and gated:

**Region size is the workload, not the code.** `--region-size 4
--lod0-distance 12` (restoring e5099687's pre-shrink footprint) cut
region instances 1150 -> 412 at rd 32 and cull+emit 0.21 -> 0.13. The
2/8 shrink was tuned at rd 96 where GPU vertex cost dominated; at
rd <= 48 the frame is CPU-bound and the extra drawables are pure loss.

**Hi-Z is net-negative at rd <= 48.** Same-config A/B: rd 32 wall 0.69
with Hi-Z vs 0.57 without (gpu 0.60 vs 0.42); rd 48 wall 0.76 vs 0.70
(gpu 0.65 vs 0.48). It culls ~800 runs/frame but the pyramid pass +
verdict bookkeeping costs more than the overdraw it saves at these
triangle counts. `configure_device` now auto-gates Hi-Z off when the
render distance (`--chunks`, default 32) is <= 48; `--nohiz` still
forces it off and rd > 48 keeps the old behaviour.

**Settled results** (region 4/12, auto-gated Hi-Z off):

| config | wall | gpu | cull+emit | draws | tris |
|---|---|---|---|---|---|
| rd 32 | 0.45-0.47 | 0.28 | 0.11 | 283 | 679K |
| rd 48 | 0.51-0.54 | 0.33 | ~0.15 | 500 | 1.01M |

rd 32 is now at parity-or-better vs `40e762af` (0.50 / 0.43 / 0.07 /
301 / 684K) -- the residual walk delta is ~0.04 ms. Strict validation
clean over 6000 frames. Open: whether region size should also become
render-distance-conditional (4/12 at <=48, 2/8 above) rather than a
flag, and re-testing Hi-Z at rd 96 to confirm the gate threshold.

**rd 48 settled A/B with `--hiz` force-on** (new flag; `--nohiz`/`--hiz`
are now the explicit overrides of the auto-gate): Hi-Z ON wall
0.54-0.58 / gpu 0.45 / 435 draws / 916K tris vs OFF wall 0.51-0.54 /
gpu 0.33 / 500 draws / 1.01M tris. Hi-Z loses ~0.03 ms wall and ~0.12
ms gpu at rd 48 -- the pyramid pass costs more GPU than the ~65 culled
draws save, and the verdict bookkeeping adds walk time. The <= 48
gate threshold is confirmed; the untested gap is rd 56-64.

**rd 64 + the rd-96 question answered.** `--chunks 96` boots at rd 64 --
the settings codec clamps render distance to 2..64 and the boot settings
override the flag, so the rd-96 fly view that motivated Hi-Z is not
reachable on this build. rd 64 settled A/B (region 4/12), default
camera: Hi-Z ON wall ~0.70 / gpu 0.48 / 622 draws vs OFF wall ~0.62 /
gpu 0.40 / 820 draws. Near-horizontal `--cam 0,-10,0,0,300` (Hi-Z's best
case): ON ~0.67 / 0.48 / 607 draws vs OFF ~0.61 / 0.39 / 817 draws. Hi-Z
loses at every reachable distance and both views -- it culls ~200-290K
tris but the pyramid pass + verdict bookkeeping costs more. The gate is
now `render_distance <= 64`: off by default everywhere the game can go,
`--hiz` opts back in.

**Hi-Z becomes a settings row, default off.** The distance gate is
replaced by the thing it was approximating: `hiz_occlusion` is now one of
V1's own settings rows (`kVulkanRows`, Vulkan category, toggle, default
off), persisted in `user://settings.cfg` beside `frustum_culling` and
friends. `--hiz`/`--nohiz` remain the run's own A/B and are not written
back -- the `--nocull` precedent. Startup resolves
`options.hiz && (hiz_occlusion || hiz_force)`, so the file's row, the
menu toggle mid-run (`set_hiz_occlusion`, effective next frame) and the
flags all land on the same switch. `test_v1_settings_file` round-trips
the new key; gates clean except the pre-existing rescheck failure.

### Frame trims, crossing fix, altitude hole, auto far-merge (run 267)

Four commits after run 266, all on the same recipe unless noted.

**Frame trims shipped** (`a8a4086b`): glfw event polling moved to every
4th frame (~250 Hz -- the pump was ~14% of main-thread samples) and
`ThreadPool::enqueue_task` now notifies only when the target worker is
actually asleep (`PerWorker::waiting` under the queue mutex). Settled
wall ~0.96-1.04 ms across three runs.

**Reprioritize shell scan bounded** (`be3689a9`): `MeshReprioritize` had
grown to ~6.9 ms per chunk-border crossing -- the far2 tier's shell
walked ~127k guaranteed-empty cells per crossing at rd <= 48 (far2
starts at 50, beyond render distance). `vert_range` is now capped at the
world's column count and the horizontal reach at render distance + 2,
both derived from what streaming can actually load. Measured 6.9 ->
2.1 ms avg, matching the `--far2-distance 0` A/B. All 1347 tests pass.

**Acquire-timeout freezes fixed** (`243c44ee`): the 60 s `--fly` runs
showed ~1 `vkAcquireNextImageKHR` timeout per 50 s -- a ~250 ms freeze.
Cause: the presenter thread ran at normal priority, so during streaming
bursts (15 pool workers saturating cores) a queued `vkQueuePresentKHR`
waited out a run queue, presents landed late, swapchain images stayed
checked out, and acquire starved for its full timeout. Two fixes:
presenter thread raised to `THREAD_PRIORITY_ABOVE_NORMAL` (same
treatment the cull-walk workers already had) and swapchain
`minImageCount + 2` (was +1) for one more image of slack. Two
consecutive 60 s fly runs: zero timeouts, worst frame ~50-79 ms (the
remaining spikes are the mesh-queue drains, same as `40e762af`).

**Altitude chunk-hole fixed** (`6afb0165`): flying to y~500, stopping,
and dropping made a band of full-detail chunks vanish until ascending
again. At altitude the whole ground column is past
`lod0_region_min_distance`, so thousands of chunks merge into far
regions; on the way down the unwind frees regions via the
`sources.size() < 2` path, which keeps `active_chunk_keys` and requests
a visibility walk -- but `far_region_visibility_may_have_flipped` only
models distance shells and the player chunk, not `region.active`, which
`in_region_mesh` reads directly. The walk skipped the just-freed
regions, members stayed hidden forever (no crossings left to
re-trigger), and only re-ascending -- which re-straddles a shell --
brought them back. `FarRegionRenderData` now records `sync_active`
alongside the other sync inputs and a mismatch counts as
may-have-flipped. Instrumented repro (env-scripted climb to y=500,
drop to y=70): 71 chunks stuck hidden in freed regions before, 0 after.
Repro harness and all instrumentation reverted before commit.

**Far-merge tuning is now render-distance-conditional** (`50f02666`):
the compiled defaults (2x2 regions, lod0>=8) are the rd-96 sweep's
answer; where the CPU walk binds first the A/B went the other way. On
the first `set_mesh_render_distance` call -- the one both the vk tool
and the engine controller make before streaming, while the region key
grid is still unbaked -- rd <= 48 picks 4x4/lod0>=12 and rd > 48 keeps
2x2/8. Explicit `set_far_merge_tuning` (the `--region-size` /
`--lod0-distance` flags) still wins; a mid-run distance change cannot
retune because regions already exist.

A/B, auto vs forced `--region-size 2 --lod0-distance 8`, last ~5 s
windows of `--fly --frames 40000` runs (settings LOD 16/32, godrays on):

| rd | picked | auto wall / gpu | old wall / gpu |
|---|---|---|---|
| 24 | 4/12 | 0.55 / 0.31 | 0.58 / 0.31 |
| 32 | 4/12 | 0.64 / 0.38 | 0.80 / 0.34 |
| 48 | 4/12 | 0.77 / 0.41 | 1.39 / 0.32 |
| 64 | 2/8 | 1.68 / 0.33 | 4.58 / 0.45 |

The rd 64 pair ran identical config, so its gap is fly-run terrain/state
variance, not the feature. Stationary confirmation (`--frames 80000`,
world fully streamed; resident chunk counts identical between configs
at every rd, so generation output is provably the same):

| rd | draws auto vs old | wall auto vs old | gpu auto vs old |
|---|---|---|---|
| 24 | 392 vs 371 | 0.47 vs 0.48 | 0.37 vs 0.36 |
| 32 | 460 vs 563 | 0.51 vs 0.55 | 0.47 vs 0.43 |
| 48 | 678 vs 1173 | 0.56 vs 0.72 | 0.53 vs 0.52 |
| 64 | 998 vs 2073* | 0.69 vs 1.08* | 0.64 vs 0.58* |

*same 2/8 config both sides -- the old run was still catching up on
dirty-queue work (94 vs 49 ms/s), so its world was less merged; run
variance, not a feature delta. Stationary wins are smaller than fly
because crossing/streaming churn is where the 4x drawable count hurt
most; rd 24 is break-even (lod_distance=16 leaves chunks at distance
9-12 full-detail, which lod0>=8 merged and lod0>=12 does not -- auto
draws slightly more there, wall still par). GPU pays ~0.02-0.05 ms of
off-frustum verts for the bigger regions; wall wins because the frame
is CPU-bound. Gates clean, 1347 tests pass.

### Dirty-region scan, godrays skip, loading-tail ceiling (run 268)

Three commits after run 267, all measured on `--stream --chunks N
--frames F` runs at the user's LOD 16/32 settings.

**Far-region queue scanned its whole map every frame** (`mesh_manager_*`).
`process_far_region_queue` iterated every entry of `far_regions` to find
dirty candidates; at 2x2 regions and rd 64 that is tens of thousands of
entries for a handful of dirty ones -- MeshQueueFar ran ~118 ms/s of pure
scan, and DirtyMeshQueue ~119 ms/s total, forever (the "perpetual churn"
was the scan, not rebuilds: surfaces and draws were already stable). A
`dirty_far_region_keys_` set, maintained at the single dirty-mark site
and pruned of cleared/gone entries each pass, takes MeshQueueFar to
~0.25 ms/s and DirtyMeshQueue to ~0.87 ms/s at the same rd 64 / 2x2
config (`bin/rd64_2x8_fix.out` vs `bin/rd64_2x8_long.out`).

**Auto far-merge now covers every reachable distance** (`kAutoMaxDistance`
48 -> 64). The rd 64 question run 267 left open is settled: both tunings
run to full settle (`--frames 80000` / `250000`, stationary), and
4x4/lod0>=12 still wins on wall -- ~0.69-0.86 ms vs ~1.0 ms, 998 vs 2052
draws -- while 2x2's GPU edge (0.38 vs ~0.6 ms, fewer submitted tris from
the more aggressive merge) does not matter on a CPU-bound frame. Every
settings path clamps render distance to <= 64 (the V1 codec and
`settings_menu_codec.cpp` both), so the rd-96 answer the compiled
defaults encode is unreachable; it stays only as the >64 hedge. The
mid-run retune concern is moot: one tuning is correct everywhere.

**Godrays pass skipped when the sun is not visible** (`vk_post.cpp`).
`sun_visibility <= 0.02` already made the shader's tap loop a no-op, but
the full-screen pass still recorded every frame -- benchmark views
report `visibility 0.00` with 52 taps of setup for a copy. The pass is
now not recorded at all below the shader's own cutoff (verified: it no
longer appears in `gpu passes`), and the tap count scales with
visibility (`min(1, vis/0.5)`, floor 4) so a faint source marches
coarsely. When the sun is up the pass and its quality row are unchanged.

**Loading-tail clocks ship at 8 ms, not 1000** (`frame_budgets.hpp`,
`world_updater_budgets.cpp`). The latch's loading budgets (512 rebuilds,
512 uploads, open clocks) re-arm whenever the fill settles with mesh
work pending -- including mid-flight quiet moments -- and an open clock
let one frame pop ~384 rebuilds for a 32.7 ms `slow-queue` frame. A/B on
`--fly --frames 60000` rd 32 (`bin/fly_tail_{default,8ms,newdefault}.out`):
open clocks gave 49 frames >16.7 ms / 12 >33.3 ms / worst 51.1 ms; the
8 ms ceiling gives 36-58 >16.7 ms (the work spreads over more frames)
but **0-1 >33.3 ms / worst ~32 ms**. The docs' own interleaved tail-clock
study (`docs/streaming.md`) found no tail-duration cost to the ceiling,
and the fill itself runs on the active budgets -- only the post-fill
drain and flight re-arms take the loading clocks. Default changed;
`FARLANDS_LOADING_TAIL_BUDGET_MS` still overrides for A/B.

Also this session: `rescheck` green again -- 68 orphaned `.import`
sidecars (sources deleted long ago) moved to `bin/stale_imports_backup/`
(gitignored, recoverable). Gates clean, 1347 tests / 2,251,656 assertions
pass.

### Slow-frame attribution and the unload/remesh drains (run 269)

The hitch tail got a per-phase probe and three bounded drains, all
measured on `--stream --chunks 32 --fly` rd 32 at LOD 16/32.

**Probe**: `tick_world_update` (world_session_internal.hpp, called from
`StreamedWorld::tick`) snapshots the perf timers around
`WorldUpdater::update` and prints `[slow-world] <ms>: <phase> <ms> ...`
when the update alone passes 12 ms. It named the causes directly
instead of guessing from averages.

**ChunkUnload was the worst frame, not the mesh queue.** With the
count-only drain (`unloads_per_frame` 200), a fast fly produced
`[slow-world]` events up to 73.5 ms of which ChunkUnload alone was
64.9 ms -- each `try_unload_chunk` takes shard locks, notifies the
mesh manager, tears down GPU slots and runs `destroy_surface`'s
pending-copy scans, so 200 of them is a multiple-frame burst. A new
`unload_budget_ms` (default 4.0, `FARLANDS_UNLOAD_BUDGET_MS` override,
0 disables) clocks the drain like the mesh budgets do: A/B on the same
fly (`bin/fly_unload_{off,on}.out`) took slow-world events 308 -> 173
and removed ChunkUnload from every worst frame (top was 41.5 ms
ProcessCompletedChunks; ChunkUnload's own worst dropped to ~3.7 ms).

**Two unbounded tails inside the completion drain** (`chunk_world*`).
`drain_cross_boundary_and_prune` ran `take_all()` on the
cross-boundary vegetation remesh queue every call -- a crossing can
queue hundreds, each writing chunk data and dirtying a mesh -- and
scanned both pending-placement maps every frame under a mutex. The
remesh drain now takes at most 64 per call with a 2 ms clock and
re-queues what it did not reach (`CrossBoundaryRemeshQueue::take`),
and the placement prune runs every 16th drain (`placement_prune_divider_`).
The light-propagation result drain inside `process_completed_chunks`
is also bounded by the frame's effective budget now.

**Shared drain window, file-cap split** (`world_updater*`). The
loading clocks share one 8 ms window across the install, mesh-completion
and dirty-queue phases; `process_mesh_budgets` returns the window's
spend so `update` can hand `process_far_region_visibility` what is
left. The function moved verbatim to `world_updater_budgets.cpp` (the
cap forced the split) and the constant to `world_updater_internal.hpp`.

**Godrays tap curve retuned** (`vk_post.cpp`): full taps at
visibility >= 0.3 (was 0.5), floor scale 0.1 below that. Fewer tap-count
transitions in the band where rays are actually visible; the pass skip
at <= 0.02 is unchanged. Dusk/dawn shots were captured for the eyeball
check (local `bin/` BMPs, not committed): `--cam 270,0` faces the dusk
sun at -X, `--cam 90,0` the dawn sun at +X, and `--chat-line
"/time set dusk|dawn"` needs `MSYS_NO_PATHCONV=1` under Git Bash or
`/time` becomes a path.

**Where the tail stands**: 60 s fly runs went 697 -> ~126 slow-world
events (>12 ms update) and worst frame ~73 -> ~34-37 ms. The residual
is no longer one cause: ProcessCompletedChunks bursts (6-25 ms, the
install/light/dirty loop plus shard-lock waits against the workers),
ChunkLoadUnload scans (up to ~18 ms), occasional DirtyMeshQueue /
MeshQueueOverhead / FluidSimAdvance / FarRegionVisibility spikes. Each
is now budgeted or bounded; what remains is per-iteration cost inside
the loops, the next place to look if the tail still feels busy.

Gates clean, 1347 tests / 2,251,656 assertions pass.

### Mob sight ray was O(distance) per body per tick (run 270)

Reported: ~1500 goblins at ~200 fps beside the player, ~10 fps at
100-200 blocks. The cause was the sight check, not the crowd.

`Goblin::behavior_state` (`goblin_behavior.cpp`) and V1's port
(`mob_fight.cpp::step_body`) both computed `sees` -- a block ray
from the body's eyes to the player's -- for every body with a target,
every 20 Hz think tick, at any distance. The Godot ray walks the line
through the chunk map; the vk port samples it every quarter block, so
a 150-block gap is ~600 `get_block_world` calls per body per tick.
1500 bodies x 20 Hz x ~600 lookups is tens of millions of map queries
a second; beside the player the same rays are a few dozen samples,
which is why the cost only appeared with distance.

The flag feeds exactly three policy reads, all short-range: `in_reach`
(gap <= reach + slack), `press` (gap <= close_gap) and the hunt
acquisition (gap <= aggro_range, itself already distance-gated on the
Godot side). Past `max(close_gap, reach + reach_slack, aggro_range)`
the value cannot change a decision, so both sides now skip the ray and
report `sees = false` there -- behaviour identical, cost bounded at
~16 blocks of ray per body per tick regardless of crowd size or
spacing. `hunt_player`'s own `sees` call was already behind its
aggro-range check and is unchanged.

Gates clean, 1347 tests / 2,251,656 assertions pass.

### Godot vs V1 timings, same machine same settings (run 271)

`py tools/check_timings.py --runs 3` for the Godot side (isolated
APPDATA, release extension `template_release` built 2026-12-21 12:09,
1152x648 window, rd 32 pinned) and `bin/vulkan_v1_release.exe
--novsync --novalidation --stream --chunks 32` for V1 -- V1's window is
its 1280x720 default, ~20% more pixels, so its frame wins are
understated. All timings within `timings_baseline.txt`.

Fill (fresh world, rd 32):

| | Godot | V1 |
|---|---|---|
| chunks | 20,230 | 23,968 |
| time | 1.73 s | 2.14 s |
| throughput | 11,682 chunks/s | 11,183 chunks/s |

Parity, as expected -- worldgen and meshing are the same shared core.
The chunk totals differ because the probes count residency differently
(Godot's `loaded=`, V1's filled ring); the rate is the comparable
number.

Flight, 640 blocks in 20 s at 32 blocks/s:

| | Godot | V1 |
|---|---|---|
| mean frame | 1.09 ms (~909 fps) | 0.61 ms (~1,639 fps) |
| worst frame | 17.25 ms | 22.84 ms |
| frames >16.7 ms | 1 / 18,185 (0.01%) | 12 / 32,780 (0.04%, 0.60/s) |
| frames >33.3 ms | 0 | 0 |
| chunks streamed | 22,796 (~1,140/s) | ~18.4k mesh builds (~1,000/s) |

Standing still, settled world:

| | Godot | V1 |
|---|---|---|
| mean frame | ~0.81 ms (~1,230 fps) | ~0.48 ms (~2,100 fps) |
| steady worst | 2.02 ms | ~2.6 ms per-second worst |

V1's mean frame is ~1.7-1.8x faster in both probes; the gap is engine
overhead (scene tree, rendering server) the shared world/mesh code does
not pay. Honest caveat: V1's >16.7 ms tail during flight is busier than
Godot's (12 vs 1 events) -- the streaming-burst tail runs 269-270 have
been bounding -- though nothing crossed 33 ms on either side, and V1's
worst single frame (22.84 ms) is a burst, not a freeze.

### Mob path planning on the worker pool (run 272)

The run behind closing the "Mob path planner" row of `docs/v1-open.md`:
V1's mob routes moved off the frame thread onto the engine-free
`src/pathfinding/` services -- `nav::PathService` A* (string-pull
smoothed waypoints) on `vk_stream`'s `ThreadPool`, a `NavFieldService`
shared crowd field tried first on every ask, and a per-frame drain of
finished jobs into each body's `route_job` mailbox
(`src/engine/mobs/mob_paths.cpp`). `kRoutesPerFrame`/`route_budget_left()`
are gone; the chase/stroll/loot asks submit and the body keeps its old
route until the answer lands.

Command:

```
bin/vulkan_v1_release.exe --user user/mobpaths --stream --player \
    --novsync --novalidation --chunks 4 --frames 3000 \
    --chat-after 90 \
    --chat-line "/summon zombie 500" --chat-line "/summon zombie 500" \
    --chat-line "/summon zombie 500" --press W
```

Result, exit 0:

- `[v1] ran 3000 frames: 0.82 ms avg, 39.21 ms worst` with 1433 zombie
  bodies (the summon ring seats fewer than the 1500 asked) chasing a
  walking player -- the whole mob sim, crowd push and route mailbox
  drain included, on a frame thread that never plans.
- `[v1] nav trace: ... 4333 plans, found 4333, truncated 0, failed 0`
  and the trace file's `ASK n`/`PLAN n` pairs match one-for-one: the
  trace job number (`route_trace_job`) fixed the earlier bug where every
  drained answer printed the latest counter.
- `scons gates`, `scons v1release` and `bin/run_tests.exe` (1347 cases,
  2,251,656 assertions) all pass.

`plan_route` stays as the synchronous fallback for the pool-less demo
and headless paths; `nav_route_cache.cpp` stays Godot-side.

### Evidence sweep: the unproven rows (run 273)

The run behind closing six "unproven" rows of `docs/v1-open.md`. Small
`[v1]` prints were added where the log had none (`[v1] air` on breath
transitions in `vk_scene_hand.cpp`, `[v1] crowd: N bodies woke` in
`mob_sim_crowd.cpp`, `[v1] tooltip: "<name>"` on hover change in
`vk_hud_overlay.cpp`, deepest-column depth in `print_water_ring`), then
scripted probes produced the lines.

- **Air bar / drowning.** `--pond 12 --chat-line "/tp 4 245 0"` put the
  eye in the pond's 7-deep column: `air: breath starts draining` ->
  `air: out of breath` -> ten `health: the world took 2.0 half-hearts`
  -> `the body died at 4.00,245.00,0.00`. Earlier `/tp` attempts
  showed the failure modes worth keeping: `/tp` onto a lake column
  the live fluid sim had already drained (`in_water=0`, no drain), and
  `/tp` 58 blocks up (`the world took 54.0 half-hearts` -- a fall, not
  a drown).
- **Two bodies pushing.** The 300-zombie dogpile printed
  `crowd: pushed 28 of 301 apart (largest 0.040 blocks, body 156
  against body 196)` and 22 more like it.
- **A body waking -- and the bug it found.** First attempts parked
  nobody: a diagnostic pass showed `busy 0, moving 200` for the whole
  crowd. The cause was a units bug in `mob_sim_crowd.cpp`: the sleep
  slot's `speed` was the sim's per-tick velocity length **multiplied by
  `mob_rig::kTickRate`**, so a standing body's ~0.078 read as ~1.56
  against `still_speed` 0.1 -- nothing could ever park. The game
  (`goblin_sleep.cpp`) compares the raw `get_velocity().length()`; the
  multiply is removed. After the fix a lone zombie at 60 blocks read
  `moving 0` and `crowd: 1 of 1 asleep`; five zombies at ~45-50 blocks
  read `10 of 10 asleep`/`5 of 5 asleep`.
- **The wake itself.** Parked bodies only glimpse-wake on a ~120 s
  cadence (the policy's own throttle, same as the game's), so the
  probe walked the player back: `/fly` + `--input "30,W,15"` toward
  the sleepers printed `crowd: 1 bodies woke` five times as the crowd
  crossed the park line, then `5 of 5 asleep` after the player flew on.
- **Tooltip.** `--inventory --give iron_sword 1 --pointer 4,408,480`
  (hotbar slot 0 at the 1152x648 panel geometry) printed
  `tooltip: "Iron Sword"`; the shot has the drawn box.
  An earlier hover over a stone stack printed `tooltip: "Stone"`.
- **Goblin on screen.** `/summon goblin 6` + `--shot` produced a
  goblin_shot BMP/PNG pair (the shot is 1152x648, not the 1280x720 the
  window asks for).
- **Save cross-check, other direction.** `probes/probe_save_open.gd`
  against a dir holding V1's `chunks/world.meta`+`inventory.bin`:
  `PROBE meta exists: true`, `load metadata: true`, `seed: 12345` --
  the game opens V1's save metadata. Both probe runs then crashed in
  Godot teardown (access violation at 0x120 after `quit(0)`), a
  shutdown bug worth its own look; the printed verdicts precede it.
- **Phase 6's Godot-side checks**: the save half is the probe above;
  the fresh A/B baseline is run 271's timings table.

`bin/run_tests.exe`: 1347 cases, 2,251,656 assertions, all pass;
`scons gates` clean.

### Mob draw path and `.mtl` rows were already closed (run 274)

Auditing the two remaining "mob" substitutes in `docs/v1-open.md`
turned up that both rows described a client that no longer exists:

- **Draw path.** `Mobs::draw_parts` (`src/client/mobs/vk_mobs_draw.cpp`) feeds
  `SkinPass::add_mob_instance` one instance record per body (per-part
  pose matrices plus light/layer) and the instanced vertex stage
  (`shaders/skin_instanced.vert`) transforms and shades every vertex
  on the GPU; `scene:bodies` is a single pass draw, not CPU-collected
  triangles. `p.skins` is a member of `SceneResources`
  (`vk_scene_setup.hpp:47`), never null, so every mob with a loaded
  skin takes this path; only a model whose PNG fails to load falls
  back to the flat overlay.
- **Skin `.mtl`.** `load_mob_skin` (`src/client/mobs/vk_mobs_skin.hpp`) reads
  the PNG beside the OBJ -- which is also all the game reads, since
  neither `Goblin2.mtl` nor `zombie_atlas.mtl` ships in the tree
  (the OBJs' `mtllib` lines point at files that do not exist; Godot's
  `goblin_model_rig.cpp` hardcodes `Goblin.png` for the same reason).
  The skin is uploaded as a texture-array layer and `skin.frag`
  samples it per-pixel at the mesh's real uvs; the earlier probe
  printed `Goblin.png 64x64, 180 of 180 triangles take its texel`.
  The only approximation left is the source=2 flat-colour fallback a
  face with no uv takes, which no shipped model exercises.

Both rows removed from the open list; remaining substitutes are the
screen wipe, block icon art and hotbar keys.

### Block icon art: verified against the game's own renders, alpha bug fixed (run 275)

The "block icon art" substitute is closed, and closing it found a real
parity bug.

- **The lit-quad path is the game's icon, re-derived.** `icon_faces`
  (`src/client/ui/vk_block_icon.hpp`) uses the game's own camera (45 deg
  round, 30 up, ortho size 1.75), the same three camera-facing faces
  in the same texture order (`texture_indices` is +X,-X,+Y,-Y,+Z,-Z,
  the mesh's surface order), the same far-to-near painter order, and
  per-face light constants measured off the game's rig.
- **Pixel-level check.** `probes/probe_icon_dump.gd` loads Main.tscn,
  lets `BlockIconRenderer` finish its batch, and saves its 192x192
  icon captures to `user://icon_<id>.png`. Re-rasterizing V1's formula
  in Python and diffing against those captures: stone, bedrock, snow
  and grass icons match with **MAE 4.8-7.9/255, median 1-2** (the
  residual is MSAA edges and the affine fit). The gain/sheen constants
  reproduce the game's two-light-plus-ambient rig essentially exactly.
- **The bug: texture alpha.** The game's icon material is a plain
  `StandardMaterial3D` with transparency never enabled, so the icon
  render is opaque -- verified on the dumped glass icon, whose alpha
  histogram is identical to grass's (every covered texel ~255).
  V1's `ui.frag` kLit mode discarded `texel.a < 0.1` and multiplied
  the output alpha by `texel.a`, so glass, torch, chain, short_grass
  and acid icons were mostly holes, and `vk_icon_art`'s shatter mask
  inherited the same cutout. Both now treat a lit face as opaque:
  the shader ignores texture alpha, and the shatter's mask is the
  face-quad coverage the game's silhouette alpha actually is.
- Item sprites (`UiMode::kBlock`) keep their alpha cutout -- that path
  draws the raw layer, which is what the game's item fallback does.

Row removed from `docs/v1-open.md`; remaining substitutes are the
screen wipe and hotbar keys.

### Hotbar digits: gated like the game's, kept bindable (run 276)

The "hotbar keys" row is closed. Two halves:

- **A parity bug, fixed.** The game reads `KEY_1..KEY_9` in
  `PlayerController::_input`, which returns early while inventory,
  table, chat, settings or the wand menu is up, and `Hotbar::_input`
  gates the same way -- a screen up keeps the digits. V1's hotbar
  action loop had no such gate, so a digit press with a screen open
  moved the held slot. `vk_hud_input.cpp` now wraps the loop in
  `!screen_open()`, the same gate the wheel and drop already use.
  Verified with scripted input: `--inventory --input 3,3` and
  `--input 6,6` print nothing and select nothing; without a screen
  the same presses pick slots 2 and 5.
- **The deliberate difference stays.** The game's digits are hardcoded
  physical keycodes; V1's are `hotbar_1..9` actions with defaults on
  the same physical keys (`GLFW_KEY_1`/`SDL_SCANCODE_1`, matching
  `get_physical_keycode`), bindable through the shared
  `settings.cfg [controls]` like every other action. Rebinding is a
  superset of the game's behaviour, not a gap.

Row removed from `docs/v1-open.md`; the substitutes table is now the
screen wipe alone.

### The screen wipe: the game's pile, seal and blast (run 277)

The last substitute row is closed. `src/ui/curtain_bodies.hpp` replaces
the old upright-column rule (deleted): V1's own small 2D rigid-body rule with the
game's numbers -- the 4.4-times gravity, entry speed and spin spreads,
the 0.86 collider, 0.08/0.9 damping, SAT contacts against the walls and
every neighbour at the game's 300 Hz, the 8 px / 0.2 rad still test at
0.06 s with the 6 px crush limit, and the same coverage read (90% inside,
top still 0.3 s, 4 s fuse). The hold is the game's seal: the drawn
squares swell at 2.4/s to 3.4 until a 160x90 coverage stamp calls the
wall exact or the 2 s fuse does, then the lattice takes over for
`kHoldTime`/`kSealedHold`. `curtain_math.hpp`'s `Cell` gained the
reveal's own drift and spin plus the press-to-skip blast
(`blast_lattice`, `kBlastSpeed`/`kBlastDamp`/`kBlastVary`/`kBlastSpin`),
and `Window::any_press_edge` feeds the game's "any press" skip through
`Launcher::curtain_press` with its 80 ms guard.

Two bugs the verification caught:

- **The curtain was never drawn past the fade.** `vk_hud.cpp` gated
  `launcher_.draw` on `active() || cover() > 0`, and `cover_` is the
  0.3 s reveal fade -- the ~8 s pile/seal/hold/reveal ran invisibly.
  `curtain_active()` joins the gate. The old substitute had the same
  hole; nobody had watched it.
- **Coverage fuse, faithfully.** The pile's top layer parks just above
  the screen's top edge (centre test), so `filled` settles at ~0.87 and
  the cover declares at the 4 s fuse rather than the still rule. The
  game's `process_cover` measures identically, so a Godot pile that
towers the same way fuses the same way; the seal swell covers what the
  metric misses either way.

Verified with `FARLANDS_SHOT_BURST` frame series: the fall shows the
world through the raining squares, the seal closes it to 98% black, the
hold is a still wall, and a scripted Space press at 6 s throws the
lattice -- black fraction collapses 0.86 -> 0.00 in ~0.4 s with the
squares thrown outward from the press point (edge density 0.43 vs
centre 0.19), the game's own blast shape. 1348 tests pass; the new
cases pin lattice determinism, the blast spreads, the pile's cover and
seal.

`docs/v1-open.md`'s substitutes table is empty; only the structural
rows remain.

### The SDL3 window backend builds and runs (run 278)

`VK_WINDOW=sdl scons v1release` now compiles `src/client/platform/vk_window_sdl.cpp`
against SDL 3.4.22 (`C:/SDL3-devel-3.4.22-VC/SDL3-3.4.22`, overridable with
`SDL3_DIR`). The file had been written against an older SDL3 surface and
failed on four names: `SDL_SetMainReady` is gone (`SDL_MAIN_HANDLED`
covers `main`), `SDL_WINDOW_FULLSCREEN_DESKTOP` is `SDL_WINDOW_FULLSCREEN`,
`SDL_CreateWindow` takes the flags word, and the Vulkan entry points need
the SDL3 Vulkan header included directly -- the umbrella header no longer
pulls it in.

Verified on this machine: windowed (`--launcher --frames 60 --shot`) and
borderless (`--borderless --frames 90`) both create the Vulkan surface,
render a populated frame and exit clean, with `SDL3.dll` beside the exe
(it is a runtime dependency, not committed -- `bin/` is ignored). Key
and button state come from `SDL_GetKeyboardState`/`SDL_GetMouseState`
polled inside `key_down`/`mouse_down`, so the scripted `--input` path
needs no SDL event plumbing; wheel, text, resize, focus and close all
arrive as `SDL_EVENT_*` in `poll_events`. Android remains unbuilt.

### The Tools page takes the game's own frame (run 279)

The page was a floating 400-unit panel; the game's is the transparent
`build_scrolling_page`: no panel at all, a title band, the button column
on its section plate, Back and Done on the bottom edge. `vk_tools_screen`
now computes that builder's own arithmetic in interface units -- the
248-unit content box, the scroll's insets, the 200x20 rows on a 24-unit
pitch from y=38, the footer band from y=-28 to -8 -- and draws the
nine-sliced `button.png` widgets and the `section_shadow` plate through
the same helpers the settings menu uses (`draw_section_plate` moved into
`vk_menu_widgets` for both callers). Pixel comparison against the Godot
probe's tools screenshot (`probes/probe_tools_shots.gd` saves it under
`user://tools_shots/`): title, all five row
labels and the footer land on the same bands; the button column's bright
run is the same rect.

Two chrome gaps found on the way: the Tools page and the two makers are
menu pages in the game, so the world behind them runs the panel blur --
`blur_screen_open` covered only menu and inventory, now it covers the
Tools page and the skin/block makers too (the liquid lab is its own
overlay and stays sharp, as the game's does). And the lab's backdrop is
black at 0.55, not the menu's 0.35 scrim.

The three makers themselves are still V1 layouts: the game's pages are
opaque ink canvases (white or near-black by the shared dark-mode row)
with a colour wheel, a live body preview, a right-hand button column, a
name field, a noise slider and a gallery dialog -- V1's are a centred
panel with eight swatches and inline cards. That restyle, starting with
the colour wheel V1 does not have, is the next pass.

### The Skin Maker takes the game's own frame (run 280)

The page is the game's `settings_menu_maker.cpp` layout now, not V1's
centred panel: an opaque ink canvas (white or near-black by the stored
`gui/skin_dark_mode` row), the 340x478 VHS-circle `ColourPicker` at
(20,20) with its hex readout under the title band, the live 3D body
preview centred in its 400x440 box, the four-button column at the top
right (DARK/LIGHT MODE, UV OVERLAY, the tool cycle, UNDO), the name
field over SAVE over LOAD at the bottom right, NOISE and "ESC to exit"
along the bottom. Escape closes LOAD's dialog before the page, as the
game's does.

Painting is the game's ray-cast kind, not the old flat canvas:
`pick_skin_body` (`vk_skin.cpp`) inverts `draw_skin_body`'s camera --
same yaw/pitch/zoom the pointer orbits and dolleys -- so a press names
the atlas face and texel it lands on, and `SkinPainter`'s new
`hit_face`/`box_face` bounds let fill and box stay inside that face.
The preview draws `noised_skin_image`, the slider's grain baked into a
copy the way `SkinPreview::set_noise` does, never into the skin. LOAD
opens the game's dialog: the 0.55 dim, the centred panel in the house
`effect_background` art (which is literally (33,33,33) -- the "dark"
screenshot is faithful), a five-column grid of 96px cards whose bodies
spin at the gallery's own rate, name and X per card, sidecar noise
restored on load and re-saved on save.

Verification: `--skin-maker` shot pixel-matches the Godot probe's page
(same button bands, same picker position, same bottom row); a scripted
pointer drag across the body changed 24,795 preview pixels and nothing
outside it; `--skin-maker-demo` still round-trips a stroke through
save/load headless; the gallery opens on a scripted LOAD click and
wears the game's own dark panel art. `Key::kZ` joined the key table for
the game's Ctrl+Z undo. Gates clean; 1354 tests / 2,251,656 assertions.

### The Block Maker takes the game's own frame (run 281)

The old `vk_block_gallery`/`vk_block_painter` pair is gone; the page is
the skin maker's twin on the game's `build_block_maker_page`: the same
opaque ink canvas and shared `gui/skin_dark_mode` row, the same picker
and hex band, a lit 16x16 cube in the 400x360 preview box (the game's
400x400 viewport y-squashed 0.9), the same four top-right buttons
(DARK/LIGHT MODE, UV OVERLAY, the DRAW/FILL/BOX cycle, UNDO), the name
field over SAVE over LOAD, NOISE on `gui/block_noise` and "ESC to
exit".

`vk_block_cube` is the preview's own math: the unit cube's faces from
`ViewmodelMeshes::build_unit_cube_mesh` scaled by 12 with affine UV
reads, the game's camera (fov 70, yaw -35, pitch 14, dist 37, orbit
0.35 rad/px clamped to +-85 pitch, zoom 0.25 clamped 12..40), its two
lights plus 0.35 ambient, and `pick_block_cube` -- the same triangle
raycast `block_preview.cpp` does, answering face UV so DRAW, FILL and
BOX land exactly where the game's do. Saves go to `user/blocks/` as
`<name>.png` plus the `<name>.json` `{"noise":...}` sidecar, clean
image only, the game's name rules ("myblock" fallback, 32 chars).

LOAD opens the same dialog the skin page has: 0.55 dim, the centred
660x504 panel in the house art, "LOAD BLOCK"/CLOSE header, a
five-column grid of 96px cards whose cubes spin at the gallery timer's
rate on the card rig (yaw -40 + spin, pitch 12, dist 33, environment
shading), name and X per card, sidecar noise restored on load.

Verification: scripted `--pointer`/`--input` runs -- a drag across the
cube centre painted 5 texels and recorded 1 stroke, FILL painted all
256, SAVE wrote `user://blocks/myblock.png` + `.json` under the blocks dir, LOAD opened the
gallery and a card click loaded `v1_maker_demo` back. Cube placement
and shading were pixel-compared against the Godot probe shots (lum
194.3 vs 196.6, mask IoU 0.876); button rows land within ~2 px. On the
way: both galleries' content insets were missing `UIArt::panel`'s
12-unit content margin -- fixed in the skin and block layouts alike.
Gates clean; 1354 tests / 2,251,656 assertions.

### The Liquid Texture Lab takes the game's own frame (run 282)

`vk_liquid_screen.*` is the game's page now, not V1's approximation:
`ui/liquid_lab_panel.hpp` holds the container arithmetic in pixels
(16 px margin, the framed panel, the 18 px title, the 1.0:1.5 body
split, the two 14 px-separated settings columns, the preview column's
LIVE/TILED/SHEET rows and the eight 32 px thumbnails, the footer), and
`vk_liquid_screen_draw.cpp` and `vk_liquid_screen_draw_popups.cpp`
paint it -- backdrop black at 0.55, the
section headers, the style-cycle button, the seed LineEdit with Roll,
the 21 slider rows on the game's slider art with the value centred on
the track (`String::num(v,3)`), the toggle buttons held-down-is-on, the
kernel OptionButton with its dropdown, the four 34x22 ramp stop
swatches opening the shared VHS-circle `ColourPicker` with OK/Cancel,
the three frame previews (LIVE current frame, TILED 3x3 seam check,
SHEET the strip itself, KEEP_ASPECT like the game's TextureRects), the
status/live/world lines, and the footer's sixteen widgets auto-sized
from the same font metrics the draw uses.

Playback is the game's clock: `frame_time` ticks at 20/s, Pause
freezes, a looping strip's last frame advances to index 1. Changes
debounce 0.12 s into one `liquid::generate`; the status line carries
the game's own readout plus the flat-top/bottom percentages. Save
writes `.rgba` (FARLLIQ1 + RGBA) + the `.json` sidecar in the game's
key order; the load list scans the sidecars; Delete removes both
pixel extensions; Bind writes under the target's own name. The two
deliberate differences stand: Live answers by width (`lab::live_answer`)
because V1 has no world-layer push, and the strip is `.rgba` not `.png`.

Verification: `--liquid-lab-screen-demo` prints the layout, one
generate's digest, a save's two files and the live answer, no window.
Scripted `--pointer`/`--input` runs on `--stream --chunks 4`: the
style button cycled Water->Lava (new digest), a click on the
resolution track produced a 27x27 strip, the kernel dropdown opened
and Warp regenerated, a ramp swatch opened the colour picker (the
wheel's saturated pixels in the shot) and OK/Cancel sat under it, and
a second slider press regenerated again. `--liquid-lab` shots show
the live and tiled previews carrying real strip pixels and the sheet
letterboxed exactly as KEEP_ASPECT_CENTERED does in the game. On the
way: the makers' Backspace path sat below the `maker_open()` early
return and never fired -- the makers' and the lab's fields now get
their own edge-tracked Backspace, Enter submits the seed, and
`Hud::on_text` routes to the lab's focused field (the skin maker's
missing `return` is fixed too). Gates clean; 1355 tests /
2,251,656 assertions.
