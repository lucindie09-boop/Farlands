#include "godot_bindings/nav_trace.hpp"

#include "godot_bindings/cached_node.hpp"
#include "godot_bindings/nav_trace_internal.hpp"

#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>

using namespace godot;

// The player's body, resolved once: `get_node_or_null("Player")` builds a NodePath and walks the
// scene's children by name for it, and this runs EVERY FRAME of every session with a goblin in it.
// A scene rebuild replaces the node, so a dead reference is re-resolved.
Node3D* NavTrace::player() {
    if (Node3D* cached = VoxelEngine::resolve_cached<Node3D>(player_id_)) {
        return cached;
    }
    SceneTree* tree = get_tree();
    if (tree == nullptr) return nullptr;
    Node* scene = tree->get_current_scene();
    if (scene == nullptr) return nullptr;
    Node3D* found = Object::cast_to<Node3D>(scene->get_node_or_null(NodePath("Player")));
    VoxelEngine::cache_object(player_id_, found);
    return found;
}

// The world's own cell queries, found once. A probe or a stub world has none, and the map is then
// written as `?` rather than as a guess.
Node* NavTrace::world() {
    if (Node* cached = VoxelEngine::resolve_cached<Node>(world_id_)) {
        return cached;
    }
    SceneTree* tree = get_tree();
    if (tree == nullptr) return nullptr;
    Node* root = tree->get_root();
    if (root == nullptr) return nullptr;
    Node* found = root->get_node_or_null(NodePath("/root/Main/ChunkManager"));
    VoxelEngine::cache_object(world_id_, found);
    return found;
}

// The player's movement, step by step, with the blocks around his feet.
//
// Written when his feet CELL changes, when he has moved a fifth of a block, or when the blocks
// around him have changed under him -- a gap he stood beside, a block he placed.
void NavTrace::track_player(double delta) {
    Node3D* body = player();
    if (body == nullptr) return;
    const Vector3 at = body->get_global_position();
    Vector3 step;
    const bool has_step = has_last_at_;
    if (has_step) step = at - last_player_at_;
    const bool moved = !has_last_at_ || at.distance_to(last_player_at_) >= kPlayerStep;
    const bool cell_changed = !has_last_at_ ||
                              std::floor(at.x) != std::floor(last_player_at_.x) ||
                              std::floor(at.y) != std::floor(last_player_at_.y) ||
                              std::floor(at.z) != std::floor(last_player_at_.z);
    // The MAP is the expensive question and it is asked LAST. A player who has moved writes a line
    // and needs it; one who has not may only be missing a block placed under his own feet, and that
    // is asked kStillSampleSeconds at a time rather than on all 135 cells every frame.
    String map;
    if (!moved && !cell_changed) {
        still_timer_ -= delta;
        if (still_timer_ > 0.0) return;
        still_timer_ = kStillSampleSeconds;
        map = column_map(at);
        if (map == last_player_map_) return;
    } else {
        still_timer_ = kStillSampleSeconds;
        map = column_map(at);
    }
    last_player_at_ = at;
    has_last_at_ = true;
    last_player_map_ = map;
    String step_text("first");
    if (has_step) {
        step_text = "(";
        step_text += nav_trace::fixed(step.x, 2);
        step_text += ", ";
        step_text += nav_trace::fixed(step.y, 2);
        step_text += ", ";
        step_text += nav_trace::fixed(step.z, 2);
        step_text += ")";
    }
    String line = nav_trace::pad_left(nav_trace::fixed(now(), 2), 7);
    line += "s player feet=(";
    line += nav_trace::fixed(at.x, 2);
    line += ", ";
    line += nav_trace::fixed(at.y, 2);
    line += ", ";
    line += nav_trace::fixed(at.z, 2);
    line += ") cell=";
    line += nav_trace::cell_text(at);
    line += " step=";
    line += step_text;
    line += " 3x3=";
    line += map;
    append_line(player_lines_, line);
    while (static_cast<int32_t>(player_lines_.size()) > kMaxPlayerLines) {
        player_lines_.erase(player_lines_.begin());
    }
}

// The 3x3 of column tops around a FEET position, as one readable grid: rows are z-1, z, z+1 and
// columns are x-1, x, x+1. `0` is the floor under those feet, `1` a block at their own level (a step
// up), `2` a two-block wall, `-1` a hole one deep, `X` nothing solid within reach. Anything that is
// not air counts as a block -- a liquid is not a floor.
String NavTrace::column_map(const Vector3& at) {
    Node* space = world();
    if (space == nullptr || !space->has_method("get_block")) return String("?");
    const int32_t x = static_cast<int32_t>(std::floor(at.x));
    const int32_t y = static_cast<int32_t>(std::floor(at.y));
    const int32_t z = static_cast<int32_t>(std::floor(at.z));
    String rows;
    for (int32_t dz = -1; dz <= 1; ++dz) {
        String row;
        for (int32_t dx = -1; dx <= 1; ++dx) {
            int32_t top = 255;
            // Strictly greater: the band is +6 .. -7, which is the range the script scanned
            // and the range every recorded trace was written at. `>=` probes one cell deeper
            // and prints a floor the player never had.
            for (int32_t dy = kPlayerScanUp; dy > -kPlayerScanDown; --dy) {
                if (int64_t(space->call("get_block", x + dx, y + dy, z + dz)) != 0) {
                    top = dy;
                    break;
                }
            }
            if (dx > -1) row += String(",");
            // The floor under the feet is (feet - 1), and that is the 0 of this grid.
            row += top == 255 ? String("X") : String::num_int64(top + 1);
        }
        if (dz > -1) rows += String(" / ");
        rows += row;
    }
    return String("[") + rows + "]";
}
