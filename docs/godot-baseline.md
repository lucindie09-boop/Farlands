# The Godot baseline V1 is judged against

The numbers on this page are the *game's*, taken on the same machine as V1's and at the
same pixel count, so that "V1 got faster" is a comparison rather than a claim. They are
wall-clock numbers: read them to one significant figure, and re-take them after any
change to the load path. [The two engines, side by side](#the-two-engines-side-by-side)
has the comparison itself, including where V1 is behind.

## What the run was

| | |
|---|---|
| Commit | `cb65743e` (the flying probe, the release-extension retake, and V1's side of the comparison) |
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

Getting Godot to open the release library at all takes one workaround, and it is in the
script rather than in the tree: Godot's editor binary is a debug-enabled build, so its
feature tags make `voxel_engine.gdextension`'s `windows.debug.x86_64` entry the one it
opens, even when the project is only being run as a script -- the `windows.release` entry
is never reached. For the length of a measurement `check_timings.py` therefore points that
key at `bin/libgdextension.windows.template_release.x86_64.dll` and restores the file in a
`finally`, so a developer's editor and the game they run from it keep loading the debug
build.

## Numbers

| Metric | Value | Source |
|---|---|---|
| Boot: engine init | 931 ms | `probe_launch.gd` `engine_ms`, median of 3 |
| Boot: title up | 1035 ms | `probe_launch.gd` `uptime_ms` at the title, median of 3 |
| Boot: world visible | 1648 ms | `probe_launch.gd` `uptime_ms` at the world, median of 3 |
| Fill, render distance 32 | 20,230 chunks in 1.9 s (10,563 chunks/s) | `probe_start_fill.gd`, `PROBE fill rate` |
| Settle, steady frame | 3.1 ms mean, 4-5 ms worst, ~320 fps, settled at 4.0 s | `probe_fps_settle.gd`, t=4..12 s at rd=32 |
| Flight, 32 blocks/s along +X, rd=32 | 640.1 blocks in 20.0 s; mean 3.71 ms, worst 28.5 ms; 55 of 5379 frames over 16.7 ms (1.0%), none over 33.3 ms | `probe_fly.gd` |

Every row was taken on the **release** extension at 1152x648. The debug numbers that used
to be on this page are not mixed in with them: they described a different build, and a
table that averages two builds is a table nobody can act on.

The settle sample is the last nine seconds of a 12 s window; `settled=1`, `budget=4`,
`pending_mesh=0`, `queue depth=0` throughout, i.e. the world had finished streaming. The
first second after the gate releases still carries the tail: a 9.3 ms mean and a 108 ms
worst frame.

## The two engines, side by side

V1 is the same engine with no Godot in the link: its own Vulkan window driving the game's
`ChunkWorld`, lighting and mesh code. Both sides below are `--novsync`, 1152x648, render
distance 32, a fresh world at seed 12345, and both fly the same 32 blocks per second.

| | Game, release (Godot 4.7.1) | V1, release (`/O2`, no Godot), 4 workers |
|---|---|---|
| Fill at rd 32 | 20,230 chunks in 1.9 s -- **10,563 chunks/s** | 20,723 chunks in 9.9 s -- **2,097 chunks/s** (second run: 20,947 in 10.6 s) |
| Standing still, rd 32 | 3.1 ms mean, 4-5 ms worst, no frame over 16.7 ms | 2.80 ms mean, 13.1 ms worst, 0 of 2000 frames over 16.7 ms |
| Flying, 32 blocks/s, rd 32 | **3.71 ms mean**, 28.5 ms worst, 1.0% over 16.7 ms, none over 33.3 ms | **5.01 ms mean**, 60.0 ms worst, 3.4% over 16.7 ms, 0.5% over 33.3 ms (GPU 2.08 ms average) |

Read to one significant figure. Standing still the two are the same number. Under a stream,
at V1's original four threads, **the game was the faster and the steadier of the two** --
about five times V1's fill rate, a mean frame a third shorter, and none of V1's 33 ms-plus
frames. That is what the next table tests, and the fill half of it does not survive the
test. A repeat of that same four-thread configuration came in at 2,168 chunks/s and a
5.17 ms mean, so the run above is not a lucky one.

What it cannot yet say is *why*, and the first version of this section said it too early: it
put the whole gap down to "V1's streaming driver and upload path". The two runs did not
even agree on their worker count. The shared update code derives its per-frame generation
budgets from the pool size and only holds early meshing back at twelve workers or more, so
V1's four threads were running a different policy rather than a smaller copy of the game's.
The arithmetic also says the pool cannot be the whole story: if four threads scaled
perfectly to fifteen, 2,097 chunks/s would become about 7,900, and the game is at 10,563.
So the pool is measured first, and whatever is left after it belongs to V1's own driver.

V1 now sizes its pool exactly as the game does -- hardware threads minus one, or
`FARLANDS_WORKER_COUNT` -- so one binary can run both policies and the difference between
these two rows is the pool and nothing else:

| V1 pool | Fill at rd 32 | Standing still, 2000 frames | Flying, 32 blocks/s |
|---|---|---|---|
| 4 workers | 20,723 chunks in 9.6 s -- **2,168 chunks/s** | 3.05 ms mean, 17.7 ms worst, 1 of 2000 frames over 16.7 ms | **5.17 ms mean**, 46.4 ms worst, 3.9% over 16.7 ms, 0.2% over 33.3 ms (19.3 s, 617 blocks) |
| Full pool, 15 workers on this desktop | 20,723 chunks in 1.66 s -- **12,489 chunks/s** | 3.21 ms mean, 32.5 ms worst, 14 of 2000 over 16.7 ms | **4.00 ms mean**, 77.0 ms worst, 1.4% over 16.7 ms, 0.2% over 33.3 ms (18.4 s, 589 blocks) |

Each row is two runs of the same command, with and without `--fly`:

```text
FARLANDS_WORKER_COUNT=4 ./bin/vulkan_v1_release.exe --novsync --novalidation --stream --chunks 32 --frames 2000
FARLANDS_WORKER_COUNT=4 ./bin/vulkan_v1_release.exe --novsync --novalidation --stream --chunks 32 --fly --frames 2000
./bin/vulkan_v1_release.exe --novsync --novalidation --stream --chunks 32 --frames 2000
./bin/vulkan_v1_release.exe --novsync --novalidation --stream --chunks 32 --fly --frames 2000
```

Every run prints its fill line and two `[v1] timings` blocks -- the performance timer's own
average, minimum and maximum per stage, once when the fill settles and once for the whole
run -- so a row that still trails the game says which stage it trails in instead of leaving
it to a guess about which component is at fault.

### What the parity run says

- **The fill gap was the pool.** 2,168 chunks/s to 12,489 is 5.8x on 3.75x the threads, and
  at parity V1 is level with the game (one significant figure: 13,000 against 11,000). The
  arithmetic objection above -- perfect scaling from four threads reaching only ~7,900 -- is
  answered by the budgets rather than by linear scaling: twelve workers is where the shared
  code stops holding early meshing back, and V1's four were below that line.
- **Standing still is unchanged.** 3.05 ms at four threads, 3.21 at fifteen, the game at 3.1:
  one number, and the pool is not what a still frame costs. V1's worst still frame is worse
  than the game's (17.7 or 32.5 ms against 4-5 ms), on 1 of 2000 frames or 14 of 2000.
- **The flight mean closes; the flight tail does not.** Mean 5.17 to 4.00 ms against the
  game's 3.71 -- 4 and 4, to one significant figure -- but V1 still spends 0.2% of frames
  over 33.3 ms with a 77 ms worst, where the game has none over 33.3 and a 28.5 ms worst.
  The mean was the pool. The tail is not.
- **Where the tail is.** The `[v1] timings` blocks name the largest single samples at
  fifteen workers: `DirtyMeshQueue` 63.0 ms max (0.14 ms average), `ProcessCompletedMeshes`
  28.0 ms max, `MeshUploadGpu` 26.1 ms max. At four threads `DirtyMeshQueue` maxes at
  34.8 ms and `ProcessCompletedChunks` averages 1.31 ms a frame against 0.46. So the worst
  frame is the one that queues the dirty set on the main thread, not the upload path the
  first version of this section blamed -- and no single timer accounts for the whole 77 ms,
  which is what to instrument next.

Two things to hold against those numbers before quoting them:

- The flight cameras differ in pitch. Both sit at `y = 300` and travel +X, and both look
  down -Z; V1 looks 20 degrees down and the game's player looks level, so the frusta are
  not identical at the edges.
- Frame times are GPU readings: one significant figure, and re-take after any change to
  the load path.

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
steady state on this machine is 3.1 ms mean with a 4-5 ms worst frame, so `settle_1s` was
`-1.00` on every run and the gate could not pass at all. The probe now takes its ceilings
from that measurement (4.5 ms mean, 8.0 ms worst, overridable by environment), which is
headroom for launch-to-launch noise and still tight enough that a real regression trips it and *also* requires the world to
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
