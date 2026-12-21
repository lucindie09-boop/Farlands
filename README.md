# Farlands

A Minecraft-style voxel engine: procedural terrain, chunked streaming, greedy meshing,
colored lighting, day/night cycle, distance LOD, fluids, mobs, inventory and crafting.

![Farlands — the standalone Vulkan client](docs/v1-shots/world-sea.png)

The game is now a **standalone Vulkan client** (`tools/vk/`, built to
`bin/vulkan_v1.exe`) — no engine, no GDScript, just the window and the GPU. The original
Godot 4 + C++ GDExtension build is still in the tree as the reference implementation the
port is checked against; [docs/v1-open.md](docs/v1-open.md) is the one list of what still
differs.

**New here?** [GAME.md](GAME.md) is the plain-language overview;
[docs/README.md](docs/README.md) indexes every document.

## Build and play

Requires Python 3 + SCons, a C++17 compiler, and for V1 a Vulkan SDK, `glslc` and GLFW
3.5.1 (`VULKAN_SDK`, `GLSLC`, `GLFW_DIR`; defaults `C:/glfw-3.5.1`).

```bash
scons v1release   # the game: bin/vulkan_v1_release.exe
./bin/vulkan_v1_release.exe            # plays directly (launcher + player + edit)

scons extension target=template_release  # the Godot build's library
# then open the project root in Godot 4 and press Play
```

`bin/vulkan_v1.exe --help`-style flags (`--stream`, `--fly`, `--shot`, `--set`, …) are the
benchmark and probe surface — [docs/v1-plan.md](docs/v1-plan.md) and
[docs/archive/v1-runs.md](docs/archive/v1-runs.md) record what each run proved.

## Controls

WASD move, mouse look, Space jump, Ctrl sneak, F fly, Shift sprint, 1–9 hotbar,
E inventory, T or / chat, Esc menu, F5 camera, left click break/punch, right click
place/use, Q drop. Rebinding lives in Settings → Controls. The full table and the
liquid/mob rules are in [GAME.md](GAME.md) and [docs/](docs/README.md).

## Layout

- `tools/vk/` — the Vulkan client (window, renderer, HUD, input)
- `src/` — the shared engine-free core both builds link: worldgen, chunk world,
  meshing, lighting, fluids, pathfinding, inventory, mobs
- `src/godot_bindings/` — the Godot adapter, retired when parity is signed off
- `data/` — every tunable: blocks, items, recipes, mobs, biomes, terrain, shaders
- `docs/` — per-system pages and their engineering notes; `docs/archive/` holds the
  closed reviews and the run log
- `tests/` — 1,347 doctest cases; `scons test` builds the suite

## Gates

`scons gates` runs the five text checks (file sizes, portability, engine-free, res
paths, docs); `scons timings` is the local wall-clock gate; CI adds the test suite,
benchmarks, fuzzers and clang-tidy. Details in
[CONTRIBUTING.md](CONTRIBUTING.md) and [docs/testing.md](docs/testing.md).

Farlands is licensed under the GNU General Public License v3.0 (see `LICENSE`);
third-party material is listed in `THIRD_PARTY_NOTICES.md`.
