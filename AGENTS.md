# AGENTS.md

The rules for anyone -- person or agent -- changing this tree. Every subagent loads this file, so
it holds only what must be obeyed or remembered on every change: how to run agents in parallel,
the constraints, and the locking rules. History, measurements and the per-subsystem write-ups live
in [docs/engineering-record.md](docs/engineering-record.md) and the per-system notes under `docs/`.

## Goal
A Minecraft-style voxel engine (standalone Vulkan client): chunked streaming, greedy meshing,
colored lighting, biome-based terrain, frustum/LOD-prioritized rendering. Everything builds and
tests with no engine in the link; the Godot 4 + C++ GDExtension implementation was removed once
the port was finished. Use the seams that exist rather than adding another:
- Types: `src/core/base_types.hpp`.
- Files, directories, clock, env, argv: `src/core/platform.hpp`.
- JSON: `src/core/json_file.hpp`.
- Chunk rendering: `src/render/render_device.hpp`.

## Where to look
- How it works now: [ARCHITECTURE.md](ARCHITECTURE.md). Build and run: [README.md](README.md).
  Conventions: [CONTRIBUTING.md](CONTRIBUTING.md). Plan: [roadmap.md](roadmap.md).
- Per system, in [docs/](docs/README.md): shapes ([shapes](docs/shapes.md),
  [notes](docs/shapes-notes.md)), [streaming](docs/streaming.md)
  ([notes](docs/streaming-notes.md)),
  [rendering](docs/rendering-notes.md), inventory and GUI ([gui-notes](docs/gui-notes.md)),
  build files ([schematic](docs/schematic-notes.md)),
  [terrain](docs/terrain-notes.md), [pathfinding](docs/pathfinding-notes.md), [light](docs/light.md),
  [fluids](docs/fluids-notes.md), [tests and CI](docs/testing.md).
- What was built and what it measured, subsystem by subsystem, plus the long form of every
  constraint below: [docs/engineering-record.md](docs/engineering-record.md).

