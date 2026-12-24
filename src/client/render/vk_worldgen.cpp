#include "src/client/render/vk_worldgen.hpp"

#include "worldgen/biome_search_config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1::detail {

namespace {

// One data file's bytes, or an empty string and a line on stderr.
std::string read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "[v1] worldgen: %s not found, using its defaults\n", path);
        return std::string();
    }
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return bytes.str();
}

} // namespace

void set_biome_size(VoxelEngine::TerrainParams& terrain, float size) {
    terrain.biome_size = size;
    terrain.climate_temp_scale = terrain.climate_temp_base_scale / size;
    terrain.climate_humidity_scale = terrain.climate_humidity_base_scale / size;
}

bool load_worldgen(WorldGenConfig& out) {
    bool complete = true;

    const std::string terrain_text = read_file("data/terrain_config.json");
    if (!terrain_text.empty() &&
        !out.terrain.load_from_text(terrain_text.data(), terrain_text.size())) {
        std::fprintf(stderr, "[v1] worldgen: data/terrain_config.json did not parse\n");
        complete = false;
    }

    // The engine-free loader reads the file itself, and it is the same entry point the
    // tests use, so there is no second reader here.
    if (!VoxelEngine::BiomeConfig::load("data/biomes.json", out.biomes)) {
        // The game resets to defaults here rather than carrying a half-read table, because a
        // partial biome table would classify some columns twice and others not at all.
        out.biomes.reset_defaults();
        std::fprintf(stderr, "[v1] worldgen: data/biomes.json unreadable, defaults used\n");
        complete = false;
    }

    const std::string vegetation_text = read_file("data/vegetation.json");
    if (!vegetation_text.empty() &&
        !out.vegetation.load_from_text(vegetation_text.data(), vegetation_text.size())) {
        std::fprintf(stderr, "[v1] worldgen: data/vegetation.json did not parse\n");
        complete = false;
    }

    // Main.tscn's ChunkManager runs `biome_size = 0.25`; this is the value a world with
    // no save generates from. A save's own biome_size re-applies after the meta load.
    set_biome_size(out.terrain, 0.25f);

    std::printf("[v1] worldgen: seed %d, sea level %.0f, climate %.2f/%.2f %.2f/%.2f, %s\n",
                out.terrain.seed, static_cast<double>(out.terrain.sea_level),
                static_cast<double>(out.biomes.temp_cold_max),
                static_cast<double>(out.biomes.temp_hot_min),
                static_cast<double>(out.biomes.hum_dry_max),
                static_cast<double>(out.biomes.hum_humid_min),
                complete ? "from data" : "partial");
    return complete;
}

VoxelEngine::ChunkGenerator make_generator() {
    WorldGenConfig config;
    (void)load_worldgen(config);
    VoxelEngine::ChunkGenerator generator(config.terrain);
    generator.set_biome_config(config.biomes);
    generator.set_vegetation_config(config.vegetation);
    return generator;
}

const char* biome_at(const VoxelEngine::ChunkGenerator& generator, int32_t x, int32_t z) {
    return VoxelEngine::biome_name(generator.get_biome(x, z));
}

BiomeAnswer nearest_biome(const VoxelEngine::ChunkGenerator& generator, const char* name,
                          int32_t x, int32_t z, int32_t max_radius_blocks) {
    BiomeAnswer answer;
    VoxelEngine::BiomeType target = VoxelEngine::BiomeType::Plains;
    if (name == nullptr || !VoxelEngine::biome_from_name(name, target)) {
        return answer;
    }
    int32_t found_x = 0;
    int32_t found_z = 0;
    float height = 0.0f;
    VoxelEngine::ChunkGenerator::BiomeSearchReport report;
    answer.found = generator.find_nearest_biome(target, x, z, max_radius_blocks, found_x, found_z,
                                                height, &report);
    answer.x = found_x;
    answer.z = found_z;
    answer.height = height;
    answer.probes = report.probes;
    answer.reached = report.reached_blocks;
    answer.gave_up = report.gave_up;
    answer.distance = std::max(std::abs(found_x - x), std::abs(found_z - z));
    return answer;
}

void print_biome_at(const VoxelEngine::ChunkGenerator& generator, int32_t x, int32_t z) {
    std::printf("[v1] biome: %s at %d,%d\n", biome_at(generator, x, z), x, z);
    std::fflush(stdout);
}

void print_nearest_biome(const VoxelEngine::ChunkGenerator& generator, const char* name,
                         int32_t x, int32_t z) {
    const BiomeAnswer answer = nearest_biome(generator, name, x, z,
                                             VoxelEngine::biome_search::kRadiusBlocks);
    if (!answer.found) {
        std::printf("[v1] biome: no %s within %d blocks of %d,%d (%d probes%s)\n", name,
                    VoxelEngine::biome_search::kRadiusBlocks, x, z, answer.probes,
                    answer.gave_up ? ", gave up" : "");
    } else {
        std::printf("[v1] biome: nearest %s at %d,%d, %d blocks (%d probes%s)\n", name,
                    answer.x, answer.z, answer.distance, answer.probes,
                    answer.gave_up ? ", gave up" : "");
    }
    std::fflush(stdout);
}

} // namespace vk1::detail
