#include "pathfinding/nav_view.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine {
namespace nav {

namespace {
// How far below the scan start a column is allowed to look before it is
// reported as a hole. Deep enough for a cliff face inside the window, shallow
// enough that a void column never costs a full-column walk.
constexpr int32_t kMaxColumnScan = 64;
// Above the scan start, only the clearance check looks, and it reaches just over
// one body height from the surface it stands on.
constexpr int32_t kClearanceReach = 4;
} // namespace

void NavView::load_buffer(int32_t x, int32_t z, int32_t lowest, int32_t highest) const {
    buffer_x_ = x;
    buffer_z_ = z;
    buffer_lo_ = lowest;
    buffer_hi_ = highest;
    if (highest < lowest) return;
    buffer_.resize(static_cast<size_t>(highest - lowest) + 1);
    reader_(x, z, lowest, highest, buffer_.data());
}

const NavView::Column* NavView::column(int32_t x, int32_t z, int32_t hint_y) const {
    // An agent can only have ARRIVED from a surface within max_rise of its own, so the scan starts
    // just above that and walks down to the ground.
    const int32_t rise = static_cast<int32_t>(std::ceil(costs_.max_rise));
    const int32_t hint = std::clamp(hint_y, box_.min_y, box_.max_y);
    return column_from_start(x, z, std::min(box_.max_y, hint + rise + 1), hint);
}

const NavView::Column* NavView::column_at_feet(int32_t x, int32_t z, int32_t feet_y) const {
    const int32_t feet = std::clamp(feet_y, box_.min_y, box_.max_y);
    return column_from_start(x, z, feet, feet);
}

const NavView::Column* NavView::column_from_start(int32_t x, int32_t z, int32_t start_y,
                                                 int32_t hint_y) const {
    const uint64_t key = node_key(x, start_y, z);
    const auto it = columns_.find(key);
    if (it != columns_.end()) return &it->second;
    Column col = compute_column(x, z, start_y, hint_y);
    const auto [inserted, _] = columns_.emplace(key, col);
    (void)_;
    return &inserted->second;
}

NavView::Column NavView::compute_column(int32_t x, int32_t z, int32_t start_y,
                                        int32_t hint_y) const {
    Column col;
    ++columns_resolved_;

    const int32_t start = std::clamp(start_y, box_.min_y, box_.max_y);
    const int32_t lowest = std::max(box_.min_y, start - kMaxColumnScan);

    // One ranged read covers the whole walk plus the clearance check above it, so
    // the scan below costs no further map locks. Cells the buffer does not hold
    // (a clearance check for a column resolved earlier) still go through the
    // sampler, so this is a pure optimisation.
    if (reader_) {
        load_buffer(x, z, lowest, std::min(box_.max_y, start + kClearanceReach));
    }

    // The top of a collision too thin to be a surface in its own right. The agent
    // still walks over it, so the surface it ends up on is never *below* this:
    // reporting the ground under a sub-block detail instead would leave that
    // detail inside the agent's body, and the column would read as blocked. That
    // is exactly how a 1/16-high block like gravel_path turned every path in the
    // world into an obstacle.
    float raised_top = -1.0f;
    int32_t raised_cell = 0;

    bool liquid_passed = false;
    // A hazardous liquid above rules out floating on nicer liquid under it: lava over water is
    // not a place to be, and the cell that refuses the column is the one just passed.
    bool hazard_passed = false;
    for (int32_t y = start; y >= lowest; --y) {
        const Cell c = sampler_(x, y, z);
        switch (c.cls) {
            case CellClass::Unknown:
                col.unknown = true;
                return col;
            case CellClass::Air:
                break;
            case CellClass::Liquid: {
                // NO body space is needed over a liquid: the body floats at its top, so the
                // surface a swimmer's feet ride at is the liquid's own top cell, and the column is
                // somewhere a route may cross. Descending to the floor instead -- which is all
                // that could be done before the walker had a swim -- put every crossing at the
                // bottom of the pond, where the way out is a climb the planner refuses, so a
                // goblin took a thirteen-block ring around a two-block puddle.
                if (c.wade && !hazard_passed) {
                    const float top = static_cast<float>(y) + 1.0f;
                    if (body_fits(x, z, top)) {
                        col.found = true;
                        col.surface_cell = y;
                        col.surface_top = top;
                        col.liquid = true;
                        col.wade = true;
                        col.clearance = true;
                        return col;
                    }
                    // Water with no room over it (a ceiling a body does not fit under) is not a
                    // place to be, and it is not a gap either: keep descending and report the
                    // submerged floor it ends on, which the planner refuses.
                }
                // Liquid does not support the body: keep descending to the
                // floor, but remember that the feet will be submerged.
                hazard_passed = hazard_passed || !c.wade;
                liquid_passed = true;
                break;
            }
            case CellClass::Partial:
            case CellClass::Solid: {
                const float block_top = static_cast<float>(y) + c.hi;
                if (c.hi < costs_.min_stand_top) {
                    // Thinner than anything an agent stands on by itself (a decal,
                    // a lip). Keep looking down for real ground, but remember it.
                    if (block_top > raised_top) {
                        raised_top = block_top;
                        raised_cell = y;
                    }
                    break;
                }
                const bool raised = raised_top > block_top;
                const float top = raised ? raised_top : block_top;
                // A standable surface the body could not STEP to from where it is is an OVERHANG
                // over it, not its floor. The scan starts one step-up above the feet, so a slab
                // roof with 1.5 of headroom resolved to the top of the roof -- every body was put
                // on top of it, the step up to it was refused, and a corridor a body fits through
                // read as a wall at every height. Keep descending to the surface it stands on; a
                // thin detail remembered above the overhang goes with it.
                if (top > static_cast<float>(hint_y) + costs_.max_rise + costs_.epsilon &&
                    body_fits(x, z, static_cast<float>(hint_y))) {
                    raised_top = -1.0f;
                    raised_cell = 0;
                    break;
                }
                col.found = true;
                col.surface_cell = raised ? raised_cell : y;
                col.surface_top = top;
                col.liquid = liquid_passed;
                col.clearance = body_fits(x, z, col.surface_top);
                return col;
            }
        }
    }

    // A column with no floor under it still remembers the liquid it descended through. Liquid
    // does not support the body, so a pool over nothing reads as unfound -- and an unfound
    // column is a GAP, which is how a channel of lava over unloaded or empty ground came out as
    // something a route could hop across. `liquid` is what it is: this is not dry ground either
    // way, and the planner's own usable test refuses it.
    col.liquid = liquid_passed;

    // Nothing but sub-block detail in the whole scan: the agent stands on the
    // highest of it, which is what an unloaded-thin-platform or a lone decal
    // over a void amounts to.
    if (raised_top > static_cast<float>(lowest)) {
        col.found = true;
        col.surface_cell = raised_cell;
        col.surface_top = raised_top;
        col.liquid = liquid_passed;
        col.clearance = body_fits(x, z, raised_top);
    }
    return col;
}

bool NavView::body_fits(int32_t x, int32_t z, float stand_top) const {
    const float body_lo = stand_top;
    const float body_hi = stand_top + costs_.body_height;
    const int32_t y0 = static_cast<int32_t>(std::floor(body_lo));
    const int32_t y1 = static_cast<int32_t>(std::floor(body_hi - costs_.epsilon));
    for (int32_t y = y0; y <= y1; ++y) {
        if (y > box_.max_y) break;  // sky above the window
        const Cell c = sample(x, y, z);
        if (c.cls == CellClass::Unknown) return false;
        if (!c.blocks_body()) continue;
        const float lo = static_cast<float>(y) + c.lo;
        const float hi = static_cast<float>(y) + c.hi;
        if (lo < body_hi - costs_.epsilon && hi > body_lo + costs_.epsilon) return false;
    }
    return true;
}

} // namespace nav
} // namespace VoxelEngine
