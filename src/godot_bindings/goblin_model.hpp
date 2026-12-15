#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_MODEL_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_MODEL_HPP

#include "godot_bindings/player_model.hpp"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// The goblin's body, native. Replaces scripts/goblin_model.gd (and zombie_model.gd,
// which is the same body wearing another picture and another export).
//
// It IS the player's body: the same two clips, the same blend tree (the native
// PlayerModel -- the rest pose blended into the run by the walk amount, the idle added
// over it), the same walk-amount-from-speed rule, the same world light on a cell's own
// light. What differs is only what a body wears and how it hangs together, and both are
// here:
//
//   - the picture: Goblin.png, not the skin (the skin is a 64x64 atlas with a painter
//     attached, and a goblin has neither).
//   - the rig: the export is ONE mesh of many surfaces, authored in Blockbench as named
//     boxes. A surface cannot be turned on its own, so the boxes are split back into the
//     six parts the player's clips already name, and each part is hung from its own joint
//     (`build_rig`, `part_mesh`).
//   - the head: it is the goblin's own. The mob turns to look about, so nothing aims the
//     head but the goblin (`track_head_look`), rather than the player's own look.
//   - the hands: an offhand torch and a kept tool, read off the body's own fields.
//
// THE ONE THING THE PARENT STILL OWES: PlayerModel reaches its overrides through the
// attached GDScript (`script_has("_held_arm_name")` and friends) and has no native seam,
// so five overrides here are written to be virtual but are not yet dispatched through:
// `held_arm_name`, `inspect_arm`, `inspect_sign`, `arms_are_batched` and
// `track_head_look`. Until PlayerModel declares those five `virtual` (and calls them
// instead of the script lookup), this class behaves as the player's body with the
// goblin's rig and picture -- correct mesh, correct skin, the player's held arm and the
// player-facing neck. Making them virtual is a one-word change per method in
// player_model.hpp/.cpp and nothing else here moves.
//
// Everything else is complete and needs no seam: the split, the shared rig and branch
// caches (per class AND per source mesh), the batch, the hands' own fields, the neck's
// arithmetic, the part freeing/restoring, and the probe surface.
struct GoblinPart {
    std::string name;
    std::vector<int32_t> surfaces;
    // The surfaces the part's joint is read from, when that is not simply all of them:
    // a head's ears, chin and nose ride WITH it but their box sits in front of the neck,
    // and a head turning about a point in front of its neck sweeps sideways.
    std::vector<int32_t> joint_surfaces;
};

class GoblinModel : public PlayerModel {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(GoblinModel, PlayerModel)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    GoblinModel() = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _exit_tree() override;

    // The mesh to split (Goblin.obj), handed over by the spawn tool before the body is
    // added to the tree: the rig is built from it at `_ready`.
    void set_source_mesh(const godot::Ref<godot::Mesh>& value) { source_mesh_ = value; }
    [[nodiscard]] godot::Ref<godot::Mesh> get_source_mesh() const { return source_mesh_; }

    // A world point the head should look at. The mob body is the only caller.
    void look_at_point(const godot::Vector3& point);
    // Back to straight ahead. The head eases there, nothing snaps.
    void clear_look();

    // A hand is being filled: its arm comes back first (a batched body's parts leave the
    // tree), then the base seats the item.
    void hold_offhand(const godot::String& arm_name, int64_t id, double facing = 1.0);
    void hold_main(const godot::String& arm_name, int64_t id, double facing = 1.0);

    // --- the base class's overrides, see the header comment -----------------------------
    [[nodiscard]] godot::String held_arm_name() const override;
    [[nodiscard]] godot::String inspect_arm() const override;
    [[nodiscard]] double inspect_sign() const override;
    [[nodiscard]] bool arms_are_batched() const override;
    void track_head_look() override;
    void push_batch_hands() override;

