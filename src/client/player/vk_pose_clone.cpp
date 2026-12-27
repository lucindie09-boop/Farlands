// The pose clone's body and its markers. See vk_pose_clone.hpp for why a copy is the freeze.

#include "src/client/player/vk_pose_clone.hpp"

#include "pathfinding/chunk_nav_source.hpp"
#include "pathfinding/nav_view.hpp"
#include "pathfinding/path_smoother.hpp"
#include "pathfinding/pathfinder.hpp"
#include "render/player_model.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/player/vk_pose_tools.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

namespace {

// The tool's one clone. Function-local so the object is built on first use, and no static of a
// type that needs a device is created before there is one (the body holds plain values).
PoseClone& active() {
    static PoseClone clone;
    return clone;
}

// The game's own path colours (`pose_clone_debug.cpp:27-29`): raw grid orange, waypoints
// green, and the partial-route amber that overrides both when a budget ran out.
constexpr float kPathColourRaw[4] = {1.0f, 0.22f, 0.12f, 0.40f};
constexpr float kPathColourWaypoints[4] = {0.25f, 1.0f, 0.4f, 0.5f};
constexpr float kPathColourPartial[4] = {1.0f, 0.72f, 0.15f, 0.5f};
// The marker cube is 1.02 a side centred on the cell (`pose_clone_debug.cpp:198`), which is
// the cell's own bounds grown by 0.01 a face.
constexpr float kPathCubeGrow = 0.01f;

// `path_service.cpp:25-29`'s window rule, kept verbatim: the search box pads the two ends by
// half their separation plus sixteen, clamped between 32 and 128.
int32_t search_pad(const VoxelEngine::nav::NavNode& from, const VoxelEngine::nav::NavNode& to) {
    const int32_t separation =
        std::max(std::abs(from.x - to.x), std::abs(from.z - to.z));
    return std::clamp(separation / 2 + 16, 32, 128);
}

double now_ms() {
    using clock = std::chrono::steady_clock;
    return std::chrono::duration<double, std::milli>(clock::now().time_since_epoch()).count();
}

} // namespace

bool PoseClone::spawn(const ThirdPersonBody& body, const farlands::Vec3& feet, float yaw,
                      float pitch) {
    if (body_.has_value()) {
        return false;
    }
    // The whole pose, by value: phase, swing, leg swing, strike clock, held block and palette
    // come across with the position, so the copy is the frame the player was drawn in.
    body_ = body;
    feet_ = feet;
    yaw_ = yaw;
    // Moved, not advanced. `update` with a zero delta leaves the swing and the phase exactly as
    // they were copied (`step_walk_swing` and `walk_phase` both return their input at delta 0)
    // and decays the strike by nothing, so this places the still without starting one. The speed
    // is therefore not read; zero says so.
    body_->update(0.0f, feet.x, feet.y, feet.z, yaw, pitch, 0.0f, true);
    // The player's body is only drawn in third person; the clone is drawn wherever it stands.
    body_->set_visible(true);
    return true;
}

void PoseClone::draw(Overlay& overlay, SkinPass& skins, const farlands::Vec3& eye) const {
    if (!body_.has_value()) {
        return;
    }
    body_->draw(skins, eye);
    // Last, so a cube inside the body reads through it: the overlay writes no depth.
    draw_pose_markers(overlay, feet_, yaw_);
    // The route's cells, on the path pipeline: additive and depth-free, so a marker inside a
    // hill still reads (`pose_clone_debug.cpp:217-221` picks the colour the same way).
    const std::vector<farlands::Vec3>& points =
        show_path_waypoints_ ? path_points_ : path_cells_;
    if (points.empty()) {
        return;
    }
    const float* colour = path_truncated_ ? kPathColourPartial
                        : show_path_waypoints_ ? kPathColourWaypoints
                                               : kPathColourRaw;
    for (const farlands::Vec3& cell : points) {
        const farlands::Vec3 min{cell.x - kPathCubeGrow, cell.y - kPathCubeGrow,
                                 cell.z - kPathCubeGrow};
        const farlands::Vec3 max{cell.x + 1.0f + kPathCubeGrow,
                                 cell.y + 1.0f + kPathCubeGrow,
                                 cell.z + 1.0f + kPathCubeGrow};
        overlay.add_path_cube(min, max, colour);
    }
}

