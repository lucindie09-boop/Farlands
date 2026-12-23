// The goblin's crowd: registering the body with the shared BodyBatch, pushing its six part
// transforms, and taking its parts out of the tree and the renderer once the crowd draws
// them instead.
//
// `BodyBatch` owns the MultiMeshes and the slots, and it is the native class of that name now
// (src/godot_bindings/body_batch.cpp); this file is the body's side of it -- the branch (one
// node and one material per class and source mesh, so a second mob cannot ride the first mob's
// picture), the slot's part order resolved once, and the freeing that keeps a hundred bodies
// from holding a hundred copies of the same scene nodes.

#include "godot_bindings/body_batch.hpp"
#include "godot_bindings/goblin_model.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/goblin_model_internal.hpp"

#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/window.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/core/object.hpp>

using namespace godot;
using namespace GoblinModelDetail;

Dictionary GoblinModel::part_meshes() const {
    Dictionary meshes;
    const Array body = get_body_meshes();
    for (int64_t i = 0; i < body.size(); ++i) {
        MeshInstance3D* const mi = mesh_of(body, i);
        if (mi != nullptr && mi->get_mesh().is_valid()) {
            meshes[String(mi->get_name())] = mi->get_mesh();
        }
    }
    return meshes;
}

// What moves this body, resolved here and handed to the crowd's pass: it reads the owner's
// velocity every frame and must not walk the scene asking `has_method` a hundred times.
Node* GoblinModel::resolve_speed_owner() {
    Node* node = get_parent();
    while (node != nullptr) {
        if (node->has_method("get_velocity")) {
            return node;
        }
        node = node->get_parent();
    }
    return nullptr;
}

// The clips and the tree go with the limbs the batch is about to free. A mixer whose tracks
// name a node that is gone does not fail quietly: it logs "couldn't resolve track" once per
// track, per clip, per body -- five lines a mob, three times, so fifteen a body and fifteen
// hundred at a hundred -- and then plays nothing anyway, because there is nothing left for
// it to turn.
void GoblinModel::free_animation_hosts() {
    if (AnimationTree* const tree = get_animation_tree(); tree != nullptr) {
        remove_child(tree);
        memdelete(tree);
        set_animation_tree(nullptr);
    }
    if (AnimationPlayer* const player = get_clip_player(); player != nullptr) {
        remove_child(player);
        memdelete(player);
        set_clip_player(nullptr);
    }
}

