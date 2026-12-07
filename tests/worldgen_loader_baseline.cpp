// THE LOADER-LEVEL BASELINE FOR THE WORLDGEN CONFIG REFACTOR. Not a test yet.
//
// `BiomeConfig::load` and `VegetationConfig::load` reach `FileAccess` and
// `godot::JSON` through `core/json_config.hpp`, so they cannot run in
// `bin/run_tests`: that binary never initialises the gdextension interface
// table, and the first `FileAccess::open` would die on a null function pointer.
// The harness is therefore compiled OUT (`#ifdef` below) and becomes live when
// the two loaders take a `std::string` path and read through
// `schematic::minimal_json`, which this file assumes.
//
// To enable it: include `worldgen_loader_baseline.hpp` in an existing test
// translation unit and add one case (then `python tools/check_docs.py --fix`,
// because it adds a counted case):
//
//     TEST_CASE("worldgen loaders: config digests and rejections") {
//         CHECK(run_worldgen_loader_baseline(stdout));
//     }
//
// It deliberately carries no `TEST_CASE` line while disabled: `check_docs.py`
// counts that token textually, and a case that cannot run must not be counted
// as one of the passing ones.
//
// What it records, per malformed input: whether the load was rejected, and a
// canonical digest of every field the loader can set. Message text is captured
// only if the refactor's log sink exposes it; rejection plus the resulting
// struct is what actually decides equivalence.

#ifdef FARLANDS_WORLDGEN_LOADER_BASELINE

#include "worldgen_loader_baseline.hpp"

#include "worldgen/biome_config.hpp"
#include "worldgen/vegetation_config.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace {

uint64_t mix(uint64_t hash, uint64_t value) {
    hash ^= value;
    hash *= 1099511628211ULL;
    return hash;
}

uint64_t mix_float(uint64_t hash, float value) {
    // Bit pattern, not a rounded decimal: a loader that reads 0.43 as 0.4300001
    // is a different loader, and this has to say so.
    uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "float is 32 bits here");
    std::memcpy(&bits, &value, sizeof(bits));
    return mix(hash, bits);
}

// Every field `BiomeConfig::load` can write.
uint64_t digest(const VoxelEngine::BiomeConfig& c) {
    uint64_t h = 1469598103934665603ULL;
    h = mix(h, static_cast<uint64_t>(c.underwater_surface));
    h = mix_float(h, c.temp_cold_max);
    h = mix_float(h, c.temp_hot_min);
    h = mix_float(h, c.hum_dry_max);
    h = mix_float(h, c.hum_humid_min);
    for (const VoxelEngine::BiomeSurface& s : c.surfaces) {
        h = mix(h, static_cast<uint64_t>(s.surface));
        h = mix(h, static_cast<uint64_t>(s.subsurface));
        h = mix(h, static_cast<uint64_t>(s.near_water_surface));
        h = mix(h, static_cast<uint64_t>(s.near_water_subsurface));
    }
    for (const VoxelEngine::BiomeVegetation& v : c.vegetation) {
        h = mix_float(h, v.tree_density);
        for (float w : v.tree_variants) h = mix_float(h, w);
    }
    for (const VoxelEngine::BiomeAmplification& a : c.amplification) {
        h = mix_float(h, a.height);
        h = mix_float(h, a.weirdness);
        h = mix_float(h, a.min_weirdness);
        h = mix_float(h, a.weirdness_size);
    }
    for (float v : c.preferred_continentalness) h = mix_float(h, v);
    for (float v : c.preferred_temperature) h = mix_float(h, v);
    for (float v : c.preferred_humidity) h = mix_float(h, v);
    return h;
}

// Every field `VegetationConfig::load` can write.
uint64_t digest(const VoxelEngine::VegetationConfig& c) {
    uint64_t h = 1469598103934665603ULL;
    h = mix(h, static_cast<uint64_t>(c.tree_trunk_height));
    h = mix(h, static_cast<uint64_t>(c.hills.chunk_chance_pct));
    h = mix(h, static_cast<uint64_t>(c.hills.spacing_radius));
    return h;
}

bool write_file(const std::filesystem::path& path, const char* text) {
    std::FILE* file = std::fopen(path.string().c_str(), "wb");
    if (file == nullptr) return false;
    const bool ok = std::fwrite(text, 1, std::strlen(text), file) == std::strlen(text);
    std::fclose(file);
    return ok;
}

struct Case {
    const char* name;
    const char* text;   // what goes in the file; "" means "the file is absent"
};

