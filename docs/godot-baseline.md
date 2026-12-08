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
| Build | `scons` (template_debug extension, `bin/libgdextension.windows.template_debug.x86_64.dll`) |
| GPU | NVIDIA GeForce RTX 5060 Ti, Vulkan 1.4.357, Forward+ |
| Render distance | 32 chunks for fill and settle, as `check_timings.py` sets it |
| World | fresh, in an isolated `APPDATA` (no save, no terrain cache) |
| Seed | 12345 (the controller's default) |
| Spawn | `(0, ~252, 0)` -- the probes walk down from y=320 and find solid ground at y=250 |
| Resolution | the engine's default, 1152x648 (nothing in `project.godot` or the scripts overrides it) |
| vsync | disabled for the settle probe; measured with `--novsync` on the V1 side |

Reproduce with `python tools/check_timings.py --runs 3` for boot, fill and settle, and
`probes/probe_start_fill.gd` directly for the fill detail lines.

## Numbers

| Metric | Value | Source |
|---|---|---|
| Boot: engine init | 1173 ms | `probe_launch.gd` `engine_ms`, median of 3 |
| Boot: title up | 109.6 ms | `probe_launch.gd` `title_ms`, median of 3 |
| Boot: world visible | 890.6 ms | `probe_launch.gd` `world_ms`, median of 3 |
| Fill, render distance 32 | 20,230 chunks loaded, `PROBE fill OK` | `probe_start_fill.gd` |
| Settle, steady frame | 3.5 ms mean, 5.5 ms worst, ~283 fps | `probe_fps_settle.gd`, t=8..12 s at rd=32 |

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
- `check_timings.py` allowed 120 s for the settle probe; at render distance 32 the load
  alone runs past that, so it was raised to 420 s.

**Still open:** `check_timings.py` exits with `the frame rate never settled in 12 s`,
because `probe_fps_settle.gd` only counts a run as settled when the mean is under
`SETTLE_MEAN_MS = 1.15 ms`, i.e. about 870 fps. The steady state measured here is 3.5 ms,
so `settle_1s` is `-1.00` on every run and the gate cannot pass on this machine. That
threshold needs re-taking (`--write`) before the settle metric can be quoted as a
baseline; the per-second lines above are the measurement, not the gate.