void GoblinModel::init_batch() {
    // The no-batch control arm, for probes that need the rig as ordinary scene nodes.
    if (env_is("FARLANDS_BATCH_FRAME", "0")) {
        return;
    }
    if (!get_body_material().is_valid() || get_body_meshes().is_empty()) {
        return;
    }
    const std::string key(cache_key().utf8().get_data());
    auto& cache = branch_cache();
    BatchBranch branch;
    bool have = false;
    const auto found = cache.find(key);
    if (found != cache.end() && found->second.node != nullptr &&
        ObjectDB::get_instance(found->second.node->get_instance_id()) != nullptr) {
        branch = found->second;
        have = true;
    }
    if (!have) {
        SceneTree* const tree = get_tree();
        if (tree == nullptr || tree->get_root() == nullptr) {
            return;
        }
        // Under the ROOT at identity: the transforms it is handed are world transforms, and
        // a batch under any node with a transform would draw the crowd somewhere else.
        BodyBatch* const node = memnew(BodyBatch);
        node->set_name("BodyBatch");
        tree->get_root()->add_child(node);
        // One batch per source mesh, so the debug screen and the probes find them all by
        // group rather than by name (the second one is auto-renamed BodyBatch2).
        node->add_to_group("body_batch");
        Ref<ShaderMaterial> branch_material;
        branch_material.instantiate();
        const Ref<Shader> shader = batch_shader();
        if (shader.is_valid()) {
            branch_material->set_shader(shader);
        }
        branch_material->set_shader_parameter("albedo_texture", skin_texture());
        // Closed opaque boxes: there is no sprite texel here to cut away.
        branch_material->set_shader_parameter("alpha_scissor", 0.0);
        branch.source = source_mesh_;
        branch.node = node;
        branch.material = branch_material;
        cache[key] = branch;
    }

    batch_ = branch.node;
    batch_id_ = batch_->get_instance_id();
    batch_material_ = branch.material;
    batch_slot_ = static_cast<int64_t>(batch_->call("register", part_meshes(), batch_material_));
    if (batch_slot_ < 0) {
        batch_ = nullptr;
        return;
    }

    // The batch's own part order, resolved ONCE: a frame writes an array rather than a name
    // per part. By NAME off the part nodes -- an arm is not a direct child of the model, so
    // `find_child` resolves nothing and shifts every later part by one.
    batch_nodes_.clear();
    Dictionary by_name;
    const Array body = get_body_meshes();
    for (int64_t i = 0; i < body.size(); ++i) {
        MeshInstance3D* const mi = mesh_of(body, i);
        if (mi != nullptr) {
            by_name[String(mi->get_name())] = as_variant(mi);
        }
    }
    const Array order = batch_->call("part_order");
    for (int64_t i = 0; i < order.size(); ++i) {
        const Variant& name = order[i];
        const Variant found_node = by_name.get(String(name), Variant());
        if (found_node.get_type() == Variant::NIL) {
            continue;
        }
        Object* const object = found_node;
        if (Node3D* const node_part = Object::cast_to<Node3D>(object); node_part != nullptr) {
            batch_nodes_.push_back(as_variant(node_part));
        }
    }
    // The batch reads this body's parts and its light off these once a frame, in one call
    // for the whole crowd; it cannot be handed them at `register`, because the part order it
    // is written in exists only from that first registration on.
    batch_->call("set_slot_body", batch_slot_, as_variant(this), batch_nodes_);
    // The crowd's pose, baked once per rig and composed natively every frame after that: the
    // tables are in the BATCH's part order, because the pass writes node `p` from table
    // part `p`, and the batch is what calls it.
    bake_pose_tables(order);

    if (get_pose_native()) {
        Node* const owner = resolve_speed_owner();
        set_speed_owner(owner);
        set_speed_owner_resolved(true);
        batch_->call("set_slot_owner", batch_slot_, as_variant(owner));
        // Every number the frame pass uses: the walk's four, the light's three and the feed
        // interval come from the native body itself, so there is one copy of them; the
        // neck's five and the two hand field names are this mob's own.
        Dictionary timing = batch_timing();
        timing["head_yaw"] = kHeadYawLimit;
        timing["head_pitch"] = kHeadPitchLimit;
        timing["head_turn"] = kHeadTurnPerTick;
        timing["head_step"] = kHeadStepSeconds;
        timing["head_ease"] = kHeadDrawEase;
        timing["head_rest_ease"] = kHeadRestEase;
        timing["off_field"] = String("offhand_item");
        timing["main_field"] = String("main_hand_item");
        timing["pose_seconds"] = get_pose_seconds();
        timing["body_seconds"] = get_body_seconds();
        batch_->call("set_pose_rig", get_pose_rig(), timing, Variant(get_chunk_manager()));
        set_native_frame(static_cast<bool>(batch_->call("frames_natively")));
        if (get_native_frame()) {
            // Nothing per frame is this body's any more: the pass has the clocks, the light,
            // the neck, the stand-ins and the hand lights, and it calls `_process` back for
            // the states that are not a per-frame fact.
            set_native_posed(true);
            set_process(false);
            free_animation_hosts();
            push_batch_hands();
            free_part_meshes();
            free_part_nodes();
        }
    }
    for (int64_t i = 0; i < body.size(); ++i) {
        // NOT `visible = false`: a hand item hangs under its ARM, and visibility is
        // inherited, so hiding the arm would hide the torch with it. `layer_mask` is not
        // inherited, so a part on no layer draws nothing while anything parented under it
        // still does.
        if (MeshInstance3D* const mi = mesh_of(body, i); mi != nullptr) {
            mi->set_layer_mask(0);
        }
    }
}

// This body's six parts into its slot: after the clips have turned them and after the light
// has been eased.
void GoblinModel::push_batch() {
    if (batch_slot_ < 0 || batch_ == nullptr) {
        return;
    }
    if (ObjectDB::get_instance(batch_id_) == nullptr) {
        batch_ = nullptr;
        batch_slot_ = -1;
        return;
    }
    // The batch draws the whole crowd in one pass of its own, and feeds its own material
    // there (one `apply_item_lighting` a frame for the crowd); a body has nothing left to
    // push, which is the point of it.
    if (static_cast<bool>(batch_->call("draws_natively"))) {
        return;
    }
    const Array body = get_body_meshes();
    if (batch_nodes_.size() == body.size()) {
        batch_->call("write_parts", batch_slot_, batch_nodes_, get_body_light());
        return;
    }
    for (int64_t i = 0; i < body.size(); ++i) {
        MeshInstance3D* const mi = mesh_of(body, i);
        if (mi == nullptr) {
            continue;
        }
        batch_->call("write", batch_slot_, String(mi->get_name()), mi->get_global_transform(),
                     get_body_light());
    }
}

