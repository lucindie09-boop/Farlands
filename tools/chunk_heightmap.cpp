// Top-down terrain preview through the real chunk-generation pipeline.
//
// Samples ChunkGenerator::sample_column over a square of world columns --
// the same climate, land-shape, biome and squish path generate_chunk uses --
// and writes a 16-bit height PGM, an 8-bit temperature PGM, a biome-id PGM
// and a biome-shaded PPM. This is the
// "what would the world look like" image for the procedural generator; the
// eroded macro field has its own preview (tools/terrain_preview.cpp).
//
// With "blocks" as argv[5] it additionally writes surface_blocks.pgm: the
// real top block id at each sampled column, read back out of generate_chunk
// itself (vegetation off) rather than inferred from the biome.
//
// Build: cmake --build --preset debug --target chunk_heightmap
// Run:   bin/chunk_heightmap [seed] [size] [outdir] [step] [blocks] [cx] [cz]
//        (run from the repo root so data/*.json resolve; default 1337 2048
//        chunk_preview, world coords centred on cx/cz (default origin).
//        step is the world-block stride per pixel: 4 gives a 2048px image
//        over an 8192x8192-block area)

#include "core/block_table.hpp"
#include "core/chunk_coords.hpp"
#include "core/chunk_data.hpp"
#include "core/terrain_params.hpp"
#include "world/worldgen_files.hpp"
#include "worldgen/biome_config.hpp"
#include "worldgen/chunk_generator.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

using namespace VoxelEngine;

namespace {

struct Column {
    float height;
    float water_level;
    float temperature;
    float humidity;
    uint8_t biome;
};

// Rows are split into bands, one band per worker; each worker owns its
// ChunkGenerator so the const samplers never share state.
void sample_band(const WorldGenConfig& cfg, int32_t x0, int32_t z0, int32_t size,
                 int32_t step, int32_t pz_begin, int32_t pz_end,
                 std::vector<Column>& out) {
    ChunkGenerator gen(cfg.terrain);
    gen.set_biome_config(cfg.biomes);
    gen.set_vegetation_config(cfg.vegetation);
    for (int32_t pz = pz_begin; pz < pz_end; ++pz) {
        Column* row = out.data() + static_cast<size_t>(pz) * size;
        const int32_t wz = z0 + pz * step;
        for (int32_t px = 0; px < size; ++px) {
            const ChunkGenerator::ColumnSample s =
                gen.sample_column_debug(x0 + px * step, wz);
            row[px] = Column{s.height, s.water_level,
                             gen.sample_temperature_at_debug(
                                 static_cast<float>(x0 + px * step),
                                 static_cast<float>(wz), s.height),
                             gen.sample_humidity_debug(
                                 static_cast<float>(x0 + px * step),
                                 static_cast<float>(wz)),
                             static_cast<uint8_t>(s.biome)};
        }
    }
}

void write_pgm16(const std::filesystem::path& path, int32_t w, int32_t h,
                 const std::vector<Column>& cols, float hmin, float hmax) {
    std::ofstream f(path, std::ios::binary);
    f << "P5\n" << w << " " << h << "\n65535\n";
    const float span = std::max(1e-6f, hmax - hmin);
    for (const Column& c : cols) {
        const uint32_t v = static_cast<uint32_t>(
            std::clamp((c.height - hmin) / span, 0.0f, 1.0f) * 65535.0f + 0.5f);
        const char bytes[2] = {static_cast<char>(v >> 8), static_cast<char>(v & 0xFF)};
        f.write(bytes, 2);
    }
}

// Water where the column's surface sits below its water level; biome colour
// shaded by height so relief reads at a glance.
void write_ppm(const std::filesystem::path& path, int32_t w, int32_t h,
               const std::vector<Column>& cols, float hmin, float hmax) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << w << " " << h << "\n255\n";
    const float span = std::max(1e-6f, hmax - hmin);
    for (const Column& c : cols) {
        const float t = std::clamp((c.height - hmin) / span, 0.0f, 1.0f);
        uint8_t r, g, b;
        if (c.water_level > c.height) {
            // Depth below the surface: deep blue to shallow teal.
            const float d = std::clamp((c.water_level - c.height) / 48.0f, 0.0f, 1.0f);
            r = static_cast<uint8_t>(20 + 40 * (1.0f - d));
            g = static_cast<uint8_t>(60 + 120 * (1.0f - d));
            b = static_cast<uint8_t>(140 + 100 * (1.0f - d));
        } else if (c.biome == static_cast<uint8_t>(BiomeType::Ocean)) {
            r = 40; g = 90; b = 160;
        } else if (c.biome == static_cast<uint8_t>(BiomeType::Hills)) {
            r = static_cast<uint8_t>(40 + 60 * t);
            g = static_cast<uint8_t>(110 + 80 * t);
            b = static_cast<uint8_t>(50 + 40 * t);
        } else if (c.biome == static_cast<uint8_t>(BiomeType::Mountains)) {
            r = static_cast<uint8_t>(90 + 70 * t);
            g = static_cast<uint8_t>(85 + 65 * t);
            b = static_cast<uint8_t>(80 + 60 * t);
        } else if (c.biome == static_cast<uint8_t>(BiomeType::SnowyPlains)) {
            r = 225; g = 235; b = 245;
        } else if (c.biome == static_cast<uint8_t>(BiomeType::Taiga)) {
            r = 30; g = 80; b = 50;
        } else if (c.biome == static_cast<uint8_t>(BiomeType::SnowyPeaks)) {
            r = 245; g = 248; b = 252;
        } else if (c.biome == static_cast<uint8_t>(BiomeType::AridPeaks)) {
            r = 200; g = 175; b = 105;
        } else if (c.biome == static_cast<uint8_t>(BiomeType::Desert)) {
            r = 215; g = 185; b = 115;
        } else {
            r = static_cast<uint8_t>(120 + 80 * t);
            g = static_cast<uint8_t>(140 + 60 * t);
            b = static_cast<uint8_t>(70 + 40 * t);
        }
        const char px[3] = {static_cast<char>(r), static_cast<char>(g), static_cast<char>(b)};
        f.write(px, 3);
    }
}

