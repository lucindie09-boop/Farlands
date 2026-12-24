#include "godot_bindings/goblin.hpp"

#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/goblin_config.hpp"
#include "godot_bindings/goblin_internal.hpp"

using namespace godot;
using namespace goblin_cfg;

// The questions a body asks the world, and the places it picks in it.
//
// Every probe here goes through the same predicates the sim's own movement does -- the collision
// resolver for a step, `is_solid_at`/`is_liquid_at` for a cell -- so a walker and the physics can
// never disagree about what a wall, a floor or a pond is. The step probe is half a pace at feet
// height because the sim climbs 0.6 by itself; the climb probe asks the SAME box one block up,
// which is how a slab, a stair and a full block all answer as they collide rather than by id.

namespace {

// The script's own `BODY`: the step probe is solved as a player's box, not the goblin's shorter one.
Vector3 probe_box() {
    return Vector3(static_cast<real_t>(kProbeBodyWidth), static_cast<real_t>(kProbeBodyHeight),
                   static_cast<real_t>(kProbeBodyWidth));
}

} // namespace

double Goblin::eye_height() const {
    if (sim_.valid()) return sim_.get_eye_height();
    return 1.4;
}

Vector3 Goblin::flat(const Vector3& cell, const Vector3& feet) const {
    return Vector3(cell.x + 0.5f - feet.x, 0.0f, cell.z + 0.5f - feet.z);
}

bool Goblin::has_floor(const Vector3& cell, const Vector3& feet) {
    if (!sim_.valid()) return true;
    return sim_.is_solid_at(static_cast<int32_t>(cell.x), goblin::floori(feet.y) - 1,
                             static_cast<int32_t>(cell.z));
}

bool Goblin::has_floor_under(const Vector3& cell) {
    if (!sim_.valid()) return true;
    return sim_.is_solid_at(static_cast<int32_t>(cell.x), goblin::floori(cell.y),
                             static_cast<int32_t>(cell.z));
}

// Is this route cell a STEP UP: one block above the feet? Route cells are BLOCK cells -- the block a
// body stands on, one under its feet -- so a level move is a cell one below the feet and a rise is a
// cell at the feet's own level.
bool Goblin::steps_up(const Vector3& cell, const Vector3& feet) const {
    return goblin::floori(cell.y) == goblin::floori(feet.y);
}

// The cell's own standing height (cell.y + 1.0) more than half a block below the feet: a move the
// plan made on purpose, and walking off its lip is what it means.
bool Goblin::_steps_down(const Vector3& cell, const Vector3& feet) const {
    return static_cast<double>(cell.y) + 1.0 < static_cast<double>(feet.y) - 0.5;
}

bool Goblin::_route_level_ok(const Vector3& cell, const Vector3& feet) const {
    // A drop up to `max_drop` is a move the planner makes; a rise is at most one block
    // (`max_rise`), so the test is not symmetric. A waypoint blocks above the feet is never
    // a legal next cell, and reading it as level is how a body that fell off its route kept
    // walking at a waypoint it could not reach.
    const double rise = (static_cast<double>(cell.y) + 1.0) - static_cast<double>(feet.y);
    return rise <= kRouteRiseSlack && rise >= -kRouteLevelSlack;
}

bool Goblin::blocked(const Vector3& dir, const Vector3& feet, double reach) const {
    if (chunk_node_ == nullptr) return false;
    const Vector3 motion = Vector3(dir.x, 0.0f, dir.z) * static_cast<real_t>(reach);
    const Dictionary res = chunks_ != nullptr
        ? chunks_->resolve_voxel_collision(feet, motion, probe_box())
        : Dictionary(chunk_node_->call("resolve_voxel_collision", feet, motion, probe_box()));
    return static_cast<bool>(res.get("collided_x", false)) ||
           static_cast<bool>(res.get("collided_z", false));
}

// Can it step up onto whatever is in front? A one-block step is a jump the body can make; anything
// taller is a wall. The body is asked about the space one block up.
bool Goblin::climbable(const Vector3& dir, const Vector3& feet) const {
    if (chunk_node_ == nullptr) return false;
    const Vector3 up = feet + Vector3(0, 1, 0);
    const Vector3 motion = Vector3(dir.x, 0.0f, dir.z) * static_cast<real_t>(kStepProbe);
    const Dictionary res = chunks_ != nullptr
        ? chunks_->resolve_voxel_collision(up, motion, probe_box())
        : Dictionary(chunk_node_->call("resolve_voxel_collision", up, motion, probe_box()));
    return !(static_cast<bool>(res.get("collided_x", false)) ||
             static_cast<bool>(res.get("collided_z", false)));
}

