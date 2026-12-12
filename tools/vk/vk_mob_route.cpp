// V1's mob route: see vk_mob_route.hpp.

#include "tools/vk/vk_mob_route.hpp"

#include "pathfinding/block_class.hpp"
#include "pathfinding/nav_field.hpp"
#include "pathfinding/nav_types.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

// How far the field is allowed to look past the two ends. Twelve blocks is more than a chase
// ever needs at 20 Hz and small enough that one field costs a few hundred columns, not a ring.
constexpr int32_t kBoxMargin = 12;
constexpr int32_t kBoxMarginY = 6;
// A field's own bounds (`NavField::Limits`): a mob that has to walk further than this has lost
// its target anyway, and the call returns nothing rather than a route nobody will follow.
constexpr int32_t kMaxNodes = 4000;
constexpr float kMaxCost = 48.0f;
constexpr size_t kMaxWaypoints = 48;

} // namespace

bool tick_giveup(RouteGiveup& clock, float gap, bool chasing, const char** reason,
                 float& gained) {
    gained = 0.0f;
    // The refusal runs down whether or not the body is chasing: it is a memory of the wall, and
    // a body that gave up once is not immediately allowed to walk at it again.
    if (clock.refuse_ticks > 0) --clock.refuse_ticks;
    if (!chasing) {
        // Not chasing is a new attempt next time: the clock starts from wherever the body is.
        clock.start_gap = 0.0f;
        clock.best_gap = 0.0f;
        clock.stalled_ticks = 0;
        return false;
    }
    if (clock.best_gap <= 0.0f) {
        // The first tick of a route: that gap is the one progress is measured from.
        clock.start_gap = gap;
        clock.best_gap = gap;
        clock.stalled_ticks = 0;
        return false;
    }
    if (gap < clock.best_gap - kProgressBlocks) {
        clock.best_gap = gap;
        clock.stalled_ticks = 0;
        return false;
    }
    if (gap < clock.best_gap) clock.best_gap = gap;
    if (++clock.stalled_ticks < kGiveUpTicks) return false;

    // Three seconds at the same wall: the route goes with it, and the same head is refused.
    gained = clock.start_gap - clock.best_gap;
    clock.stalled_ticks = 0;
    clock.best_gap = 0.0f;
    clock.start_gap = 0.0f;
    clock.refuse_ticks = kRefuseTicks;
    ++clock.gave_up;
    if (reason != nullptr) *reason = "no progress in 3 s";
    return true;
}

VoxelEngine::nav::NavView::Sampler sampler_for(const VoxelEngine::ChunkMap& map) {
    // The game's one rule for what a block is to a body that walks: water is a liquid a body
    // may be in, lava is a wall, a slab is a surface. Nothing here re-decides it.
    return [&map](int32_t x, int32_t y, int32_t z) {
        return VoxelEngine::nav::classify_block(
            static_cast<VoxelEngine::BlockID>(map.get_block_world(x, y, z)));
    };
}

bool plan_route(const VoxelEngine::nav::NavView::Sampler& sampler, const farlands::Vec3& feet,
                const farlands::Vec3& goal, float body_height,
                std::vector<farlands::Vec3>& out) {
    out.clear();
    const VoxelEngine::nav::NavNode from{static_cast<int32_t>(std::floor(feet.x)),
                                         static_cast<int32_t>(std::floor(feet.y)),
                                         static_cast<int32_t>(std::floor(feet.z))};
    const VoxelEngine::nav::NavNode to{static_cast<int32_t>(std::floor(goal.x)),
                                       static_cast<int32_t>(std::floor(goal.y)),
                                       static_cast<int32_t>(std::floor(goal.z))};

    VoxelEngine::nav::NavBox box;
    box.min_x = std::min(from.x, to.x) - kBoxMargin;
    box.max_x = std::max(from.x, to.x) + kBoxMargin;
    box.min_z = std::min(from.z, to.z) - kBoxMargin;
    box.max_z = std::max(from.z, to.z) + kBoxMargin;
    box.min_y = std::max(0, std::min(from.y, to.y) - kBoxMarginY);
    box.max_y = std::min(VoxelEngine::WORLD_HEIGHT_Y - 1,
                         std::max(from.y, to.y) + kBoxMarginY);

    VoxelEngine::nav::NavCosts costs;
    costs.body_height = body_height;
    const VoxelEngine::nav::NavView view(box, sampler, costs);

    VoxelEngine::nav::NavField field;
    VoxelEngine::nav::NavField::Limits limits;
    limits.max_nodes = kMaxNodes;
    limits.max_cost = kMaxCost;
    if (!field.build(view, costs, to, box, limits)) return false;
    if (!field.contains(from)) return false;

    std::vector<VoxelEngine::nav::NavNode> cells;
    if (field.route(from, kMaxWaypoints, cells) == 0) return false;
    out.reserve(cells.size());
    for (const VoxelEngine::nav::NavNode& cell : cells) {
        // Two nodes of one column share a support cell (a step up and back down inside it), and
        // a waypoint walked to twice is a body that stops twice. The first one is the step.
        if (!out.empty()) {
            const farlands::Vec3& last = out.back();
            if (static_cast<int32_t>(std::floor(last.x)) == cell.x &&
                static_cast<int32_t>(std::floor(last.y)) == cell.y + 1 &&
                static_cast<int32_t>(std::floor(last.z)) == cell.z) {
                continue;
            }
        }
        // A support cell's top is where the feet rest: its own cell index plus one, which is
        // the height `PlayerSim` puts a body at on top of a block, and the centre of the cell in
        // x and z (cell -2 spans -2.0 .. -1.0, so its centre is -1.5, not -2.5).
        out.push_back(farlands::Vec3{static_cast<float>(cell.x) + 0.5f,
                                     static_cast<float>(cell.y + 1),
                                     static_cast<float>(cell.z) + 0.5f});
    }
    return true;
}

} // namespace detail
} // namespace vk1
