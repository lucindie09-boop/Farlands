// The clip half of the native PlayerModel: the shared retargeted library, its per-rig
// cache, the blend tree and the body's own player/tree nodes.

#include "godot_bindings/player_model.hpp"

#include "godot_bindings/player_model_internal.hpp"

#include <godot_cpp/classes/animation_node_add2.hpp>
#include <godot_cpp/classes/animation_node_animation.hpp>
#include <godot_cpp/classes/animation_node_blend2.hpp>
#include <godot_cpp/classes/animation_node_blend_tree.hpp>
#include <godot_cpp/classes/animation_node_time_scale.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <string>
#include <unordered_map>

using namespace godot;

namespace {

std::string key_of(const String& value) { return std::string(value.utf8().get_data()); }

struct ClipCacheEntry {
    Ref<AnimationLibrary> library;
    Ref<Animation> run;
    Ref<Animation> run_half;
};

std::unordered_map<std::string, ClipCacheEntry>& clip_cache() {
    static std::unordered_map<std::string, ClipCacheEntry> cache;
    return cache;
}

}  // namespace

String PlayerModel::rig_clip_key() const {
    String key;
    for (const char* part : PlayerModelDetail::kRigParts) {
        const Quaternion rest = PlayerModelDetail::rest_of(clip_rest_, part);
        // The PATH, not the bare name: a goblin holds things in `arm2` while the player
        // holds them in `arm`, so the two rigs' pivot paths differ even when every rest
        // rotation is identity. Sharing a cache entry across them put the player's arm
        // tracks into a goblin tree, where they resolved to nothing.
        key += part_path(part) + String("=") + String(rest) + String("|");
    }
    return key;
}

String PlayerModel::own_clip_key() const {
    return clip_key_.is_empty() ? rig_clip_key() : clip_key_;
}

Ref<AnimationLibrary> PlayerModel::clip_library() {
    const String key = rig_clip_key();
    clip_key_ = key;
    auto& cache = clip_cache();
    auto found = cache.find(key_of(key));
    if (found != cache.end()) {
        run_clip_ = found->second.run;
        return found->second.library;
    }
    Ref<AnimationLibrary> library;
    library.instantiate();
    library->add_animation("idle", clip_for_rig(clip_idle_, "Idle"));
    run_clip_ = clip_for_rig(clip_run_, "Run");
    library->add_animation("run", run_clip_);
    library->add_animation("rest", rest_clip());
    prepare_run_clip();
    ClipCacheEntry entry;
    entry.library = library;
    entry.run = run_clip_;
    cache[key_of(key)] = entry;
    return library;
}

Ref<Animation> PlayerModel::run_clip_full() const {
    auto& cache = clip_cache();
    auto found = cache.find(key_of(own_clip_key()));
    return found != cache.end() ? found->second.run : run_clip_;
}

Ref<Animation> PlayerModel::run_clip_halved() const {
    auto& cache = clip_cache();
    auto found = cache.find(key_of(own_clip_key()));
    if (found == cache.end()) {
        return run_clip_;
    }
    if (found->second.run_half.is_valid()) {
        return found->second.run_half;
    }
    const Ref<Animation> full = found->second.run;
    if (full.is_null()) {
        return Ref<Animation>();
    }
    Ref<Animation> half = Ref<Animation>(Object::cast_to<Animation>(full->duplicate().ptr()));
    if (half.is_null()) {
        return Ref<Animation>();
    }
    half->set_name("RunHalf");
    const String arm_name = held_arm_name();
    Dictionary rest;
    rest[part_path(arm_name)] = PlayerModelDetail::rest_of(clip_rest_, arm_name);
    if (clip_retarget_script_.is_valid()) {
        clip_retarget_script_->call("scale_stride", half, rest,
                                    PlayerModelDetail::kHeldArmSwing);
    }
    found->second.run_half = half;
    return half;
}

void PlayerModel::install_run_clip(const Ref<Animation>& clip) {
    run_clip_ = clip;
    if (clip_player_ == nullptr || clip.is_null()) {
        return;
    }
    Ref<AnimationLibrary> library = clip_player_->get_animation_library("");
    if (library.is_valid()) {
        library->add_animation("run", clip);
    }
}

Ref<Animation> PlayerModel::rest_clip() {
    Ref<Animation> clip;
    clip.instantiate();
    clip->set_name("rest");
    clip->set_length(1.0);
    clip->set_loop_mode(Animation::LOOP_LINEAR);
    for (const char* part : PlayerModelDetail::kRigParts) {
        Node3D* const node = owner_ != nullptr
                                 ? Object::cast_to<Node3D>(owner_->find_child(part, true, false))
                                 : nullptr;
        if (node == nullptr) {
            continue;
        }
        const int32_t track = clip->add_track(Animation::TYPE_ROTATION_3D);
        clip->track_set_path(track, NodePath(String(owner_->get_path_to(node))));
        clip->track_insert_key(track, 0.0,
                               PlayerModelDetail::rest_of(clip_rest_, part,
                                                          node->get_quaternion()));
    }
    return clip;
}

Ref<AnimationNodeAnimation> PlayerModel::anim_node(const StringName& animation) const {
    Ref<AnimationNodeAnimation> node;
    node.instantiate();
    node->set_animation(animation);
    return node;
}

