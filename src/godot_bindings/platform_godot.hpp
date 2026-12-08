#pragma once

namespace VoxelEngine {

// Points farlands::active_platform() at the engine's file, directory, time and
// process calls, including res:// paths that live inside a .pck and therefore have
// no path on disk.
//
// Call it once, from initialize_chunk_module (src/godot_bindings/register_types.cpp),
// beside install_godot_log_sink() -- before any loader runs, because the block and
// item registries read their data files through the core's platform seam.
void install_godot_platform();

} // namespace VoxelEngine
