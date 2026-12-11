# V1's recorded runs

A claim that a thing works is worth what the run behind it is worth. This page is the record:
one line per run that was actually made on a machine, with the command, the commit it ran on
and what the log said. A row in `docs/migration-checklist.md` may say `[run: ...]` only when
its command appears here.

- **Machine**: the Windows development machine, one GPU run at a time (two V1 processes at once
  distort the frame timings they report).
- **Commit**: `e9192cf3` unless a run says otherwise.
- **Logs**: `/tmp/<name>.log` at the time of the run; the first and last lines are copied here
  so the record survives the temporary file.
- **What a run proves**: that the command exits 0 and that the lines quoted are what it printed.
  It does not prove that a picture looks right -- a run with a window is still needed for that,
  and a run with no line about a bar or a bar's pixels proves nothing about the bar.

| # | run | needs | exit | log lines |
|---|-----|-------|------|-----------|
| 1 | `scons test` | build only | 0 | -- |
| 2 | `bin/run_tests.exe` | build only | 0 | 1087 cases, 423,520 assertions |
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

**4. `bin/vulkan_v1.exe --ui-demo`** -- the pointer and key script through V1's settings screen,
no window. First: `[v1] ui-demo: 1152x648, panel scale left of the first row, 4 rows on page 0`.
Last: `[v1] ui-demo: click quit   page=7/8 selected=4 key=quit value= hover=4`. Exit 0.
What it shows: a slider dragged (`distance=33` then `distance=64`), the wheel moving the
selection, a page change (`page Vulkan  page=7/8`), a toggle clicked
(`frustum_culling value=Off`), and quit pressed.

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
| 36 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1133 cases, 423,520 assertions, all pass |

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
| 39 | `scons test v1release v1` then `bin/run_tests.exe` | 0 | 1158 cases, 423,520 assertions, all pass |

Run 38 is D3's settlement: the timed spawn is off unless a run asks for it, so the game's own
world is what V1 draws by default. The idle stroll and the swim stroke are code plus their two
tests; no run has raised a stroll (one roll in 120 ticks) or put a body in water, so their rows
are marked done on the tests and say so.

Brief 26's hurt edge is drawn as flat bands and its crosshair colour is picked but never fed:
the shot from `--stream --player --hurt 6` has no red edge, because the hurt window closed before
the frame the shot reads. The registry and its API are covered by test_screen_effects; no Vulkan
pass walks the stack.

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
