# Worldgen config loaders: the BEFORE baseline

The refactor replaces `src/worldgen/biome_config.{cpp,hpp}` and
`src/worldgen/vegetation_config.{cpp,hpp}` (both `godot::Dictionary` over
`core/json_config.hpp`) with `src/schematic/minimal_json.hpp`, and takes the
`print_string` call out of `src/lighting/light_propagator.cpp`. This note is what
was recorded before that, and what still has to be run.

Nothing here has been executed: the harnesses were written without a build and
without a Godot run. The commands and the source-derived semantics are the
output; the digests are still to be produced by the commands below.

## What already exists, and why it does not cover this

- `tests/test_worldgen_digest.cpp` hashes per-block-ID counts and spill counts
  over 25 surface chunks, 25 floor chunks and 25 ocean chunks at seed
  `0x5EED1234`, against a checked-in `8771869678933030654`. It **does not load
  either JSON file**: it constructs `BiomeConfig` and `VegetationConfig` by hand
  (its own comment says the cache key covers the raw JSON separately). It is a
  generator/cache-version guard and stays green through any loader regression.
- `probes/probe_registry_digest.gd` digests the block registry, not worldgen.
- `probes/probe_seed_repro.gd` prints ground heights for a pinned seed but
  hashes nothing.

So both harnesses below are new, and neither duplicates one of those.

## Harness 1 (runnable today): `probes/probe_worldgen_config_digest.gd`

`data/biomes.json` and `data/vegetation.json` are read once at engine boot by
`VoxelEngineConfig` (`res://data/biomes.json`), so a probe that hashes generated
world output exercises exactly what the loaders produced.

    probes/run_probe.sh probes/probe_worldgen_config_digest.gd

It pins seed `0x5EED1234`, `render_distance` 4, hashes a 25x25 transect spaced 5
blocks apart (ground height plus the surface and subsurface block ids) and one
chunk at full resolution (every block id in y 488..536), and prints:

    PROBE worldgen_config_digest = <u64>
    PROBE ground y range = <min>..<max> over a 25x25 transect
    PROBE surfaces = {<block id>: <count>, ...}
    PROBE canopy = {logs, leaves, water, other}
    PROBE settings: seed=... render_distance=...

Record all five lines. The digest is over block ids only, so mesh, shader and UI
changes cannot move it; the component counts say *which* input moved (height range
= amplification, surfaces = materials, canopy = vegetation) instead of only that
something did. It refuses to print a digest if the origin chunk never generates,
so a silent hash-of-air cannot become the baseline.

Godot writes `probes/probe_worldgen_config_digest.gd.uid` on first import; the
file is not in this change.

## Harness 2 (compiled out until the refactor): `tests/worldgen_loader_baseline.cpp`

`BiomeConfig::load` and `VegetationConfig::load` go through `FileAccess` and
`godot::JSON`, so they cannot run in `bin/run_tests`: that binary never initialises
the gdextension interface table and the first `FileAccess::open` would die on a
null function pointer. The harness therefore sits behind
`FARLANDS_WORLDGEN_LOADER_BASELINE` and is an empty translation unit today.

Each case is fed to **both** loaders from one file, and both are recorded as
accepted or rejected plus a canonical digest of every field the loader can set
(floats hashed by bit pattern, so a read that differs in the last mantissa bit is a
different loader). 13 cases: `valid`, `bad_json`, `truncated`, `root_is_array`,
`empty_file`, `missing_required_field`, `wrong_type_number`, `unknown_biome_name`,
`duplicate_name`, `duplicate_key_root`, `out_of_range`, `biome_not_object`,
`tree_variants_not_object`.

To enable, once the loaders take a `std::string` path:

    // in an existing test translation unit
    #include "worldgen_loader_baseline.hpp"
    TEST_CASE("worldgen loaders: config digests and rejections") {
        CHECK(run_worldgen_loader_baseline(stdout));
    }
    python tools/check_docs.py --fix    # it adds a case to the counted suite

## What the loaders do today, read from source (not executed)

`read_json_dictionary` returns `std::nullopt` for a missing, unreadable or
unparseable file, and for a root that is not a dictionary. It prints **nothing**:
every parse failure is silent, so "the error messages must be identical" cannot
hold across the refactor for parse errors -- there are none today. `minimal_json`
reports a byte offset, so those messages are new, not preserved.

Loader-owned messages that DO exist today and must survive verbatim (from
`src/worldgen/biome_config.cpp`):

    biomes.json: skipping unknown biome name "<name>"
    biomes.json: weirdness_size_amplification above 2.0 is clamped (biome "<name>")
    biomes.json tree_variants has more than 2 entries; extras are ignored (exactly 2: oak, spruce)