// Free a batched body's part MESHES, keeping the part NODES: the nodes are what the pose
// writes and what the crowd's draw reads the world transform from, and the arm is what a
// torch hangs under. `mesh = null` is what removes the engine's render instance for it --
// taking the node out of the tree does not. FARLANDS_BATCH_MESH=0 keeps them, the control
// arm.
void GoblinModel::free_part_meshes() {
    if (env_is("FARLANDS_BATCH_MESH", "0")) {
        return;
    }
    if (batch_ == nullptr || !static_cast<bool>(batch_->call("draws_natively"))) {
        return; // nothing draws these parts otherwise: a fallback build keeps its meshes
    }
    const Array body = get_body_meshes();
    for (int64_t i = 0; i < body.size(); ++i) {
        MeshInstance3D* const mi = mesh_of(body, i);
        if (mi == nullptr) {
            continue;
        }
        const String part(mi->get_name());
        const bool arm = part == String(kOffhandArm) || part == String(kMainArm);
        if (arm && mi->get_mesh().is_valid()) {
            // The two arms a hand can fill keep a reference, so `restore_part` can give one
            // back: a held item's seat is measured off its arm's mesh.
            arm_meshes_[std::string(part.utf8().get_data())] = mi->get_mesh();
        }
        mi->set_mesh(Ref<Mesh>());
    }
}

// Take a batched body's part NODES out of the scene graph: the rig stops existing as scene
// objects and becomes six transforms the native pass writes and the native draw reads.
//
// The pose pass writes a part's ROTATION and nothing else, so a part outside the tree keeps
// a MODEL-SPACE transform and the draw composes the body's with it, one multiply where a
// child would have walked a parent chain. That is the whole trick: the node was only ever a
// place to keep a quaternion and a rig offset, and both survive without it.
void GoblinModel::free_part_nodes() {
    if (env_is("FARLANDS_BATCH_PARTS", "0")) {
        return;
    }
    if (node_free_ || !get_native_frame()) {
        return;
    }
    if (batch_ == nullptr || !static_cast<bool>(batch_->call("draws_natively"))) {
        return;
    }
    if (!get_offhand().is_empty() || !get_main_hand_item().is_empty()) {
        return;
    }
    node_free_ = true;
    // Rebased FIRST, all of them: a part can be nested under another (an arm under a
    // shoulder), so its own transform is not in the model's frame until it is moved into it.
    // Then each leaves its holder, which is what makes that frame its local transform.
    const Transform3D into_model = get_global_transform().affine_inverse();
    const Array body = get_body_meshes();
    std::unordered_map<MeshInstance3D*, Transform3D> rebased;
    for (int64_t i = 0; i < body.size(); ++i) {
        if (MeshInstance3D* const mi = mesh_of(body, i); mi != nullptr) {
            rebased[mi] = into_model * mi->get_global_transform();
        }
    }
    for (int64_t i = 0; i < body.size(); ++i) {
        MeshInstance3D* const mi = mesh_of(body, i);
        if (mi == nullptr) {
            continue;
        }
        Node* const holder = mi->get_parent();
        if (holder != nullptr) {
            freed_home_[mi] = std::make_pair(holder, mi->get_transform());
        }
        mi->set_transform(rebased[mi]);
        if (holder != nullptr) {
            holder->remove_child(mi);
        }
    }
}

// Put one freed part back in the tree, where the rig had it, because a hand is about to be
// filled and the item hangs under that arm. Rare -- once per item picked up or torch rolled
// -- and a no-op for a body whose nodes were never freed or whose part is already back.
void GoblinModel::restore_part(const String& part_name) {
    const Array body = get_body_meshes();
    for (int64_t i = 0; i < body.size(); ++i) {
        MeshInstance3D* const mi = mesh_of(body, i);
        if (mi == nullptr || String(mi->get_name()) != part_name) {
            continue;
        }
        const std::string key(part_name.utf8().get_data());
        const auto arm = arm_meshes_.find(key);
        if (arm != arm_meshes_.end() && !mi->get_mesh().is_valid()) {
            mi->set_mesh(arm->second);
        }
        const auto home = freed_home_.find(mi);
        if (home == freed_home_.end()) {
            return;
        }
        Node* const holder = home->second.first;
        const Transform3D where = home->second.second;
        freed_home_.erase(home);
        if (holder == nullptr || mi->get_parent() != nullptr) {
            return;
        }
        // A holder that is itself a freed part comes back first, or the arm would hang from a
        // node that is not in the tree.
        MeshInstance3D* const holder_mesh = Object::cast_to<MeshInstance3D>(holder);
        if (holder_mesh != nullptr && freed_home_.find(holder_mesh) != freed_home_.end()) {
            restore_part(String(holder_mesh->get_name()));
        }
        holder->add_child(mi);
        mi->set_transform(where);
        return;
    }
}

// How often the crowd's heavy per-body pass runs: the same 150 Hz as the limbs, staggered
// per slot. FARLANDS_BODY_SECONDS=0 restores every-frame, so one build can be A/B'd against
// itself; FARLANDS_POSE_SECONDS does the same for the part quaternions.
double GoblinModel::get_pose_seconds() const {
    return env_seconds("FARLANDS_POSE_SECONDS", kPoseSeconds);
}

double GoblinModel::get_body_seconds() const {
    return env_seconds("FARLANDS_BODY_SECONDS", kPoseSeconds);
}
