# AGENTS.md

The rules for anyone -- person or agent -- changing this tree. Every subagent loads this file, so
it holds only what must be obeyed or remembered on every change: how to run agents in parallel,
the constraints, and the locking rules. History, measurements and the per-subsystem write-ups live
in [docs/engineering-record.md](docs/engineering-record.md) and the per-system notes under `docs/`.

## Goal
A Minecraft-style voxel engine (Godot 4 + C++ GDExtension): chunked streaming, greedy meshing,
colored lighting, biome-based terrain, frustum/LOD-prioritized rendering. The direction of travel is
a core that builds and tests without Godot, and `scons enginefree` holds the directories that are
already clean. Use the seams that exist rather than adding another:
- Types: `src/core/base_types.hpp`; converted only at the boundary, `src/godot_bindings/convert.hpp`.
- Files, directories, clock, env, argv: `src/core/platform.hpp`.
- JSON: `src/core/json_file.hpp`.
- Chunk rendering: `src/render/render_device.hpp`.

## Where to look
- How it works now: [ARCHITECTURE.md](ARCHITECTURE.md). Build and run: [README.md](README.md).
  Conventions: [CONTRIBUTING.md](CONTRIBUTING.md). Plan: [roadmap.md](roadmap.md).
- The Godot-type conversion is done; its package-by-package record is [docs/archive/work-packages.md](docs/archive/work-packages.md).
- Per system, in [docs/](docs/README.md): shapes ([shapes](docs/shapes.md),
  [notes](docs/shapes-notes.md)), [streaming](docs/streaming.md),
  [rendering](docs/rendering-notes.md), inventory and GUI ([gui-notes](docs/gui-notes.md),
  [ui](docs/ui.md)), build files ([schematic](docs/schematic-notes.md)),
  [terrain](docs/terrain-notes.md), [pathfinding](docs/pathfinding.md), [light](docs/light.md),
  [fluids](docs/fluids.md), [tests and CI](docs/testing.md).
- What was built and what it measured, subsystem by subsystem, plus the long form of every
  constraint below: [docs/engineering-record.md](docs/engineering-record.md).