// 8-bit humidity map (0 = driest, 255 = wettest): coast proximity should
// read as bright rims around the water.
void write_humid_pgm(const std::filesystem::path& path, int32_t w, int32_t h,
                     const std::vector<Column>& cols) {
    std::ofstream f(path, std::ios::binary);
    f << "P5\n" << w << " " << h << "\n255\n";
    for (const Column& c : cols) {
        f.put(static_cast<char>(std::clamp(c.humidity, 0.0f, 1.0f) * 255.0f + 0.5f));
    }
}

// 8-bit temperature map (0 = coldest, 255 = hottest), for checking the
// latitude bands run east to west.
void write_temp_pgm(const std::filesystem::path& path, int32_t w, int32_t h,
                    const std::vector<Column>& cols) {
    std::ofstream f(path, std::ios::binary);
    f << "P5\n" << w << " " << h << "\n255\n";
    for (const Column& c : cols) {
        f.put(static_cast<char>(std::clamp(c.temperature, 0.0f, 1.0f) * 255.0f + 0.5f));
    }
}

// 8-bit biome-id map (BiomeType values), for comparing the biome footprint
// against the heightfield pixel for pixel.
void write_pgm8(const std::filesystem::path& path, int32_t w, int32_t h,
                const std::vector<Column>& cols) {
    std::ofstream f(path, std::ios::binary);
    f << "P5\n" << w << " " << h << "\n255\n";
    for (const Column& c : cols) {
        f.put(static_cast<char>(c.biome));
    }
}

// 16-bit block-id map: the real surface block at each sampled column.
void write_blocks_pgm16(const std::filesystem::path& path, int32_t w, int32_t h,
                        const std::vector<uint16_t>& ids) {
    std::ofstream f(path, std::ios::binary);
    f << "P5\n" << w << " " << h << "\n65535\n";
    for (const uint16_t id : ids) {
        const char bytes[2] = {static_cast<char>(id >> 8), static_cast<char>(id & 0xFF)};
        f.write(bytes, 2);
    }
}