// Would the body still be STANDING a half pace that way? A slide walks along ground, so a half that
// walks off a drop is not a way round the corner -- it is a body that falls. `on_floor` is the
// resolver's own answer, so this cannot disagree with what the sim does next tick. A step DOWN
// counts: the probe is taken from where the pace ends and asks whether the body would land within
// the drop it may take.
bool Goblin::stands_after(const Vector3& dir, const Vector3& feet, double reach) const {
    if (chunk_node_ == nullptr) return true;
    const Vector3 ahead = feet + Vector3(dir.x, 0.0f, dir.z) * static_cast<real_t>(reach);
    const Vector3 down(0, static_cast<real_t>(-kFallProbe), 0);
    const Dictionary landed = chunks_ != nullptr
        ? chunks_->resolve_voxel_collision(ahead, down, probe_box())
        : Dictionary(chunk_node_->call("resolve_voxel_collision", ahead, down, probe_box()));
    return static_cast<bool>(landed.get("on_floor", true));
}

// The cell this body is STANDING ON rather than merely inside: its own when that column has a floor
// at its feet, and otherwise the nearest neighbour whose floor is under the box -- which is the cell
// carrying it. A body at the edge of a lip is the second case, and a plan asked from the hole column
// starts on the pit floor.
Vector3 Goblin::_standing_cell(const Vector3& feet) {
    const Vector3 own(std::floor(feet.x), feet.y, std::floor(feet.z));
    if (has_floor(own, feet)) return own;
    Vector3 best = own;
    double best_distance = static_cast<double>(kInf);
    for (int32_t dx = -1; dx <= 1; ++dx) {
        for (int32_t dz = -1; dz <= 1; ++dz) {
            if (dx == 0 && dz == 0) continue;
            const Vector3 cell = own + Vector3(static_cast<real_t>(dx), 0.0f,
                                               static_cast<real_t>(dz));
            if (!has_floor(cell, feet)) continue;
            const double distance = std::sqrt(
                std::pow(static_cast<double>(cell.x) + 0.5 - static_cast<double>(feet.x), 2.0) +
                std::pow(static_cast<double>(cell.z) + 0.5 - static_cast<double>(feet.z), 2.0));
            if (distance < best_distance) {
                best_distance = distance;
                best = cell;
            }
        }
    }
    return best;
}

bool Goblin::wet_cell(const Vector3& cell) {
    if (!sim_.valid()) return false;
    return sim_.is_liquid_at(goblin::floori(cell.x), goblin::floori(cell.y),
                              goblin::floori(cell.z));
}

// The top of the liquid the body is floating in, as a feet height: the cells above its own feet are
// scanned up while they are liquid, so a pond's surface is one past its last full cell and a body
// bobbing above it still has a surface to be measured from.
double Goblin::water_top(const Vector3& feet) {
    if (!sim_.valid()) return feet.y;
    const int32_t x = goblin::floori(feet.x);
    const int32_t z = goblin::floori(feet.z);
    int32_t y = goblin::floori(feet.y);
    const int32_t limit = goblin::floori(feet.y) + 3;
    double top = feet.y;
    while (y <= limit && sim_.is_liquid_at(x, y, z)) {
        top = static_cast<double>(y) + 1.0;
        y += 1;
    }
    return std::max(top, static_cast<double>(feet.y));
}

// The feet cell of a column it could stand on and be dry in, on one of three levels: the body's own,
// one ABOVE (a shore it has to climb over a lip to reach) and one below. Empty and not liquid in the
// feet cell, not liquid over the head, and solid underneath. `top` is the water's own surface, and a
// stand above it is refused: that is the one climb the swim cannot make.
Vector3 Goblin::dry_stand(int32_t x, int32_t cy, int32_t z, double top) {
    if (!sim_.valid()) return Vector3(0, 0, 0);
    const int32_t levels[3] = {cy, cy + 1, cy - 1};
    for (int32_t ly : levels) {
        if (static_cast<double>(ly) > top + 0.01) continue;
        if (sim_.is_solid_at(x, ly, z) || sim_.is_liquid_at(x, ly, z)) continue;
        if (sim_.is_liquid_at(x, ly + 1, z)) continue;
        if (!sim_.is_solid_at(x, ly - 1, z)) continue;
        return Vector3(static_cast<real_t>(x), static_cast<real_t>(ly), static_cast<real_t>(z));
    }
    return Vector3(0, 0, 0);
}

// The nearest column of dry, standable ground around the body, or ZERO. It rings out from the body's
// own column so a goblin at the edge of a pond swims the short way, and only a shore at or below the
// water's own TOP counts: the lift that carries a body over a rim exists only while it is still in
// the liquid.
Vector3 Goblin::shore_from(const Vector3& feet) {
    const int32_t cx = goblin::floori(feet.x);
    const int32_t cy = goblin::floori(feet.y);
    const int32_t cz = goblin::floori(feet.z);
    const double top = water_top(feet);
    for (int32_t radius = 1; radius <= kShoreReach; ++radius) {
        for (int32_t dz = -radius; dz <= radius; ++dz) {
            for (int32_t dx = -radius; dx <= radius; ++dx) {
                // The ring, not the square: a column found last round is not looked for again.
                if (std::max(std::abs(dx), std::abs(dz)) != radius) continue;
                const Vector3 stand = dry_stand(cx + dx, cy, cz + dz, top);
                if (stand != Vector3(0, 0, 0)) return stand;
            }
        }
    }
    return Vector3(0, 0, 0);
}

