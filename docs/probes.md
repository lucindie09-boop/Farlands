# Probes: proving claims a unit test cannot make

The V1 client probes and headless demos live in `src/client/probes/` and link
into `bin/v1_probes` (`cmake --build --preset debug --target v1_probes`, or the full preset for both the game and the
probes). Their output is pinned against `tools/probe_golden/` by
`tools/run_probe_suite.py`.

Most of this engine is testable headlessly through the test binary in `tests/`.
A probe covers what is left: a windowless run through the client's own entry
points, a real loaded registry, a real world, or a frame draw.

## Run the suite

```bash
cmake --build --preset debug --target v1_probes
python tools/run_probe_suite.py              # every pinned probe
python tools/run_probe_suite.py --probe mob-demo
python tools/run_probe_suite.py --update     # regenerate goldens, only for an intended change
```

Each probe's exit code is its verdict. The suite compares the normalised stdout
to the golden: it folds line endings, path separators, the checkout path,
millisecond figures, rounded floats, scientific-notation tolerances and the mob
demo's closing hash. A golden is a test; read the diff before committing it.

Windowed demos are built into `bin/vulkan_v1` (for example `--menu` and
`--fill-demo`). They need a window and a GPU, so CI runs them with
`--validate-strict` and `--shot` under `xvfb-run`; see
[docs/testing.md](testing.md).

## Pinned probes

One row per headless flag in `tools/run_probe_suite.py`.

| Slug | Arguments |
|---|---|
| `look-demo` | `--look-demo 37,-12` |
| `skin-demo` | `--skin-demo` |
| `clips-demo` | `--clips-demo` |
| `seam-probe` | `--seam-probe` |
| `ui-rules-demo` | `--ui-rules-demo` |
| `brief41-demo` | `--brief41-demo` |
| `brief42-demo` | `--brief42-demo` |
| `brief43-demo` | `--brief43-demo` |
| `skin-tools-demo` | `--skin-tools-demo` |
| `liquid-lab-demo` | `--liquid-lab-demo` |
| `pose-tools-demo` | `--pose-tools-demo` |
| `dummy-demo` | `--dummy-demo` |
| `skin-maker-demo` | `--skin-maker-demo` |
| `liquid-lab-screen-demo` | `--liquid-lab-screen-demo` |
| `block-painter-demo` | `--block-painter-demo` |
| `ui-demo` | `--ui-demo` |
| `launcher-demo` | `--launcher-demo` |
| `settings-demo` | `--settings-demo` |
| `export-codes` | `--export-codes` |
| `shift-demo` | `--shift-demo` |
| `mob-demo` | `--mob-demo` |
| `mine-demo` | `--mine-demo stone,stone_pickaxe,120` |
| `kit-demo` | `--kit-demo torch` |
| `liquid-demo` | `--liquid-demo water` |
| `schematic` | `--schematic schematics/church.schematic` |
| `biome` | `--biome 100,200` |
| `nearest-biome` | `--nearest-biome ocean` |
| `far-hole-demo` | `--far-hole-demo` |

Two headless flags stay out of the suite on purpose: `--mob-loot-demo` exits 1
by design (a recorded open finding), and `--parity` hashes raw float bits, so
`tests/test_parity.cpp` and `tools/check_parity.py` cover it per platform.

## Add a probe

1. Put the probe in `src/client/probes/`, with its flag wired in
   `src/client/probes/main.cpp` and the help text updated there.
2. If it is a headless check, add its `(slug, arguments)` row to
   `tools/run_probe_suite.py`, run the suite with `--update`, and commit the
   new golden with the change that intended it.
3. A probe that edits the world must use a scratch world and read the edit back
   before it trusts it.

The older GDScript probe notes were removed with the Godot version; the git
history keeps them.
