#ifndef FARLANDS_GODOT_BINDINGS_VIEWMODEL_HPP
#define FARLANDS_GODOT_BINDINGS_VIEWMODEL_HPP

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <cstdint>
#include <vector>

class PlayerController;
namespace VoxelEngine {
class ChunkManager;
}

// The first-person hand: the held item or block, the arm, the punch/place swing, the
// walk bob, the mouse sway and the equip animation, ported from scripts/viewmodel.gd
// (deleted in the next commit, so the port and the deletion stay separate).
//
// Everything that depends only on numbers was already native beside this node --
// ViewmodelPose owns the swing/bob/sway curves and ViewmodelMeshes owns the cube, the
// shaped-block and the extruded-sprite geometry -- so this class is the glue: it builds
// the node tree (hand -> arm and swing pivot -> item), reads the hotbar, caches the
// meshes, pushes the world's light onto its shaders, and keeps the F12 adjustment HUD.
//
// The signal, the exported properties and the methods other files call are the
// script's, unchanged: `swung(strength)` is what the native PlayerModel plays the third-person
// stroke from, `punch()`/`place()` are called by the controller, the hotbar and the
// probes, and the `_`-named members below are bound under their script names because
// probes read and write them (probe_items.gd sets `_display_id` and calls
// `_update_item_transform`; probe_drop_swing.gd reads `_swing`).
class Viewmodel : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Viewmodel, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    Viewmodel() = default;

    void _ready() override;
    void _process(double delta) override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;
    // The same handler, bound for probes: a native `_input` is a virtual and cannot be
    // called from GDScript, and the F12 panel's keys are otherwise only reachable by
    // synthesizing real input.
    void inject_input(const godot::Ref<godot::InputEvent>& event);

    // The per-frame step, bound for the cost probe (a native `_process` is a virtual,
    // not callable from GDScript). It is the same code `_process` runs.
    void step(double delta) { _process(delta); }

    // A full punch (a hit, a throw, a dropped stack) and the weaker place stroke.
    void punch();
    void place();

    void set_chunk_manager_path(const godot::NodePath& path);
    [[nodiscard]] godot::NodePath get_chunk_manager_path() const { return chunk_manager_path_; }

    // Exported tuning, carried over with the script's names and defaults. arm_side,
    // arm_from, arm_grip, arm_size and arm_roll were the inputs of the script's
    // `_align_to_grip`, which nothing called; they stay exported so the .tscn and the
    // inspector keep every property the script had, and nothing reads them at runtime.
    [[nodiscard]] int32_t get_arm_index() const { return arm_index_; }
    void set_arm_index(int32_t value) { arm_index_ = value; }
    [[nodiscard]] double get_arm_side() const { return arm_side_; }
    void set_arm_side(double value) { arm_side_ = value; }
    [[nodiscard]] godot::Vector3 get_arm_from() const { return arm_from_; }
    void set_arm_from(const godot::Vector3& value) { arm_from_ = value; }
    [[nodiscard]] godot::Vector3 get_arm_grip() const { return arm_grip_; }
    void set_arm_grip(const godot::Vector3& value) { arm_grip_ = value; }
    [[nodiscard]] double get_arm_size() const { return arm_size_; }
    void set_arm_size(double value) { arm_size_ = value; }
    [[nodiscard]] double get_arm_roll() const { return arm_roll_; }
    void set_arm_roll(double value) { arm_roll_ = value; }
    [[nodiscard]] godot::Vector3 get_hold_from() const { return hold_from_; }
    void set_hold_from(const godot::Vector3& value) { hold_from_ = value; }

    // --- probe surface, bound under the script's own names ---------------------------
    [[nodiscard]] double get_swing() const { return swing_; }
    void set_swing(double value) { swing_ = value; }
    [[nodiscard]] double get_swing_place() const { return swing_place_; }
    void set_swing_place(double value) { swing_place_ = value; }
    [[nodiscard]] double get_swing_s() const { return swing_s_; }
    void set_swing_s(double value) { swing_s_ = value; }
    [[nodiscard]] double get_swing_angle() const { return swing_angle_; }
    void set_swing_angle(double value) { swing_angle_ = value; }
    [[nodiscard]] int32_t get_block_id() const { return block_id_; }
    void set_block_id(int32_t value) { block_id_ = value; }
    [[nodiscard]] int32_t get_display_id() const { return display_id_; }
    void set_display_id(int32_t value) { display_id_ = value; }
    [[nodiscard]] godot::Dictionary get_item_poses() const { return item_poses_; }
    [[nodiscard]] godot::Dictionary get_item_pose_by_id() const { return item_pose_by_id_; }
    [[nodiscard]] godot::Node3D* get_item_scale_node() const { return item_scale_node_; }
    [[nodiscard]] godot::MeshInstance3D* get_item() const { return item_; }
    [[nodiscard]] godot::String get_adjustment_mode() const { return adjustment_mode_; }
    void set_adjustment_mode(const godot::String& value) { adjustment_mode_ = value; }
    [[nodiscard]] godot::String item_pose_for(int64_t id) const;
    [[nodiscard]] godot::Vector3 eye_position() const;
    void update_item_transform();
    bool edit_item_pose(int64_t keycode);

protected:
    static void _bind_methods();

