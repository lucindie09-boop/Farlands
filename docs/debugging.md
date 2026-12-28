# Debugging

Work outwards from the cheapest instrument. Most engine problems announce
themselves in a counter before they are visible, and every instrument below is
already in the build.

## 1. The performance report

`ChunkManager.get_performance_report()` returns the report. In the game it is
**F3, then P**: the report takes over the screen — GENERAL, PERFORMANCE and SPECS
step aside — and refreshes every 2 s while it is up; P again or F3 closes it.
Nothing prints it, and nothing calls it at all while it is down — the FPS label
used to print it every 2 s, which was a periodic stall of its own, and that print
is gone. The probes under `probes/` call it directly when they need it. Its
counters are grouped by the stage they belong to, and four of them are invariants
— **these must be 0**:

| Counter | Must be | Means |
|---|---|---|
| `Water-only skips` | 0 | An upload was skipped because the hash saw only the opaque mesh change. Water you can swim in and not see |
| `Unrendered` | 0 | Geometry in range, not covered by a far region, and nothing drawing it |
| `Liquid missing` | 0 | A chunk whose data holds liquid and whose opaque geometry is on the GPU, with no liquid geometry on the GPU |
| `Liquid repairs` | — | Remeshes spent fixing `Liquid missing`. Should not climb once the world is settled |

Every row prints on every interval, with a `-` where a timer had no samples. These
rows used to print only when they had one, so the per-chunk section ran from four rows
to twenty and back as the world went from streaming to idle — and the panel splits
its columns by line count, so the whole page moved with it.

Calling the report resets the engine's phase timers, so the numbers in one call
cover the time since the previous call. With nothing calling it, those timers run
for the whole session; F3's CPU row is unaffected because it diffs the cumulative
clock. The report's chunks-per-second figure assumes a 2 s interval, so it is only
right when the report is read about that often — which is why the panel asks at
exactly 2 s and not on the 20 Hz readout.

**The build was not what costs.** The panel times each call and prints it as its
first line (`Report build: 0.21 ms (max 6.99)`). On the 500-goblin world at render
distance 32 (20,230 chunks), paced at 60 Hz, the 2 s refresh used to take 57–63 ms
and logged a spike at every single refresh — and none of it was the report: the
call was 0.08–0.25 ms and the cost was `_layout_report`, which re-ran its whole
font/column search (a dozen fills and text measurements of the page) on every
refresh. That search is cached now: a refresh costs 2–3 ms, and `/spikes` reports
0 spikes with the panel up and 0 with it down.

Two measured facts sit behind that. The report's render counters come from a walk
of every chunk in the map (`MeshManager::gather_render_stats`); while something is
reading the report, `MeshManager::advance_render_stats_sweep` walks ~1200 chunks a
frame with the cursor-resumable map walk and `get_performance_report()` returns the
last completed sweep — so the counters are at most one sweep (~0.3 s at 60 fps)
old, and a call no longer pays for the whole map (0.95–1.5 ms settled and up to
6.7 ms while streaming, against 0.08–0.25 ms now).

**One pass answers one request.** The sweep used to start again as soon as its
cursor wrapped, so for the whole idle window after a refresh it re-walked the same
chunks every frame. On a settled RD 8 world (2,449 chunks) that measured **1.40–1.50
ms a frame against 0.78–0.85 ms with nothing asking**, for three seconds after every
call — and since the panel refreshes every 2 s, an open F3 screen never let the walk
stop. A completed pass now records the request stamp it answered and is not started
again for that request, so a refresh costs its ~7 ms call plus three frames of
walking (~2 ms in total at that chunk count) instead of 0.6 ms on every frame in
between. The three-second idle window still bounds a pass that is interrupted, and
`clear()` still drops it with the world. The layout search still costs
~60 ms when it runs: on the page's first draw, on a screen-size or GUI-scale
change, and when a counter gaining a digit outgrows the pairing that fitted (which
now starts from that pairing, one step smaller, ~14 ms).

The report also carries the phase timings (`dirty_mesh_queue` and the band
timings among them) and the shard-lock contention readings
(`ChunkMap::drain_shard_lock_stats`): contended waits only, plus hold times for
multi-shard exclusive locks. Read the **ratio** — waits far larger than any hold
means a convoy behind many writers, not one slow lock.

## 2. `/genstats` — the generation sweep

`/genstats` prints what the sweep examined and why each candidate was rejected,
per pass, plus a rolling window over the last 120 frames; `/genstats reset`
zeroes the counters and keeps the candidate-list size. The reading that matters
is **generations per check**, and the state to recognise is a full check budget
with zero generations (the sweep is walking terrain that is already loaded).

