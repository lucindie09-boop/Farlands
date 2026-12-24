#!/usr/bin/env python
import os, sys
from SCons.Script import AddPostAction, Copy

# A plain `git clone` leaves godot-cpp/ an empty directory, because it is a
# submodule: the tree is a gitlink, not its contents. `SConscript` then reports
# `missing SConscript file 'godot-cpp/SConstruct'`, which reads like a broken
# checkout rather than the one command that fixes it. Say so here instead.
if not os.path.exists(os.path.join("godot-cpp", "SConstruct")):
    print("godot-cpp/ is not populated — it is a git submodule, so a clone gets")
    print("an empty directory until it is initialised. Run:\n")
    print("    git submodule update --init --recursive\n")
    print("and build again.", file=sys.stderr)
    Exit(1)

env = SConscript("godot-cpp/SConstruct")
env.Append(CPPPATH=["src/"])

# Chunk dimensions are a build, not a setting (src/core/chunk_coords.hpp): the chunk's
# storage, its palette sections and every mesh loop are sized from that constant, so another
# size is another build. `scons CHUNK=16` makes one for a test run (docs/debugging.md §2c);
# 32 is the default every world, save and test in the tree is written at.
chunk = ARGUMENTS.get("CHUNK", "")
if chunk:
    env.Append(CPPDEFINES=[("FARLANDS_CHUNK_SIZE", chunk)])

# Generate compile_commands.json for clang-tidy static analysis
env.Tool('compilation_db')
cdb = env.CompilationDatabase('compile_commands.json')

# Optional TSan support (Linux/GCC/Clang only)
tsan = ARGUMENTS.get("TSAN", "0")
if tsan == "1" and sys.platform != "win32":
    env.Append(CCFLAGS=["-fsanitize=thread", "-g", "-O1"])
    env.Append(LINKFLAGS=["-fsanitize=thread"])

# Optional ASan+UBSan support (Linux/GCC/Clang only)
asan = ARGUMENTS.get("ASAN", "0")
if asan == "1" and sys.platform != "win32":
    env.Append(CCFLAGS=["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g", "-O1"])
    env.Append(LINKFLAGS=["-fsanitize=address,undefined"])

# Optional coverage support (Linux/GCC/Clang only)
coverage = ARGUMENTS.get("COVERAGE", "0")
if coverage == "1" and sys.platform != "win32":
    # Atomic profile counters: meshing and chunk work run on worker threads, and
    # the default single-word counter updates race there. gcov then reads torn
    # counts and reports them as negative hit counts (gcc bug 68080), which lcov
    # 2.x refuses. Only the counters are atomic; nothing else about the build
    # changes, and coverage runs are not performance runs.
    env.Append(CCFLAGS=["--coverage", "-fprofile-update=atomic"])
    env.Append(LINKFLAGS=["--coverage"])

# Collect all .cpp files in src/ and subdirectories
sources = Glob("src/*.cpp") + Glob("src/*/*.cpp")

# Exclude standalone tools from the main library
lib_sources = [s for s in sources if os.path.basename(str(s)) not in ("terrain_debug.cpp", "benchmark.cpp")]

# Remove any non-existent .cpp files (like crc32.cpp which is header-only)
lib_sources = [s for s in lib_sources if os.path.exists(str(s))]

# Windows crash reports: dbghelp is what writes the minidump and turns a stack of
# addresses into function names, and /DEBUG is what produces the .pdb beside the
# DLL that makes our own frames readable — a minidump of an optimized DLL with no
# symbols is just a column of numbers.
if sys.platform == "win32":
    # dbghelp: crash reports (see debug/crash_dump.hpp). pdh: the GPU Engine
    # performance counters the F3 screen's GPU row reads (debug/system_stats_*).
    # dbghelp: minidump symbolisation (debug/crash_dump*); pdh: the GPU Engine
    # counters (debug/system_stats_windows.cpp); dxgi: the adapter's VRAM total.
    # psapi: this process's working set, the P page's `Mem` row (debug/system_stats_windows.cpp).
    # advapi32: the CPU's registry name for the F3 SPECS row (debug/system_stats_windows.cpp).
    env.Append(LIBS=["dbghelp", "pdh", "dxgi", "psapi", "advapi32"])
    env.Append(LINKFLAGS=["/DEBUG:FULL"])

library = env.SharedLibrary("bin/libgdextension{}{}".format(env["suffix"], env["SHLIBSUFFIX"]), source=lib_sources)
# V1 is the default build (brief 45): the extension is built by its own alias, not by a bare
# `scons`, so a machine that runs `scons` gets the client the migration is for.
Alias("extension", library)
Default(cdb)

