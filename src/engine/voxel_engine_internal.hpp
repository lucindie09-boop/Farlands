#ifndef FARLANDS_VOXEL_ENGINE_INTERNAL_HPP
#define FARLANDS_VOXEL_ENGINE_INTERNAL_HPP

// What the engine controller's translation units share and no caller outside
// them should see. Declarations only: the definition lives in
// voxel_engine_config.cpp, which already owns every read of `res://data/*`.

namespace VoxelEngine {

// Loads the block shapes and then the block table into the registry, once per
// process, falling back to the built-in blocks when the definitions do not load.
//
// The engine reads the bytes here because an exported build keeps `data/*.json`
// inside the .pck, where a plain file read cannot reach them; the loaders
// themselves are engine-free and walk the text (core/json_file.hpp).
void bootstrap_block_registry();

} // namespace VoxelEngine

#endif // FARLANDS_VOXEL_ENGINE_INTERNAL_HPP
