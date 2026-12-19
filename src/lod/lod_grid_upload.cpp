// The far mode's upload half: a finished tile's geometry is kept, and the merge
// cluster it belongs to is rebuilt into the mesh that cluster's instance draws.
//
// Split out of lod_grid.cpp the way this repository asks (nothing above 500 lines,
// the original name keeping its subject), and the subject here is batched drawing:
// draw calls are what a far field costs in this engine, so how many instances exist
// is the whole of this file's job. Nothing here is a member's private business --
// the class declared it, so any translation unit can define it.
#include "lod/lod_grid.hpp"

#include <algorithm>
#include <queue>
#include <vector>

namespace VoxelEngine {

void LodGrid::drain_completed(int32_t max_uploads) {
    std::queue<CompletedTile> ready;
    {
        std::lock_guard<std::mutex> lock(sink->mutex);
        while (!sink->completed.empty()) {
            ready.push(std::move(sink->completed.front()));
            sink->completed.pop();
        }
    }
    int32_t uploaded = 0;
    while (!ready.empty()) {
        CompletedTile result = std::move(ready.front());
        ready.pop();
        auto it = tiles.find(tile_key(result.tx, result.tz));
        const bool stale = result.epoch != epoch || it == tiles.end() ||
                           it->second.spacing != result.spacing ||
                           it->second.request != result.request;
        stats.columns_sampled = sink->columns_sampled.load(std::memory_order_relaxed);
        if (stale) {
            ++stats.tiles_failed;
            continue;
        }
        if (uploaded >= max_uploads) {
            // Put it back rather than dropping it: it is a finished tile.
            std::lock_guard<std::mutex> lock(sink->mutex);
            sink->completed.push(std::move(result));
            break;
        }
        Tile& tile = it->second;
        tile.in_flight = false;
        if (result.mesh.vertices.empty()) {
            // An empty answer is FINAL, not a failure to retry (see Tile::settled in
            // the header): the sampler is a pure function of the configuration, so a
            // second pass finds the same hole -- and the tiles of a refused level,
            // which are the nearest ones, would otherwise be re-sampled every frame
            // and spend the build budget on themselves while the reach's own outer
            // rings never got built at all.
            tile.settled = true;
            ++stats.tiles_failed;
            continue;
        }

        ++uploaded;
        ++stats.uploads;
        ++stats.tiles_built;
        stats.last_build_ms = result.build_ms;
        // The tile's geometry is kept and its cluster's mesh is merged again
        // below: one draw call per cluster instead of one per tile.
        tile.raw = std::move(result.mesh);
        tile.quads = tile.raw.terrain_quads + tile.raw.water_quads;
        tile.has_mesh = true;
        if (static_cast<size_t>(tile.level) < buckets.size()) {
            buckets[static_cast<size_t>(tile.level)]
                .clusters[lod::lod_cluster_key(tile.level, tile.tx, tile.tz)]
                .dirty = true;
        }
    }
}

void LodGrid::rebuild_cluster(int32_t level, uint64_t cluster_key) {
    if (level < 0 || static_cast<size_t>(level) >= buckets.size()) return;
    Bucket& bucket = buckets[static_cast<size_t>(level)];
    const auto cluster_it = bucket.clusters.find(cluster_key);
    if (cluster_it == bucket.clusters.end()) return;
    Cluster& cluster = cluster_it->second;
    cluster.dirty = false;

    int32_t count = 0;
    int32_t quads = 0;
    int32_t tiles_in_cluster = 0;
    float min_x = 1.0e30f;
    float max_x = -1.0e30f;
    float min_z = 1.0e30f;
    float max_z = -1.0e30f;
    float min_y = 1.0e30f;
    float max_y = -1.0e30f;
    for (const uint64_t tile_map_key : cluster.tile_keys) {
        const auto tit = tiles.find(tile_map_key);
        if (tit == tiles.end()) continue;
        const Tile& tile = tit->second;
        if (tile.level != level || !tile.has_mesh || tile.raw.vertices.empty()) continue;
        count += static_cast<int32_t>(tile.raw.vertices.size());
        quads += tile.raw.terrain_quads + tile.raw.water_quads;
        ++tiles_in_cluster;
        min_x = std::min(min_x, tile.raw.min_x);
        max_x = std::max(max_x, tile.raw.max_x);
        min_z = std::min(min_z, tile.raw.min_z);
        max_z = std::max(max_z, tile.raw.max_z);
        min_y = std::min(min_y, tile.raw.min_y);
        max_y = std::max(max_y, tile.raw.max_y);
    }

    render::RenderDevice* device = render_device();
    if (device == nullptr) {
        // No world installed a device: nothing can be drawn, and inventing a mesh
        // nobody can free would be worse than drawing nothing.
        cluster.tiles = tiles_in_cluster;
        cluster.quads = quads;
        cluster.vertices = 0;
        return;
    }
    if (count == 0) {
        // Nothing of this cluster is wanted: hide the instance, and when no tile
        // claims the cluster at all, free its GPU side too — a walked-away reach
        // must not hold its meshes.
        if (cluster.instance().is_valid()) {
            device->set_drawable_visible(cluster.instance(), false);
        }
        if (cluster.tile_keys.empty()) {
            if (cluster.mesh().is_valid()) {
                if (cluster.instance().is_valid()) {
                    device->set_drawable_mesh(cluster.instance(), render::MeshHandle{});
                }
                device->destroy_mesh(cluster.mesh());
            }
            if (cluster.instance().is_valid()) {
                device->destroy_drawable(cluster.instance());
            }
            // Erased, not just emptied: `cluster` dangles from here on, so
            // nothing below may touch it.
            bucket.clusters.erase(cluster_it);
            return;
        }
        cluster.tiles = 0;
        cluster.quads = 0;
        cluster.vertices = 0;
        return;
    }

    // Four float streams, in the shape render::make_lod_surface declares, rather
    // than the engine's packed arrays: the device takes bytes plus a layout, so a
    // merge writes the same numbers and nothing here names an engine type. 44 bytes
    // a vertex and no index buffer -- the tiles are already triangle soup.
    std::vector<float> points;
    std::vector<float> colors;
    std::vector<float> uvs;
    std::vector<float> layers;
    points.reserve(static_cast<size_t>(count) * 3);
    colors.reserve(static_cast<size_t>(count) * 4);
    uvs.reserve(static_cast<size_t>(count) * 2);
    layers.reserve(static_cast<size_t>(count) * 2);
    for (const auto& [key, tile] : tiles) {
        if (tile.level != level || !tile.has_mesh || tile.raw.vertices.empty()) continue;
        for (const lod::LodVertex& v : tile.raw.vertices) {
            points.push_back(v.x);
            points.push_back(v.y);
            points.push_back(v.z);
            // The baked face constant rides in the vertex colour, so the shader has one
            // multiplier to apply and no normal to derive. Its alpha was the water flag
            // that UV2.y already carries, so it was dead -- the biome blend weight goes
            // there instead, and the vertex format does not grow a byte for it.
            colors.push_back(v.shade);
            colors.push_back(v.shade);
            colors.push_back(v.shade);
            colors.push_back(v.mix);
            uvs.push_back(v.u);
            uvs.push_back(v.v);
            // UV2: the pair a cell blends between and the water flag, in two floats.
            //   x = the cell's own layer, y = water + 2 * (the layer it blends toward)
            // Both parts are small exact integers, so a shader can take them apart again
            // and a cell's value survives interpolation -- which it has to, because a
            // layer index interpolated between two different layers would sample a
            // texture that is neither of them.
            layers.push_back(v.layer);
            layers.push_back(v.water + 2.0f * v.layer2);
        }
    }

    // One mesh per cluster, cleared and refilled rather than replaced: the
    // cluster's whole geometry is merged again each time any of its tiles
    // moves, so a new RID per merge is churn the engine then has to free on
    // the same frame.
    if (!cluster.mesh().is_valid()) {
        cluster.set_mesh(device->create_mesh());
    } else {
        device->clear_mesh(cluster.mesh());
    }
    render::VertexStream streams[render::kLodStreamCount];
    const render::SurfaceView surface_view = render::make_lod_surface(
        streams, points.data(), colors.data(), uvs.data(), layers.data(),
        static_cast<uint32_t>(count));
    const uint32_t surface = device->add_surface(cluster.mesh(), surface_view);
    if (presenter != nullptr) {
        // The device owns materials as ids; the presenter registers the engine's own
        // material with it and hands the id back (one map lookup per merge). An invalid
        // id means the scene has no material to register, and then the surface is drawn
        // with the device's own default rather than with something made up here.
        const render::MaterialId id = presenter->material_id(*device);
        if (id != render::kInvalidMaterial) {
            device->set_surface_material(cluster.mesh(), surface, id);
        }
    }

    // The cull box is the union of the geometry merged in, taken from the meshes
    // themselves rather than derived from the tile indices, so it cannot describe
    // somewhere the geometry is not. It goes on the mesh as well as the instance:
    // the mesh is the cluster's whole far field, drawn from exactly one drawable.
    const float box_min_y = min_y - 1.0f;
    const float box_size_y = std::max(max_y - min_y, 2.0f);
    const float box_size_x = std::max(max_x - min_x, 1.0f);
    const float box_size_z = std::max(max_z - min_z, 1.0f);
    render::Bounds bounds;
    bounds.center[0] = min_x + box_size_x * 0.5f;
    bounds.center[1] = box_min_y + box_size_y * 0.5f;
    bounds.center[2] = min_z + box_size_z * 0.5f;
    bounds.half_extents[0] = box_size_x * 0.5f;
    bounds.half_extents[1] = box_size_y * 0.5f;
    bounds.half_extents[2] = box_size_z * 0.5f;
    device->set_mesh_bounds(cluster.mesh(), bounds);

    if (!cluster.instance().is_valid()) {
        cluster.set_instance(device->create_drawable());
        device->set_drawable_cast_shadows(cluster.instance(), false);
        // The vertices are WORLD coordinates (see lod/lod_surface.hpp), so the
        // transform must stay identity. It was set to a tile origin here once, when
        // there was an instance per tile, which drew every tile but the first at
        // double its offset: a ring of tiles and exactly one of them visible.
        static constexpr float kIdentityTransform[16] = {
            1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        device->set_drawable_transform(cluster.instance(), kIdentityTransform);
    }
    // The scenario is the device's: it was set when the drawable was created, and a
    // world change re-points every drawable the device holds.
    device->set_drawable_mesh(cluster.instance(), cluster.mesh());
    device->set_drawable_bounds(cluster.instance(), bounds);
    device->set_drawable_visible(cluster.instance(), true);

    cluster.tiles = tiles_in_cluster;
    cluster.quads = quads;
    cluster.vertices = count;
}


} // namespace VoxelEngine
