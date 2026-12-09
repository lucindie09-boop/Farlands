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
| 2 | `bin/run_tests.exe` | build only | 0 | 1087 cases, 422,803 assertions |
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

## What these runs do not prove

- No run here was watched with eyes on the window: the picture, the cracked block's look, the
  goblin's walk and the fight's feel are not measured by any line above.
- A line about a body's position proves the body moved, not that it moved well.
- The cull sweep proves two frames drawn from one process agree; it does not prove the world
  drawn is the world a person would expect.
