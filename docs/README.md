# Farlands documentation

Read the document that matches your question rather than the biggest one. The root
documents are the map; the substance of a system is here.

## By question

| Question | Document |
|---|---|
| What is the game, in plain language? | [GAME.md](../GAME.md) |
| What is this, how do I build it, what are the controls? | [README.md](../README.md) |
| How does the engine work, and why is it built this way? | [ARCHITECTURE.md](../ARCHITECTURE.md) |
| I want to change something — what do I have to touch? | [howto.md](howto.md) |
| What does this key in this JSON file do? | [data-schemas.md](data-schemas.md) |
| What does this word mean? | [glossary.md](glossary.md) |
| Something is wrong in game — where do I look? | [debugging.md](debugging.md) |
| How is a feature proved to work? | [probes.md](probes.md) |
| What has already been tried and rejected? | [decisions/](decisions/README.md) |
| What is left to do on the mobs? | [mob-plan.md](mob-plan.md) |
| What does a mob do, and how do I add one? | [mob-behavior.md](mob-behavior.md) |
| What did the saved terrain cache buy, and why is it off? | [terrain-cache-plan.md](archive/terrain-cache-plan.md) |
| How do I contribute without breaking the gates? | [CONTRIBUTING.md](../CONTRIBUTING.md) |
| Why is the tree split the way it is? | [file_size_plan.md](file_size_plan.md) |
| How should the main menu look, and what is the evidence for it? | [main-menu.md](main-menu.md) |
| How should the settings screen be organised, and what is the evidence? | [settings-menu.md](settings-menu.md) |
| Which feature of the Godot game maps to which V1 file? | [migration-checklist.md](migration-checklist.md) |
| What still differs from the Godot game? | [v1-open.md](v1-open.md) -- the one open-gaps list; closed items leave it |

Closed reviews, finished plans, one-off verification records and the run log are
history and live in [archive/](archive/): [v1-gaps.md](archive/v1-gaps.md),
[v1-missing.md](archive/v1-missing.md), [v1-runs.md](archive/v1-runs.md) (new runs still
append there), [terrain-cache-plan.md](archive/terrain-cache-plan.md) (the cache was
measured and rejected), [work-packages.md](archive/work-packages.md) (the Godot-type
conversion, all waves done), [cutover-verification.md](archive/cutover-verification.md)
(brief 47's sign-off) and [godot-baseline.md](archive/godot-baseline.md) (the Godot
build's timing baseline).

## By system

A `*-notes.md` file is the engineering record of a system: what was decided, what
it cost, and the traps that were paid for once. The plain file beside it is the
description of how the system works today.

| System | Description | Notes |
|---|---|---|
| Block shapes, collision, liquids | [shapes.md](shapes.md) | [shapes-notes.md](shapes-notes.md) |
| Chunk streaming, LOD priority, shard locks | [streaming.md](streaming.md) | — |
| Far-field LOD (the seed-grid mode was removed; the voxel tiers remain) | — | [lod-modes.md](lod-modes.md) |
| V1, the standalone Vulkan renderer: purpose, what is done, what is next | — | [v1-plan.md](v1-plan.md) |
| Sky light, block light, what a shadow looks like | [light.md](light.md) | — |
| Rendering, liquids, the shader stack | — | [rendering-notes.md](rendering-notes.md) |
| Inventory, crafting, editors, viewmodel | — | [gui-notes.md](gui-notes.md) |
| Build files from other tools | — | [schematic-notes.md](schematic-notes.md) |
| Terrain generation and the worldgen data | [ARCHITECTURE.md](../ARCHITECTURE.md) | [terrain-notes.md](terrain-notes.md) |
| Pathfinding | — | [pathfinding.md](pathfinding.md) |
| Fluid flow | — | [fluids.md](fluids.md) |
| Mob behaviour: the axes, the policy, the data | [mob-behavior.md](mob-behavior.md) | — |
| Tests, benchmarks and CI | [CONTRIBUTING.md](../CONTRIBUTING.md) | [testing.md](testing.md) |

[AGENTS.md](../AGENTS.md) holds the constraints that are not negotiable.
[engineering-record.md](engineering-record.md) holds the notes that cut across
systems (locking, the save format, the crash reporter, the parts of code quality
and performance that apply everywhere) and a summary of what was built.

## The seven gates

Every push runs seven checks that exist because each one caught something a
normal build cannot see. Run any of the first six with `cmake --build --preset debug --target <name>`:

| Gate | Catches |
|---|---|
| `sizecheck` | a `.cpp`/`.hpp` over 500 lines ([tools/check_file_sizes.py](../tools/check_file_sizes.py)) |
| `funcsize` | a single function over 350 lines — the file cap cannot see a 480-line file that is one function ([tools/check_function_lengths.py](../tools/check_function_lengths.py)) |
| `portability` | a Windows-only shape outside `#ifdef _WIN32`, or a standard attribute after a decl-specifier ([tools/check_portability.py](../tools/check_portability.py)) |
| `enginefree` | a `godot::` name or a `godot_cpp` include in one of the six directories the test binary and the fuzz harnesses build with no engine ([tools/check_engine_free.py](../tools/check_engine_free.py)) |
| `docscheck` | a cited path that does not exist, a link into a heading that does not exist, a count that no longer matches the tree, a doc line nobody can diff ([tools/check_docs.py](../tools/check_docs.py)) |
| `rescheck` | a `res://` literal whose case does not match the file on disk, so a path that only resolves on Windows fails ([tools/check_res_paths.py](../tools/check_res_paths.py)) |
| clang-tidy | a `bugprone-*`, `concurrency-*` or `performance-*` finding in `src/` — locally `python tools/check_tidy.py` |

The first six run in CI directly; the seventh is the static-analysis job. The
common thread is that all six are Linux-only in CI, so each one also exists as a
local command that reproduces it.

An eighth local-only gate was `timings` (removed with the old build aliases);
([tools/check_timings.py](../tools/check_timings.py)) reruns the boot, world-fill
and fps-settle probes and compares them with `timings_baseline.txt`. The gate itself
needs a window and a GPU, so it cannot run in CI -- but a `timing-gate` job runs
its `--selftest`, which exercises the comparison's pass, regression and
missing-entry paths without a Godot binary. What its ceilings mean and what it
can and cannot catch are in [testing.md](testing.md).

`docscheck` is the only one that reads outside the tree: once `bin/run_tests`
exists it runs it (once, cached) so that an assertion count in prose is compared
against the real number rather than only noted as unverified. `cmake --build --preset debug --target run_tests` first
if you want that comparison; `CHECK_DOCS_NO_SUITE=1` to skip it.

## Adding to this directory

Write in the same voice as the rest: say what a thing does and why it is that way
rather than what it is called, wrap prose at ~96 columns, wrap code spans and
links as atoms, and run `cmake --build --preset debug --target docscheck` (plus
`cmake --build --preset debug --target reflow` if a line got long). Keep a section under the gate's word budget: if one grows past it, give it
subheadings or promote it to its own file rather than letting it become a wall.
The gate checks paths, anchors, counts and budgets; it cannot check that what you
wrote is true.