**Contents** -- [Goal](#goal) · [Working with subagents](#working-with-subagents) ·
[Constraints](#constraints) · [Locking](#locking)

## Working with subagents
- **Parallel edits, one build.** Subagents go in parallel across **disjoint files**; the *build*
is the only thing that has to be serial, so it happens **once, after every agent has finished**.
Do not shrink a batch or serialise the agents because "they would fight over the build" — forbid
mid-way builds instead. Instruction to give every agent, verbatim: **no `scons`, no
`bin/run_tests`, no Godot run, no git command**; write the edits for a single build that the
parent runs afterwards. The one exception is a probe that needs no build (a `.gd` under
`probes/`): one agent may run the engine, and only while no `scons` is running, because a
running Godot holds the extension DLL.
- **Give each agent its files and its exclusions by name.** A disjoint set plus "do not touch
X, Y, Z, `SConstruct`, `base_types.hpp`, `assets/`, `prototypes/`, `.freebuff/`". If the work
needs a file outside its set, it **reports that** rather than editing it — a signature change
that ripples into a sibling's file is how a green tree becomes a broken one at merge time.
- **Verify the footprint before believing the report.** A batch of four reported two agents
with no edits; one had added 140 lines (over the 500 cap, and the file had to be reverted) and
its test did not compile at all. `git status --short`, `git diff --stat` and the build are the
record; the summary is a claim.
- **Hand them the recipe that is already proven, not the problem.** Strings cross into a
converted file as `std::string_view` and are materialised **once** as the engine's own
`godot::String` at the top of the function (`const godot::String name_gd(std::string(name).c_str());`
— there is no `(pointer, length)` constructor), leaving every diagnostic as it was: that fixed
eleven messages at once, while rewriting them one at a time was six failed builds. Types come
from `core/base_types.hpp`, whose field names match the engine's so the swap is mechanical.
- **What a build-less agent can still deliver:** the analysis that changes the plan. That is
worth the run — the last batch established that `data/block_definitions.json` has an **array**
root so `read_json_dictionary` is not its reader, and that `read_json_dictionary`'s real callers
are the strings batch, before any of it was converted blind.

## Constraints

### Gates and builds
- **Seven gates run in CI on every push**: `scons sizecheck`, `funcsize`, `portability`,
  `enginefree`, `rescheck` and `docscheck` (`scons gates` runs these six together -- do it
  before a batch's commit), and
  clang-tidy, which only CI runs: a finding it reports there is the one to fix. They are text
  checks; none of them compiles anything. `python tools/check_docs.py --fix` rewrites the counts a
  file-adding change invalidates -- never hand-edit a count.
- **What stays local on every change**: the build, the test suite, and the probes (CI cannot run
  them; they need a window and a frame to hash). Plain `scons` is the only build that compiles the
  extension-only files (`src/godot_bindings/` and the engine-coupled parts of `mesh`,
  `world` and `engine`); `scons test` builds a subset and passes over a broken one. A running
  Godot holds the extension DLL, so a build can report success and leave `~` and `.locked` files
  behind: close the game first, and a build that left those has not built.
- **Tests** use `CHECK` / `CHECK_FALSE` only: exceptions are off, so `REQUIRE` is a compile error
  and the `*_MESSAGE` forms are silent no-ops ([docs/testing.md](docs/testing.md)). A probe that
  runs for more than a few frames is a benchmark; a probe that edits the world snapshots it
  first and then verifies the write.
- Bias toward minimal, high-impact changes that reuse existing infrastructure.

### C++ rules the gates enforce
- **No `.cpp` or `.hpp` above 500 lines** in `src/`, `tests/` or `tools/` (`scons sizecheck`, warns
  at 480), and **no function above 350 lines** (`scons funcsize`, warns at 320; the few that
  predate it are grandfathered in `tools/check_function_lengths.py`). Split along
  responsibilities, not size: the original filename stays the entry point,
  pieces are `<name>_<topic>.cpp`, what two files share goes in `<name>_internal.hpp`, fixtures
  in `tests/<name>_test_support.hpp`, and a split moves text verbatim before it changes any. A
  helper that was `static` or in an anonymous namespace becomes `inline` in a named namespace once
  two files share it, and a header does not inherit the includer's `using namespace`. A new `.cpp`
  is globbed by `SConstruct` unless it is named in `shared_sources`, a fuzz source list or a
  tool's `Program()`. The recipe and the traps: [docs/file_size_plan.md](docs/file_size_plan.md).
- **Fuzz source lists are Godot-free by construction.** The harnesses link a pure core under
  `FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION`, so a source in one may not reach a registry or loader
  behind that define: it links on no machine but the CI runner. A file is in a list because a
  harness needs it, not because it is nearby.
- **Engine-free directories** -- `src/ui`, `src/fluids`, `src/pathfinding`, `src/schematic`,
  `src/worldgen`, `src/lighting` -- build into the test binary and the fuzz harnesses
  with no Godot in the link: no `godot::` name, no `godot_cpp` include, no `using namespace godot`
  (`scons enginefree`). A leak compiles on this machine and breaks the Linux fuzz and coverage legs.
- **`_WIN32` is the only gate for Windows-only code, and standard attributes come first**
  (`[[nodiscard]] inline bool f()`). MSVC accepts the other order and finds `dbghelp.h`; GCC and
  clang reject both, and the Linux jobs run only in CI. `scons portability` catches these. A strict
  second opinion is `clang-cl -fsyntax-only` with the flags from `compile_commands.json`. A helper
  local to one `.cpp` goes in an anonymous namespace (or `static`), or its external linkage can
  collide with a sibling's name at link time.
- **clang-tidy** (`bugprone-*`, `concurrency-*`, `performance-*` over `find src -name '*.cpp'`):
  any finding in project sources fails the job. Bind a reference rather than copy-initialising
  from a function that returns `const std::string&`, and never return a `const&` parameter -- that
  is a use-after-free when a caller passes a temporary, so return by value. A Windows-only region
  carries a scoped `// NOLINTNEXTLINE(check) - reason`. Reproducing the job locally:
  [the record](docs/engineering-record.md#constraints-and-preferences-in-full).

### Godot extension rules
- **New logic goes in an engine-free directory; the bindings stay thin.** The Godot layer is the part
  being replaced, so a feature starts in one of the directories `scons enginefree` already holds and
  crosses into the engine only as a thin `src/godot_bindings/` adapter -- a new file there is fine when
  the 500-line cap forces a split (a split moves text verbatim before it changes any).
- **Never declare `static` (including `static inline` members) variables of godot-cpp types**
  (`String`, `Array`, `Dictionary`, `Packed*Array`, `Image`, ...) at namespace or class scope. Their
  constructors call the gdextension interface table, a null pointer until `gdextension_init`, so
  the DLL crashes at load ("Can't open dynamic library ... Error 5", WinError 1114). Use std types
  or function-local statics; `Ref<T>`, `std::unordered_map` and `bool` statics are safe.
- **Put a node into a `Variant` with `as_variant()`** (`src/godot_bindings/variant_util.hpp`). A
  pointer converts to `bool`, so when the pointee type is incomplete in that translation unit the
  node silently becomes `true` -- in a Dictionary, an Array, `set_meta`, `Callable::bind` or a
  `.call` -- with no error. `as_variant()` fails to compile where the class is not included.
- **Size a godot-cpp `Array` before indexing it** (`arrays.resize(n)`). `Array::operator[]` on an
  out-of-range index returns null, and the write faults at address 0 (it did, in
  `GodotRenderDevice::add_surface`).

### Data and formats
- Chunk size is 32 by default but a build knob (`scons CHUNK=...`, `FARLANDS_CHUNK_SIZE`, see
  `src/core/chunk_coords.hpp`): never hard-code 32. World height is 1024 blocks (`WORLD_HEIGHT_Y`).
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
  bottom corners; afterwards delete `.godot/imported/player.glb-*` so Godot reimports.

### Gameplay invariants
- The frustum source is a `Camera3D` child named "Camera3D" on the player node.
- Block targeting casts from the player's **eye along the look direction**
  (`PlayerController::get_aim_origin` / `get_aim_direction`), never from the `Camera3D`: the
  third-person camera sits off the eye, so camera rays diverge at close range. The third-person
  camera belongs on the look ray, and the head tracks the aim, not the camera.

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
