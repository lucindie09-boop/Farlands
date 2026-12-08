// The far mode's one demand on the scene it draws into: the camera's far plane has to
// reach the horizon the mode draws.
//
// Split out of lod_grid.cpp, which keeps the tiles, the build/upload pipeline and the
// per-frame update. The plane, and the value it had before the mode raised it, belong to
// the presenter (lod/lod_presenter.hpp): only the scene can read the plane it starts on,
// so both functions here are one call and the policy lives behind the seam.
#include "lod/lod_grid.hpp"

#include "lod/lod_tile_policy.hpp"

namespace VoxelEngine {

void LodGrid::push_camera_far() {
    if (presenter == nullptr) return;
    // The horizon plus one tile: the outermost ring's tiles are 256 blocks wide and
    // their far corners are the furthest geometry the mode draws, so a plane on the
    // horizon itself would clip the last ring's far half away.
    presenter->ensure_far_plane(
        static_cast<float>(get_outer_radius_blocks() + lod::kTileBlocks));
}

void LodGrid::restore_camera_far() {
    if (presenter == nullptr) return;
    presenter->restore_far_plane();
}

} // namespace VoxelEngine
