# The Godot baseline V1 is judged against

The numbers on this page are the *game's*, taken on the same machine as V1's and at the
same pixel count, so that "V1 got faster" is a comparison rather than a claim. They are
wall-clock numbers: read them to one significant figure, and re-take them after any
change to the load path. [The two engines, side by side](#the-two-engines-side-by-side)
has the comparison itself, including where V1 is behind.

The far field these numbers were taken with -- `src/lod`, the `--far` flag,
`FARLANDS_PROBE_FAR` and the settings rows -- has since been removed whole
([lod-modes.md](../lod-modes.md)); every "far field" below is the record of the
comparison as it ran, not a feature the tree still has.

## What the run was

| | |
|---|---|
| Commit | `7aa9b510` (the flying probe, the release-extension retake, V1's side of the comparison, and the far field on both) |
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
| Boot: engine init | 898 ms | `probe_launch.gd` `engine_ms` |
| Boot: title up | 993 ms | `probe_launch.gd` `uptime_ms` at the title |
| Boot: world visible | 1592 ms | `probe_launch.gd` `uptime_ms` at the world |
| Fill, render distance 32 | 20,230 chunks in 1.73 s (11,679 chunks/s) | `probe_start_fill.gd`, `PROBE fill rate` |
| Settle, steady frame | 3.1 ms mean, 4-5 ms worst, ~320 fps, settled at 4.0 s | `probe_fps_settle.gd`, t=4..12 s at rd=32 |
| Flight, 32 blocks/s along +X, rd=32 | 640.1 blocks in 20.0 s; mean 3.51 ms, worst 26.5 ms; 47 of 5680 frames over 16.7 ms (0.83%), none over 33.3 ms | `probe_fly.gd` |

The boot, fill and flight rows were re-taken at `7aa9b510`, one run each; the earlier take
on the same machine gave 931/1035/1648 ms of boot, 10,563 chunks/s of fill and a 3.71 ms
flight mean with a 28.5 ms worst frame. The settle row was not re-taken --
`check_timings.py` reports the settle's *time*, not its mean and worst -- so it is the
earlier session's number and is labelled as such in the comparison below.

Every row was taken on the **release** extension at 1152x648. The debug numbers that used
to be on this page are not mixed in with them: they described a different build, and a
table that averages two builds is a table nobody can act on.

The settle sample is the last nine seconds of a 12 s window; `settled=1`, `budget=4`,
`pending_mesh=0`, `queue depth=0` throughout, i.e. the world had finished streaming. The
first second after the gate releases still carries the tail: a 9.3 ms mean and a 108 ms
worst frame.

## The 11 December take

`scons timings` on 2026-12-11, on this machine, with the release extension
`bin/libgdextension.windows.template_release.x86_64.dll` built on 2026-12-09 15:58. That date
matters: these figures describe that build, not commit `34cfed37`'s. The tool named the library
in Godot's own `--verbose` output, and every ceiling in `timings_baseline.txt` passed.

| Metric | Value | Ceiling |
|---|---|---|
| Boot: engine init | 1013.50 ms | 1400 |
| Boot: title up | 1109.50 ms | 1550 |
| Boot: world visible | 1764.50 ms | 2470 |
| Fill, rd 32 | 20,230 chunks in 1.833 s (11,038 chunks/s) | 2.90 s |
| Settle | 4.00 s to settle | 6.00 |
| Flight, 32 blocks/s, rd 32 | 3.93 ms mean, 31.58 ms worst; 68 of 5,080 frames over 16.7 ms (1.34%), 0 over 33.3; 23,068 chunks loaded | 5.60 ms mean |

Against the `7aa9b510` numbers above: boot is 115 ms slower at engine init, 117 ms slower to
the title and 173 ms slower to the world; the fill rate is 5% lower (11,038 against 11,679
chunks/s); the flight mean is 0.42 ms higher, and its tail is fatter over 16.7 ms (1.34%
against 0.83%) while still empty over 33.3 ms -- the older take's worst frame was 26.5 ms, this
one's is 31.58 ms. Every row is inside its ceiling, so what this take can say is that the
build is in band; it is one run of each probe, not a median, and it does not separate drift
from noise.

The settle row is the time to settle, which is all `check_timings.py` reports. The 3.1 ms
mean and 4-5 ms worst in the table above still come from the earlier session.

V1's side is not in this take. `--compare` pairs the two engines launch for launch in one
session, and that run is still owed.

## The two engines, side by side

V1 is the same engine with no Godot in the link: its own Vulkan window driving the game's
`ChunkWorld`, lighting and mesh code. Both sides below are `--novsync`, 1152x648, render
distance 32, a fresh world at seed 12345, and both fly the same 32 blocks per second.

### The same load on both engines, with and without the far field

Taken back to back at `7aa9b510`, on one machine in one session: `--novsync`, 1152x648,
render distance 32, a fresh world at seed 12345, both flying +X at 32 blocks/s, and V1 on
the pool it now sizes the way the game does (15 workers on this desktop). The far field is
the game's own `src/lod` on both sides -- `FARLANDS_PROBE_FAR=1` for the probes, `--far` for
V1 -- and both start it at the world's drawn radius, 1,120 blocks at rd 32.

| At rd 32 | Game, far off | Game, far on | V1, far off | V1, far on |
|---|---|---|---|---|
| Fill | 20,230 in 1.73 s -- **11,679 chunks/s** | 20,230 in 2.87 s -- **7,038 chunks/s** | 20,723 in 1.43 s -- **14,453 chunks/s** | 20,723 in 1.56 s -- **13,291 chunks/s** |
| Standing still | 3.1 ms (earlier session, see below) | -- | 2.45 ms mean, 22.7 ms worst | 2.70 ms mean, 53.4 ms worst |
| Flying, 32 blocks/s | **3.51 ms mean**, 26.5 ms worst, 47 of 5680 frames over 16.7 ms (0.83%), none over 33.3 | **3.56 ms mean**, 27.3 ms worst, 50 of 5613 (0.89%), none over 33.3 | **2.97 ms mean**, 76.0 ms worst, 17 of 2000 (0.8%), 4 over 33.3 (0.2%) | **2.85 ms mean**, 61.7 ms worst, 18 of 2000 (0.9%), 3 over 33.3 (0.1%) |

**These figures were re-taken on 2026-12-09 -- see [the retake](#the-retake) below, which
replaces them.** They stay here because they are the session the pool finding and the
far-field cost came from, and because a table that quietly disappears is a table nobody can
check a new number against. The tail numbers in it were taken before this desktop went
noisy: the same probe on the same code that measured 3.1 ms mean and 4-5 ms worst frames when
it was written later reported 300 ms worst frames, and `7a3a0b7c`, which predates every change
here, fails the settle probe at 208.97 ms.

The guard has now refused twice more, with the numbers it saw: settle worst **113.43 ms** and
**116.92 ms** against its own 8 ms ceiling, while the fill stayed in band at 1.95 s and 1.72 s
against 2.90 s. The fill is behaving; it is this desktop's occasional multi-frame stall that
makes an A/B meaningless. Nothing in this table has been re-taken since, and **V1's `--nocull`
row -- the run that draws everything, which is the row that would say what culling is worth
end to end -- has not been recorded at all.** It is one `--compare` run away, and it stays
unrecorded until that gate passes.

Two more attempts at `d1ac62c0` (2026-12-09, the release extension of that commit, V1's
release binary beside it) saw settle worst **104.02 ms** and **104.73 ms**, with the fill in
band at **1.65 s** and **1.66 s** against 2.90 s. The stall repeats, and it has now been
localized rather than assumed:

- **Which second.** The first one after the gate releases, at about **0.10 s**. The fill probe
  names it: `slow at=0.103s frame=102.92ms`, and the settle probe's own line puts
  `worst=110.75ms` in `t=1` with every second after it at 3-6 ms.
- **Not the load.** At render distance 2 (185 chunks, world settled inside that same second) the
  worst frame is **107.77 ms**; at distance 32 (20,230 chunks) it is 102-119 ms. A one-time cost,
  flat in the number of chunks.
- **Not the extension's update.** The fill probe's dump of that frame splits it
  `ProcessTotal=3.193 ms`, `ChunkManagerProcess=3.224`, `WorldUpdate=3.133`,
  `ProcessCompletedChunks=0.565`, against `outside_callback=115.869 ms` -- the time is outside
  the `_process` the extension owns.
- **Not the mesh-rebuild tail.** The worst `[slow-rebuild]` in the same run was **1.16 ms**
  (`waits=1 waited=1.15 wait_kind=keys-exclusive`). The 23 ms tail this page blamed is not it.
- **Not another scripted node.** `QUIET=1`, which turns off the process of every scripted node,
  left the frame at **123.86 ms** (and found no scripted nodes in the tree to turn off).
- **Not the draw loop.** `NO_RENDER=1` left it at **103.46 ms**.
- **About half of it is the renderer.** The same probe under `--headless` measures **50.37 ms** on
  that frame.
- **Not only the world entry.** `probe_launch.gd` shows the same class of frame at world creation
  in its first second: **623.53 ms**.

So the code path is not in this tree: it is Godot's own frame around the extension's callback,
first-touch engine and RenderingServer work when the world becomes visible. What that costs a
player is one hitch of about 100 ms at the moment the world appears -- worth its own item, and
not a reason to call a desktop busy.

The probe now reports that frame apart from the tail: `probe_fps_settle.gd` prints
`first_worst`, and `steady_worst` (the seconds after the load settled) beside the run's own
`worst`. The noise gate reads **`steady_worst`**, which is the number its 8 ms ceiling was
measured for -- the gate used to read the run's worst, so this one frame would have refused an
A/B on any machine, forever. Every number stays printed, and a note says which one was judged.
The table above is unchanged on this page; the retake it was waiting for is
[below](#the-retake).

Read to one significant figure. Three things are true of it, and only the last is a gap:

- **The fill rate is V1's**, with or without the far field: 14,453 against 11,679, and
  13,291 against 7,038 with the field on. Sizing V1's pool like the game's was the whole of
  the old five-times gap; the arithmetic objection that used to sit here (four threads
  scaling perfectly to fifteen would reach only ~7,900 chunks/s) was answered by the
  budgets rather than by scaling, because twelve workers is where the shared code stops
  holding early meshing back.
- **The mean frame is V1's too**, standing and flying, and the far field does not change
  that: 2.97 ms against 3.51, and 2.85 against 3.56. The far field costs V1 0.3 ms of
  standing frame and nothing measurable in flight, and costs the game 0.16 s of fill.
- **The tail is the game's.** V1's worst frame is 76 ms where the game's is 26.5, and V1
  spends 0.2% of frames over 33.3 ms where the game spends none -- while the rate of frames
  over 16.7 ms is the same on both sides, 0.8 to 0.9%. So V1 does not hitch more often; when
  it does, it costs three times as much. That is the open gap.

Two things to hold against the numbers before quoting them:

- The flights are the same path and speed but not the same length: the probes fly a fixed
  20 s (640 blocks) and V1 runs a fixed 2000 frames (230 to 235 blocks, about 7.3 s). The
  percentages are per frame, which is what makes them comparable, but a 20 s run has more
  chances to catch an outlier than a 7 s one.
- The flight cameras differ in pitch. Both sit at `y = 300` and travel +X, and both look
  down -Z; V1 looks 20 degrees down and the game's player looks level, so the frusta are
  not identical at the edges. Frame times are GPU readings: one significant figure, and
  re-take after any change to the load path.

Reproduce, one window at a time:

```text
FARLANDS_PROBE_FAR=1 py -3 tools/check_timings.py --runs 1
./bin/vulkan_v1_release.exe --novsync --novalidation --stream --chunks 32 --far --frames 2000
```

### The four-thread comparison this page used to carry

It is kept because it is where the pool finding came from, and because it is the reason the
old page's attribution was wrong. V1 used to hard-code four workers; the shared update code
derives its per-frame generation budgets from the pool size, so four threads were a
different policy rather than a smaller copy of the game's:

| V1 pool | Fill at rd 32 | Standing still, 2000 frames | Flying, 32 blocks/s |
|---|---|---|---|
| 4 workers | 20,723 chunks in 9.6 s -- **2,168 chunks/s** | 3.05 ms mean, 17.7 ms worst, 1 of 2000 frames over 16.7 ms | **5.17 ms mean**, 46.4 ms worst, 3.9% over 16.7 ms, 0.2% over 33.3 ms (19.3 s, 617 blocks) |
| Full pool, 15 workers | 20,723 chunks in 1.66 s -- **12,489 chunks/s** | 3.21 ms mean, 32.5 ms worst, 14 of 2000 over 16.7 ms | **4.00 ms mean**, 77.0 ms worst, 1.4% over 16.7 ms, 0.2% over 33.3 ms (18.4 s, 589 blocks) |

Six times the fill on 3.75 times the threads, and the means do not separate at four
threads in the still case at all -- which is why the first version of this page, which put
the whole gap down to "V1's streaming driver and upload path", was premature: it compared a
four-thread V1 with a fifteen-thread game and called the difference a driver's.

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

## The retake

Taken on 2026-12-09 at `d1ac62c0`, with `py -3 tools/check_timings.py --compare`, the release
extension and V1's release binary, `--novsync`, 1152x648, render distance 32, seed 12345 and a
fresh world on every launch. Two sessions: the far field **off** on both sides, then **on** on
both sides (`FARLANDS_PROBE_FAR=1`, which is also `--far` for V1). Three pairs per session,
alternating which engine flies first so a drift over the session lands on both. The tool
compares each difference with the spread between runs of the same binary and says which side of
that line it is on; only what it called outside the spread is in bold.

| Flying, 32 blocks/s, rd 32 | Game, far off | Game, far on | V1, far off | V1, far on |
|---|---|---|---|---|
| Mean frame | **3.55 ms** | **3.64 ms** | **1.31 ms** | **1.43 ms** |
| Worst frame | 28.68 ms | 29.47 ms | 63.27 ms | 76.75 ms |
| Frames over 33.3 ms | **0** | **0** | **5** | **8** |
| Flight | 5,624 frames, 640.1 blocks | 5,484, 640.1 | 7,473, 378.2 | 7,341, 402.3 |
| Fill | 1.80 s | 2.87 s | -- | -- |
| Settle, steady worst frame | 5.50 ms | 6.17 ms | -- | -- |

What the run says, in the tool's own terms:

- **The mean frame is V1's, and by twice as much as before**: 1.31 ms against 3.55 ms with the
  far field off, and 1.43 against 3.64 with it on. Both differences are outside the run-to-run
  spread (0.11 ms and 0.09 ms), so they are results and not noise. The old table had V1 at
  2.97 ms, so the mean has halved since `7aa9b510`.
- **The far field costs V1 0.12 ms of mean frame and the game 0.09 ms.** Neither is a result at
  this spread.
- **The tail is still V1's, and still not quotable**: 63.27 and 76.75 ms against 28.68 and
  29.47 ms, but V1's own three runs spread 103 and 128 ms, wider than the difference, so the
  tool calls the worst frame noise. What IS outside the spread is how often V1 crosses 33.3 ms:
  5 and 8 frames against none. The gap is smaller than the old table's 76 against 26.5, and it
  is still the open one.

Two things to hold against it:

- **V1's flights are shorter**, 378 and 402 blocks against the game's 640, because the frame
  count that is supposed to match the game's distance comes from a calibration run and V1's own
  rate changed between the two. Per-frame counts are still comparable, but a shorter flight has
  fewer chances to meet a chunk, so V1's ``over 33.3`` count is if anything understated.
- **The settle mean was not re-taken.** `check_timings.py` reports the settle's time and the
  steady worst frame, not that window's mean, so the 3.1 ms mean in the table above is still
  the earlier session's number.

The `--nocull` row -- V1 drawing everything, the one that would say what culling is worth end
to end -- is still unrecorded: `--compare` flies both engines with the same features on, and
culling off is not that.

## The flight, which the baseline did not have

A standing world cannot be compared with V1's flying one, so `probes/probe_fly.gd` waits
for the same fill to drain and then moves the player straight along +X at **32 blocks per
second** -- the constant `src/client/render/vk_scene.cpp` flies at -- sampling the frame time every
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

## The 12 December retake

> **The game's column in this section is inflated -- see [the correction](#standing-still-and-the-fill-rate-corrected).**
> Its probe never pressed Continue, so the menu kept processing over the world and the frame
> times carried the menu's cost. The V1 column stands; V1 has no menu.

Taken on 2026-12-12 with `py -3 tools/check_timings.py --compare --pairs 3`, the release
extension rebuilt from this tree (`bin/libgdextension.windows.template_release.x86_64.dll`,
2026-12-12 16:5x) and `bin/vulkan_v1_release.exe` from the same tree. Both engines ran
`--novsync`, 1152x648, render distance 32, a fresh world at seed 12345, flying +X at 32 blocks/s;
the tool alternates which engine flies first, so a drift over the session lands on both. It
compares every difference with the spread between runs of the same binary, and all three
differences below were outside that spread.

The noise check ran first and passed: fill settled at 1.70 s (ceiling 2.90 s) and the steady
worst frame was 5.07 ms, under the probe's 8 ms ceiling but above the 4-5 ms a quiet run records,
so the tool calls these numbers provisional.

| Flying, 32 blocks/s, rd 32 | Game | V1 |
|---|---|---|
| Mean frame, three runs | 3.64 ms (3.62 / 3.67 / 3.64) | 1.42 ms (1.42 / 1.42 / 1.35) |
| Worst frame, three runs | 26.57 ms (26.57 / 27.06 / 25.58) | 98.85 ms (86.07 / 106.22 / 98.85) |
| Frames over 33.3 ms | 0 / 0 / 0 | 8 / 6 / 7 |
| Flight | 640.1 blocks, 5,491 frames | 365.7 blocks, 6,698 frames |
| Fill, noise check | 1.70 s | -- |
| Settle, steady worst frame | 5.07 ms (the run's own worst was 106.26 ms, the world coming up) | -- |

The tool's verdicts, word for word:

- `mean: game 3.64 ms against v1 1.42 ms is outside the noise (difference 2.22 ms, widest spread 0.07 ms)`
- `worst: game 26.57 ms against v1 98.85 ms is outside the noise (difference 72.28 ms, widest spread 20.15 ms)`
- `over 33.3 ms: game 0.00 frames against v1 7.00 frames is outside the noise (difference 7.00 frames, widest spread 2.00 frames)`

So the shape is the 2026-12-09 retake's: **the mean frame is V1's** by 2.2 ms, and **the tail is
V1's** -- ~100 ms worst frames and six to eight frames over 33.3 ms per flight, against none on
the game's side. The mean is where it was (1.42 against 1.31 and 1.41); the tail is 30 to 40 ms
worse than that take's 63.27 / 76.75 ms, and this page does not attribute that: the same
machine called the worst frame noise a week ago on a wider spread, and the run was provisional.

Two things to hold against it, unchanged from the last retake: V1's flight is shorter (366
against 640 blocks) because its frame count comes from a calibration run and its own rate moved
between the two, so its `over 33.3` count is if anything understated; and V1's camera looks 20
degrees down where the game's player looks level, so the frusta differ at the edges.

## Standing still, and the fill rate (corrected)

The first version of this section reported the game's still frame as 3.20 ms at rd 32, and that
was wrong. The probe it read, `probe_fps_settle.gd`, hid the title and called `menu._release()`,
but neither `_release` nor `_booted` was ever a member of `MenuLayer`: the call did nothing, the
menu kept processing over the world, and the "steady frame" it printed was the menu's. The real
Continue path measures **0.83 ms** for the same world (`probes/probe_played_fps.gd`, which presses
the title's own `_on_start()` and waits for the transition). `probe_fps_settle.gd` and
`probe_fly.gd` now take that path too; `probe_start_fill.gd` still uses the old hand-off, which
does not change its fill numbers but does change any frame number read from it.

| rd 32, standing still | Game | V1 |
|---|---|---|
| Still frame, mean | **0.83 ms** (~1,200 fps) | 1.19 ms (~840 fps) |
| Still frame, worst | 2.20 ms (settled seconds) / 3.48 ms (8 s as played) | 29.84 ms (4,000 frames) |
| Draw calls | 229 | 1,291 |
| Fill | 11,517 chunks/s (20,230 in 1.756 s) | 11,662 chunks/s (23,968 in 2.055 s) |
| Fill, rd 16 | 11,285 chunks/s (6,573 in 0.582 s) | 12,230 chunks/s (7,273 in 0.595 s) |
| Fill, rd 8 | 9,285 chunks/s (2,449 in 0.264 s) | 11,976 chunks/s (2,449 in 0.204 s) |

- **The fill rate is level between the engines**: V1 is 8% ahead at rd 16 and 1% ahead at rd 32,
  and 29% ahead at rd 8, where the game's fixed boot cost is a larger share of a small load. V1
  fills more chunks at rd 32 (23,968 against 20,230) in more wall time, so per chunk it is level.
- **The still frame is the game's**: 0.83 ms against V1's 1.19 ms -- the opposite of what the
  broken probe said (3.20 against 1.19).
- **The tail is still V1's**: a 29.84 ms worst standing frame against the game's 2.20 to 3.48 ms.

The rd 8 and rd 16 still-frame rows are not tabulated: the world's saved render distance overwrites
the probe's, and 12 s was not long enough for the unload to finish (`loaded=7165` at rd 8 and
`loaded=9382` at rd 16 against 20,230 at rd 32), so only the rd 32 row describes a settled world.

Reproduce:

```text
RD=32 SECS=12 probes/run_probe_shot.sh probes/probe_fps_settle.gd 420
probes/run_probe_shot.sh probes/probe_played_fps.gd 300
./bin/vulkan_v1_release.exe --novsync --novalidation --stream --chunks 32 --frames 4000
```

## The flight, re-flown through the real Continue

The same boot bug was in `probe_fly.gd`, so every game-side flight number on this page (3.51, 3.55,
3.64 ms) was measured with the menu processing over the world. One pair after the fix, rd 32, 32
blocks/s:

| Flight, rd 32 | Game | V1 |
|---|---|---|
| Mean frame | **1.04 ms** (640 blocks, 19,094 frames) | 1.46 ms (4,267 frames) |
| Worst frame | 28.49 ms | 75.04 ms |
| Frames over 33.3 ms | 0 | 5 |

The game's flight mean drops from 3.64 ms to 1.04 ms, so V1's 1.46 ms is 40% above it rather than
below it. V1's column is unchanged by the fix because V1 has no menu. What survives is the tail: V1
hits 75.04 ms where the game hits 28.49, and crosses 33.3 ms five times where the game does not.

This also touches the gate: `timings_baseline.txt`'s `fps_settle_s 6.0` and `fly_mean_ms 5.6` were
recorded against the inflated probe. They are ceilings and the corrected numbers sit far below them,
so `scons timings` still passes, but they were measured on the wrong frame and `--write` is what
should replace them.

## Why the game is ahead on the mean, and where V1's lows come from

V1 is 0.3 to 0.4 ms behind on a still frame and 0.4 ms behind in flight. Profiling by the runs'
own per-second lines says the two gaps have different causes, and that one of them is not a gap
at all.

**The mean is geometry.** At rd 32 with the far field off, the game draws **229 calls and 1.40 M
primitives** for 20,230 chunks; V1 draws **1,291 calls, 8.58 M vertices and 2.86 M triangles**
for 23,968 chunks. V1's own GPU time is 0.61 to 0.63 ms of its 1.10 to 1.14 ms frame, and the
game's whole frame is 0.83 ms. So V1 is not slower per triangle -- it draws about twice as many,
because the game's three LOD tiers and merged regions cut distant geometry while V1's near field
draws full-detail chunk surfaces to the edge of the ring.

That is a feature gap, not a slow path. `MeshManager` gives each chunk a detail tier by distance
(`lod_distance = 6` in Main.tscn starts the mid tier, `far_lod_distance` the far one), builds the
reduced mesh, and merges LOD-reduced chunks into one surface per region -- 4x4 chunks for mid LOD
and 8x8 for far (`mesh_manager.hpp`'s `region_size_xz`), so the whole view is 229 drawables. V1's
chunk path has neither: `record_drawable` issues one indexed draw per chunk surface and there is no
`lod_distance` anywhere in `src/client`, so 1,291 visible chunks are 1,291 full-detail draws. V1 does
have a merged far field (`src/lod`), but it starts beyond the loaded ring and was off in this run. `--nocull` is not the experiment for
this: it left the draw count at 1,291 in `--stream` mode, so the flag does not reach the device
on that path.

**The standing lows were a measurement artifact, not a V1 weakness.** A 50,000-frame standing run
(60 s, rd 32) prints one second at a time: the **first** second carries a 47.26 ms frame and the
second a 10.94 ms one, and every second after them has a worst frame of **1.5 to 4.98 ms** with a
mean of 1.10 to 1.29 ms. The 43.18 and 26.53 ms "worst" quoted from the shorter runs are that
startup frame (the first frame at full detail, 881 -> 1,291 surfaces) and one 26.53 ms event that
did not recur. Against the game's steady worst of 2.20 to 3.48 ms, V1's steady worst is the same
order of magnitude. The earlier verdict -- "the tail is still V1's" -- was wrong for the standing
case: it compared V1's whole-run worst with the game's settled worst.

**The flight lows are real, and they are streaming.** A 30,000-frame flight prints a worst frame
of **10 to 104 ms in every single second**, while its mean stays at 1.35 to 1.78 ms; the early
seconds are the worst (38 to 104 ms) and later ones settle to 10 to 17 ms. The game's flight has
one 28.49 ms frame in 19,094. V1's own run line says its region uploads on the frame thread, and
the hitch rate follows how many chunks arrive; the game budgets that work per frame. What was not
instrumented is the upload itself, so the frame-thread upload is the design match for the pattern
rather than a measured single cause.

What this changes on this page: the flight table's "V1's tail is 2.6x the game's" stands, but it
belongs to streaming, not to the still frame; and the standing comparison's tail row should be read
as a startup frame.

## The chunk LOD arrives, and V1 takes the lead

The gap this page measured was that V1 never set the mesh manager's LOD distance: every chunk kept
full detail and was its own drawable. It does now (`src/client/render/vk_stream_lod.cpp`): `lod_distance 6`,
`lod_detail_level 0.5`, `far_lod_distance 16`, `far_lod_detail_level 0.25` -- Main.tscn's value and
the manager's three defaults. Same runs, same conditions (rd 32, 1152x648, `--novsync`, fresh
world), before and after:

| rd 32 | V1 before | V1 after | Game |
|---|---|---|---|
| Draw calls | 1,291 | **171** | 229 |
| Triangles | 2.86 M | **0.93 M** | 1.40 M prims |
| Standing, mean | 1.19 ms | **0.63 ms** | 0.83 ms |
| Standing, gpu | 0.55 ms | **0.29 ms** | -- |
| Flight, mean | 1.46 ms | **0.82 ms** | 1.04 ms |
| Flight, worst | 75.04 ms | **35.03 ms** | 28.49 ms |
| Flight, frames over 33.3 ms | 5 | **2** | 0 |
| Fill | 11,662 chunks/s | 10,381 chunks/s | 11,517 chunks/s |

So on a still frame and in flight V1 now leads the game, and it draws fewer triangles than the game
at the same radius. Two costs come with it and are not hidden:

- **The fill is 10% slower** (11,662 to 10,381 chunks/s at rd 32), because building reduced meshes
  and merging regions is extra work for the workers. At rd 16 it is 10,941 against the game's
  11,285; at rd 8 it is 12,007 against 9,285.
- **A small radius got slower**: rd 8 goes 0.36 to 0.55 ms and rd 16 0.54 to 0.59, because the
  manager's per-frame LOD sweeps now run and there is little geometry for them to save. At rd 32
  the geometry saved is worth far more than the sweep costs (1.19 to 0.63).

The tail is smaller but not gone: the flight still prints a 15 to 37 ms worst frame in every
second (it was 10 to 104), and 42 of 20,000 frames are over 16.7 ms. That is the frame-thread
upload on a streaming run, and it is the next thing to budget.

A shot of the result (`--stream --chunks 32 --clock 1 --frames 30 --shot`) shows terrain, trees,
clouds and the hand with no gaps at the tier boundaries, but one still is not a seam test: the
boundaries should be compared against the game's picture at the same pose before this row is
called closed.

### The upload stops copying on the frame thread

The upload path used to append a surface's bytes to a growing vector, then allocate one staging
buffer the size of the whole batch and copy the batch into it, every flush. Both costs were the
frame thread's, and the streaming flight showed them: a 15 to 37 ms worst frame every second.

The bytes now go straight into a mapped 4 MB staging block when the surface is staged, and a
block travels with the batch that reads it and comes back for reuse when its fence signals. A
flush allocates nothing and copies nothing; it records the copies and submits them. Same runs,
rd 32, before and after:

| rd 32 | before | after | Game |
|---|---|---|---|
| Standing, mean | 0.63 ms | **0.58 ms** | 0.83 ms |
| Flight, mean | 0.82 ms | **0.60 ms** | 1.04 ms |
| Flight, worst | 35.03 ms | **32.65 ms** | 28.49 ms |
| Flight, frames over 16.7 ms | 42 of 20,000 | **11 of 20,000** | 0 of 19,094 |
| Flight, frames over 33.3 ms | 2 | **0** | 0 |
| Fill | 10,381 chunks/s | **11,722 chunks/s** | 11,517 chunks/s |

The fill is now quicker than the game's, which it was not. The remaining 11 late frames are fewer
but not zero, and the worst frame is still above the game's; nothing here claims the tail is
gone.

### What the 11 late frames are doing

A probe on the world tick and on the draw flush (`--fly --frames 20000`) printed the section
totals of every frame over 8 ms. What it showed:

- **Every slow frame is in the world tick.** The draw path never printed, and the GPU's worst
  frame in the same run was 0.67 ms, so this is the frame thread's CPU work.
- **Inside the tick: `DirtyMeshQueue` 5 to 20 ms**, draining 200 to 325 chunk rebuilds, and
  `FarRegionVisibility` 1 to 12 ms. `MeshReprioritize`, `ChunkUnload` and `ChunkLoadUnload` stayed
  under 1.2 ms, and the mesh queue's own bookkeeping (`MeshQueueOverhead`) under 0.4 ms.
- **It is the fill's clocks, not the gameplay ones.** The queue's gameplay budget is 0.35 ms and 8
  rebuilds (`src/core/frame_budgets.hpp:196`, `:107`); the loading budget is 512 rebuilds and
  multi-millisecond clocks (`:105`, `:201`). A frame that drains 237 rebuilds is on the loading
  budget. `WorldUpdater` picks it from `LoadingLatch` and `fill_settled_`, and `fill_settled_`
  needs idle generation (`world_updater.cpp:418-424`), so a camera moving at 32 blocks/s keeps
  re-entering the loading state for a few blocks at a time.

The change this points at: retire the loading clocks after the first fill settles, with one bool
in `WorldUpdater`, so they apply to the first fill only. It is not in yet. It needs a decision
first, because the same clocks are what a teleport or a world switch wants, and `WorldUpdater`
keeps `budgets` private, so the switch has to live in the updater, not in V1.

## The flight clock (18 December)

V1 now takes `--fly-seconds <s>`: the scripted flight waits for the streamed world to
settle (the same point `probe_fly.gd` starts moving) and then flies that many seconds of
frame time at 32 blocks/s before ending the run. `tools/check_timings.py --compare` uses
it for both engines, so the two flights cover the same 20 s / about 640 blocks instead of
matching a frame count to a distance guessed from a calibration run. The flight records
above were taken before this flag existed and are left as recorded; their caveats about
shorter V1 flights describe those runs, not the current tool.