private:
    // --- construction ----------------------------------------------------------------
    void build_arm();
    void build_item();
    void create_hud();
    void load_block_definitions();
    void load_block_shapes();
    void load_item_poses();
    void flip_arm_mesh_uvs(godot::Node3D* arm);
    void apply_skin(godot::Node3D* arm);
    [[nodiscard]] godot::Ref<godot::ArrayMesh> build_cube_mesh() const;
    [[nodiscard]] godot::Ref<godot::ArrayMesh> generate_item_mesh(
        const godot::Ref<godot::Texture2D>& texture) const;
    [[nodiscard]] godot::Ref<godot::ArrayMesh> build_shaped_block_mesh(
        const godot::String& shape_key) const;
    [[nodiscard]] static godot::Ref<godot::ArrayMesh> mesh_from(
        const godot::Dictionary& data);
    [[nodiscard]] static godot::String remap_shape_for_viewmodel(const godot::String& shape);

    // --- the frame -------------------------------------------------------------------
    void tick_swing(double delta);
    [[nodiscard]] bool is_breaking() const;
    void push_world_lighting(double delta);
    void update_swing_hooks();
    void update_arm_animation(const godot::Vector3& current_rot,
                              const godot::Vector3& current_pos);
    void update_arm_rotation();
    void refresh_held_item();
    void update_block_transform();
    // One row of the F12 key table, applied to the arm's or the block's seven numbers.
    bool apply_tune(bool block, int32_t code);
    void update_hud_labels();
    void on_item_swapped(int64_t slot);

    godot::NodePath chunk_manager_path_ =
        godot::NodePath("../../../ChunkManager");
    // --- exported tuning --------------------------------------------------------------
    int32_t arm_index_ = 3;
    double arm_side_ = 1.0;
    godot::Vector3 arm_from_ = godot::Vector3(0.30, 0.25, -0.42);
    godot::Vector3 arm_grip_ = godot::Vector3(0.20, 0.10, -0.60);
    double arm_size_ = 0.72;
    double arm_roll_ = 90.0;
    godot::Vector3 hold_from_ = godot::Vector3(0.42, 0.10, -0.55);

    PlayerController* player_ = nullptr;
    godot::Node* chunk_node_ = nullptr;
    VoxelEngine::ChunkManager* chunks_ = nullptr;
    // The arm's mesh instances and the material each surface was given, so the world
    // light can be re-pushed onto them every frame (created in apply_skin).
    std::vector<godot::MeshInstance3D*> arm_instances_;
    std::vector<godot::Ref<godot::ShaderMaterial>> arm_materials_;
    godot::Node3D* hand_bob_ = nullptr;
    godot::Node3D* arm_root_ = nullptr;
    godot::Node3D* arm_pivot_ = nullptr;
    godot::Node3D* arm_ = nullptr;
    godot::Node3D* swing_node_ = nullptr;
    godot::Node3D* item_scale_node_ = nullptr;
    godot::MeshInstance3D* item_ = nullptr;
    godot::Ref<godot::ShaderMaterial> material_;
    // The eye's light, eased. The cell's value is the target, not the answer.
    godot::Vector4 eye_light_ = godot::Vector4(0.0, 0.0, 0.0, 1.0);
    bool eye_light_ready_ = false;
    godot::Ref<godot::ArrayMesh> cube_mesh_;
    int32_t block_id_ = -2;
    int32_t prev_block_id_ = -2;
    // The id ACTUALLY on screen this frame: for the first half of a swap the outgoing
    // item is still drawn, and its own pose must be the one applied.
    int32_t display_id_ = -2;
    double equip_ = 0.0;
    bool is_swapping_ = false;
    double swing_ = 0.0;
    double swing_place_ = 0.0;
    double swing_strength_ = 1.0;
    godot::Dictionary item_meshes_;
    godot::Dictionary shaped_block_meshes_;
    godot::Array block_defs_;
    godot::Vector3 item_sway_offset_;
    godot::Vector2 mouse_delta_;
    bool freeze_animations_ = false;
    // Set by `item_swapped` for ONE refresh, as a SLOT: that slot's id changed without
    // the hand changing what it holds (a rod's cast/retract), so the new mesh replaces
    // the old at once instead of being drawn in by the equip animation. -1 for none.
    int32_t instant_swap_slot_ = -1;
    godot::Dictionary block_shapes_;
    double walk_dist_ = 0.0;
    double bob_ = 0.0;
    godot::Vector3 last_pos_;
    bool has_last_pos_ = false;
    godot::Vector3 bob_offset_;
    godot::Vector3 bob_rotation_;
    // F12 adjustment HUD.
    godot::Control* hud_panel_ = nullptr;
    bool hud_visible_ = false;
    godot::String adjustment_mode_ = "ARM";
    double rotation_x_ = 10.0;
    double rotation_y_ = -16.0;
    double rotation_z_ = 0.0;
    double arm_scale_ = 1.17;
    double arm_position_x_ = 1.41;
    double arm_position_y_ = -0.1;
    double arm_position_z_ = -1.59;
    double block_rotation_x_ = 0.0;
    double block_rotation_y_ = -7.0;
    double block_rotation_z_ = 0.0;
    double block_scale_ = 0.83;
    double block_position_x_ = 0.15;
    double block_position_y_ = -0.36;
    double block_position_z_ = 0.23;
    // ITEM/ITEM2/ITEM3, each {rot, pos, scale, peak_rot, peak_pos}. A Dictionary, as
    // the script kept it, because probes read the table and the HUD edits it in place.
    godot::Dictionary item_poses_;
    godot::Dictionary item_pose_by_id_;
    double swing_s_ = 0.0;
    double swing_angle_ = 0.0;
};

#endif // FARLANDS_GODOT_BINDINGS_VIEWMODEL_HPP