// The same table is fed to both loaders. `biomes.json` and `vegetation.json`
// share these shapes because they share the reader, so one table covers both.
const Case kCases[] = {
    {"valid",
     "{\"tree_trunk_height\": 7, \"hills\": {\"chunk_chance_pct\": 40,"
     " \"spacing_radius\": 2}, \"underwater_surface\": \"gravel\","
     " \"climate\": {\"temp_cold_max\": 0.4},"
     " \"biomes\": {\"hills\": {\"surface\": \"stone\","
     " \"tree_density\": 0.5, \"tree_variants\": {\"oak\": 0.25, \"spruce\": 0.75},"
     " \"weirdness_size_amplification\": 1.5}}}\n"},
    {"bad_json", "{\"tree_trunk_height\": 7, \"hills\": {\"chunk_chance_pct\":}}\n"},
    {"truncated", "{\"tree_trunk_height\": 7\n"},
    {"root_is_array", "[1, 2, 3]\n"},
    {"empty_file", ""},
    {"missing_required_field", "{}\n"},
    {"wrong_type_number", "{\"tree_trunk_height\": \"seven\","
     " \"hills\": {\"chunk_chance_pct\": \"often\"},\n"
     " \"climate\": {\"temp_cold_max\": \"cold\"},"
     " \"biomes\": {\"hills\": {\"height_amplification\": \"tall\"}}}\n"},
    {"unknown_biome_name", "{\"biomes\": {\"tundra\": {\"surface\": \"stone\"},"
     " \"plains\": {\"surface\": \"sand\"}}}\n"},
    {"duplicate_name", "{\"biomes\": {\"hills\": {\"surface\": \"stone\"},"
     " \"hills\": {\"surface\": \"sand\"}}}\n"},
    {"duplicate_key_root", "{\"tree_trunk_height\": 3, \"tree_trunk_height\": 9}\n"},
    {"out_of_range", "{\"hills\": {\"chunk_chance_pct\": 500,"
     " \"spacing_radius\": -4}, \"tree_trunk_height\": 999,"
     " \"biomes\": {\"hills\": {\"weirdness_size_amplification\": 99.0,"
     " \"tree_variants\": {\"oak\": 1, \"spruce\": 1, \"birch\": 1}}}}\n"},
    {"biome_not_object", "{\"biomes\": {\"hills\": 5}}\n"},
    {"tree_variants_not_object", "{\"biomes\": {\"hills\": {\"tree_variants\": [1, 2]}}}\n"},
};

}  // namespace

// Prints one line per case per loader, then a digest pair those lines agree on.
// Returns false only when the harness itself could not run (no temp directory),
// never because a load was rejected: rejections are the observation.
bool run_worldgen_loader_baseline(std::FILE* out) {
    std::error_code ec;
    const std::filesystem::path dir =
        std::filesystem::temp_directory_path(ec) / "farlands_worldgen_baseline";
    if (ec) return false;
    std::filesystem::create_directories(dir, ec);
    if (ec) return false;

    const std::filesystem::path path = dir / "config.json";
    int rejected = 0;
    for (const Case& c : kCases) {
        if (!write_file(path, c.text)) {
            std::fprintf(out, "BASELINE error: could not write %s\n", path.string().c_str());
            return false;
        }

        VoxelEngine::BiomeConfig biomes;
        const bool biomes_ok = VoxelEngine::BiomeConfig::load(path.string(), biomes);

        VoxelEngine::VegetationConfig vegetation;
        const bool vegetation_ok = vegetation.load(path.string());

        if (!biomes_ok) ++rejected;
        std::fprintf(out, "BASELINE case=%-24s biomes=%-5s biome_digest=%llu\n",
                     c.name, biomes_ok ? "ok" : "reject",
                     static_cast<unsigned long long>(digest(biomes)));
        std::fprintf(out, "BASELINE case=%-24s veg=%-5s veg_digest=%llu\n",
                     c.name, vegetation_ok ? "ok" : "reject",
                     static_cast<unsigned long long>(digest(vegetation)));
    }
    std::fprintf(out, "BASELINE cases=%zu rejected=%d\n",
                 sizeof(kCases) / sizeof(kCases[0]), rejected);
    return true;
}

#else

// Compiled out on purpose: see the comment at the top of this file. The empty
// translation unit is the point -- `scons` globs tests/*.cpp, and this file must
// link today without running anything.

#endif  // FARLANDS_WORLDGEN_LOADER_BASELINE