# Pre-compile sources shared between the library and standalone targets once
# with env, so cloned envs (debug_env, bench_env, test_env) don't recompile
# them with potentially different flags (e.g. --coverage).
# Note: chunk_data.cpp is NOT in shared_sources because the library uses
# PaletteStorage while tests use the simpler ChunkData implementation.
# Note: light_propagator.cpp is NOT in shared_sources because it requires
# MeshManager which standalone tools don't have.
shared_sources = [
    "src/core/terrain_params.cpp",
    "src/worldgen/chunk_generator.cpp",
    "src/worldgen/chunk_generator_columns.cpp",
    "src/worldgen/chunk_generator_terrain.cpp",
    "src/worldgen/chunk_generator_lattice.cpp",
    "src/worldgen/chunk_generator_sampling.cpp",
    "src/worldgen/chunk_generator_cleanup.cpp",
    "src/worldgen/biome_config.cpp",
    "src/worldgen/vegetation_config.cpp",
    "src/worldgen/vegetation_generator.cpp",
    "src/core/block_types.cpp",
    # The dropped item's body rule: the game's drop node and V1 both solve against it,
    # so it is in the shared list and covered by tests/test_item_body_shape.cpp.
    "src/core/item_body_shape.cpp",
    # And what happens to a pile after it lands -- merge, collect flight, fade -- for the
    # same reason: both renderers ask it.
    "src/core/item_drop_life.cpp",
    # One placement rule for the game's node and V1's editor: which id lands in which
    # cell (slab merge, stair rotation, wall merge), covered by test_block_placement.
    "src/world/block_placement.cpp",
    # The texture pack's files, read without the engine, so V1 resolves a face name the
    # same way the game's manager does (test_texture_pack_files).
    "src/render/texture_pack_files.cpp",
    # The title's update-log card reads the game's changelog, so the test binary needs it.
    "src/ui/changelog.cpp",
    # The chat's command parse, shared by V1's box and its test (test_chat_command).
    "src/ui/chat_command.cpp",
    # The throw a dropped stack leaves behind, shared by V1's HUD and its test (test_icon_throw).
    "src/ui/icon_throw.cpp",
    # The cloud mask's geometry, the game's greedy cover and walls, for V1's one draw.
    "src/render/cloud_mesh.cpp",
    # The screen-effect stack's registry, which the test binary pins (test_screen_effects).
    "src/render/screen_effects.cpp",
    # And how fast a body walks, which a mob needs in either renderer.
    "src/core/mob_pace.cpp",
    # And the OBJ reader: a mob's parts, for the renderer that has no importer.
    "src/core/obj_model.cpp",
    # And the walk cycle: how far a limb turns, which that renderer has no AnimationTree for.
    "src/core/mob_rig.cpp",
    "src/core/block_types_shapes.cpp",
    "src/core/block_types_load.cpp",
    "src/core/block_types_families.cpp",
    "src/core/block_types_defaults.cpp",
    "src/core/shape_resolver.cpp",
    "src/core/shape_resolver_rules.cpp",
    "src/core/inventory.cpp",
    "src/core/crafting.cpp",
    "src/core/item_registry.cpp",
    "src/core/item_use.cpp",
    "src/core/item_pose_table.cpp",
    "src/core/loot_table.cpp",
    "src/core/mob_attributes.cpp",
    "src/core/mob_behavior_parse.cpp",
    "src/core/mob_behavior_fields.cpp",
    "src/core/mob_behavior_bindings.cpp",
    "src/core/mob_behavior_validate.cpp",
    "src/core/mob_behavior_load.cpp",
    "src/core/mob_behavior_policy.cpp",
    # The loop around that policy -- the blow's clock, the death, the loot's table -- for the
    # same reason: one mob loop, driven by the game and by V1.
    "src/core/mob_loop.cpp",
    "src/core/skin_pixel_math.cpp",
    "src/core/viewmodel_meshes.cpp",
    "src/core/viewmodel_math.cpp",
    "src/core/edit_map.cpp",
    "src/mesh/mesh_builder.cpp",
    "src/mesh/mesh_builder_faces.cpp",
    "src/mesh/mesh_builder_faces_aabb.cpp",
    "src/mesh/mesh_builder_greedy.cpp",
    "src/mesh/mesh_builder_solid.cpp",
    "src/mesh/mesh_builder_solid_faces.cpp",
    "src/mesh/mesh_builder_solid_emit.cpp",
    "src/mesh/mesh_builder_cross.cpp",
    "src/mesh/mesh_builder_fluid.cpp",
    "src/mesh/chunk_neighbor_accessor.cpp",
    "src/mesh/ambient_occlusion.cpp",
    "src/mesh/smooth_lighting.cpp",
    "src/lighting/block_light_region.cpp",
    "src/engine/collision_resolver.cpp",
    "src/engine/collision_resolver_turned.cpp",
    "src/engine/item_body_solver.cpp",
    "src/engine/item_pair_solver.cpp",
    "src/engine/player_damage.cpp",
    "src/engine/entity_push.cpp",
    "src/engine/sleep_policy.cpp",
    "src/engine/player_controller.cpp",
    "src/engine/player_controller_box.cpp",
    "src/render/texture_pack_manager.cpp",
    "src/render/minecraft_pack_converter.cpp",
    "src/render/block_outline_mesh.cpp",
    "src/fluids/fluid_rules.cpp",
    "src/fluids/fluid_state_table.cpp",
    "src/fluids/chunk_fluid.cpp",
    "src/fluids/fluid_sim.cpp",
    "src/pathfinding/nav_view.cpp",
    "src/pathfinding/pathfinder.cpp",
    "src/pathfinding/nav_field.cpp",
    "src/pathfinding/nav_field_service.cpp",
    "src/pathfinding/path_smoother.cpp",
    "src/pathfinding/path_service.cpp",
    "src/schematic/gzip_inflate.cpp",
    "src/schematic/nbt_reader.cpp",
    "src/schematic/schematic_reader.cpp",
    "src/schematic/schematic_reader_classic.cpp",
    "src/schematic/schematic_reader_palette.cpp",
    "src/schematic/minimal_json.cpp",
    "src/schematic/mc_palette.cpp",
    "src/schematic/mc_palette_classic_rows.cpp",
    "src/schematic/mc_palette_resolve.cpp",
    "src/schematic/paste_plan.cpp",
    # The process's own CPU share and working set, which the P page's `Proc` and `Mem` rows
    # read: the same readers the game's F3 screen uses, now in V1's link as well.
    "src/debug/system_stats_windows.cpp",
    "src/debug/system_stats_posix.cpp",
]
# Remove any non-existent .cpp files (like crc32.cpp which is header-only)
shared_sources = [s for s in shared_sources if os.path.exists(str(s))]
shared_objects = env.Object(shared_sources)

# Object lookup for standalone tools that link only a subset of shared_sources.
# Keyed by source basename (extension-agnostic: .o on GCC/Clang, .obj on MSVC).
shared_obj_by_src = {os.path.splitext(os.path.basename(str(s)))[0]: o for s, o in zip(shared_sources, shared_objects)}

# The lookup above is keyed by basename, so two entries with the same basename
# would silently collapse onto one object and the tool that asked for the other
# would link the wrong one. Catch that here instead of at link time.
if len(shared_obj_by_src) != len(shared_sources):
    _seen = {}
    _dupes = []
    for _s in shared_sources:
        _key = os.path.splitext(os.path.basename(str(_s)))[0]
        if _key in _seen:
            _dupes.append('{} vs {}'.format(_seen[_key], _s))
        _seen[_key] = _s
    raise Exception('shared_sources has duplicate basenames: ' + '; '.join(_dupes))