**Contents** -- [Goal](#goal) · [Working with subagents](#working-with-subagents) ·
[Constraints](#constraints) · [Locking](#locking)

## Working with subagents
- **Parallel edits, one build.** Subagents go in parallel across **disjoint files**; the *build*
is the only thing that has to be serial, so it happens **once, after every agent has finished**.
Do not shrink a batch or serialise the agents because "they would fight over the build" — forbid
mid-way builds instead. Instruction to give every agent, verbatim: **no configure or build, no
`bin/run_tests`, no game run, no git command**; write the edits for a single build that the
parent runs afterwards. The one exception is a probe that needs no build: one agent may run
it, and only while no build is running.
- **Give each agent its files and its exclusions by name.** A disjoint set plus "do not touch
X, Y, Z, `CMakeLists.txt`, `CMakePresets.json`, `base_types.hpp`, `assets/`, `prototypes/`, `.freebuff/`". If the work
needs a file outside its set, it **reports that** rather than editing it — a signature change
that ripples into a sibling's file is how a green tree becomes a broken one at merge time.
- **Verify the footprint before believing the report.** A batch of four reported two agents
with no edits; one had added 140 lines (over the 500 cap, and the file had to be reverted) and
its test did not compile at all. `git status --short`, `git diff --stat` and the build are the
record; the summary is a claim.
- **Hand them the recipe that is already proven, not the problem.** Types come from
`core/base_types.hpp`; a new rule goes in the engine-free core where the tests can link it.
- **What a build-less agent can still deliver:** the analysis that changes the plan.

## Constraints

### Gates and builds
- **Seven gates run in CI on every push**: `sizecheck`, `funcsize`, `portability`,
  `enginefree`, `rescheck`, `docscheck` and `clientlayers` (`cmake --build --preset debug --target gates`
  runs these seven together -- do it before a batch's commit), and
  clang-tidy, which only CI runs: a finding it reports there is the one to fix. They are text
  checks; none of them compiles anything. `clientlayers` holds `src/client`'s include
  direction: app -> render -> ui -> base -> core, with makers/mobs/player/platform/probes
  on top ([docs/archive/client-layers-plan.md](docs/archive/client-layers-plan.md)). Run one gate with
  `cmake --build --preset debug --target <gate>`. `python tools/check_docs.py --fix` rewrites
  the counts a file-adding change invalidates -- never hand-edit a count.
- **What stays local on every change**: the build, the test suite, and the probes (CI cannot run
  them; they need a window and a frame to hash). `cmake --workflow --preset debug` configures and builds the tests, the tools and the
  Vulkan client with its headless probes when its dependencies are found.
- **Tests** build with exceptions on (`/EHsc`; doctest auto-detects them), so `REQUIRE` and the
  `INFO`/`CAPTURE`/`*_MESSAGE` forms work — `CHECK`/`CHECK_FALSE` stay the default for ordinary
  assertions ([docs/testing.md](docs/testing.md)). A probe that
  runs for more than a few frames is a benchmark; a probe that edits the world snapshots it
  first and then verifies the write.
- Bias toward minimal, high-impact changes that reuse existing infrastructure.

### C++ rules the gates enforce
- **No `.cpp` or `.hpp` above 500 lines** in `src/`, `tests/` or `tools/` (`cmake --build --preset debug --target sizecheck`, warns
  at 480), and **no function above 350 lines** (`cmake --build --preset debug --target funcsize`, warns at 320; the few that
  predate it are grandfathered in `tools/check_function_lengths.py`). Split along
  responsibilities, not size: the original filename stays the entry point,
  pieces are `<name>_<topic>.cpp`, what two files share goes in `<name>_internal.hpp`, fixtures
  in `tests/<name>_test_support.hpp`, and a split moves text verbatim before it changes any. A
  helper that was `static` or in an anonymous namespace becomes `inline` in a named namespace once
  two files share it, and a header does not inherit the includer's `using namespace`. A new `.cpp`
  in the core must be added to `FARLANDS_CORE_SOURCES` in `CMakeLists.txt`; client and test
  sources are globbed, unless they belong to a fuzz source list or a specific tool target. The recipe and the traps: [docs/archive/file_size_plan.md](docs/archive/file_size_plan.md).
- **Fuzz source lists are engine-free by construction.** The harnesses link a pure core under
  `FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION`, so a source in one may not reach a registry or loader
  behind that define: it links on no machine but the CI runner. A file is in a list because a
  harness needs it, not because it is nearby.
- **Engine-free directories** -- `src/ui`, `src/fluids`, `src/pathfinding`, `src/schematic`,
  `src/worldgen`, `src/lighting`, `src/engine`, `src/world`, `src/mesh` -- build into the test
  binary and the fuzz harnesses with no engine in the link (`cmake --build --preset debug --target enginefree`).
- **`_WIN32` is the only gate for Windows-only code, and standard attributes come first**
  (`[[nodiscard]] inline bool f()`). MSVC accepts the other order and finds `dbghelp.h`; GCC and
  clang reject both, and the Linux jobs run only in CI. `cmake --build --preset debug --target portability` catches these. A strict
  second opinion is `clang-cl -fsyntax-only` with the flags from `compile_commands.json`. A helper
  local to one `.cpp` goes in an anonymous namespace (or `static`), or its external linkage can
  collide with a sibling's name at link time.
- **clang-tidy** (`bugprone-*`, `concurrency-*`, `performance-*` over `find src -name '*.cpp'`):
  any finding in project sources fails the job. Bind a reference rather than copy-initialising
  from a function that returns `const std::string&`, and never return a `const&` parameter -- that
  is a use-after-free when a caller passes a temporary, so return by value. A Windows-only region
  carries a scoped `// NOLINTNEXTLINE(check) - reason`. Reproducing the job locally:
  [the record](docs/engineering-record.md#constraints-and-preferences-in-full).

### Data and formats
- Chunk size is 32 by default but a build knob (`cmake --preset debug -DFARLANDS_CHUNK_SIZE=...`,
  see `src/core/chunk_coords.hpp`): never hard-code 32. World height is 1024 blocks (`WORLD_HEIGHT_Y`).
- `data/block_definitions.json` is the single source of truth for block properties. **IDs are
  positional (entry order is the save-format ID): always append a block, never insert** -- an insert
  shifts every later ID and corrupts existing worlds.
- Other data: `data/recipes.json` (shaped `pattern` + `key`, and shapeless; a `key` entry may list
  several ingredients), `data/block_shapes.json` (the shared shape registry for non-full blocks),
  and the worldgen tuning in `data/terrain_config.json`, `data/biomes.json` and
  `data/vegetation.json`; every field is in [docs/data-schemas.md](docs/data-schemas.md).
- **Save format v3**: header `[width][height][depth][version=3][crc32]` as u32, RLE body, CRC32
  verified on load, atomic write `.tmp` -> `.bak` -> target. v1 and v2 load transparently, and a CRC
  mismatch falls back to the `.bak`.
- glTF has no pivot metadata: a node's origin is a part's rotation anchor. `player.glb` is re-baked
  by `tools/rebake_player_pivots.py` (idempotent), because Blockbench's exporter anchors nodes at
  bottom corners.

### Gameplay invariants
- Block targeting casts from the player's **eye along the look direction**: the third-person
  camera sits off the eye, so camera rays diverge at close range. The third-person camera
  belongs on the look ray, and the head tracks the aim, not the camera.

## Locking
- 64 shards (`key % 64`), each a `shared_mutex` and an `unordered_map`; `ShardLock` is shared,
  `ExclusiveShardLock` exclusive. A batch takes its shards in ascending order.
- **`_locked` methods**: the caller already holds the exclusive lock; use `_fast` accessors only.
  **Auto-locking methods** (no suffix) take their own shared lock and must not be called under an
  exclusive one: that deadlocks with no stack, no report and no log line. A debug build's
  lock-order checker names the accessor and the shard instead of hanging.
- **Never re-acquire a shard you already hold shared** (no `queue_dirty_chunk` inside a `lock_keys`
  scope, no second `lock_all()` while one is alive). Use `queue_dirty_chunk_fast()`,
  `get_chunk_render_data_fast()` and `ShardLock::reset()`. Windows SRW locks block new shared
  acquisitions once a writer queues, so the recursion becomes a hard deadlock. A neighbour read
  under a caller-held 3x3x3 band uses the `_fast` accessor: its shard is one you already own.
- **`lock_keys` has two forms.** `lock_keys(uint64_t[N])` locks the whole array;
  `lock_keys(keys, count)` locks only what was filled. Pass the count whenever the array is only
  partly filled, or it reads untouched slots and takes shards nothing asked for.
- Fluid simulation is single-threaded: a wake that comes from a worker is posted
  (`FluidSim::post_block_changed`) and drained on the main thread, never applied where it was
  raised.
- Who locks what, per operation, and the deadlock history: the record's
  [Locking and concurrency](docs/engineering-record.md#locking--concurrency-fixes) and
  [Locking hierarchy](docs/engineering-record.md#locking-hierarchy) sections.
