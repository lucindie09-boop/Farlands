#include "tools/vk/vk_worldgen.hpp"

#include <cstdio>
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
    load_worldgen(config);
    VoxelEngine::ChunkGenerator generator(config.terrain);
    generator.set_biome_config(config.biomes);
    generator.set_vegetation_config(config.vegetation);
    return generator;
}

} // namespace vk1::detail