`reject_loaded` high means near rings being re-confirmed; `reject_above` /
`reject_below` / `reject_oob` should be near zero, because the list is per-column
bands now. Holes in the world are the thing this instrument exists for: run
`probes/probe_stream_bench.gd` for the two numbers a player feels (cold start
after a teleport, and columns without ground during a flight).

The band's **shape** and what its ±32-block pad **bought** are two more readings.
`band shape` histograms `count(band)` over the 32 world slices for non-fill
columns (`fill columns` are reported separately, because their band reaches the
world floor by design); `band_max_slices` is the tallest band seen. The `installs`
lines classify every installed chunk against its column's estimated content
bounds: `above column top` and `below land` can only be offered because of the pad
(or the fill rule), so `above_empty` / `below_empty` count generations the pad
paid for and got nothing, while `inside [land, top]` is terrain the estimate
itself claimed and `bounds unknown` is installs with no cached bounds to judge
against. A fat 24-31 bucket with a large pad-empty count is a pad worth
narrowing; a small top bucket with few pad-empties says the ±32 is not the cost.

## 2b. `/squish` — the one-chunk test toggle

`/squish [on|off|slice <n>|span <n>]` compresses the whole vertical relief into a
kept region of chunk slices — one by default, `span` slices tall otherwise (8 =
256 blocks) — for the design and the span sweep see
[terrain-notes.md](terrain-notes.md#the-squish-test-toggle-not-a-world-type). It
regenerates, so the vertical half of generation can be taken out of a
measurement. Three readings together tell the story: `/genstats`' `band shape`
becomes `1=every column` (one candidate slice per column, `fill columns` 0), the
`installs` line becomes `inside [land, top]` only with **zero** pad-empties, and
`probe_gen_stats` prints the same numbers beside the normal world's when run as
`RD=32 SQUISH=0 VEG=0` / `RD=32 SQUISH=1 VEG=0` (see [probes.md](probes.md)), and
its `FILL` line is the one that answers "how long to fill"; add `SPAN=<n>` to run
the same fill against a taller kept region (the span sweep in
[terrain-notes.md](terrain-notes.md)). The per-column CPU
comparison is `./bin/benchmark.exe`'s `squish band` lines, which need no world
at all. Two traps: it is a test toggle, not a world — never save a world with it
on (the properties are bound storage-less precisely so a scene save cannot bake
it into `Main.tscn`) — and never judge it from a fixed frame window. Comparing a
fixed 300-frame window once made the squish look *flat* at RD 32, because that
window was priced against the normal world's unfinished boot backlog; measured
to fill, it is ≈5× faster there (7.3 s → 1.4 s) and ≈3.6× at RD 64 (14.3 s →
3.9 s, against ≈12 s → ≈3 s hand-timed in the game).

## 2c. Chunk size — a build, not a command

There is no `/chunksize`, and there cannot be one: a chunk's size is baked into the
engine. `CHUNK_WIDTH`, `CHUNK_HEIGHT` and `CHUNK_DEPTH` in
[src/core/chunk_coords.hpp](../src/core/chunk_coords.hpp) size every chunk's storage, its
16³ palette sections, every mesh loop and the LOD region merge — so a different size is a
different build of the extension (which is also why `/squish` can move terrain *inside* a
chunk but nothing can resize one).

The knob is the define behind those constants:

```
cmake --preset debug -DFARLANDS_CHUNK_SIZE=16 && cmake --build --preset debug
cmake --preset debug -DFARLANDS_CHUNK_SIZE=64 && cmake --build --preset debug
cmake --preset debug -DFARLANDS_CHUNK_SIZE=32 && cmake --build --preset debug
```

`-DFARLANDS_CHUNK_SIZE=<n>` passes the define; editing the `#define` default does
the same. Four `static_assert`s are the contract: the three dims are one number (both
indices assume a cube), the size is a multiple of 16 (whole palette sections), it divides
`WORLD_HEIGHT_Y` (whole slices), and it is at most 64 (a saved edit packs a local coord in
6 bits per axis, `core/edit_map.hpp`). 16, 32 and 64 pass; 24 fails the cube.

What it buys: the same 1024-block world split differently — 64 slices at 16-block chunks, 16
at 64 — a world whose terrain is genuinely different, and the cheapest lever on chunk count
and on the fixed per-chunk overhead in `/genstats` and the performance report. The cost is
cubic either way: 16 quadruples the chunk count and that overhead, 64 cuts it eightfold and
makes every chunk's generation and mesh eight times the work.
The scripts read the numbers from the engine (`get_chunk_size()` / `get_world_slices()`), so
`/squish`'s slice range, the F3 chunk grid and the `RD:` readout stay true at any size;
the fog's chunk and the far-hole probe take their own 32 from the same constant.

The trap this knob found is worth keeping: `world_to_chunk_local` used to split world
coordinates with literal `>> 5` / `& 31`, so a 16 build turned y=273 into chunk 8, local
**17** — a coordinate no 16-block chunk has. The light lookup then indexed `light_secs[1]`
in a 1-section palette and dereferenced garbage, and the game died on its first frame in
`ChunkMap::get_light_world` (`0xC0000005` reading `0x0`). Any literal shift that assumes
32 belongs in the same class of bug.

Two traps of its own. **Data does not cross sizes**: an edit map written at 32 has local
coordinates a 16-block chunk may not have, so those edits are skipped on load; above 32 the
file itself changes — a 6-bit coordinate field no longer fits its u16 slot, so the entry
widens and the version becomes 2, which a 32 build rejects rather than read as v1's 5-bit
layout and silence-place every edit in the wrong cell. And a world or cache written at
another size is not the same world — clear `user://chunks/` when you switch, so the terrain
you measure is fresh. And
**a test build is not a shipping build**: the tests, the probes and the benchmarks all
assume 32, so run them on the default build only.

## 3. Crash reports

The handler is ours, installed before any class registers. It writes
`user://crashes/crash-<stamp>.txt` (exception code, read/write and address, the
faulting instruction's module and offset, a symbolised stack, the loaded modules,
our DLL's build time) and a `.dmp` beside it, plus a `-firstchance.txt` capped at
8 writes. The report is written **before** the dump because it is what can be
read without a debugger.

- `probes/run_crash_probe.sh` arms a deliberate fault and proves the whole
  path works in the build you have. It is debug-build and env-armed only
  (`FARLANDS_CRASH_TEST=1`), so a synthetic crash never lands in your folder
  unasked.
- A process that dies **before** the engine can print anything leaves a log that
  stops mid-initialisation, with no Godot error above it. That is the signature
  this handler was written for: read the stack first, then the module list, and
  only then reach for a debugger.

## 4. Probes

For anything that only exists on screen or only exists in the loaded registry, a
probe is the instrument — see [probes.md](probes.md). Two rules matter when
reading one:

- A probe that edits the world must go through `probes/run_probe.sh`, which
  snapshots and restores `user://chunks`. Both runners refuse to start while a
  game process is up, and that check exists because the earlier version deleted
  and recreated a live userdata directory.
- A probe that edits the world must **read the write back**. A write to a chunk
  with no render data is queued as a pending placement and returns without
  changing anything, which reads exactly like a wrong rule.

## 5. The benchmark

`./bin/benchmark.exe --check benchmark_baseline.txt` is the regression
instrument: six metrics, each with 2× headroom (plus the print-only `squish
band` A/B below, which is better when its ratio rises and so is deliberately not
in the baseline file). Two traps in using it —
**run it on an idle machine**, never straight after a 14-way parallel build (a
first reading has reported `build_mesh` at 3.97 ms against a 3.80 ms baseline
that four idle runs put at 3.22–3.54), and remember it is *noise-sensitive in the
fast direction*, so a large improvement is worth re-running before believing too.

## 5b. The session nav trace

The native `NavTrace` is installed by the first goblin to wake and writes
`user://nav_trace.txt` when the game closes, printing the tail of it and the absolute path to
the console on the way out. It answers the one question a mob's route cannot show in the
world: **why it is walking where it is walking**.

Three lists, in the order they are written. **Player steps** come first, for the reason
the section after next gives; then **events**, every plan a goblin asked for (`ASK`: the body's speed state, the
start cell, the target cell, and the budget it was allowed — `ms` on the answer is what the
search *spent*, not what it had), every answer (`PLAN`: `found`/`truncated`, how many cells came
back, the cell the route ENDS on, the route's first few cells, expansions, milliseconds, and the
search's own error), and the chase's own decisions (a hit that starts one, the patience or the
leash ending one, and **why a route was dropped** — level slip, stuck, or blocked by something
unclimbable, with the waypoint it was pushing at and the jump count). Positions
are **cells**, rounded down like the planner's own conversion, and a route's end is stated as
the *feet* cell of its last support block — so it can be held against the target's cell
directly.

Before all three lists comes what the session RAN: the engine, the hash and timestamp of
`src/godot_bindings/goblin.cpp`, and the timestamp, size and name of every extension library in `res/bin`.
That line exists because a whole round was spent reading a trace of a fix that was in the tests
and not in the `.dll` the game had loaded, and the file said nothing about which binary had been
running. Read it first: if the library's stamp predates the change you are looking for, the trace
is not about that change. Beside the plan counts is a tally of **why routes were dropped**
(`route drops: stuck 3, lip 1`), because the reasons exist as event lines but a session's shape
is the number.

**Samples** are once a second: the player's cell, then the sixteen goblins nearest him, each with
its state, its position, its enemy, the cell it planned to, the waypoint it is walking to, the
remaining route,
the patience clock, whether it believes it is in reach, and the walk's own counters (`blocked`,
`stuck`, `jumps`, `ground`), plus what the walker is ASKING for (`wish`) and what the body is
doing with it (`vy`), whether it is in water, the frames it has spent pressed at a lip only the
swim's lift can make (`lip`), and the ticks it has stroked this session (`strokes`). `wish`
against `vy` is the pair a position cannot show: a body pressed at a wall has a wish and no
speed, and a body bobbing in water has both and no ground. A `jumps` that never rises beside a
route that climbs is the body not trying to climb it; a `jumps` that rises beside `blocked`
climbing is it trying to climb something it cannot; `lip` climbing to 90 is the give-up about to
fire. The nearest ones are the bodies a chase or a stuck body is being read about, and the rest
are a count at the end of the line (`(+484 more goblins not sampled)`): a line carrying all 500
was ~550 KB, built by `+=` once a second, which measured as a 28 ms hitch on the sample's own
clock (`/spikes`, 2026-11-30). Raise `SAMPLE_GOBLINS` for a trace that needs the whole crowd.
A goblin's line also carries the **3x3 of column tops around its feet**, in the same notation as
the player's step track (`0` the floor under the feet, `1` a step up, `-1` a hole one deep, `X`
nothing solid in reach). It is there because "it fell in a hole" is a question about the ground
beside the lip the body was standing on, which no column of numbers about the body can answer:
`nav_trace` 2026-11-27 12:10 shows a body at `x=0.80` in the air beside a route cell it never
reached, and the sample could not say whether anything was under it.

**A leap is two events, not a sample.** `LEAP face=... speed=... target=... wish=...` is written when
the jump is pressed, with the distance to the step's face and the wish it was taken with, and
`LEAP landed on=... target=... ON IT|MISSED at=(...)` a tick after the body touches down again. A
flight is under a second, so a once-a-second sample either misses it or shows only the fall after it
— which is how a leap that overshoots, one that comes down short and one that is clipped in the air
all read the same. The pair says which, and `wish=` beside them says whether the leap kept the
corner's press.


**The sample's `next=` is the raw BLOCK cell the body would stand on.** `PLAN`'s `path=` states
the feet cell of that same block, so the two differ by exactly one in `y` — reading the sample
as feet cells hid every step up for a round: `next=(1, 249, -4)` under a body at feet 249 is a
cell one block ABOVE it, not level with it.

**Player steps** are the top of the body, and they exist because the goblin's lines settle
everything except the question that matters at a corner: what does the *player* do there? The
walker calls `(-2, 249, -1) -> (-1, 249, -2)` a wall and slides or drops the route; the player
walks that corner all day. So every step he takes is written with his exact feet, the cell, the step
since the last line, and the **3x3 of column tops around his feet** as one grid — rows `z-1, z, z+1`
and columns `x-1, x, x+1`, where `0` is the floor under his feet, `1` a block at his feet's own
level, `2` a two-block wall, `-1` a hole one deep and `X` nothing solid within reach. A line is
written when his feet change cell, when he has moved a fifth of a block, or when the blocks around
him change under him; standing still writes nothing, and a whole crossing costs a dozen lines.
`feet=` against `3x3=` is the pair to read: a jump shows as the feet rising between two lines while
the grid says nothing grew, and a corner walked past a wall shows the column of that wall and the
hole beside it in the same grid he crossed. It reads its blocks from `ChunkManager.get_block`
through a node found once, and answers `?` when there is no world to ask, so a probe can build a
recorder without one (`probes/probe_trace_player.gd`, and `NavTrace.muted`, which stops a probe
writing over the session's own file).

The reading that matters is a `PLAN`'s `end=` against the `to=` of its `ASK`. `found` with an
end three blocks under the target is the goal anchored on ground the target is not standing on;
`truncated=true` is a budget running out, so what came back is the frontier it reached and not
what was asked for; `found=false truncated=false` is the whole reachable graph searched with
genuinely no route. A `wait=` climbing against `CHASE_WAIT_TICKS` is the patience about to end
the chase.

The probes that spawn mob bodies share the plumbing in `probes/probe_world.gd`, and it is worth
knowing why before writing another one: wait for `is_fill_settled()` rather than for the player to
be on the floor, ask the body's own resolver (`stand_in_column`) rather than scanning down from the
feet — under a roof that finds a ceiling, and a body placed on one suffocates and cannot be shoved —
and build the fixture on `pad` in the sky, because a probe's world is the engine's default seed, not
the player's.

It is diagnostic only: nothing in it changes the game, a session with no goblin records nothing,
and a stub-world probe records nothing either, because the trace is installed only where the
chunk manager can plan.

## 6. Flag thresholds in shaders sit *inside* the encoded range

A vertex attribute is bytes until the shader sees it: the material byte, the
normal's packed direction, the UV's unorm decode. When a flag is packed into the
same byte as a small value — the model-face bit is direction + 128 — the shader
tests it as a float (`raw >= 128.0`), and the round-trip is not exact. A value
that encodes to exactly the threshold can decode a hair under it, and only on
some pixels: the failure looks like z-fighting or speckled wrong textures, not
like a missing feature. The campfire's top faces were direction 0, hence byte
128, hence the only faces that flickered — green where the block array's layer
happened to be grass, dark grey where it was the lit campfire's.

Two habits keep this class from coming back:

- **Test thresholds strictly inside the encoded range**, never at its edge —
  `>= 127.5`, not `>= 128.0`. The safe test is "could any unflagged value reach
  this?" (here the codes only reach 5).
- **When a bug is pixel-speckled rather than geometric, suspect the decode, not
  the geometry.** Dump the mesh first (the model-dump probe prints every quad);
  if the geometry is clean, the wrong pixels are sampling the wrong resource —
  check which array a vertex's flag byte routes it to before suspecting overlap.

## Symptom → first instrument

| Symptom | Look at |
|---|---|
| Water visible but not drawable, or vice versa | The four invariants above, then the upload hash. Water needs both surfaces uploaded under one hash |
| A shape renders as a plain cube | The `shape` name did not resolve. Read `get_selection_boxes(id)` back — an unknown shape only logs |
| A block write "did nothing" | Pending placement: the chunk had no render data. Move to open ground and read it back |
| A chunk off-screen is never meshed | The view-first heap reserve. With one heap a merely off-screen chunk never reached the front |
| Chunks briefly draw at the wrong detail at a tier edge | The transition shell walk (`for_each_shell_cell`) versus the box filter it replaced |
| A large paste hangs | A locking read inside the exclusive 3×3×3 band. In a debug build the lock-order checker names the accessor and the shard |
| An ocean drains into a hole, or a build leaves a lake-shaped gap | Generated water is deliberately inert; a *pasted* liquid's `still` form is what keeps a lake in place |
| A pasted build is partly placed | The writer handed cells back because their chunk was not resident. The controller retries them; request/pin is the mechanism |
| Placing an item does nothing | The item has no `place` object. That is the only bridge into block space |
| The world is darker/different after a terrain change | `weirdness_scale` / `shape_strength_*` in `data/terrain_config.json`, then the biome amplification knobs, which blend across borders |
| Speckled wrong texture / flicker on one face direction only | A packed-flag threshold at the byte's edge (§6) — the decode is losing pixels, not the geometry |
| A doc claim no longer holds | `cmake --build --preset debug --target docscheck` recounts the tree instead of you |

## Before you believe a change is good

```bash
cmake --preset debug && cmake --build --preset debug && ./bin/run_tests.exe
cmake --build --preset debug --target gates
./bin/benchmark.exe --check benchmark_baseline.txt
```

and if it touches generation, streaming or the mesh queue, the streaming probe
before and after — the numbers in ARCHITECTURE.md's sweep sections came from it,
and they are the difference between "this looks fine" and a `-30%` claim.

Two habits that make the answer trustworthy: **A/B both versions on one build**
(a temporary env toggle, shipped only long enough to measure, is what makes that
possible), and keep the losing measurement. The frustum pass's re-arm gate and
the backlog-scaled mesh budget were both "obviously wasteful" fixes that measured
*worse*, and both are recorded in [decisions/README.md](decisions/README.md).
