// The streaming LOD tiers, in one place: see vk_stream.hpp's declaration.
//
// The values are the game's own: `Main.tscn` sets `lod_distance = 6`, and the other
// three are the mesh manager's defaults (`lod_detail_level 0.5`, `far_lod_distance
// 16`, `far_lod_detail_level 0.25`). Past 6 chunks a chunk is meshed at the mid
// detail level, past 16 at the far one, and every reduced chunk is merged into one
// region surface -- 4x4 chunks at the mid tier, 8x8 at the far one.
//
// V1 ran with all four at zero, and `lod_distance = 0` makes the manager answer a
// detail level of 1.0 for every chunk (`mesh_manager_lifecycle.cpp`), so no chunk
// was ever reduced and no region was ever built: 1,291 full-detail draws and 2.86 M
// triangles at rd 32 against the game's 229 draws and 1.40 M (docs/godot-baseline.md).
//
// They are set on the updater rather than the mesh manager because the updater owns
// them: it pushes all four to the manager whenever the player's chunk changes
// (`world_updater.cpp:122-125`), which the first tick already is.

#include "tools/vk/vk_stream.hpp"

#include "mesh/mesh_manager.hpp"
#include "world/world_updater.hpp"

namespace vk1 {
namespace detail {

void apply_game_lod(VoxelEngine::MeshManager& mesh, VoxelEngine::WorldUpdater& updater,
                    int32_t render_distance) {
    mesh.set_mesh_render_distance(render_distance);
    updater.set_lod_distance(6);
    updater.set_lod_detail_level(0.5f);
    updater.set_far_lod_distance(16);
    updater.set_far_lod_detail_level(0.25f);
}

} // namespace detail
} // namespace vk1
