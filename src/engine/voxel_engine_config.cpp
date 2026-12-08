// The controller's configuration surface that needs no engine: world metadata, the
// inventory, the dirty chunk flush, and the biome lookup the tools ask for. Kept apart
// from engine/voxel_engine_controller.cpp, which owns the lifecycle and the per-frame
// update.
//
// The reads of data/*.json and the seed-mismatch warning live in
// godot_bindings/voxel_engine_config_godot.cpp: both need `FileAccess` (an exported build
// keeps the data inside the .pck) and the second needs the engine's own string.

#include "engine/voxel_engine_controller.hpp"

#include "worldgen/biome_config.hpp"

#include <cmath>
#include <string>

namespace VoxelEngine {

void VoxelEngineController::save_world_metadata() {
    const TerrainParams& params = world_updater.get_terrain_params();
    chunk_world.save_world_metadata(params);
}

bool VoxelEngineController::world_metadata_exists() const {
    return chunk_world.world_metadata_exists();
}

void VoxelEngineController::save_inventory(const Inventory& inventory) {
    chunk_world.save_inventory(inventory);
}

bool VoxelEngineController::load_inventory(Inventory& inventory) {
    return chunk_world.load_inventory(inventory);
}

void VoxelEngineController::flush_dirty_chunks(bool wait_for_completion, double timeout_sec) {
    chunk_world.flush_dirty_chunks(wait_for_completion, timeout_sec);
}

std::unique_ptr<ChunkGenerator> VoxelEngineController::make_search_generator() {
    return world_updater.make_search_generator();
}

// An empty optional is "not found", which the binding still reports as found = false
// with the coordinates zeroed -- the same four keys it always wrote.
std::optional<farlands::Vec3i> VoxelEngineController::find_biome(farlands::StringView biome_name,
                                                               int32_t center_x, int32_t center_z,
                                                               int32_t max_radius_blocks) {
    // The name lookup wants a C string and a view is not one, so it is copied once here.
    const std::string name(biome_name);
    BiomeType target;
    if (!biome_from_name(name.c_str(), target)) {
        return std::nullopt;
    }
    int32_t out_x = 0;
    int32_t out_z = 0;
    float out_height = 0.0f;
    if (!world_updater.find_nearest_biome(target, center_x, center_z, max_radius_blocks, out_x,
                                          out_z, out_height)) {
        return std::nullopt;
    }
    return farlands::Vec3i{out_x, static_cast<int32_t>(std::round(out_height)), out_z};
}

} // namespace VoxelEngine