| Case | BiomeConfig::load | VegetationConfig::load | Where it comes from |
|---|---|---|---|
| valid | true, all fields applied | true, all fields applied | normal path |
| bad_json / truncated / root_is_array / empty_file | false | false | `read_json_dictionary` nullopt |
| missing_required_field | true, defaults stand | true, defaults stand | nothing is required; every read is `if (has(...))` |
| wrong_type_number | true, value becomes 0 | true, value becomes 0 | `static_cast<double>(Variant)` on a String |
| unknown_biome_name | true, entry skipped + warning | true, no biomes block | `biome_from_name` |
| duplicate_name | true, last entry wins (Godot's JSON keeps the last) | n/a | unverified: depends on the engine parser |
| duplicate_key_root | true, last key wins | true, last key wins | same |
| out_of_range | true; `chunk_chance_pct` 500, `spacing_radius` -4 and `tree_trunk_height` 999 are used as written; `weirdness_size_amplification` clamps to 2.0 + warning | true; 500 / -4 used as written | no clamp except weirdness_size |
| biome_not_object | true, that biome keeps defaults | n/a | `Dictionary b = biomes[name]` on a non-dictionary |
| tree_variants_not_object | true, keeps defaults + warning if size > 2 | n/a | `Dictionary tv = b["tree_variants"]` |

Two rows above are read from the code rather than observed, because Godot's
`Variant` conversion behaviour (last-key-wins, non-dictionary → empty dictionary,
and whether the engine prints a conversion error in a debug build) can only be
confirmed by running it. Treat those cells as expectations to check, not facts.

## What changes by construction, and is safe on the shipped data

`minimal_json` is stricter: it rejects trailing commas, comments, bare keys and
**duplicate keys in one object**, and caps nesting. A data file that loads today
could therefore fail after the refactor. Checked now, with a duplicate-key
detecting parser over the three files worldgen reads:

- `data/biomes.json` -- no duplicate keys; top level `biomes`, `climate`,
  `underwater_surface`; biome names `hills`, `ocean`, `plains`.
- `data/vegetation.json` -- no duplicate keys; top level `hills`,
  `tree_trunk_height`.
- `data/terrain_config.json` -- no duplicate keys.

So the strictness costs nothing on the shipped files, and the duplicate-key rule is
a deliberate improvement for a hand-edited file.

## Still to do

1. Run the probe on `HEAD` and paste its five lines here (the BEFORE digest).
2. After the refactor: run it again and diff all five lines; then enable harness 2,
   build, and diff its per-case accept/reject and digests against the table above.
3. `src/lighting/light_propagator.cpp` has no probe-level observable of its own;
   its only engine use is `print_string`, so its check is that the light tests
   (`tests/test_light_*.cpp`) stay green and the log line still appears once.

## Measured AFTER (MSVC, `scons test`, harness enabled for one run)

The harness is compiled out; it was enabled with `#define
FARLANDS_WORLDGEN_LOADER_BASELINE 1` plus one `TEST_CASE`, run, and restored.
13 cases, **6 rejected** (the four parse failures plus both duplicate-key
cases). Defaults digest `8919932067122727321` (biomes) and
`14062750761250855446` (vegetation) is what a rejected load leaves behind.

| Case | BiomeConfig | VegetationConfig | vs the BEFORE table |
|---|---|---|---|
| valid | ok, `12760549806888430157` | ok, `12844075162609361002` | same |
| bad_json / truncated / root_is_array / empty_file | reject | reject | same |
| missing_required_field | ok, defaults | ok, defaults | same |
| wrong_type_number | ok, **defaults** | ok, **defaults** | **differs**: Godot coerced `"seven"` to `0`, so the old loader stored 0; this one keeps the default |
| unknown_biome_name | ok, `11449969242588776270`, warning | ok, defaults | same |
| duplicate_name | **reject** | **reject** | **differs**: Godot kept the last entry; `minimal_json` rejects the file |
| duplicate_key_root | **reject** | **reject** | **differs**, same reason |
| out_of_range | ok, `17321500700944320921` (clamp + warning) | ok, `7343422383208318300` | same |
| biome_not_object | ok, defaults | ok, defaults | same |
| tree_variants_not_object | ok, defaults | ok, defaults | same |

Both differences are on malformed input only, and none of them can occur in
`data/biomes.json`, `data/vegetation.json` or `data/terrain_config.json`: they
have no duplicate keys and no wrongly-typed fields. Neither is silently
acceptable: rejecting a duplicate-key file is the stricter reading and is kept
deliberately, and keeping the default instead of coercing garbage to 0 is the
safer one. Say so in review rather than rediscovering it.

The worldgen output baseline for the refactor itself is unchanged:
`probes/probe_worldgen_config_digest.gd` prints **5008077255956043704** before
and after, with the same ground range (248..381) and the same surface census.