    // --- probe surface: the script's own names, read and written by probes ---------------
    [[nodiscard]] int64_t get_batch_slot() const { return batch_slot_; }
    void set_batch_slot(int64_t value) { batch_slot_ = value; }
    [[nodiscard]] godot::Quaternion get_step_q() const { return step_q_; }
    void set_step_q(const godot::Quaternion& value) { step_q_ = value; }
    [[nodiscard]] double get_head_delta() const { return head_delta_; }
    void set_head_delta(double value) { head_delta_ = value; }
    [[nodiscard]] bool get_has_look() const { return has_look_; }
    void set_has_look(bool value) { has_look_ = value; }
    [[nodiscard]] godot::Vector3 get_look_point() const { return look_point_; }
    void set_look_point(const godot::Vector3& value) { look_point_ = value; }
    [[nodiscard]] int64_t get_offhand_drawn() const { return offhand_drawn_; }
    void set_offhand_drawn(int64_t value) { offhand_drawn_ = value; }
    [[nodiscard]] int64_t get_main_drawn() const { return main_drawn_; }
    void set_main_drawn(int64_t value) { main_drawn_ = value; }
    [[nodiscard]] bool get_node_free() const { return node_free_; }
    [[nodiscard]] godot::Node* get_batch() const { return batch_; }
    // The branch's material and this body's part nodes, under the script's own names: two probes
    // read them to check what the crowd wears and to re-run the per-body write.
    [[nodiscard]] godot::Ref<godot::ShaderMaterial> get_batch_material_p() const { return batch_material_; }
    [[nodiscard]] godot::Array get_batch_nodes_p() const { return batch_nodes_; }
    [[nodiscard]] int64_t get_batch_node_count() const { return batch_nodes_.size(); }
    // How often the crowd's own passes run; the probe measures another rate by setting
    // FARLANDS_POSE_SECONDS / FARLANDS_BODY_SECONDS in the environment.
    [[nodiscard]] double get_pose_seconds() const;
    [[nodiscard]] double get_body_seconds() const;

protected:
    // What a second mob's model states: its picture and its own export's boxes.
    // ZombieModel overrides both and reuses the rig, the batch and the clips.
    [[nodiscard]] virtual godot::Ref<godot::Texture2D> skin_texture() const;
    [[nodiscard]] virtual std::vector<GoblinPart> body_parts() const;

private:
    // --- the rig -------------------------------------------------------------------------
    void build_rig();
    [[nodiscard]] godot::AABB surfaces_box(const std::vector<int32_t>& surfaces) const;
    [[nodiscard]] godot::Vector3 part_pivot(const std::string& part,
                                           const godot::AABB& box) const;
    [[nodiscard]] godot::Ref<godot::ArrayMesh> part_mesh(const std::vector<int32_t>& surfaces,
                                                         const godot::Vector3& pivot);
    // This class's own identity in the two caches: the surface split and the skin are the
    // class's, so the source mesh alone is not a rig's identity.
    [[nodiscard]] godot::String cache_key() const;

    // --- the batch -----------------------------------------------------------------------
    void init_batch();
    void push_batch();
    [[nodiscard]] godot::Dictionary part_meshes() const;
    void free_part_meshes();
    void free_part_nodes();
    void restore_part(const godot::String& part_name);
    void free_animation_hosts();
    [[nodiscard]] godot::Node* resolve_speed_owner();

    // --- the two hands -------------------------------------------------------------------
    void sync_offhand();
    void sync_main_hand();
    [[nodiscard]] int64_t hand_id(const char* field, const char* getter, int reader);
    [[nodiscard]] int reader_for(godot::Node* body, const char* field, const char* getter) const;

    // --- the neck ------------------------------------------------------------------------
    void turn_head(const godot::Quaternion& want, double ease_seconds);

    godot::Ref<godot::Mesh> source_mesh_;

    // The neck: the point it is looking at, how far the ticks have turned it, and how far
    // the drawn head has eased onto that step.
    godot::Vector3 look_point_;
    bool has_look_ = false;
    godot::Quaternion step_q_;
    double head_accum_ = 0.0;
    double head_delta_ = 1.0 / 60.0;

    // The batch: the crowd's node, this body's slot in it, and its part nodes in the
    // batch's own order (resolved once: an order that cannot change after the rig exists).
    godot::Node3D* batch_ = nullptr;
    godot::ObjectID batch_id_;
    godot::Ref<godot::ShaderMaterial> batch_material_;
    int64_t batch_slot_ = -1;
    godot::Array batch_nodes_;

    // A batched body's parts leave the tree (the crowd draws them), so a hand item has
    // nowhere to hang: the arm of a body whose hand fills comes back, and this is where it
    // came from.
    bool node_free_ = false;
    std::unordered_map<godot::MeshInstance3D*, std::pair<godot::Node*, godot::Transform3D>>
        freed_home_;
    // The meshes taken off the two arms a hand can fill, so `restore_part` can give one
    // back: a held item's seat is measured off its arm's mesh.
    std::unordered_map<std::string, godot::Ref<godot::Mesh>> arm_meshes_;

    // What each hand was last drawn with, so an unchanged frame costs one comparison.
    int64_t offhand_drawn_ = 0;
    int64_t main_drawn_ = 0;
    // The body a hand is read off, and how it answers: a field, a getter, or nothing.
    godot::Node* hand_body_ = nullptr;
    int reader_off_ = 0;
    int reader_main_ = 0;
};

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_MODEL_HPP
