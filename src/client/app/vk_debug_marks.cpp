// The chunk lattice and the body boxes: see vk_debug_marks.hpp. The geometry is
// `src/render/debug_marks.hpp`'s; this file only colours it and says what it drew.

#include "src/client/app/vk_debug_marks.hpp"

#include "core/chunk_coords.hpp"
#include "render/debug_marks.hpp"
#include "src/client/makers/vk_block_tools.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "engine/mobs/nav_trace.hpp"
#include "src/client/render/vk_ghost.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/player/vk_paste.hpp"
#include "src/client/player/vk_pose_tools.hpp"
#include "src/client/render/vk_scene.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// The lattice's own colour: a cold blue, which is not a colour any block in the world has.
constexpr float kBorderColour[3] = {0.35f, 0.85f, 1.0f};
// A body's box: the game's own red, so a hitbox reads as a mark and not as a block.
constexpr float kHitboxColour[3] = {1.0f, 0.35f, 0.35f};
// The nav trail's amber: the paste ghost is cyan, a hitbox is red and the chunk lattice is
// cold blue, so a fourth trace colour has to be one no mark above takes.
constexpr float kTrailColour[3] = {1.0f, 0.72f, 0.25f};

} // namespace

void draw_debug_marks(Overlay& overlay, const Camera& camera, const MobSim& mobs, bool borders,
                      bool hitboxes, const PasteScript* paste) {
    // The paste's ghost is not a debug mark: it is the preview of a write the player asked for,
    // so it draws whether or not this run asked for the two debug overlays.
    if (paste != nullptr) draw_paste_ghost(overlay, *paste);
    // The wand's ghost is the same kind of mark: a plan the player is holding, drawn from the
    // anchor to the place or the cancel. It draws nothing while the wand has no plan.
    draw_wand_tool(overlay);
    // The nav trace is fed every frame, whatever the two flags say: its printed line is about the
    // run, and a run that never asked for a box still wants it. Only the drawing waits for a flag.
    nav_trace::frame(mobs);
    if (!borders && !hitboxes) return;
    // The trail the sim keeps (`nav_trace::trail_cells`, newest first): one amber wire box a
    // cell, the same cells the engine used to draw itself before the overlay stayed client-side.
    for (const VoxelEngine::nav_trace::TrailCell& cell : nav_trace::trail_cells()) {
        draw_cell_ghost(overlay, cell.x, cell.y, cell.z, cell.x, cell.y, cell.z, kTrailColour);
    }
    // The line is printed when what it counts changes: the first frame draws no chunks and no
    // bodies, and a run that spawns a mob later should say so rather than keep the first answer.
    static int32_t reported_boxes = -1;
    static int32_t reported_bodies = -1;
    static int32_t reported_alive = -1;
    int32_t boxes = 0;
    int32_t bodies = 0;

    if (borders) {
        // The lattice around the camera's own cell, from sixteen blocks below the eye to sixteen
        // above: one box a cell, so the borders are countable rather than implied.
        VoxelEngine::debug_marks::Box lattice[(2 * kBorderRadiusChunks + 1) *
                                              (2 * kBorderRadiusChunks + 1)];
        const int32_t count = VoxelEngine::debug_marks::chunk_boxes(
            camera.x, camera.z, kBorderRadiusChunks, VoxelEngine::CHUNK_WIDTH,
            camera.y - kBorderReachY, camera.y + kBorderReachY, lattice,
            static_cast<int32_t>(sizeof(lattice) / sizeof(lattice[0])));
        for (int32_t i = 0; i < count; ++i) {
            overlay.add_box_outline(lattice[i].min, lattice[i].max, kBorderColour);
        }
        boxes = count;
    }

    if (hitboxes) {
        // The player's own box, from the eye down to the feet, and then one box a live body.
        const farlands::Vec3 player_feet{camera.x, camera.y - 1.62f, camera.z};
        const VoxelEngine::debug_marks::Box player =
            VoxelEngine::debug_marks::body_box(player_feet);
        overlay.add_box_outline(player.min, player.max, kHitboxColour);
        ++bodies;
        // The rig's five pivots, drawn with the boxes they belong to: the game's
        // `pose_pivot_marker.gdshader` marks the same five points on the player's rig.
        draw_pose_markers(overlay, player_feet, static_cast<double>(camera.yaw));
        // Every live body, in spawn order: the crowd's own count is what the loop walks.
        const int32_t alive = mobs.alive_count();
        for (int32_t i = 0; i < alive; ++i) {
            const VoxelEngine::debug_marks::Box body =
                VoxelEngine::debug_marks::body_box(mobs.body_feet(i));
            overlay.add_box_outline(body.min, body.max, kHitboxColour);
            ++bodies;
        }
    }

    if (boxes != reported_boxes || bodies != reported_bodies ||
        mobs.alive_count() != reported_alive) {
        reported_boxes = boxes;
        reported_bodies = bodies;
        reported_alive = mobs.alive_count();
        std::printf("[v1] marks: %d chunk boxes (radius %d), %d hitboxes (player and %d of %d "
                    "bodies alive)\n",
                    boxes, kBorderRadiusChunks, bodies, bodies > 0 ? bodies - 1 : 0,
                    mobs.alive_count());
        std::fflush(stdout);
    }
}

} // namespace detail
} // namespace vk1