# Terrain-generation objects needed by standalone terrain tools (no mesh/lighting).
terrain_tool_objects = [shared_obj_by_src[n] for n in [
    "terrain_params", "chunk_generator", "chunk_generator_columns", "chunk_generator_terrain",
    "chunk_generator_lattice", "chunk_generator_sampling", "chunk_generator_cleanup",
    "biome_config", "vegetation_config",
    "vegetation_generator", "block_types", "block_types_defaults", "inventory", "item_registry",
    "edit_map", "minimal_json",
]]

# Pre-compile chunk_data.cpp once for non-test standalone tools (debug, bench, greedy, memory, repro)
# Give it a unique target name to avoid conflicts with test environment
chunk_data_object = env.Object("src/core/chunk_data_standalone", source="src/core/chunk_data.cpp")

# Debug terrain renderer (standalone executable).
# chunk_data.cpp is not in shared_sources (the library compiles its own copy),
# so standalone programs that link chunk_generator.o must add it explicitly.
debug_env = env.Clone()
debug_env.Append(LIBS=[])
debug_prog = debug_env.Program("bin/terrain_debug", ["tools/terrain_debug.cpp"] + terrain_tool_objects + [chunk_data_object])
Alias("debug", debug_prog)

# Voxelized heightmap renderer (standalone executable).
hmap_env = env.Clone()
hmap_env.Append(LIBS=[])
hmap_prog = hmap_env.Program("bin/heightmap_voxel", ["tools/heightmap_voxel.cpp"] + terrain_tool_objects + [chunk_data_object])
Alias("heightmap_voxel", hmap_prog)

# Biome-border blend profile (standalone executable).
blend_env = env.Clone()
blend_env.Append(LIBS=[])
blend_prog = blend_env.Program("bin/blend_measure", ["tools/blend_measure.cpp"] + terrain_tool_objects + [chunk_data_object])
Alias("blend_measure", blend_prog)

# Generation-scheduler window check (standalone executable).
sched_env = env.Clone()
sched_env.Append(LIBS=[])
sched_prog = sched_env.Program("bin/sched_window_check", ["tools/sched_window_check.cpp"] + terrain_tool_objects + [chunk_data_object])
Alias("sched_window_check", sched_prog)

# Per-column scheduler-bounds cost probe (standalone executable).
tcost_env = env.Clone()
tcost_env.Append(LIBS=[])
tcost_prog = tcost_env.Program("bin/time_column_cost", ["tools/time_column_cost.cpp"] + terrain_tool_objects + [chunk_data_object])
Alias("time_column_cost", tcost_prog)

# Planner cost on real generated terrain (standalone executable).
path_env = env.Clone()
path_env.Append(CPPPATH=["src/"])
path_env.Append(LIBS=[])
nav_tool_objects = [shared_obj_by_src[n] for n in [
    "nav_view", "pathfinder", "path_smoother",
]]
path_prog = path_env.Program("bin/path_cost",
                             ["tools/path_cost.cpp"] + terrain_tool_objects +
                             [chunk_data_object] + nav_tool_objects)
Alias("path_cost", path_prog)

# Block-file report (standalone executable). Reads a .schematic straight off
# disk: the inflater and the NBT reader are self-contained, so this needs no
# Godot runtime and no compression library.
schem_env = env.Clone()
schem_env.Append(CPPPATH=["src/"])
schem_env.Append(LIBS=[])
schem_tool_objects = [shared_obj_by_src[n] for n in [
    "gzip_inflate", "nbt_reader", "schematic_reader", "schematic_reader_classic",
    "schematic_reader_palette", "minimal_json", "mc_palette", "mc_palette_classic_rows",
    "mc_palette_resolve",
    "paste_plan",
]]
schem_prog = schem_env.Program("bin/schematic_report",
                               ["tools/schematic_report.cpp",
                                "tools/schematic_report_format.cpp"] + schem_tool_objects)
Alias("schematic_report", schem_prog)

# Elevation domain-warp sweep (standalone, renders BMPs for visual comparison).
warp_env = env.Clone()
warp_env.Append(CPPPATH=["src/"])
warp_env.Append(LIBS=[])
warp_prog = warp_env.Program("bin/elevation_warp_sweep", ["tools/elevation_warp_sweep.cpp"])
Alias("warp_sweep", warp_prog)

# Coarse-lattice elevation sweep (standalone, renders BMPs for visual comparison).
cl_env = env.Clone()
cl_env.Append(CPPPATH=["src/"])
cl_env.Append(LIBS=[])
cl_prog = cl_env.Program("bin/coarse_lattice_sweep", ["tools/coarse_lattice_sweep.cpp"])
Alias("coarse_sweep", cl_prog)

# Performance benchmark (standalone executable)
bench_env = env.Clone()
bench_env.Append(CPPPATH=["src/"])
bench_env.Append(LIBS=[])
bench_prog = bench_env.Program("bin/benchmark", ["tools/benchmark.cpp"] + shared_objects + [chunk_data_object])
Alias("bench", bench_prog)

# Greedy meshing measurement on real generated terrain (standalone executable)
greedy_env = env.Clone()
greedy_env.Append(CPPPATH=["src/"])
greedy_env.Append(LIBS=[])
greedy_prog = greedy_env.Program("bin/greedy_measure", ["tools/greedy_measure.cpp"] + shared_objects + [chunk_data_object])
Alias("greedy_measure", greedy_prog)

# RAM/VRAM estimate at a given render distance (standalone executable)
mem_env = env.Clone()
mem_env.Append(CPPPATH=["src/"])
mem_env.Append(LIBS=[])
mem_prog = mem_env.Program("bin/memory_estimate", ["tools/memory_estimate.cpp"] + shared_objects + [chunk_data_object])
Alias("memory_estimate", mem_prog)