Ref<AnimationRootNode> PlayerModel::build_tree() const {
    Ref<AnimationNodeBlendTree> root;
    root.instantiate();
    root->add_node("rest", anim_node("rest"), Vector2(0, 0));
    root->add_node("run", anim_node("run"), Vector2(0, 1));
    Ref<AnimationNodeTimeScale> timescale;
    timescale.instantiate();
    root->add_node("timescale", timescale, Vector2(1, 1));
    Ref<AnimationNodeBlend2> blend;
    blend.instantiate();
    root->add_node("blend", blend, Vector2(2, 1));
    root->add_node("idle", anim_node("idle"), Vector2(2, 2));
    Ref<AnimationNodeAdd2> add;
    add.instantiate();
    root->add_node("add", add, Vector2(3, 1));
    root->connect_node("timescale", 0, "run");
    root->connect_node("blend", 0, "rest");
    root->connect_node("blend", 1, "timescale");
    root->connect_node("add", 0, "blend");
    root->connect_node("add", 1, "idle");
    root->connect_node("output", 0, "add");
    return root;
}

Ref<Animation> PlayerModel::clip_for_rig(const Ref<Animation>& source,
                                         const String& clip_name) {
    // The source clip names its arms by the rig's own names (`arm`, `arm_001`), but a
    // body may hold things in the other one: a goblin's held arm is `arm2`. Map each
    // source arm to the part this body actually uses, then to its path -- a reparented
    // limb is no longer reachable by its own name.
    Dictionary map;
    map["arm"] = part_path(held_arm_name());
    map["arm_001"] = part_path(held_arm_name() == "arm" ? "arm2" : "arm");
    map["leg"] = part_path("leg");
    map["leg_001"] = part_path("leg2");
    map["torso"] = part_path("torso");
    map["head"] = part_path("head");
    PackedStringArray owned;
    owned.push_back("head");
    if (clip_retarget_script_.is_null() || source.is_null()) {
        return source;
    }
    const Variant result = clip_retarget_script_->call(
        "retarget", source, map, owner_, 1.0, Quaternion(), owned);
    Ref<Animation> clip = result;
    if (clip.is_null()) {
        return source;
    }
    clip->set_name(clip_name);
    clip->set_loop_mode(Animation::LOOP_LINEAR);
    add_rest_tracks(clip);
    return clip;
}

void PlayerModel::prepare_run_clip() {
    if (run_clip_.is_null()) {
        return;
    }
    const Dictionary rest = rest_by_path();
    if (clip_retarget_script_.is_valid()) {
        clip_retarget_script_->call("smooth_cycle", run_clip_, rest);
    }
    Dictionary gains;
    const int32_t count = run_clip_->get_track_count();
    for (int32_t track = 0; track < count; ++track) {
        if (run_clip_->track_get_type(track) != Animation::TYPE_ROTATION_3D) {
            continue;
        }
        const String path = String(run_clip_->track_get_path(track));
        const String part = part_of_path(path);
        if (part != "leg" && part != "leg2" && part != "arm" && part != "arm2") {
            continue;
        }
        if (!clip_rest_.has(part)) {
            continue;
        }
        const Quaternion base = PlayerModelDetail::rest_of(clip_rest_, part);
        double peak = 0.0;
        const int32_t keys = run_clip_->track_get_key_count(track);
        for (int32_t key = 0; key < keys; ++key) {
            const Quaternion value = run_clip_->track_get_key_value(track, key);
            peak = std::max<double>(peak, (base.inverse() * value).get_angle());
        }
        if (peak > 0.001) {
            const double swing = (part == "leg" || part == "leg2") ? 1.4 : 1.0;
            gains[path] = swing / peak;
        }
    }
    if (!gains.is_empty() && clip_retarget_script_.is_valid()) {
        clip_retarget_script_->call("scale_stride", run_clip_, rest, 1.0, gains);
    }
}

void PlayerModel::add_rest_tracks(const Ref<Animation>& clip) const {
    Dictionary named;
    const int32_t tracks = clip->get_track_count();
    for (int32_t i = 0; i < tracks; ++i) {
        named[part_of_path(String(clip->track_get_path(i)))] = true;
    }
    for (const char* part : PlayerModelDetail::kRigParts) {
        if (named.has(part)) {
            continue;
        }
        Node3D* const node = owner_ != nullptr
                                 ? Object::cast_to<Node3D>(owner_->find_child(part, true, false))
                                 : nullptr;
        if (node == nullptr) {
            continue;
        }
        const int32_t track = clip->add_track(Animation::TYPE_ROTATION_3D);
        clip->track_set_path(track, NodePath(String(owner_->get_path_to(node))));
        clip->track_insert_key(track, 0.0,
                               PlayerModelDetail::rest_of(clip_rest_, part,
                                                          node->get_quaternion()));
    }
}

void PlayerModel::init_body_animation() {
    capture_clip_base();
    const Ref<AnimationLibrary> cached = clip_library();
    if (cached.is_null()) {
        return;
    }
    const Ref<AnimationLibrary> library =
        Ref<AnimationLibrary>(Object::cast_to<AnimationLibrary>(cached->duplicate().ptr()));
    clip_player_ = memnew(AnimationPlayer);
    clip_player_->set_name("Clips");
    clip_player_->add_animation_library("", library);
    owner_->add_child(clip_player_);
    tree_ = memnew(AnimationTree);
    tree_->set_name("ClipsTree");
    tree_->set_tree_root(build_tree());
    owner_->add_child(tree_);
    tree_->set_process_priority(PlayerModelDetail::kTreePriority);
    tree_->set_animation_player(tree_->get_path_to(clip_player_));
    tree_->set("parameters/add/add_amount", 1.0);
}
