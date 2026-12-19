// The worker half of the seed-grid far mode: one tile's surface, sampled from the
// generator on a thread-pool task and handed back to the main thread to upload.
//
// This is the file that decides what the mode costs, so the shape of it is the
// cost model. A column costs one sample_shaped_column — the whole
// climate/blend/weirdness stack, ~0.32 ms measured — plus a lod::march_surface
// over sample_shaped_density inside the column's own band_outer (~0.02 ms at a
// 2-block stride, tools/lod_sample_bench.cpp). That is half of what the old
// sample_column_debug + find_surface_y pair cost, because they each paid the
// stack separately; the march went from "written, tested and unused" to the
// path of record once sample_shaped_column gave the density query a cached
// weirdness to work from.
#include "core/chunk_coords.hpp"
#include "lod/lod_grid.hpp"
#include "lod/lod_march.hpp"
#include "lod/lod_surface.hpp"
#include "worldgen/chunk_generator.hpp"

#include <chrono>
#include <cmath>
#include <vector>

namespace VoxelEngine {

namespace {

struct ColumnContext {
    const uint8_t* biome_layers = nullptr;
    uint8_t underwater_layer = 0;
    const ChunkGenerator* generator = nullptr;
    int32_t* counter = nullptr;
};

// The vertical march's stride. The stack above it is ~16x this cost, so the
// stride is chosen for exactness, not speed: at 2 blocks the only miss the
// stride phase can produce is a detached cap thinner than the stride, which
// the bench measured as zero mismatches against find_surface_y over 512
// columns (tools/lod_sample_bench.cpp).
constexpr int32_t kSurfaceMarchStep = 2;

lod::SurfaceSample sample_column(const ColumnContext& ctx, int32_t x, int32_t z) {
    lod::SurfaceSample out;
    if (ctx.counter) ++(*ctx.counter);
    const ChunkGenerator::ShapedColumn shaped =
        ctx.generator->sample_shaped_column(x, z);
    const ChunkGenerator::ColumnSample& column = shaped.sample;
    const int32_t top = static_cast<int32_t>(
        std::ceil(column.height + shaped.band_outer));
    const int32_t bottom = static_cast<int32_t>(
        std::floor(column.height - shaped.band_outer));
    const lod::MarchResult march = lod::march_surface(
        top, bottom, kSurfaceMarchStep, [&](int32_t y) {
            return ctx.generator->sample_shaped_density(x, y, z, shaped) > 0.0f;
        });
    // find_surface_y's fallback, kept: a band that marched to nothing reports
    // the macro height rather than a hole.
    const int32_t surface =
        march.found ? march.y : static_cast<int32_t>(column.height);
    if (surface <= 0 || surface >= WORLD_HEIGHT_Y) {
        // Outside the world's vertical extent: a hole, never invented terrain.
        return out;
    }
    out.valid = true;
    out.height = static_cast<float>(surface);
    const bool flooded = column.water_level > 0.0f;
    if (flooded) {
        out.water = column.water_level;
        out.layer = ctx.underwater_layer;
    } else {
        out.water = lod::kNoWater;
        const size_t biome = static_cast<size_t>(column.biome);
        out.layer = ctx.biome_layers[biome];
    }
    return out;
}

} // namespace

// Runs on a pool thread. It reads only its own copies of the configuration (the
// params, the biome config and the layer table were copied in by the caller), so
// there is nothing to lock and nothing to race with a world edit: this task never
// touches chunk data at all, which is the point of the mode.
void LodGrid::build_tile(const std::shared_ptr<CompletedTile>& result) {
    const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();

    ChunkGenerator generator(terrain_params);
    generator.set_biome_config(biome_config);

    ColumnContext ctx;
    ctx.biome_layers = biome_layers;
    // `underwater_layer`, NOT `water_layer`: the flooded columns this names are
    // TERRAIN (a sea floor shallow enough that its floor quad is kept), and the
    // water block's layer is the LIQUID quad's own -- the one build_tile_mesh is
    // handed below. Handing them the same byte painted every shallow sea floor and
    // every shelf at a coastline with the water texture, which is the blue the far
    // field's shallows wore.
    ctx.underwater_layer = underwater_layer;
    ctx.generator = &generator;
    int32_t sampled = 0;
    ctx.counter = &sampled;

    const int32_t origin_x = result->tx * kTileBlocks;
    const int32_t origin_z = result->tz * kTileBlocks;
    // One column per world column, shared with every tile that wants it. A tile of
    // the outer level is ONE cell, so three of its four corners are repeats of a
    // neighbour's, and the occlusion ring below asks for four more nodes per node --
    // all of them its neighbours' own. Without the table a 27 km reach samples
    // 185,017 columns where 46,656 exist, and `sampled` counts the misses, so the
    // stats keep reporting the sampler's own work rather than everybody's asks.
    lod::SurfaceSampler raw = [&ctx](int32_t x, int32_t z) {
        return sample_column(ctx, x, z);
    };
    lod::NodeCache& cache = sink->cache;
    lod::SurfaceSampler sampler = [&cache, &raw](int32_t x, int32_t z) {
        return cache.get(x, z, raw);
    };
    // The far field's occlusion: how much lower this node sits than the four nodes a
    // spacing away from it, which are the neighbouring tiles' own corners. A node the
    // sampler refuses is a hole, not a wall, so it occludes nothing.
    const int32_t spacing = result->spacing;
    // One read of the ring answers both questions the mesh asks of a node -- how
    // occluded it is and which surface it is next to -- because they are the same four
    // nodes. A node the sampler refuses is a hole, not a wall: it occludes nothing and
    // it wears the node's own layer, so the mix cannot pull in a texture from outside
    // the world.
    lod::NodeSurfaceFn node_surface = [&cache, &raw, spacing](int32_t x, int32_t z) {
        const lod::SurfaceSample self = cache.get(x, z, raw);
        lod::NodeSurface out;
        if (!self.valid) return out;
        auto at = [&](int32_t nx, int32_t nz) {
            return cache.get(nx, nz, raw);
        };
        const lod::SurfaceSample north = at(x, z - spacing);
        const lod::SurfaceSample south = at(x, z + spacing);
        const lod::SurfaceSample east = at(x + spacing, z);
        const lod::SurfaceSample west = at(x - spacing, z);
        auto height_or = [&self](const lod::SurfaceSample& s) {
            return s.valid ? s.height : self.height;
        };
        out.ao = lod::concavity_shade(self.height, height_or(north), height_or(south),
                                      height_or(east), height_or(west), spacing);
        auto layer_or = [&self](const lod::SurfaceSample& s) {
            return s.valid ? s.layer : self.layer;
        };
        out.mix = lod::layer_mix(self.layer, layer_or(north), layer_or(south),
                                 layer_or(east), layer_or(west));
        return out;
    };
    result->mesh = lod::build_tile_mesh(origin_x, origin_z, kTileBlocks, result->spacing, sampler,
                                        water_layer, result->neighbour_spacing, node_surface);
    result->columns_sampled = sampled;
    result->build_ms = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - start)
                           .count();

    sink->columns_sampled.fetch_add(sampled, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(sink->mutex);
    sink->completed.push(std::move(*result));
}

} // namespace VoxelEngine