# Headless simulation parity (generate, fluid ticks, block hashes) and the phases beyond
# it (the streaming ring, the player, the item drops). Its twin inside the extension is
# `ChunkManager::sim_parity`; the two print the same lines.
parity_env = env.Clone()
parity_env.Append(CPPPATH=["src/"])
parity_env.Append(LIBS=[])
parity_prog = parity_env.Program("bin/parity_sim",
                                 ["tools/parity_sim.cpp", "src/world/sim_parity.cpp",
                                  "src/world/parity_beyond.cpp",
                                  "src/world/parity_beyond_items.cpp",
                                  "src/world/parity_beyond_mobs.cpp",
                                  "src/world/parity_beyond_anim.cpp"] +
                                 shared_objects + [chunk_data_object])
Alias("parity", parity_prog)

# Stride-2 greedy repro (null vs real neighbors)
repro_env = env.Clone()
repro_env.Append(CPPPATH=["src/"])
repro_env.Append(LIBS=[])
repro_prog = repro_env.Program("bin/repro_stride2", ["tools/repro_stride2.cpp"] + shared_objects + [chunk_data_object])
Alias("repro_stride2", repro_prog)

# Unit tests (standalone executable, no Godot runtime needed)
test_env = env.Clone()
test_env.Append(CPPPATH=["src/", "tests/", Dir(".").abspath])
test_env.Append(LIBS=[])
# Disable doctest's internal threading to avoid ThreadSanitizer false positives
# in doctest's thread pool when built with TSan (Linux CI)
test_env.Append(CPPDEFINES=["DOCTEST_NO_MULTITHREADED", "DEBUG_ENABLED"])
# Add chunk_data for integration test (not in shared_sources because library uses PaletteStorage)
# Compile separately with the DOCTEST_NO_MULTITHREADED flag
test_chunk_data_object = test_env.Object("src/core/chunk_data_test", source="src/core/chunk_data.cpp")
# The terrain-cache codec is part of the library, but the test executable does
# not link the library; compile it once with the test environment as well.
test_terrain_cache_object = test_env.Object(
    "src/core/terrain_cache_format_test", source="src/core/terrain_cache_format.cpp")
test_terrain_cache_key_object = test_env.Object(
    "src/core/terrain_cache_key_test", source="src/core/terrain_cache_key.cpp")
test_terrain_cache_manifest_object = test_env.Object(
    "src/core/terrain_cache_manifest_test", source="src/core/terrain_cache_manifest.cpp")
test_terrain_cache_reader_object = test_env.Object(
    "src/core/terrain_cache_reader_test", source="src/core/terrain_cache_reader.cpp")
test_terrain_cache_writer_object = test_env.Object(
    "src/core/terrain_cache_writer_test", source="src/core/terrain_cache_writer.cpp")
# Add light_propagator for light removal tests (not in shared_sources because it requires MeshManager)
# Compile separately with the DOCTEST_NO_MULTITHREADED flag
test_light_propagator_object = test_env.Object("src/lighting/light_propagator_test", source="src/lighting/light_propagator.cpp")
# The sky walk is a second TU of the same class and carries the same MeshManager
# reference, so it is compiled the same way.
test_light_propagator_sky_object = test_env.Object("src/lighting/light_propagator_sky_test", source="src/lighting/light_propagator_sky.cpp")
# Note: edit_map.cpp and block_light_region.cpp are already in shared_sources via library build
# The crosshair's geometry is pure (no godot types), so it is compiled into the
# test executable like the codecs above.
test_crosshair_shape_object = test_env.Object(
    "src/render/crosshair_shape_test", source="src/render/crosshair_shape.cpp")
# The parity phases, so the beyond-simulation run is pinned in CI: the same sources
# `bin/parity_sim` links, minus its `main`.
test_parity_objects = [
    test_env.Object("src/world/" + os.path.splitext(os.path.basename(s))[0] + "_test", s)
    for s in ["src/world/sim_parity.cpp", "src/world/parity_beyond.cpp",
              "src/world/parity_beyond_items.cpp", "src/world/parity_beyond_mobs.cpp",
              "src/world/parity_beyond_anim.cpp"]]
# The item-name rules are pure as well; they read items.json through the schematic
# JSON reader, which this executable already links.
test_item_names_object = test_env.Object(
    "src/ui/item_names_test", source="src/ui/item_names.cpp")
test_prog = test_env.Program("bin/run_tests", Glob("tests/*.cpp") + shared_objects +
                             [test_chunk_data_object, test_terrain_cache_object,
                              test_terrain_cache_key_object, test_terrain_cache_manifest_object,
                              test_terrain_cache_reader_object,
                              test_terrain_cache_writer_object,
                              test_light_propagator_object, test_light_propagator_sky_object,
                              test_crosshair_shape_object, test_item_names_object] +
                             test_parity_objects)
Alias("test", test_prog)

# File-size guard: no C++ file under src/, tests/ or tools/ may exceed 500 lines.
# A mega file is what this alias exists to prevent, so it always re-runs.
sizecheck = env.Command("bin/.sizecheck_stamp", [], '"{}" tools/check_file_sizes.py'.format(sys.executable))
AlwaysBuild(sizecheck)
Alias("sizecheck", sizecheck)

# Function-length guard: no single function under src/, tests/ or tools/ may exceed
# 350 lines (a handful of pre-existing ones are grandfathered in the script). The file
# cap cannot see a 480-line file that is one function. Same always-runs treatment.
funcsize = env.Command("bin/.funcsize_stamp", [], '"{}" tools/check_function_lengths.py'.format(sys.executable))
AlwaysBuild(funcsize)
Alias("funcsize", funcsize)

# Portability guard: nothing Windows-only may sit outside an `#ifdef _WIN32`
# region, and no standard attribute may follow a decl-specifier. MSVC accepts
# both; GCC and clang do not. Same always-runs treatment as sizecheck.
portability = env.Command("bin/.portability_stamp", [], '"{}" tools/check_portability.py'.format(sys.executable))
AlwaysBuild(portability)
Alias("portability", portability)

# Documentation guard: every path the markdown cites must exist, the counts it
# states must match the tree, and no doc may become a wall nobody can diff. The
# third gate of the same family as the two above - a check that only CI would run
# otherwise. Same always-runs treatment.
docscheck = env.Command("bin/.docscheck_stamp", [], '"{}" tools/check_docs.py'.format(sys.executable))
AlwaysBuild(docscheck)
Alias("docscheck", docscheck)

