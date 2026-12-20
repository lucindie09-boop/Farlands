#ifndef FARLANDS_FAR2_LOD_HPP
#define FARLANDS_FAR2_LOD_HPP

// The fourth LOD tier's startup configuration, process-wide like
// MeshBuilder's merge probe: set once before streaming, read by
// MeshManager::compute_chunk_detail_level on every rebuild decision.
//
// A distance at or below the far tier's (far_lod_distance, 16) disables the
// tier, as does a detail level that is not below the far tier's
// (far_lod_detail_level, 0.25): the check lives in
// mesh_manager_lifecycle.cpp so a misconfigured pair can never produce a
// tier finer than the one it replaces.
//
// Plain variables, not atomics: every reader and writer is the main thread
// (the LOD sweeps, the rebuild pop and the region cull report all run there;
// workers receive their detail level in the build task).

namespace VoxelEngine {

inline int32_t far2_lod_distance = 0;
inline float far2_lod_detail_level = 0.125f;

inline void set_far2_lod(int32_t distance, float detail) {
    far2_lod_distance = distance;
    far2_lod_detail_level = detail;
}

} // namespace VoxelEngine

#endif // FARLANDS_FAR2_LOD_HPP
