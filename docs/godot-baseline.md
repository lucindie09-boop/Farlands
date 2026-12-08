# The Godot baseline V1 is judged against

The numbers on this page are the *game's*, taken on the same machine and build as the
V1 measurements in [work-packages.md](work-packages.md), so that "V1 got faster" is a
comparison rather than a claim. They are wall-clock numbers: read them to one
significant figure, and re-take them after any change to the load path.

## What the run was

| | |
|---|---|
| Commit | `06e9ee23` (V1 streams through the game's world code) |
| Engine | Godot 4.7.1-stable, `Godot_v4.7.1-stable_win64_console.exe` |
| Build | `scons target=template_release`: the **release** extension, `bin/libgdextension.windows.template_release.x86_64.dll` (`voxel_engine.gdextension` maps `windows.release.x86_64` at that path) |
| GPU | NVIDIA GeForce RTX 5060 Ti, Vulkan 1.4.357, Forward+ |
| Render distance | 32 chunks for fill, settle and flight, as `check_timings.py` sets it |
| World | fresh, in an isolated `APPDATA` (no save, no terrain cache) |
| Seed | 12345 (the controller's default) |
| Spawn | `(0, ~252, 0)` -- the probes walk down from y=320 and find solid ground at y=250 |
| Resolution | 1152x648, passed as `--resolution` on every probe launch by `check_timings.py`; every probe prints the window it got (`window=WxH`) so a mismatch shows up in the output |
| vsync | disabled for the settle probe; measured with `--novsync` on the V1 side |

Reproduce with `python tools/check_timings.py --runs 3` for boot, fill, settle and the
flight, and `probes/probe_start_fill.gd` directly for the fill detail lines. Before it
measures anything, `check_timings.py` refuses to run unless the release library exists and
prints its path, size and mtime with the results, because a run that quietly fell back to
the debug library would otherwise be recorded as a release baseline. It also asks Godot
(`--verbose`) which library it opened and fails if the answer is the debug one.

## Numbers

| Metric | Value | Source |
|---|---|---|
| Boot: engine init | 1173 ms | `probe_launch.gd` `engine_ms`, median of 3 |
| Boot: title up | 109.6 ms | `probe_launch.gd` `title_ms`, median of 3 |
| Boot: world visible | 890.6 ms | `probe_launch.gd` `world_ms`, median of 3 |
| Fill, render distance 32 | 20,230 chunks loaded, `PROBE fill OK` | `probe_start_fill.gd` |
| Fill rate | *pending*: `PROBE fill rate chunks=... chunks_per_s=...` | `probe_start_fill.gd` |
| Settle, steady frame | 3.5 ms mean, 5.5 ms worst, ~283 fps | `probe_fps_settle.gd`, t=8..12 s at rd=32 |
| Flight, 32 blocks/s along +X, rd=32 | *pending*: `PROBE fly summary ... mean=...ms worst=...ms over16=...` | `probe_fly.gd` |

The boot, fill and settle rows above were taken on the **debug** extension; the release
re-take replaces them, and the two *pending* rows only exist once it has run. Nothing on
this page is filled in from anything but a run.

The settle sample is the last five seconds of a 12 s window; `settled=1`, `budget=4`,
`pending_mesh=0`, `queue depth=0` throughout, i.e. the world had finished streaming.

## What was broken, and what is still broken

Every headless probe used to exit `0xC0000005`. The crash is **not** in the game code:
`probes/probe_teardown_min.gd`, which touches no Farlands class at all, crashes the same
way. The dump names the faulting frame as
``godot::Theme::get_class_static'::`2'::`dynamic atexit destructor for 'string_name''``,
running inside `DllMain(PROCESS_DETACH)` -> `common_exit` -> `_execute_onexit_table`: the
vendored godot-cpp is at **`godot-4.5-stable`** while the engine is **4.7.1**, so a static
`StringName` is destroyed after Godot has released the string-name table it points into
(read at `0x120`, inside the Godot executable).

`tools/check_timings.py` now reads the probe's output and reports that exit as a known
teardown crash instead of a failed run; every caller still fails if the summary it needs
is absent, and any other non-zero exit is fatal. The real fix is a godot-cpp at the 4.7
tag, which is a dependency bump with its own build.

Two probe bugs blocked the run and are fixed:

- `probe_start_fill.gd` and `probe_fps_settle.gd` both called `bool(menu.get("_booted"))`,
  which is not a valid GDScript call when `_booted` is absent, so the probe errored out
  before printing anything and was killed by the timeout. They compare instead.
- `check_timings.py` allowed 120 s per probe, and it was raised to 420 s. It was not the
  load: at render distance 32 the world fills in about 3 s (`probe_fly.gd` reports
  `ready after 2.8s` for 22,059 chunks), and the fill probe's own settle line is seconds.
  The 120 s looked short only because the probes above were dying before they printed
  anything and hanging until the timeout, so 420 s is headroom for a cold shader cache
  rather than a measured need.

**Settle gate, fixed by measurement rather than by hope.** `check_timings.py` used to exit
with `the frame rate never settled in 12 s`, because `probe_fps_settle.gd` only counted a
run as settled when a second's mean frame was under 1.15 ms, i.e. about 870 fps. The
steady state on this machine is 3.5 ms, so `settle_1s` was `-1.00` on every run and the
gate could not pass at all. The probe now takes its ceilings from that measurement (4.5 ms
mean, 8.0 ms worst -- the measurement plus roughly 30% and 45%, enough for launch-to-launch
noise and tight enough that a real regression trips it) and *also* requires the world to
have finished streaming in that second: the fill's own predicate, no mesh work in flight,
no dirty chunk queued. That second half is the part that does not depend on the machine,
and it is a real assertion: a run whose tail never drains still fails, however fast its
frames are. What the ms ceilings can no longer catch is a regression smaller than the
noise between two launches on this desktop, and they are ceilings for this desktop, not a
target for another.

## The flight, which the baseline did not have

A standing world cannot be compared with V1's flying one, so `probes/probe_fly.gd` waits
for the same fill to drain and then moves the player straight along +X at **32 blocks per
second** -- the constant `tools/vk/vk_scene.cpp` flies at -- sampling the frame time every
frame and printing one line a second plus a summary with blocks flown, blocks/s, mean,
worst, and the frames over 16.7 ms and over 33.3 ms. The step is a function of elapsed
time, not of the frame count: a per-frame step would let a faster machine cover more
ground, meet more chunks and collect more hitches, and the two counts would then describe
two different flights.

The gated number is the flight's **mean frame time**. A percentage can measure 0.0, and a
baseline ceiling of 0.0 would fail on the next single hitch, so the counts over 16.7 and
33.3 ms and the worst frame are printed next to the mean and quoted on this page, while the
gate holds the mean -- the frame a player actually sees while the world streams under them.

What is still not like-for-like, and should be said rather than smoothed over:

- The probe flies at V1's altitude (`y = 300`) and holds the player's own view, which in
  the recorded run looked straight down -Z (`forward=(-0.00,-0.00,-1.00)`, printed by the
  probe) -- the same heading V1 travels across at yaw 0. The pitch is not identical: V1
  looks down 20 degrees, the player looks level, so the frusta differ at the edges and the
  hitch counts compare streaming under a fast straight flight, not identical pixels.
- The fill wall times are not comparable across render distances -- V1's recorded run was at
  distance 4 (1,057 chunks) and this one is at 32 (20,230). The chunks-per-second rate is
  the number to compare; the wall times are not.
- Frame times are GPU readings: read them to one significant figure, and re-take them after
  any change to the load path.