# Asset-path guard: every `res://` literal must name its file with the case that
# file has on disk. Windows resolves a drifted path anyway, so the failure shows
# up only in an export or on a case-sensitive checkout. Same always-runs
# treatment as the gates above.
rescheck = env.Command("bin/.rescheck_stamp", [], '"{}" tools/check_res_paths.py'.format(sys.executable))
AlwaysBuild(rescheck)
Alias("rescheck", rescheck)

# Engine-free guard: the six directories the test binary and the fuzz harnesses
# build with no Godot in the link may not name a `godot::` type or include a
# godot_cpp header. MSVC resolves the include and the extension build has the
# engine anyway, so the break lands on the Linux fuzz legs and nowhere else.
# Same always-runs treatment as the gates above.
enginefree = env.Command("bin/.enginefree_stamp", [], '"{0}" tools/check_engine_free.py'.format(sys.executable))
AlwaysBuild(enginefree)
Alias("enginefree", enginefree)

# The six cheap structural gates in one invocation, for the end of a batch: CI runs
# these same scripts on every push, so running them once per batch rather than after
# every file is enough. clang-tidy is deliberately not here - it is minutes long and
# the static-analysis job owns it - and neither is the build or the test suite, which
# are the change's own proof and take seconds.
gates = env.Command(
    "bin/.gates_stamp",
    [],
    " && ".join('"{}" {}'.format(sys.executable, script) for script in (
        "tools/check_file_sizes.py",
        "tools/check_function_lengths.py",
        "tools/check_portability.py",
        "tools/check_engine_free.py",
        "tools/check_res_paths.py",
        "tools/check_docs.py",
    )),
)
AlwaysBuild(gates)
Alias("gates", gates)

# Wall-clock gate for the player-facing timings (boot, fill, fps settle). It is
# local-only by design: it needs a window and a GPU, which CI runners have not.
timings = env.Command("bin/.timings_stamp", [], '"{}" tools/check_timings.py'.format(sys.executable))
AlwaysBuild(timings)
Alias("timings", timings)

# Rewrap the docs to the width the guard wants (whitespace only, verified).
reflow = env.Command("bin/.reflow_stamp", [], '"{}" tools/reflow_docs.py'.format(sys.executable))
AlwaysBuild(reflow)
Alias("reflow", reflow)

# LibFuzzer harnesses (Clang-only, Linux/macOS)
# Build with: scons fuzz  (requires clang++)
if sys.platform != "win32":
    # Create fresh environment to avoid godot-cpp GCC-specific flags
    fuzz_env = Environment()
    fuzz_env["CC"] = "clang"
    fuzz_env["CXX"] = "clang++"
    fuzz_env.Append(CPPPATH=["src/"])
    fuzz_env.Append(CPPDEFINES=["FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION"])
    fuzz_env.Append(CCFLAGS=["-std=c++17", "-fsanitize=fuzzer,address,undefined", "-fno-omit-frame-pointer", "-g", "-O1"])
    fuzz_env.Append(LINKFLAGS=["-fsanitize=fuzzer,address,undefined"])
    # Pre-compile chunk_data.cpp for fuzz harnesses with unique target name
    fuzz_chunk_data_object = fuzz_env.Object("src/core/chunk_data_fuzz", source="src/core/chunk_data.cpp")
    # Reference source files directly to avoid VariantDir file locking.
    #
    # Everything here has to stay godot-free: the harnesses link a pure core, and a
    # source that reaches a registry whose loader lives behind `FUZZING_BUILD_MODE_
    # UNSAFE_FOR_PRODUCTION` is an undefined symbol at link time. `core/inventory.cpp`
    # was here and is not any more: its save decoder range-checks an id against
    # `ItemRegistry`, which the fuzz build cannot link, and no harness uses `Inventory`
    # in the first place. A harness that wants it has to bring a registry-free path.
    fuzz_sources_common = [fuzz_chunk_data_object, "src/core/block_types.cpp", "src/core/block_types_shapes.cpp", "src/core/block_types_load.cpp", "src/core/block_types_defaults.cpp", "src/core/edit_map.cpp", "src/lighting/block_light_region.cpp"]
    fuzz_palette = fuzz_env.Program("bin/fuzz_palette", ["tools/fuzz_palette.cpp"] + fuzz_sources_common)
    # edit_map.cpp's apply_edit_map_to_chunk calls ChunkData methods, so any
    # harness that links edit_map must also link the ChunkData implementation.
    fuzz_edit_map_sources = [fuzz_chunk_data_object, "src/core/edit_map.cpp", "src/core/block_types.cpp", "src/core/block_types_shapes.cpp", "src/core/block_types_load.cpp", "src/core/block_types_defaults.cpp"]
    fuzz_chunk = fuzz_env.Program("bin/fuzz_chunk_load", ["tools/fuzz_chunk_load.cpp"] + fuzz_edit_map_sources)
    fuzz_recovery = fuzz_env.Program("bin/fuzz_chunk_recovery", ["tools/fuzz_chunk_recovery.cpp"] + fuzz_edit_map_sources)
    fuzz_light = fuzz_env.Program("bin/fuzz_light_propagation", ["tools/fuzz_light_propagation.cpp"] + fuzz_sources_common)
    fuzz_mesh_sources = fuzz_sources_common + [
        # The solid pass resolves a neighbour's shape to decide a face, and that
        # resolver is its own translation units: without them here the fuzz binary
        # links with an undefined resolve_shape_boxes and the whole `fuzz` target
        # fails to build.
        "src/core/shape_resolver.cpp",
        "src/core/shape_resolver_rules.cpp",
        "src/mesh/mesh_builder.cpp",
        "src/mesh/mesh_builder_faces.cpp",
        "src/mesh/mesh_builder_faces_aabb.cpp",
        "src/mesh/mesh_builder_greedy.cpp",
        "src/mesh/mesh_builder_solid.cpp",
        "src/mesh/mesh_builder_solid_faces.cpp",
        "src/mesh/mesh_builder_solid_emit.cpp",
        "src/mesh/mesh_builder_cross.cpp",
        "src/mesh/mesh_builder_fluid.cpp",
        "src/mesh/chunk_neighbor_accessor.cpp",
        "src/mesh/ambient_occlusion.cpp",
        "src/mesh/smooth_lighting.cpp",
    ]
    fuzz_mesh = fuzz_env.Program("bin/fuzz_mesh_builder", ["tools/fuzz_mesh_builder.cpp"] + fuzz_mesh_sources)
    # The block-file decoders are where untrusted bytes enter: a pasted schematic is
    # a gzip member around an NBT tree, and both halves are pure and
    # dependency-free (the inflater borrows only the header-only CRC32), so each is
    # its own two-source program rather than another entry in a shared list.
    fuzz_inflate = fuzz_env.Program("bin/fuzz_gzip_inflate",
                                    ["tools/fuzz_gzip_inflate.cpp", "src/schematic/gzip_inflate.cpp"])
    fuzz_nbt = fuzz_env.Program("bin/fuzz_nbt_reader",
                                ["tools/fuzz_nbt_reader.cpp", "src/schematic/nbt_reader.cpp"])
    Alias("fuzz", [fuzz_palette, fuzz_chunk, fuzz_recovery, fuzz_light, fuzz_mesh,
                   fuzz_inflate, fuzz_nbt])