int32_t floor_div(int32_t a, int32_t b) {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

int32_t ceil_div(int32_t a, int32_t b) {
    return a >= 0 ? (a + b - 1) / b : -((-a) / b);
}

// The surface-block pass: generate_chunk for real over every chunk column
// touching the sampled area, restricted to the y sections that can hold a
// surface (get_chunk_height_range already pads by density_margin). Each
// pixel column then scans its sections top-down for the first block that is
// neither air nor water — exactly the block the material pass painted, with
// vegetation off so trees never count as ground. pz_begin/pz_end bound the
// pixel rows this worker owns, same banding as sample_band.
void sample_surface_blocks(const WorldGenConfig& cfg, int32_t x0, int32_t z0,
                           int32_t size, int32_t step,
                           int32_t pz_begin, int32_t pz_end,
                           std::vector<uint16_t>& out) {
    ChunkGenerator gen(cfg.terrain);
    gen.set_biome_config(cfg.biomes);
    gen.set_vegetation_config(cfg.vegetation);

    const int32_t span = size * step;
    const int32_t cx_lo = floor_div(x0, CHUNK_WIDTH);
    const int32_t cx_hi = floor_div(x0 + span - 1, CHUNK_WIDTH);
    const int32_t pz_lo = z0 + pz_begin * step;
    const int32_t pz_hi = z0 + (pz_end - 1) * step;
    const int32_t cz_lo = floor_div(pz_lo, CHUNK_DEPTH);
    const int32_t cz_hi = floor_div(pz_hi, CHUNK_DEPTH);
    const int32_t cy_max = WORLD_HEIGHT_Y / CHUNK_HEIGHT - 1;

    for (int32_t cz = cz_lo; cz <= cz_hi; ++cz) {
        for (int32_t cx = cx_lo; cx <= cx_hi; ++cx) {
            // Pixel rows/columns whose world position lands inside this chunk.
            const int32_t px_a = std::max(0, ceil_div(cx * CHUNK_WIDTH - x0, step));
            const int32_t px_b = std::min(size - 1,
                floor_div(cx * CHUNK_WIDTH + CHUNK_WIDTH - 1 - x0, step));
            // pz indices are absolute pixel rows; convert the chunk's z range.
            const int32_t pz_first = std::max(pz_begin,
                ceil_div(cz * CHUNK_DEPTH - z0, step));
            const int32_t pz_last = std::min(pz_end - 1,
                floor_div(cz * CHUNK_DEPTH + CHUNK_DEPTH - 1 - z0, step));
            if (px_a > px_b || pz_first > pz_last) continue;

            const ChunkGenerator::HeightRange range =
                gen.get_chunk_height_range(cx, cz);
            const int32_t top_y =
                static_cast<int32_t>(std::ceil(range.max_h)) + 2;
            const int32_t bot_y =
                static_cast<int32_t>(std::floor(range.min_h)) - 2;
            const int32_t cy_hi = std::clamp(
                floor_div(top_y, CHUNK_HEIGHT), 0, cy_max);
            const int32_t cy_lo = std::clamp(
                floor_div(bot_y, CHUNK_HEIGHT), 0, cy_max);

            std::vector<ChunkData> sections(cy_hi - cy_lo + 1);
            for (int32_t cy = cy_lo; cy <= cy_hi; ++cy) {
                gen.generate_chunk(sections[cy - cy_lo], cx, cy, cz,
                                   nullptr, false);
            }

            for (int32_t pz = pz_first; pz <= pz_last; ++pz) {
                const int32_t wz = z0 + pz * step;
                const int32_t lz = wz - cz * CHUNK_DEPTH;
                uint16_t* row = out.data() + static_cast<size_t>(pz) * size;
                for (int32_t px = px_a; px <= px_b; ++px) {
                    const int32_t wx = x0 + px * step;
                    const int32_t lx = wx - cx * CHUNK_WIDTH;
                    uint16_t id = BlockIDs::AIR;
                    for (int32_t cy = cy_hi; cy >= cy_lo && id == BlockIDs::AIR;
                         --cy) {
                        const ChunkData& section = sections[cy - cy_lo];
                        for (int32_t ly = CHUNK_HEIGHT - 1; ly >= 0; --ly) {
                            const BlockID b = section.get_block(lx, ly, lz);
                            if (b != BlockIDs::AIR &&
                                b != BlockIDs::SURFACE_WATER &&
                                b != BlockIDs::WATER) {
                                id = b;
                                break;
                            }
                        }
                    }
                    row[px] = id;
                }
            }
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    const int32_t seed = (argc > 1) ? std::atoi(argv[1]) : 1337;
    const int32_t size = (argc > 2) ? std::atoi(argv[2]) : 2048;
    const std::string outdir = (argc > 3) ? argv[3] : "chunk_preview";
    const int32_t step = (argc > 4) ? std::atoi(argv[4]) : 1;
    const bool blocks_mode = argc > 5 && std::string(argv[5]) == "blocks";
    // Optional world-space centre (block coords); default is the origin.
    const int32_t center_x = (argc > 6) ? std::atoi(argv[6]) : 0;
    const int32_t center_z = (argc > 7) ? std::atoi(argv[7]) : 0;

    WorldGenConfig cfg;
    const bool worldgen_ok = load_worldgen(cfg);
    if (!worldgen_ok) {
        std::fprintf(stderr, "chunk_heightmap: worldgen data incomplete, using defaults\n");
    }
    cfg.terrain.seed = seed;
    if (blocks_mode) {
        // generate_chunk's set_data path reads block properties (emissive,
        // liquid) through the registry, so the real JSON table must be up.
        load_block_table();
    }

    const int32_t span = size * step;
    const int32_t x0 = center_x - span / 2;
    const int32_t z0 = center_z - span / 2;
    std::vector<Column> cols(static_cast<size_t>(size) * size);

    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    const int32_t bands = static_cast<int32_t>(std::min<unsigned>(hw, 16));
    std::vector<std::thread> workers;
    workers.reserve(bands);
    for (int32_t b = 0; b < bands; ++b) {
        const int32_t pz_begin = size * b / bands;
        const int32_t pz_end = size * (b + 1) / bands;
        workers.emplace_back(sample_band, std::cref(cfg), x0, z0, size, step,
                             pz_begin, pz_end, std::ref(cols));
    }
    for (std::thread& t : workers) {
        t.join();
    }

    float hmin = cols.front().height, hmax = hmin;
    for (const Column& c : cols) {
        hmin = std::min(hmin, c.height);
        hmax = std::max(hmax, c.height);
    }

    std::filesystem::create_directories(outdir);
    write_pgm16(std::filesystem::path(outdir) / "height.pgm", size, size, cols, hmin, hmax);
    write_temp_pgm(std::filesystem::path(outdir) / "temp.pgm", size, size, cols);
    write_humid_pgm(std::filesystem::path(outdir) / "humid.pgm", size, size, cols);
    write_pgm8(std::filesystem::path(outdir) / "biome.pgm", size, size, cols);
    write_ppm(std::filesystem::path(outdir) / "preview.ppm", size, size, cols, hmin, hmax);

    if (blocks_mode) {
        std::vector<uint16_t> ids(static_cast<size_t>(size) * size, BlockIDs::AIR);
        std::vector<std::thread> block_workers;
        block_workers.reserve(bands);
        for (int32_t b = 0; b < bands; ++b) {
            const int32_t pz_begin = size * b / bands;
            const int32_t pz_end = size * (b + 1) / bands;
            block_workers.emplace_back(sample_surface_blocks, std::cref(cfg),
                                       x0, z0, size, step, pz_begin, pz_end,
                                       std::ref(ids));
        }
        for (std::thread& t : block_workers) {
            t.join();
        }
        write_blocks_pgm16(std::filesystem::path(outdir) / "surface_blocks.pgm",
                           size, size, ids);
    }

    std::printf("chunk_heightmap: seed %d, %dx%d px at %d-block stride "
                "(%d-block span centred on origin), height %.1f..%.1f -> "
                "%s/height.pgm, %s/temp.pgm, %s/humid.pgm, %s/biome.pgm, %s/preview.ppm%s\n",
                seed, size, size, step, span,
                static_cast<double>(hmin), static_cast<double>(hmax),
                outdir.c_str(), outdir.c_str(), outdir.c_str(), outdir.c_str(),
                outdir.c_str(), blocks_mode ? ", surface_blocks.pgm" : "");
    return 0;
}
