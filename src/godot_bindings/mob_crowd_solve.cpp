#include "godot_bindings/mob_crowd.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/object.hpp>

#include <algorithm>
#include <vector>

#include "godot_bindings/bodies.hpp"

using namespace godot;

void MobCrowd::push_tick(int64_t tick) {
    (void)tick;
    // Cheapest first: a crowd of a hundred has a hundred of these calls a tick and ninety-nine are
    // the frame guard's business, not this one's.
    if (bodies_.empty() || push_disabled_) return;
    if (solve_accum_ < kSolveSeconds) return;
    const int64_t frame = static_cast<int64_t>(Engine::get_singleton()->get_physics_frames());
    if (frame == last_frame_) return;
    last_frame_ = frame;
    solve_accum_ = std::max(solve_accum_ - kSolveSeconds, 0.0);
    ++push_solves_;
    const int64_t mark = static_cast<int64_t>(Time::get_singleton()->get_ticks_usec());
    solve();
    solve_usec_ += static_cast<int64_t>(Time::get_singleton()->get_ticks_usec()) - mark;
}

void MobCrowd::solve() {
    if (bodies_.empty()) return;
    prune_bodies();
    if (bodies_.empty()) return;

    std::vector<Ref<MobBody>> sims;
    sims.reserve(bodies_.size());
    PackedVector3Array positions;
    positions.resize(static_cast<int64_t>(bodies_.size()));
    int64_t count = 0;
    for (const Ref<MobBody>& sim : bodies_) {
        if (!sim.is_valid()) continue;
        positions[count] = sim->get_tick_position();
        sims.push_back(sim);
        ++count;
    }
    positions.resize(count);
    if (sims.empty()) return;

    Node3D* who = player();
    const bool has_player = who != nullptr && who->has_method("push");
    if (has_player) positions.push_back(who->get_global_position());

    // Function-local, not a namespace/class-scope godot-cpp value: the static would run its
    // constructor at DLL load, before the extension interface exists.
    const Vector3 body_size(0.6f, 1.8f, 0.6f);
    PackedVector3Array sizes;
    sizes.resize(positions.size());
    for (int64_t i = 0; i < sizes.size(); ++i) sizes[i] = body_size;

    const PackedVector3Array deltas = Bodies::push_pairs(positions, sizes);
    if (deltas.size() != positions.size()) return;
    for (int64_t i = 0; i < static_cast<int64_t>(sims.size()); ++i) {
        // Parked bodies are obstacles here, not movers: a parked body never steps, so every
        // frame's push would stack in a velocity nothing integrates.
        if (parked_.find(sims[static_cast<size_t>(i)].ptr()) != parked_.end()) continue;
        sims[static_cast<size_t>(i)]->push(deltas[i]);
    }
    if (has_player) who->call("push", deltas[deltas.size() - 1]);
}

Node3D* MobCrowd::player() const {
    SceneTree* tree = get_tree();
    if (tree == nullptr) return nullptr;
    Node* scene = tree->get_current_scene();
    if (scene == nullptr) return nullptr;
    return Object::cast_to<Node3D>(scene->get_node_or_null(NodePath("Player")));
}
