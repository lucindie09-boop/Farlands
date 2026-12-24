#ifndef FARLANDS_VK_MOBS_HELD_HPP
#define FARLANDS_VK_MOBS_HELD_HPP

// -----------------------------------------------------------------------------
// The thing in a mob's hand, seated once.
//
// `PlayerModel::seat` (ported in `render/player_grip.hpp`) turns an item's own voxel mesh into a
// child of the arm node: it fits the mesh inside the arm's box, picks the grip point and the turn,
// and what is left is a handful of triangles in the ARM's frame. All of that depends only on the
// model, which hand it is and which item -- never on the body or the frame -- yet the draw used to
// repeat it for every body every frame, `build_box_mesh`'s allocations and a `std::string` from
// `pose_name` included. A crowd of 500 carrying goblins paid that 500 times a frame.
//
// This is the answer kept instead: one `HeldSeat` a (model, arm, item), its triangles already
// scaled, turned and gripped into the arm part's own frame. A frame then only applies the arm's
// rigid transform -- which is what the body's swing and facing do -- so the per-body cost is the
// `apply` it always had and nothing else.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/obj_model.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {

struct HeldTriangle {
    // The arm part's own frame, pivot included: `arm_matrix` takes these to the world unmodified.
    farlands::Vec3 a;
    farlands::Vec3 b;
    farlands::Vec3 c;
    // The outward unit normal in the same frame. The arm's turn rotates it, and the shade is read
    // from the turned normal per body, because a swing changes which way the item's faces point.
    farlands::Vec3 normal;
    float uv[3][2] = {};
};

struct HeldSeat {
    size_t model_index = 0;
    int32_t arm_ordinal = -1;
    int32_t item_id = -1;
    // The block texture array's layer this item samples, or -1 when it has none (the flat overlay
    // then, which draws one colour a triangle).
    int32_t hand_layer = -1;
    // The instanced rest mesh these triangles were registered as (`SkinPass::register_mob_mesh`):
    // -2 not asked yet, -1 the pass could not take them (the streamed/overlay path then).
    int32_t mesh = -2;
    // Empty when the item has no mesh to seat, which is not an error: nothing is drawn.
    std::vector<HeldTriangle> triangles;
};

// Builds the seat for `item_id` on the arm part `arm_part`. The caller keys the result by
// (model_index, arm_ordinal, item_id) and reuses it for the run.
[[nodiscard]] HeldSeat build_held_seat(const VoxelEngine::obj::Part& arm_part, size_t model_index,
                                       int32_t arm_ordinal, int32_t item_id);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOBS_HELD_HPP