# ---------------------------------------------------------------------------
# V1: a standalone Vulkan window that draws the core's own chunk data with no
# Godot in the link (docs/work-packages.md, Wave 3).
#
# It lives under tools/vk/ and is named only here. `sources` above globs
# src/*/*.cpp into the extension, so a Vulkan backend under src/ would be
# compiled into the GDExtension and break it -- this Program() is the whole
# reason that directory exists.
#
# The window and the input are behind tools/vk/vk_window.hpp, and its glob below
# picks up both the seam and its one backend, so GLFW is reached from
# tools/vk/vk_window_glfw.cpp alone. A second backend is a file beside it, not a
# second link.
#
# Both dependencies are external to the tree, so the target is skipped (with a
# notice naming what is missing) when either is missing: a missing Vulkan SDK
# must not break `scons` for everyone else. VULKAN_SDK / GLSLC / GLFW_DIR
# override the discovery in `tools/vulkan_sdk.py`. GLSLC is found separately
# from the SDK root: a compiler on PATH is as good as the SDK's own.
# ---------------------------------------------------------------------------
sys.path.insert(0, "tools")
import vulkan_sdk  # noqa: E402  (tools/ beside this file; the build's one search)

vk_sdk = vulkan_sdk.find_sdk()
vk_glslc = vulkan_sdk.find_glslc()
_vk_windows = sys.platform.startswith("win")
_vk_linux = sys.platform.startswith("linux")
vk_platform = "windows" if _vk_windows else ("linux" if _vk_linux else "unsupported")
_vk_default_glfw = "C:/glfw-3.5.1" if _vk_windows else "/usr/local/glfw-3.5.1"
vk_glfw = os.environ.get("GLFW_DIR", _vk_default_glfw)
vk_glfw_include = os.path.join(vk_glfw, "include", "GLFW", "glfw3.h")
vk_glfw_src = os.path.join(vk_glfw, "src", "init.c")
# The window backend: GLFW by default, SDL3 when VK_WINDOW=sdl. The two files answer the same
# seam (`tools/vk/vk_window.hpp`) and the build compiles exactly one of them.
vk_window = os.environ.get("VK_WINDOW", "glfw").strip().lower()
vk_use_sdl = vk_window == "sdl"
_vk_default_sdl = ("C:/SDL3-devel-3.4.22-VC/SDL3-3.4.22" if _vk_windows
                   else "/usr/local")
vk_sdl = os.environ.get("SDL3_DIR", _vk_default_sdl)
vk_sdl_include = os.path.join(vk_sdl, "include", "SDL3", "SDL.h")
if _vk_windows:
    vk_sdl_lib_dir = os.path.join(vk_sdl, "lib", "x64")
    vk_sdl_lib_name = "SDL3"
    vk_sdl_lib = os.path.join(vk_sdl_lib_dir, "SDL3.lib")
else:
    _vk_sdl_dirs = [os.path.join(vk_sdl, d) for d in ("lib", "lib64")]
    vk_sdl_lib_dir = next(
        (d for d in _vk_sdl_dirs
         if any(os.path.exists(os.path.join(d, n))
                for n in ("libSDL3.so", "libSDL3.dylib"))), _vk_sdl_dirs[0])
    vk_sdl_lib_name = "SDL3"
    vk_sdl_lib = next(
        (os.path.join(d, n) for d in _vk_sdl_dirs
         for n in ("libSDL3.so", "libSDL3.dylib") if os.path.exists(os.path.join(d, n))), "")
vk_window_ok = (os.path.exists(vk_sdl_include) and os.path.exists(vk_sdl_lib)
                if vk_use_sdl else
                os.path.exists(vk_glfw_include) and os.path.exists(vk_glfw_src))

vk_missing = []
if vk_platform == "unsupported":
    vk_missing.append("a V1 platform target (Windows or Linux/X11)")
if vk_sdk is None:
    vk_missing.append("the Vulkan SDK's headers and loader library (set VULKAN_SDK)")
if vk_glslc is None:
    vk_missing.append("glslc (set GLSLC or put it on PATH)")
if not vk_window_ok:
    vk_missing.append("SDL3's include/SDL3/SDL.h and library (set SDL3_DIR)"
                      if vk_use_sdl else
                      "GLFW 3.5.1's include/GLFW/glfw3.h and src/init.c (set GLFW_DIR)")

if vk_missing:
    print("vk: skipping bin/vulkan_v1 -- missing " + "; ".join(vk_missing))
