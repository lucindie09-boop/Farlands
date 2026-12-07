#ifndef FARLANDS_GODOT_BINDINGS_PLAYER_MODEL_HPP
#define FARLANDS_GODOT_BINDINGS_PLAYER_MODEL_HPP

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_node.hpp>
#include <godot_cpp/classes/animation_node_animation.hpp>
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/animation_root_node.hpp>
#include <godot_cpp/classes/animation_tree.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/string_name.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>
#include <godot_cpp/variant/vector3i.hpp>
#include <godot_cpp/variant/vector4.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>

// The third-person body, ported from the retired scripts/player_model.gd.
//
// This is the parent every body shares: the player's own model and the goblin's
// (scripts/goblin_model.gd extends this class directly). `assets/models/player_model.tscn`
// is the native root with player.glb as its child, and `Main.tscn` instances that
// scene at Player/PlayerModel. The class owns what the old script owned: the rig
// pivots, the two clips and their blend tree, the native crowd pose tables, the world
// light, the two hands, the strike, the neck and the skin editor.
//
// The goblin overrides are dispatched back through the script (`_held_arm_name`,
// `_inspect_arm`, `_inspect_sign`, `_track_head_look`, `_arms_are_batched`,
// `_push_batch_hands`, `_skin_albedo`, `_make_body_material`) so its body is still
// the player's body with its own rig, picture, neck and batch, exactly as before.
// `make_body_material_base` is the bound native builder: a goblin's override calls
// `super.make_body_material_base()`, and that is the material-sharing seam.
//
// Probe surface: the `_`-named members are bound under the script's own names because
// probes read and write them (`_body_light`, `_body_meshes`, `_native_posed`,
// `_hand_swing`, `_clip_rest`, ...). The methods probes call are bound too.
class PlayerModel : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(PlayerModel, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    PlayerModel();
    ~PlayerModel() override;

    void _ready() override;
    void _process(double delta) override;
    void _exit_tree() override;

    // A GDScript subclass calls these from its own virtuals: the engine does not deliver
    // the native virtual to a script override. They are idempotent, because a base body
    // also gets the virtual directly.
    void native_ready();
    void native_process(double delta);
    void native_exit_tree();

    // --- the script's own surface ---------------------------------------------------------
    godot::Array rig_parts() const;
    void apply_rest_pose();
    void bake_pose_tables(const godot::Array& parts);
    godot::Ref<godot::ShaderMaterial> make_body_material();
    // Virtual so a native subclass (GoblinModel and its own subclasses) is reached
    // the way the script's overrides were: the base body asks these questions, and a
    // mob's answers are its own. A script attached to a plain PlayerModel still wins
    // through `script_string`, because the engine does not deliver a native virtual to
    // a script override.
    [[nodiscard]] virtual godot::String held_arm_name() const;
    [[nodiscard]] virtual godot::String inspect_arm() const;
    [[nodiscard]] virtual double inspect_sign() const;
    virtual void track_head_look();
    [[nodiscard]] virtual bool arms_are_batched() const;
    virtual void push_batch_hands();
    void feed_hands();
    void hold_offhand(const godot::String& arm_name, int64_t id, double facing = 1.0);
    void hold_main(const godot::String& arm_name, int64_t id, double facing = 1.0);
    [[nodiscard]] godot::Vector3 get_offhand_global_position() const;
    [[nodiscard]] godot::Vector3 get_main_hand_global_position() const;
    void set_inspect_pose(bool on, double pitch = 0.0);
    void apply_hand_swing(double delta);
    void animate_body(double delta);
    void push_world_lighting(double delta);
    [[nodiscard]] double walk_speed();
    [[nodiscard]] double full_swing_rate() const;
    [[nodiscard]] godot::Dictionary batch_timing() const;

    // --- probes and the batch ------------------------------------------------------------
    [[nodiscard]] godot::Array get_body_meshes() const { return body_meshes_; }
    void set_body_meshes(const godot::Array& value) { body_meshes_ = value; }
    [[nodiscard]] godot::String get_clip() const { return clip_; }
    [[nodiscard]] double get_restart_blend() const { return restart_blend_; }
    [[nodiscard]] double inspect_sign_base() const { return -1.0; }
    [[nodiscard]] godot::Node3D* get_chest_pivot() const { return chest_pivot_; }
    void set_restart_blend(double value) { restart_blend_ = value; }
    [[nodiscard]] godot::Dictionary get_clip_rest() const { return clip_rest_; }
    void set_clip_rest(const godot::Dictionary& value) { clip_rest_ = value; }
    [[nodiscard]] godot::Ref<godot::ShaderMaterial> get_body_material() const {
        return body_material_;
    }
    void set_body_material(const godot::Ref<godot::ShaderMaterial>& value) {
        body_material_ = value;
    }
    [[nodiscard]] godot::Node* get_chunk_manager() const { return chunk_manager_; }
    void set_chunk_manager(godot::Node* value) { chunk_manager_ = value; }
    [[nodiscard]] godot::AnimationTree* get_animation_tree() const { return tree_; }
    void set_animation_tree(godot::AnimationTree* value) { tree_ = value; }
    [[nodiscard]] godot::AnimationPlayer* get_clip_player() const { return clip_player_; }
    void set_clip_player(godot::AnimationPlayer* value) { clip_player_ = value; }
    [[nodiscard]] godot::Ref<godot::Animation> get_run_clip() const { return run_clip_; }
    void set_run_clip(const godot::Ref<godot::Animation>& value) { run_clip_ = value; }

    [[nodiscard]] bool get_native_posed() const { return native_posed_; }
    void set_native_posed(bool value) { native_posed_ = value; }
    [[nodiscard]] bool get_native_frame() const { return native_frame_; }
    void set_native_frame(bool value) { native_frame_ = value; }
    [[nodiscard]] bool get_scripted_frame() const { return scripted_frame_; }
    void set_scripted_frame(bool value) { scripted_frame_ = value; }
    [[nodiscard]] bool get_pose_native() const { return pose_native_; }
    void set_pose_native(bool value) { pose_native_ = value; }
    [[nodiscard]] godot::String get_pose_rig() const { return pose_rig_; }
    void set_pose_rig(const godot::String& value) { pose_rig_ = value; }

    [[nodiscard]] double get_body_height() const { return body_height_; }
    void set_body_height(double value) { body_height_ = value; }
    [[nodiscard]] godot::Vector4 get_body_light() const { return body_light_; }
    void set_body_light(const godot::Vector4& value) { body_light_ = value; }
    [[nodiscard]] bool get_body_light_ready() const { return body_light_ready_; }
    [[nodiscard]] godot::Vector3i get_light_cell() const { return light_cell_; }
    [[nodiscard]] double get_light_refresh() const { return light_refresh_; }
    [[nodiscard]] double get_hand_feed_timer() const { return hand_feed_timer_; }
    void set_hand_feed_timer(double value) { hand_feed_timer_ = value; }

    [[nodiscard]] godot::Node3D* get_head() const { return head_; }
    [[nodiscard]] godot::MeshInstance3D* get_held_arm() const { return held_arm_; }
    [[nodiscard]] godot::Node3D* get_held_pivot() const { return held_pivot_; }
    [[nodiscard]] godot::Node3D* get_swing_pivot() const { return swing_pivot_; }
    [[nodiscard]] godot::Node3D* get_other_pivot() const { return other_pivot_; }
    [[nodiscard]] godot::MeshInstance3D* get_held_item() const { return held_item_; }
    [[nodiscard]] godot::Dictionary get_offhand() const { return offhand_; }
    void set_offhand(const godot::Dictionary& value) { offhand_ = value; }
    [[nodiscard]] godot::Dictionary get_main_hand_item() const { return main_hand_item_; }
    void set_main_hand_item(const godot::Dictionary& value) { main_hand_item_ = value; }
    [[nodiscard]] godot::Dictionary get_held_meshes() const { return held_meshes_; }

    [[nodiscard]] double get_swing() const { return swing_; }
    void set_swing(double value) { swing_ = value; }
    [[nodiscard]] double get_hand_swing() const { return hand_swing_; }
    void set_hand_swing(double value) { hand_swing_ = value; }
    [[nodiscard]] double get_hand_swing_strength() const { return hand_swing_strength_; }
    void set_hand_swing_strength(double value) { hand_swing_strength_ = value; }
    [[nodiscard]] double get_inspect_share() const { return inspect_share_; }
    [[nodiscard]] double get_run_time() const { return run_time_; }
    void set_run_time(double value) { run_time_ = value; }
    [[nodiscard]] double get_idle_time() const { return idle_time_; }
    void set_idle_time(double value) { idle_time_ = value; }
    [[nodiscard]] bool get_held_swing_half() const { return held_swing_half_; }
    [[nodiscard]] godot::Node* get_speed_owner() const { return speed_owner_; }
    void set_speed_owner(godot::Node* value) { speed_owner_ = value; }
    [[nodiscard]] bool get_speed_owner_resolved() const { return speed_owner_resolved_; }
    void set_speed_owner_resolved(bool value) { speed_owner_resolved_ = value; }

    [[nodiscard]] bool get_skip_head_look() const { return skip_head_look_; }
    void set_skip_head_look(bool value) { skip_head_look_ = value; }
    [[nodiscard]] bool get_inspect_pose() const { return inspect_pose_; }
    void set_inspect_pose_flag(bool value) { inspect_pose_ = value; }
    [[nodiscard]] double get_inspect_pitch() const { return inspect_pitch_; }
    void set_inspect_pitch(double value) { inspect_pitch_ = value; }
    [[nodiscard]] bool get_uv_overlay_enabled() const { return uv_overlay_enabled_; }
    void set_uv_overlay_enabled(bool value) { uv_overlay_enabled_ = value; }
    [[nodiscard]] godot::Color get_paint_color() const { return paint_color_; }

    [[nodiscard]] godot::Ref<godot::Texture2D> get_skin_texture() const { return skin_texture_; }
    void set_skin_texture(const godot::Ref<godot::Texture2D>& value) { skin_texture_ = value; }
    [[nodiscard]] godot::Ref<godot::Texture2D> skin_albedo();

    // --- skin editor, kept callable by the settings menu and tools -----------------------
    void set_uv_overlay(bool enabled);
    void apply_skin_texture();
    void set_paint_color(const godot::Color& color) { paint_color_ = color; }
    void paint_texel(const godot::Vector2& uv, const godot::Color& color);
    void undo_texel(int64_t px, int64_t py, const godot::Color& color);
    [[nodiscard]] godot::Ref<godot::Image> get_paint_image();
    void load_skin_image(const godot::Ref<godot::Image>& image);
    void apply_gray_noise(const godot::Ref<godot::Image>& base,
                          const godot::Ref<godot::Image>& noise_map, double amount);
    void set_noise(double severity);
    void fill_uv_rect(const godot::Vector2& lo, const godot::Vector2& hi,
                      const godot::Color& color);
    void fill_box_local(const godot::Vector2& lo, const godot::Vector2& hi,
                        const godot::Color& color);
    [[nodiscard]] godot::Node* manager() const;

protected:
    static void _bind_methods();

private:
    // --- construction and frame ----------------------------------------------------------
    void init_world_lighting();
    void init_chest_pivot();
    void init_held_arm();
    void init_other_arm();
    void init_body_animation();
    void init_held_item();
    void connect_swing();
    void on_swung(double strength);
    void init_offhand(godot::MeshInstance3D* arm);
    void init_main_hand(godot::MeshInstance3D* arm);
    bool seat(const godot::Dictionary& slot, int64_t id);
    bool hold(godot::MeshInstance3D* item, int64_t id);
    [[nodiscard]] godot::Dictionary main_hand() const;
    [[nodiscard]] bool main_hand_filled() const;
    [[nodiscard]] godot::Node3D* hand_parent(godot::MeshInstance3D* arm) const;
    [[nodiscard]] godot::Ref<godot::ArrayMesh> held_mesh_of(int64_t id,
                                                             const godot::Ref<godot::Texture2D>& tex);
    [[nodiscard]] godot::Ref<godot::ArrayMesh> mesh_from(const godot::Dictionary& data) const;
    void update_held_item();
    void update_offhand_light();
    void update_main_hand_light();
    void feed_hand_material(const godot::Ref<godot::ShaderMaterial>& material);
    void pose_held_arm(bool held);
    void hold_inspect_pose(double delta);
    void set_held_swing(bool held);
    void install_run_clip(const godot::Ref<godot::Animation>& clip);
    [[nodiscard]] godot::Ref<godot::Animation> run_clip_full() const;
    [[nodiscard]] godot::Ref<godot::Animation> run_clip_halved() const;
    [[nodiscard]] godot::String rig_clip_key() const;
    [[nodiscard]] godot::String own_clip_key() const;
    [[nodiscard]] godot::Ref<godot::AnimationLibrary> clip_library();
    [[nodiscard]] godot::Ref<godot::Animation> rest_clip();
    [[nodiscard]] godot::Ref<godot::Animation> clip_for_rig(
        const godot::Ref<godot::Animation>& source, const godot::String& clip_name);
    [[nodiscard]] godot::Ref<godot::AnimationNodeAnimation> anim_node(
        const godot::StringName& animation) const;
    [[nodiscard]] godot::Ref<godot::AnimationRootNode> build_tree() const;
    void capture_clip_base();
    [[nodiscard]] godot::String part_path(const godot::String& part) const;
    [[nodiscard]] godot::String part_of_path(const godot::String& path) const;
    void prepare_run_clip();
    void add_rest_tracks(const godot::Ref<godot::Animation>& clip) const;
    void advance_native_pose(double delta);
    [[nodiscard]] bool has_rotation_track(const godot::Ref<godot::Animation>& clip,
                                          const godot::String& part) const;
    [[nodiscard]] godot::PackedFloat32Array pose_table(const godot::Array& parts,
                                                       const godot::Ref<godot::Animation>& clip,
                                                       bool as_delta) const;
    [[nodiscard]] godot::Dictionary rest_by_path() const;
    void make_body_meshes();
    [[nodiscard]] godot::Node* world_chunk_manager() const;
    [[nodiscard]] double body_centre_height() const;
    [[nodiscard]] godot::Vector4 ease_light(const godot::Vector4& current,
                                            const godot::Vector4& target, double delta) const;
    void feed_material(const godot::Ref<godot::ShaderMaterial>& material);
    [[nodiscard]] godot::Node* resolve_speed_owner();
    [[nodiscard]] godot::Node* look_controller();
    [[nodiscard]] godot::Node* resolve_look_controller();
    [[nodiscard]] double aim_pitch();
    void track_head_look_internal();
    [[nodiscard]] bool script_has(const godot::StringName& method) const;
    [[nodiscard]] godot::Variant call_script(const godot::StringName& method,
                                             const godot::Variant& arg = godot::Variant());
    [[nodiscard]] godot::String script_string(const godot::StringName& method,
                                             const godot::String& fallback) const;
    [[nodiscard]] double script_double(const godot::StringName& method,
                                       double fallback) const;
    [[nodiscard]] bool script_bool(const godot::StringName& method, bool fallback) const;
    void ensure_paint_texture();
    void swap_albedo_texture(const godot::Ref<godot::Texture2D>& texture);

    // --- state --------------------------------------------------------------------------
    godot::Ref<godot::Texture2D> skin_texture_;
    bool uv_overlay_enabled_ = false;
    godot::Color paint_color_ = godot::Color(1, 1, 1, 1);
    bool skip_head_look_ = false;
    bool inspect_pose_ = false;
    double inspect_pitch_ = 0.0;
    double inspect_share_ = 0.0;
    godot::Ref<godot::ShaderMaterial> uv_overlay_material_;
    godot::Ref<godot::Image> paint_image_;
    godot::Ref<godot::ImageTexture> paint_texture_;
    godot::Node3D* owner_ = nullptr;
    godot::Node3D* head_ = nullptr;
    bool ready_done_ = false;
    bool exit_done_ = false;
    int64_t last_process_frame_ = -1;

    godot::AnimationPlayer* clip_player_ = nullptr;
    godot::AnimationTree* tree_ = nullptr;
    godot::String clip_;
    double swing_ = 0.0;
    double swing_set_ = -1.0;
    double rate_set_ = -1.0;
    godot::Ref<godot::Animation> run_clip_;
    godot::Dictionary clip_rest_;
    godot::String clip_key_;

    godot::Ref<godot::ShaderMaterial> body_material_;
    godot::Array body_meshes_;
    godot::Node* chunk_manager_ = nullptr;
    double body_height_ = 0.0;
    godot::Vector4 body_light_;
    godot::Vector4 body_light_target_;
    godot::Vector4 light_pushed_ = godot::Vector4(INFINITY, INFINITY, INFINITY, INFINITY);
    godot::Vector3i light_cell_ = godot::Vector3i(-2147483647, -2147483647, -2147483647);
    double light_refresh_ = 0.0;
    double hand_feed_timer_ = 0.0;
    bool body_light_ready_ = false;

    godot::MeshInstance3D* held_arm_ = nullptr;
    godot::Node3D* held_pivot_ = nullptr;
    godot::Node3D* swing_pivot_ = nullptr;
    godot::Node3D* other_pivot_ = nullptr;
    double hand_swing_ = 0.0;
    double hand_swing_strength_ = 1.0;
    godot::Quaternion restart_swing_;
    godot::Quaternion restart_chest_;
    godot::Quaternion restart_other_;
    double restart_blend_ = 1.0;
    godot::AABB held_arm_box_;
    godot::Node* held_controller_ = nullptr;
    godot::MeshInstance3D* held_item_ = nullptr;
    godot::Ref<godot::ShaderMaterial> held_material_;
    godot::Dictionary held_meshes_;
    int64_t held_id_ = -1;
    godot::Dictionary offhand_;
    godot::Dictionary main_hand_item_;
    bool held_swing_half_ = false;

    bool native_posed_ = false;
    bool native_frame_ = false;
    bool scripted_frame_ = false;
    godot::String pose_rig_;
    bool pose_native_ = false;
    double run_time_ = 0.0;
    double idle_time_ = 0.0;
    godot::Node* speed_owner_ = nullptr;
    bool speed_owner_resolved_ = false;
    godot::Node* look_controller_cache_ = nullptr;
    bool look_controller_resolved_ = false;
    godot::Node3D* chest_pivot_ = nullptr;

    mutable godot::Ref<godot::Script> hook_script_;
    mutable std::unordered_map<std::string, bool> hook_cache_;
    godot::Ref<godot::Script> clip_retarget_script_;
    godot::Ref<godot::Script> item_poses_script_;
    godot::Ref<godot::Animation> clip_idle_;
    godot::Ref<godot::Animation> clip_run_;
    godot::Ref<godot::Shader> body_shader_;
    godot::Ref<godot::Shader> item_shader_;
    godot::Ref<godot::Shader> uv_overlay_shader_;
};

#endif // FARLANDS_GODOT_BINDINGS_PLAYER_MODEL_HPP