bool PoseClone::plan_path(const VoxelEngine::ChunkMap& map,
                          const farlands::Vec3& player_feet) {
    // The game's toggle: a press while a route is up clears it rather than planning again
    // (`pose_clone_debug.cpp:138-142`).
    if (!path_cells_.empty() || !path_points_.empty()) {
        clear_path();
        return true;
    }
    if (!body_.has_value()) {
        std::printf("Path: use a dummy spawn egg first\n");
        std::fflush(stdout);
        return false;
    }

    namespace nav = VoxelEngine::nav;
    // The game's own request: `request_path` defaults -- 20000 expansions, a 32 ms clock, the
    // player's 1.8 body -- run here synchronously, the same search `PathService::run` makes
    // (`path_service.cpp:87-155`): A* over the move graph, then string-pull smoothing, both
    // ends re-anchored onto their column's surface.
    const nav::NavNode start{static_cast<int32_t>(std::floor(feet_.x)),
                             static_cast<int32_t>(std::floor(feet_.y)),
                             static_cast<int32_t>(std::floor(feet_.z))};
    const nav::NavNode goal{static_cast<int32_t>(std::floor(player_feet.x)),
                            static_cast<int32_t>(std::floor(player_feet.y)),
                            static_cast<int32_t>(std::floor(player_feet.z))};
    const int32_t pad = search_pad(start, goal);
    const nav::NavBox box{std::min(start.x, goal.x) - pad, 0,
                          std::min(start.z, goal.z) - pad,
                          std::max(start.x, goal.x) + pad,
                          VoxelEngine::WORLD_HEIGHT_Y - 1,
                          std::max(start.z, goal.z) + pad};

    nav::ChunkMapNavSource source(map);
    nav::NavCosts costs;
    costs.body_height = 1.8f;
    const nav::NavView view(
        box, [&source](int32_t x, int32_t y, int32_t z) { return source.sample(x, y, z); },
        costs, [&source](int32_t x, int32_t z, int32_t y_lo, int32_t y_hi,
                          nav::Cell* out) { source.read_column(x, z, y_lo, y_hi, out); });

    nav::NavQuery query;
    query.start = start;
    query.goal = goal;
    query.max_expansions = 20000;
    query.max_ms = 32.0;
    query.weight = 1.0f;
    query.body_height = 1.8f;

    const double began = now_ms();
    const nav::Pathfinder finder(view, costs);
    const nav::NavPath path = finder.search(query);
    const double search_ms = now_ms() - began;

    // Support blocks, not feet cells: the block under each node's feet is what the overlay
    // highlights (`path_service.cpp:130-141`).
    const auto to_support = [&view](const std::vector<nav::NavNode>& nodes) {
        std::vector<farlands::Vec3> out;
        out.reserve(nodes.size());
        for (const nav::NavNode& node : nodes) {
            const nav::NavView::Column* column =
                view.column_at_feet(node.x, node.z, node.y);
            const int32_t support_y =
                (column != nullptr && column->found) ? column->surface_cell : node.y - 1;
            out.push_back(farlands::Vec3{static_cast<float>(node.x),
                                         static_cast<float>(support_y),
                                         static_cast<float>(node.z)});
        }
        return out;
    };
    path_cells_ = to_support(path.nodes);
    path_points_.clear();
    if (!path.nodes.empty()) {
        nav::PathSmoother smoother(view, costs);
        path_points_ = to_support(smoother.smooth(path.nodes));
    }
    path_truncated_ = path.truncated;
    show_path_waypoints_ = false;

    // The game's own report line (`pose_clone_debug.cpp:103-125`), minus the job id a
    // synchronous plan never had.
    std::printf("Path: found=%s truncated=%s timed_out=%s grid=%d waypoints=%d "
                "expansions=%d columns=%d cells=%d locks=%d %.2f ms",
                path.found ? "true" : "false", path.truncated ? "true" : "false",
                path.stats.time_exhausted ? "true" : "false",
                static_cast<int>(path_cells_.size()),
                static_cast<int>(path_points_.size()),
                static_cast<int>(path.stats.expansions),
                static_cast<int>(path.stats.columns_resolved),
                static_cast<int>(source.cells_read()),
                static_cast<int>(source.lock_acquisitions()), search_ms);
    if (!path.found) {
        std::printf("  error=\"%s\"", finder.last_error().c_str());
    }
    std::printf("\n");
    std::fflush(stdout);
    // A plan that found nothing leaves both lists empty, which is the game's "no overlay":
    // the next P plans again rather than clearing.
    return path.found;
}

void PoseClone::toggle_path_waypoints() {
    // L answers only while both point sets are up (`pose_clone_debug.cpp:73-77`).
    if (path_cells_.empty() || path_points_.empty()) {
        return;
    }
    show_path_waypoints_ = !show_path_waypoints_;
}

void PoseClone::clear_path() {
    path_cells_.clear();
    path_points_.clear();
    path_truncated_ = false;
    show_path_waypoints_ = false;
}

bool pose_clone_toggle(const ThirdPersonBody& body, const farlands::Vec3& feet, float yaw,
                       float pitch) {
    PoseClone& clone = active();
    if (!clone.spawn(body, feet, yaw, pitch)) {
        // The game's K toggles: a press on a clone that is up takes it away.
        clone.clear();
        std::printf("[v1] pose clone: cleared\n");
        std::fflush(stdout);
        return false;
    }
    std::printf("[v1] pose clone: frozen at %.2f,%.2f,%.2f, %d joints, %d boxes\n",
                static_cast<double>(feet.x), static_cast<double>(feet.y),
                static_cast<double>(feet.z), pose_clone_joint_count(), pose_clone_box_count());
    std::fflush(stdout);
    return true;
}

void pose_clone_clear() { active().clear(); }

bool pose_clone_alive() { return active().alive(); }

farlands::Vec3 pose_clone_feet() { return active().feet(); }

double pose_clone_phase() { return active().phase(); }

double pose_clone_swing() { return active().swing(); }

void pose_clone_draw(Overlay& overlay, SkinPass& skins, const farlands::Vec3& eye) {
    active().draw(overlay, skins, eye);
}

bool pose_clone_path_plan(const VoxelEngine::ChunkMap& map,
                          const farlands::Vec3& player_feet) {
    return active().plan_path(map, player_feet);
}

bool pose_clone_path_toggle() {
    PoseClone& clone = active();
    if (!clone.has_path()) {
        return false;
    }
    clone.toggle_path_waypoints();
    return true;
}

int32_t pose_clone_box_count() { return VoxelEngine::player_model::kPartCount; }

int32_t pose_clone_joint_count() { return VoxelEngine::pose_marker::kPivotCount; }

} // namespace detail
} // namespace vk1