else:
    # GLFW is built from its source tree: the precompiled libraries are a separate download
    # and there is no CMake in this toolchain. The platform backend is chosen here (Win32 or
    # X11); only the files that backend needs are compiled.
    _vk_glfw_common = [
        "context.c", "egl_context.c", "osmesa_context.c", "init.c", "input.c",
        "monitor.c", "null_init.c", "null_joystick.c", "null_monitor.c",
        "null_window.c", "platform.c", "vulkan.c", "window.c",
    ]
    if vk_platform == "windows":
        _vk_glfw_platform = [
            "win32_init.c", "win32_joystick.c", "win32_module.c", "win32_monitor.c",
            "win32_thread.c", "win32_time.c", "win32_window.c", "wgl_context.c",
        ]
        vk_glfw_defines = ["_GLFW_WIN32"]
        vk_window_libs = ["vulkan-1", "user32", "gdi32", "shell32"]
    else:
        _vk_glfw_platform = [
            "glx_context.c", "linux_joystick.c", "posix_module.c", "posix_poll.c",
            "posix_thread.c", "posix_time.c", "x11_init.c", "x11_monitor.c",
            "x11_window.c", "xkb_unicode.c",
        ]
        vk_glfw_defines = ["_GLFW_X11"]
        vk_window_libs = ["vulkan", "dl", "m"]
    vk_glfw_sources = [
        os.path.join(vk_glfw, "src", name)
        for name in (_vk_glfw_common + _vk_glfw_platform)
    ]
    vk_glfw_sources = [] if vk_use_sdl else [s for s in vk_glfw_sources if os.path.exists(s)]
    # One window backend: the other file is left out of the glob below so the two never define
    # the same `vk1::Window` twice.
    vk_other_backend = "vk_window_glfw.cpp" if vk_use_sdl else "vk_window_sdl.cpp"

    def _vk_tool_sources():
        return [s for s in Glob("tools/vk/*.cpp")
                if os.path.basename(str(s)) != vk_other_backend]

    # Every shader in the directory, so a new file cannot be added without the build
    # compiling it (and `tools/check_shaders.py --compile` checks the same glob).
    vk_shader_env = env.Clone()
    vk_shaders = []
    vk_shader_sources = sorted(
        str(s) for s in Glob("tools/vk/shaders/*.vert") + Glob("tools/vk/shaders/*.frag")
        + Glob("tools/vk/shaders/*.comp"))
    for shader in vk_shader_sources:
        vk_shaders.append(vk_shader_env.Command(
            "bin/vk/" + os.path.basename(shader) + ".spv", shader,
            '"{}" -O --target-env=vulkan1.1 -I tools/vk/shaders -o $TARGET $SOURCE'.format(vk_glslc)))
    # hiz_depth.comp is the one source compiled twice: the multisampled scene
    # depth needs a sampler2DMS fetch the single-sample view does not, so the
    # same file builds hiz_depth_msaa.spv under -D HIZ_MSAA.
    vk_shaders.append(vk_shader_env.Command(
        "bin/vk/hiz_depth_msaa.spv", "tools/vk/shaders/hiz_depth.comp",
        '"{}" -O --target-env=vulkan1.1 -DHIZ_MSAA -I tools/vk/shaders -o $TARGET $SOURCE'
        .format(vk_glslc)))

    vk_env = env.Clone()
    # godot-cpp's headers stay on this path for the world, mesh and lighting sources
    # above, which the extension also builds. V1's own sources need none of them: the
    # cloud mask moved to `src/render/cloud_layer_generation.cpp` and carries the hash
    # it used to include.
    vk_sdk_include = os.path.join(vk_sdk, "Include" if _vk_windows else "include")
    vk_env.Append(CPPPATH=[Dir(".").abspath,
                           vk_sdk_include,
                           # The SDK puts VMA under include/vma; the Debian/Ubuntu
                           # package puts vk_mem_alloc.h straight in /usr/include.
                           os.path.join(vk_sdk_include, "vma"),
                           os.path.join("godot-cpp", "include"),
                           os.path.join("godot-cpp", "gen", "include")])
    if vk_use_sdl:
        vk_env.Append(CPPPATH=[os.path.join(vk_sdl, "include")])
        vk_env.Append(LIBPATH=[vk_sdl_lib_dir])
        vk_env.Append(LIBS=[vk_sdl_lib_name])
    else:
        vk_env.Append(CPPPATH=[os.path.join(vk_glfw, "include")])
        # GLFW compiles as C with its platform backend selected; that define is what
        # its internal headers branch on, and CMake is normally the thing that sets it.
        vk_env.Append(CPPDEFINES=vk_glfw_defines)
    if not _vk_windows:
        vk_env.Append(CCFLAGS=["-pthread"], LINKFLAGS=["-pthread"])
    vk_env.Append(LIBPATH=vulkan_sdk.library_dirs(vk_sdk))
    vk_env.Append(LIBS=vk_window_libs)
    # The lighting pass is engine-free (`scons enginefree` holds `src/lighting`) and V1
    # runs the game's own sky settle rather than a second copy of it, so the two files
    # link here. They compile into V1's own object directory because the extension
    # builds the same sources and one source cannot have two targets in one place.
    vk_light_sources = ["src/lighting/light_propagator.cpp",
                        "src/lighting/light_propagator_sky.cpp"]
    vk_light_sources = [s for s in vk_light_sources if os.path.exists(s)]
    vk_light_objects = [
        vk_env.Object("build/v1/" + os.path.splitext(os.path.basename(s))[0] + ".obj", s)
        for s in vk_light_sources]

    # The world and mesh code the game streams with, so V1 runs the engine's own
    # pipeline instead of a second copy of it. What `shared_sources` already links
    # is skipped by path, and `mesh_manager_binding.cpp` is left out on purpose: it
    # is the one mesh file that resolves Godot materials, and nothing below the
    # seam calls it.
    _vk_shared = set(os.path.normpath(str(s)) for s in shared_sources)
    # `render_device_global.cpp` is the installed-device pointer the mesh upload asks
    # for; the terrain cache and the water wake live in `core` and `fluids` but are
    # the pieces the world code calls out to, so they come along.
    vk_stream_groups = (Glob("src/world/*.cpp") + Glob("src/mesh/*.cpp")
                        + ["src/render/render_device_global.cpp"]
                        # The crosshair's pixel geometry: the overlay draws the game's
                        # own shape rather than a second reticle, so it links here.
                        + ["src/render/crosshair_shape.cpp"]
                        # The HUD's names: the same title-cased strings the game's
                        # hotbar shows, not a second spelling of them.
                        + ["src/ui/item_names.cpp"]
                        + Glob("src/core/terrain_cache*.cpp")
                        + Glob("src/fluids/*.cpp"))
    vk_world_sources = [s for s in vk_stream_groups
                        if os.path.exists(str(s))
                        and os.path.basename(str(s)) != "mesh_manager_binding.cpp"
                        and os.path.normpath(str(s)) not in _vk_shared]
    vk_world_objects = [
        vk_env.Object("build/v1/stream_" + os.path.splitext(os.path.basename(s))[0] + ".obj", s)
        for s in vk_world_sources]
    # The cloud mask's generator: the game's own, and V1's, since it moved out of the
    # Godot directory into `src/render`. It compiles into V1's object directory like the
    # lighting sources do.
    vk_cloud_sources = ["src/render/cloud_layer_generation.cpp"]
    vk_cloud_objects = [
        vk_env.Object("build/v1/cloud_" + os.path.splitext(os.path.basename(s))[0] + ".obj", s)
        for s in vk_cloud_sources if os.path.exists(s)]
    vk_prog = vk_env.Program(
        "bin/vulkan_v1",
        _vk_tool_sources() + vk_glfw_sources + shared_objects + vk_light_objects
        + vk_world_objects + vk_cloud_objects + [chunk_data_object])
    vk_env.Depends(vk_prog, vk_shaders)
    Default(vk_prog)

    # `bin/v1_probes`: the headless demos and probes, out of the game binary. It links the
    # same game code -- the demos call the HUD's, the mobs' and the menu's own entry points
    # -- minus `tools/vk/main.cpp`, whose dispatch lives in `tools/vk/probes/main.cpp`
    # instead. The `tools/vk/*.cpp` glob does not recurse, so the probe sources under
    # `tools/vk/probes/` are this target's alone and never reach `bin/vulkan_v1`.
    vk_probe_tool_sources = [s for s in _vk_tool_sources()
                             if os.path.basename(str(s)) != "main.cpp"]
    vk_probes_prog = vk_env.Program(
        "bin/v1_probes",
        vk_probe_tool_sources + Glob("tools/vk/probes/*.cpp")
        + vk_glfw_sources + shared_objects + vk_light_objects
        + vk_world_objects + vk_cloud_objects + [chunk_data_object])
    vk_env.Depends(vk_probes_prog, vk_shaders)
    # `v1` is both binaries: the game and its headless probes move together. V1 is in the
    # plain `scons` build. It is safe there because this whole block is skipped -- with a
    # printed notice, and no target at all -- when the Vulkan SDK or GLFW's headers are
    # missing, so a machine without them still builds exactly what it built before.
    Alias("v1", [vk_prog, vk_probes_prog])
    Alias("probes", vk_probes_prog)
    Default(vk_probes_prog)

    # A release build, because a frame time from an unoptimised binary is not a
    # number to write down. Everything V1 links is recompiled at /O2 into its own
    # object directory: reusing the debug objects would leave the engine-side
    # generation and meshing unoptimised, and both the build time and part of the
    # frame time are made of exactly that code.
    vk_rel = vk_env.Clone()
    if _vk_windows:
        vk_rel.Append(CCFLAGS=["/O2", "/DNDEBUG"], LINKFLAGS=["/OPT:REF", "/OPT:ICF"])
    else:
        vk_rel.Append(CCFLAGS=["-O2", "-DNDEBUG"])

    def _vk_rel_object(source):
        # The flattened relative path, not the basename: `tools/vk/main.cpp` and
        # `tools/vk/probes/main.cpp` are two files and must not share one object.
        # `relpath` raises when a source sits on another drive -- an absolute
        # GLFW_DIR on a CI runner, say -- and the absolute path is just as unique.
        src = os.path.abspath(str(source))
        try:
            rel = os.path.relpath(src, Dir(".").abspath)
        except ValueError:
            rel = src
        base = os.path.splitext(rel)[0].replace("/", "_").replace("\\", "_").replace(":", "_")
        return vk_rel.Object("build/v1rel/" + base + ".obj", source)

    vk_rel_sources = (list(_vk_tool_sources()) + list(shared_sources)
                      + [File(s) for s in vk_light_sources]
                      + [File(str(s)) for s in vk_world_sources]
                      + [File("src/core/chunk_data.cpp")]
                      + [File(s) for s in vk_cloud_sources if os.path.exists(s)]
                      + [File(name) for name in vk_glfw_sources])
    vk_rel_objects = [_vk_rel_object(source) for source in vk_rel_sources]
    vk_rel_prog = vk_rel.Program("bin/vulkan_v1_release", vk_rel_objects)
    vk_rel.Depends(vk_rel_prog, vk_shaders)

    # `bin/v1_probes_release`: the probes' release twin, on the same object list minus the
    # game's own `main.cpp` plus the probe sources.
    vk_rel_probe_objects = [obj for source, obj in zip(vk_rel_sources, vk_rel_objects)
                            if os.path.basename(str(source)) != "main.cpp"]
    vk_rel_probe_objects += [_vk_rel_object(s) for s in Glob("tools/vk/probes/*.cpp")]
    vk_rel_probes_prog = vk_rel.Program("bin/v1_probes_release", vk_rel_probe_objects)
    vk_rel.Depends(vk_rel_probes_prog, vk_shaders)
    Alias("v1release", [vk_rel_prog, vk_rel_probes_prog])
    Alias("probesrelease", vk_rel_probes_prog)

    if vk_use_sdl and _vk_windows:
        # The import library is enough to link; the DLL has to sit beside the exe
        # at run time, so the build drops the copy the devel package ships.
        _vk_sdl_dll = os.path.join(vk_sdl_lib_dir, "SDL3.dll")
        if os.path.exists(_vk_sdl_dll):
            AddPostAction([vk_prog, vk_rel_prog],
                          Copy("bin/SDL3.dll", _vk_sdl_dll))