// The standable cell in one column, scanning from eight above the goblin's feet down to eight below
// them. `dry_stand` asks the same question in a three-cell window around a hint, which is right for
// a waypoint the body is standing beside and wrong for a run-away aimed eight blocks out.
Vector3 Goblin::_stand_over(int32_t x, int32_t z, double feet_y) {
    if (!sim_.valid()) return Vector3(0, 0, 0);
    const int32_t start = static_cast<int32_t>(feet_y) + static_cast<int32_t>(kStrollUp) + 4;
    const int32_t stop = static_cast<int32_t>(feet_y) - kFleeScanDown;
    for (int32_t ly = start; ly > stop; --ly) {
        if (sim_.is_solid_at(x, ly, z) || sim_.is_liquid_at(x, ly, z)) continue;
        if (sim_.is_liquid_at(x, ly + 1, z)) continue;
        if (!sim_.is_solid_at(x, ly - 1, z)) continue;
        return Vector3(static_cast<real_t>(x) + 0.5f, static_cast<real_t>(ly),
                       static_cast<real_t>(z) + 0.5f);
    }
    return Vector3(0, 0, 0);
}

// Whether it can see the player from where it stands: the engine's own block ray from its eyes to
// theirs, and nothing solid between. The same ray the player's own picking and punching use.
bool Goblin::sees(const Vector3& feet, const Vector3& enemy_at) const {
    if (chunk_node_ == nullptr) return true;
    const Vector3 eye = feet + Vector3(0.0f, static_cast<real_t>(eye_height()), 0.0f);
    const Vector3 face =
        enemy_at + Vector3(0.0f, static_cast<real_t>(kPlayerEyeHeight), 0.0f);
    const Vector3 to = face - eye;
    const double reach = to.length();
    if (reach < 0.01) return true;
    const Vector3 direction = to / static_cast<real_t>(reach);
    const Dictionary hit = chunks_ != nullptr
        ? chunks_->raycast(eye, direction, static_cast<float>(reach))
        : Dictionary(chunk_node_->call("raycast", eye, direction, static_cast<float>(reach)));
    if (!static_cast<bool>(hit.get("success", false))) return true;
    // A hit at the far end is the face it was aimed at; anything earlier is a wall.
    const Vector3 point = hit.get("hit_point", eye);
    return eye.distance_to(point) >= reach - 0.1;
}

// A wish straight at a point, with no route behind it: the pace before a blow, and the only walking
// a body does without the planner's help.
void Goblin::step_at(const Vector3& feet, const Vector3& target) {
    const Vector3 to(target.x - feet.x, 0.0f, target.z - feet.z);
    if (to.length_squared() < 1e-6f) return;
    wish_ = to.normalized();
    yaw_target_ = goblin::yaw_of(wish_);
}

// Somewhere to be: a random column a few blocks off, handed to the planner as a point rather than
// as a direction, because the planner is what knows where the ground is. The target is aimed
// `STROLL_UP` above the goblin, not at its feet -- see the constant.
Vector3 Goblin::stroll_target(const Vector3& feet, double up) const {
    const double angle = UtilityFunctions::randf() * goblin::kTau;
    const double distance =
        UtilityFunctions::randf_range(kStrollMinRadius, kStrollRadius);
    return feet + Vector3(static_cast<real_t>(std::cos(angle) * distance),
                          static_cast<real_t>(up),
                          static_cast<real_t>(std::sin(angle) * distance));
}

void Goblin::stroll() {
    // A new roll gets both its shots at a goal -- the first aim and the level one that a cut-off
    // answer buys it.
    stroll_reaimed_ = false;
    walk_to(stroll_target(tick_feet(), kStrollUp));
}

// The same roll, aimed at the body's OWN level: the first answer came back cut off, so the point
// `STROLL_UP` above the feet was a hillside rather than a place to stand. ONCE per roll: a second
// cut-off gives the goal up and stands.
void Goblin::reaim_stroll() {
    stroll_reaimed_ = true;
    replan_reason_ = "the cut-off answer is re-aimed at its own level";
    trace_route_dropped();
    walk_to(stroll_target(tick_feet(), 0.0));
}

int32_t Goblin::stroll_now() {
    if (job_ != 0 || !sim_.valid() || !sim_.is_on_ground()) return 0;
    stroll();
    return job_;
}

void Goblin::stop_walking() {
    _abandon_route();
    // The stroll ends by asking for no further step; the sim's own friction walks the body to a
    // stop. No hold follows it -- the next stroll is the roll's business.
    idle_ticks_ = 0;
}

// Drop the route and any plan in flight, and touch nothing else: this is also what a punch calls,
// and a knockback must not have its shove wiped by housekeeping.
void Goblin::_abandon_route() {
    wish_ = Vector3(0, 0, 0);
    runup_ticks_ = 0;
    route_.clear();
    next_ = 0;
    closing_ = false;
    closest_ = kInf;
    stuck_ticks_ = 0;
    lip_ticks_ = 0;
    rise_head_ = goblin::inf();
    job_ = 0;
}
