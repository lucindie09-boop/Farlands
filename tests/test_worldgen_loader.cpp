// The worldgen configuration loaders, pinned in CI with no engine.
//
// This replaces the compiled-out harness in worldgen_loader_baseline.cpp. That
// harness could not run because the loaders reached `FileAccess` and
// `godot::JSON`; they now split into `load_from_text(...)` over
// `schematic::minimal_json` and a `load(path)` that reads the file and calls it,
// so the whole table runs in `bin/run_tests`.
//
// Every case is fed to BOTH loaders from one text, because `biomes.json` and
// `vegetation.json` share the reader. A case records whether the load was
// accepted and a digest of every field the loader can set, with floats hashed by
// BIT PATTERN: a loader that reads 0.43 as 0.4300001 is a different loader and
// this has to say so.
//
// The goldens are the ones measured after the refactor (tests/worldgen_config_baseline.md).
// Two of them are deliberate divergences from the old Godot loader and are
// recorded rather than hidden: `duplicate_name` and `duplicate_key_root` now
// reject the whole file where Godot kept the last entry, and `wrong_type_number`
// keeps the default where Godot coerced `"seven"` to 0.

#include <doctest.h>

#include "worldgen/biome_config.hpp"
#include "worldgen/vegetation_config.hpp"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

namespace {

uint64_t mix(uint64_t hash, uint64_t value) {
    hash ^= value;
    hash *= 1099511628211ULL;
    return hash;
}

uint64_t mix_float(uint64_t hash, float value) {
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

// What a rejected load leaves behind, measured rather than assumed.
constexpr uint64_t kBiomesDefaults = 8919932067122727321ULL;
constexpr uint64_t kVegetationDefaults = 14062750761250855446ULL;

struct Case {
    const char* name;
    const char* text;
    bool biomes_ok;
    uint64_t biomes_digest;
    bool vegetation_ok;
    uint64_t vegetation_digest;
};

const Case kCases[] = {
    {"valid",
     "{\"tree_trunk_height\": 7, \"hills\": {\"chunk_chance_pct\": 40,"
     " \"spacing_radius\": 2}, \"underwater_surface\": \"gravel\","
     " \"climate\": {\"temp_cold_max\": 0.4},"
     " \"biomes\": {\"hills\": {\"surface\": \"stone\","
     " \"tree_density\": 0.5, \"tree_variants\": {\"oak\": 0.25, \"spruce\": 0.75},"
     " \"weirdness_size_amplification\": 1.5}}}\n",
     true, 12760549806888430157ULL, true, 12844075162609361002ULL},
    {"bad_json", "{\"tree_trunk_height\": 7, \"hills\": {\"chunk_chance_pct\":}}\n",
     false, kBiomesDefaults, false, kVegetationDefaults},
    {"truncated", "{\"tree_trunk_height\": 7\n",
     false, kBiomesDefaults, false, kVegetationDefaults},
    {"root_is_array", "[1, 2, 3]\n",
     false, kBiomesDefaults, false, kVegetationDefaults},
    {"empty_file", "",
     false, kBiomesDefaults, false, kVegetationDefaults},
    {"missing_required_field", "{}\n",
     true, kBiomesDefaults, true, kVegetationDefaults},
    // Godot coerced "seven" to 0; the default stands instead (divergence kept).
    {"wrong_type_number", "{\"tree_trunk_height\": \"seven\","
     " \"hills\": {\"chunk_chance_pct\": \"often\"},\n"
     " \"climate\": {\"temp_cold_max\": \"cold\"},"
     " \"biomes\": {\"hills\": {\"height_amplification\": \"tall\"}}}\n",
     true, kBiomesDefaults, true, kVegetationDefaults},
    {"unknown_biome_name", "{\"biomes\": {\"tundra\": {\"surface\": \"stone\"},"
     " \"plains\": {\"surface\": \"sand\"}}}\n",
     true, 11449969242588776270ULL, true, kVegetationDefaults},
    // Godot kept the last entry; a duplicate key rejects the file (divergence kept).
    {"duplicate_name", "{\"biomes\": {\"hills\": {\"surface\": \"stone\"},"
     " \"hills\": {\"surface\": \"sand\"}}}\n",
     false, kBiomesDefaults, false, kVegetationDefaults},
    {"duplicate_key_root", "{\"tree_trunk_height\": 3, \"tree_trunk_height\": 9}\n",
     false, kBiomesDefaults, false, kVegetationDefaults},
    {"out_of_range", "{\"hills\": {\"chunk_chance_pct\": 500,"
     " \"spacing_radius\": -4}, \"tree_trunk_height\": 999,"
     " \"biomes\": {\"hills\": {\"weirdness_size_amplification\": 99.0,"
     " \"tree_variants\": {\"oak\": 1, \"spruce\": 1, \"birch\": 1}}}}\n",
     true, 17321500700944320921ULL, true, 7343422383208318300ULL},
    {"biome_not_object", "{\"biomes\": {\"hills\": 5}}\n",
     true, kBiomesDefaults, true, kVegetationDefaults},
    {"tree_variants_not_object", "{\"biomes\": {\"hills\": {\"tree_variants\": [1, 2]}}}\n",
     true, kBiomesDefaults, true, kVegetationDefaults},
};

std::string read_file(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

} // namespace

TEST_CASE("worldgen loaders: every recorded case still loads the same way") {
    int rejected = 0;
    for (const Case& c : kCases) {
        VoxelEngine::BiomeConfig biomes;
        const bool biomes_ok = VoxelEngine::BiomeConfig::load_from_text(
            c.text, std::strlen(c.text), biomes);

        VoxelEngine::VegetationConfig vegetation;
        const bool vegetation_ok = vegetation.load_from_text(c.text, std::strlen(c.text));

        INFO("case: " << c.name);
        CHECK(biomes_ok == c.biomes_ok);
        CHECK(vegetation_ok == c.vegetation_ok);
        // The digest decides even when the accept flag matches: a loader can
        // accept a file and store garbage.
        CHECK(digest(biomes) == c.biomes_digest);
        CHECK(digest(vegetation) == c.vegetation_digest);
        if (!biomes_ok) ++rejected;
    }
    // The four parse failures plus both duplicate-key cases.
    CHECK(rejected == 6);
}

TEST_CASE("worldgen loaders: load(path) reads the shipped files as load_from_text does") {
    // This pair is what proves the engine-free reader reads the real files the
    // same way the game's own path does: the engine path reads the text and
    // hands it to load_from_text, and this checks that the two agree on the
    // data files that actually ship.
    const std::string biomes_text = read_file("data/biomes.json");
    CHECK(!biomes_text.empty());
    if (biomes_text.empty()) return;  // cwd is wrong; say so rather than compare garbage

    VoxelEngine::BiomeConfig from_path;
    VoxelEngine::BiomeConfig from_text;
    CHECK(VoxelEngine::BiomeConfig::load("data/biomes.json", from_path));
    CHECK(VoxelEngine::BiomeConfig::load_from_text(
        biomes_text.data(), biomes_text.size(), from_text));
    CHECK(digest(from_path) == digest(from_text));

    const std::string vegetation_text = read_file("data/vegetation.json");
    CHECK(!vegetation_text.empty());
    if (vegetation_text.empty()) return;

    VoxelEngine::VegetationConfig vegetation_path;
    VoxelEngine::VegetationConfig vegetation_text_cfg;
    CHECK(vegetation_path.load("data/vegetation.json"));
    CHECK(vegetation_text_cfg.load_from_text(vegetation_text.data(), vegetation_text.size()));
    CHECK(digest(vegetation_path) == digest(vegetation_text_cfg));
}
