# Farlands

A Minecraft-style voxel engine: procedural terrain, chunked streaming, greedy meshing,
colored lighting, day/night cycle, distance LOD, fluids, mobs, inventory and crafting.

![Farlands — the standalone Vulkan client](docs/v1-shots/world-sea.webp)

The game is a **standalone Vulkan client** (`src/client/`, built to
`bin/vulkan_v1.exe`) — no engine, no GDScript, just the window and the GPU. The original
Godot 4 + C++ GDExtension implementation was removed once the port was finished;
[docs/v1-open.md](docs/v1-open.md) lists what still differs from it.

**New here?** [GAME.md](GAME.md) is the plain-language overview;
[docs/README.md](docs/README.md) indexes every document.

## Build and play

Requires Python 3 + CMake 3.25+ with Ninja, a C++17 compiler, and for V1 a Vulkan SDK
and `glslc` (`VULKAN_SDK`, `GLSLC`). GLFW and Vulkan Memory Allocator are fetched by
CMake (`FARLANDS_FETCH_DEPS`, on by default); `-DFARLANDS_FETCH_DEPS=OFF` or `GLFW_DIR`
uses a local GLFW 3.5.1 checkout instead (default `C:/glfw-3.5.1`).

```bash
cmake --workflow --preset debug   # configure and build tests, tools, client and probes
./bin/run_tests.exe                    # the test suite
./bin/vulkan_v1.exe                    # the client (debug build)
cmake --preset release && cmake --build --preset release  # release client
./bin/vulkan_v1_release.exe            # plays directly (launcher + player + edit)
```

Linux and macOS are supported — CI builds the client on both (`v1-linux`,
`v1-macos` in `.github/workflows/build.yml`). The presets and fetch logic are
platform-neutral; what differs is the Vulkan stack and the window library:

**Linux** (Ubuntu packages shown; equivalents exist for other distros):

```bash
sudo apt-get install -y cmake ninja-build python3 \
  libvulkan-dev vulkan-validationlayers mesa-vulkan-drivers glslc \
  libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libxext-dev
cmake --workflow --preset debug
./bin/run_tests
./bin/vulkan_v1                       # needs a Vulkan driver and a display
```

Headless (CI does exactly this): Mesa's lavapipe is a software Vulkan device and
Xvfb supplies the display —

```bash
sudo apt-get install -y xvfb xauth
xvfb-run -a ./bin/vulkan_v1 --stream --chunks 2 --window 320x180 --frames 2 \
  --novsync --validate-strict --shot /tmp/shot.bmp
```

**macOS** (Homebrew; there is no Vulkan SDK, MoltenVK provides Vulkan):

```bash
brew install cmake ninja molten-vk vulkan-headers vulkan-loader shaderc
cmake --workflow --preset debug
./bin/run_tests
./bin/vulkan_v1                       # runs on the Mac's GPU through MoltenVK
```

On both, `FARLANDS_FETCH_DEPS` (on by default) fetches GLFW and the Vulkan
Memory Allocator headers through CMake; `-DFARLANDS_FETCH_DEPS=OFF` or
`GLFW_DIR=/path/to/glfw-3.5.1` uses a local GLFW checkout instead (default
`/usr/local/glfw-3.5.1`). `VK_WINDOW=sdl` with `SDL3_DIR` builds the SDL3
window backend instead of GLFW.

`bin/vulkan_v1.exe --help`-style flags (`--stream`, `--fly`, `--shot`, `--set`, …) are the
benchmark and probe surface — [docs/archive/v1-plan.md](docs/archive/v1-plan.md) and
[docs/archive/v1-runs.md](docs/archive/v1-runs.md) record what each run proved.

### Minimum target machine

The declared floor, from what the renderer and streamer actually require:

- **GPU**: a Vulkan 1.2 device with a swapchain and the indirect-draw feature set
  (`multiDrawIndirect`, `robustBufferAccess`, `shaderDrawParameters`, non-uniform
  storage-buffer indexing — `vk_context_device_pick.cpp` rejects anything less).
  In practice that is any Vulkan 1.2 card: GTX 700-series / RX 400-series /
  Intel HD 520 era or newer. Integrated GPUs qualify; the device picker prefers
  discrete, then integrated, then virtual.
- **CPU**: 4 physical cores. The worker pool is `hardware_concurrency - 1`
  (`FARLANDS_WORKER_COUNT` overrides it for measurement); at rd 32 the fill and
  flight streaming are worker-bound, so fewer cores means a slower fill and a
  lower sustainable render distance, not a broken run.
- **RAM**: 8 GB.

Development and benchmarking run on a Ryzen 7 5700X3D / RTX 5060 Ti / 32 GB
machine; the floor above is derived from the code's requirements, and a run on
real minimum-spec hardware is still owed before it is a promise.

## Controls

WASD move, mouse look, Space jump, Ctrl sneak, F fly, Shift sprint, 1–9 hotbar,
E inventory, T or / chat, Esc menu, F5 camera, left click break/punch, right click
place/use, Q drop. Rebinding lives in Settings → Controls. The full table and the
liquid/mob rules are in [GAME.md](GAME.md) and [docs/](docs/README.md).

## Layout

- `src/client/` — the Vulkan client (window, renderer, HUD, input)
- `src/` — the engine-free core the client and the tests link: worldgen, chunk world,
  meshing, lighting, fluids, pathfinding, inventory, mobs
- `data/` — every tunable: blocks, items, recipes, mobs, biomes, terrain, shaders
- `docs/` — per-system pages and their engineering notes; `docs/archive/` holds the
  closed reviews and the run log
- `tests/` — 1,361 doctest cases; the debug preset builds the suite

## Gates

`cmake --build --preset debug --target gates` runs the six text checks (file sizes,
function sizes, portability, engine-free, res paths, docs); CI adds the test suite,
benchmarks, fuzzers and clang-tidy. Details in
[CONTRIBUTING.md](CONTRIBUTING.md) and [docs/testing.md](docs/testing.md).

Farlands is licensed under the GNU General Public License v3.0 (see `LICENSE`);
third-party material is listed in `THIRD_PARTY_NOTICES.md`.
