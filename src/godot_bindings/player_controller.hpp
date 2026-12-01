#ifndef FARLANDS_PLAYER_CONTROLLER_NODE_HPP
#define FARLANDS_PLAYER_CONTROLLER_NODE_HPP

#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/vector3i.hpp>

#include <cstdint>

#include "engine/player_controller.hpp"
#include "core/inventory.hpp"
#include "engine/voxel_engine_controller.hpp"

namespace VoxelEngine {
class CollisionResolver;
class ChunkManager;
}

class PlayerController : public godot::Node3D {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(PlayerController, godot::Node3D)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    PlayerController();
    ~PlayerController() override;

    void _ready() override;
    void _exit_tree() override;
    void _process(double delta) override;
    void _input(const godot::Ref<godot::InputEvent> &p_event) override;

    // Bound API
    void toggle_fly_mode();
    void break_block();
    void place_block();
    // Right-click entry point: a held item with a "use" action (data/items.json)
    // does that instead of placing, anything else falls through to place_block().
    void use_item();
    // True while the selected slot holds a wand: its clicks become wand_use /
    // wand_confirm / wand_menu signals instead of placing, mining or punching.
    [[nodiscard]] bool wand_held() const;
    int get_selected_block() const;
    void set_selected_block(int block_id);
    int get_block_edit_counter() const;
    // Hold-to-break state for the crack overlay: {active, x, y, z, stage}.
    godot::Dictionary get_break_state();
    
    // Inventory API
    int get_hotbar_slot_count(int slot) const;
    int get_hotbar_slot_block_id(int slot) const;
    int get_selected_hotbar_slot() const;
    void select_hotbar_slot(int slot);
    void set_hotbar_slot(int slot, int block_id, int count);
    // Whether the whole stack would fit, without taking any of it. The read-only
    // half of give_block, and the same test the mining collect gates on: a
    // pickup that asked by giving would keep whatever part fitted and report the
    // rest as refused, which would duplicate the item it left on the ground.
    bool can_add_block(int block_id, int count) const;
    int get_inventory_slot_count(int slot) const;
    int get_inventory_slot_block_id(int slot) const;
    void set_inventory_slot(int slot, int block_id, int count);
    bool give_block(int block_id, int count);
    void clear_inventory();
    // Crafting API: grid is 2x2 or 3x3 row-major block ids (0 = empty) with
    // parallel counts. match_recipe previews the result but only reports a
    // match when the grid actually holds every ingredient; craft_recipe
    // additionally returns the deducted grid plus the crafted output.
    godot::Dictionary match_recipe(const godot::PackedInt32Array& grid_ids,
                                   const godot::PackedInt32Array& grid_counts);
    godot::Dictionary craft_recipe(const godot::PackedInt32Array& grid_ids,
                                   const godot::PackedInt32Array& grid_counts);
    void save_inventory();
    bool load_inventory();
    bool set_active_texture_pack(const godot::String& pack_name);
    godot::PackedStringArray get_installed_pack_names() const;
    godot::String resolve_texture_path(const godot::String& texture_name) const;
    void set_inventory_open(bool open);
    bool is_inventory_open() const;

    // Crafting table 3x3 menu API
    void set_table_menu_open(bool open);
    bool is_table_menu_open() const;

    // Chat API
    void set_chat_open(bool open);
    bool is_chat_open() const;
    
    // Settings menu API
    void set_settings_open(bool open);
    bool is_settings_open() const;
    // The wand's menu is a modal UI like the others: the mouse is released, the
    // player stops walking and clicks belong to the menu, not the world.
    void set_wand_menu_open(bool open);
    bool is_wand_menu_open() const;
    
    void teleport_to(const godot::Vector3& pos);
    void set_fly_mode(bool on);
    bool get_fly_mode() const;

    // The look's PITCH, in radians, clamped to the same +/-90 degrees the mouse is: the yaw is the
    // node's own `rotation.y` (the input handler turns the node with `rotate_y`), so this is the
    // half of the look that is not a node property. `/coords` reads it back and `/tp` sets it, both
    // through `chat.gd`.
    float get_look_pitch() const;
    void set_look_pitch(float radians);

    // Health API (half-hearts, vanilla scale: 20 max)
    int get_health() const;
    void set_health(int value);
    bool is_dead() const;
    void die();
    void respawn();

    // Difficulty (0 peaceful, 1 easy, 2 normal, 3 hard): the first stage of the
    // receiving damage chain. It is kept here and pushed into the sim's
    // DamageInputs, leaving the other fields alone so the armor/effects added
    // later are not clobbered by a difficulty change.
    int get_difficulty() const;
    void set_difficulty(int value);

    // A blow from something in the world -- a mob's attack -- through the same
    // receiving chain a fall or a drown goes through. It is queued as an
    // attacker-caused source, so the hurt window paces repeats, the lean and the
    // `damaged` signal fire, and the push goes away from `attacker_position`.
    // `half_hearts` is what the attacker deals, before armor: the chain reduces it.
    void take_mob_hit(float half_hearts, const godot::Vector3& attacker_position);

    // A body pressed against this one adds velocity through here: the player's half of the
    // mutual push-apart (`Bodies.push_pair`), so a pack leans on the body it is crowding the
    // same way the bodies crowd each other. Not damage, and it opens no hurt window.
    void push(const godot::Vector3& velocity);

    // Ground state (true while on the floor) — used to pause walk bobbing midair.
    bool is_on_floor() const;
    bool is_in_water() const;
    // Remaining breath and its ceiling, in ticks (0 = the eye has been under a
    // liquid long enough that drowning is ticking). For a bubble HUD.
    int get_air() const { return sim_.get_air_ticks(); }
    int get_max_air() const { return VoxelEngine::PlayerSim::MAX_AIR; }
    
    void set_sensitivity(float s);
    float get_sensitivity() const;
    void set_fly_speed(float s);
    float get_fly_speed() const;

    // Third-person camera API. view: 0 = first person, 1 = behind the
    // player, 2 = in front of the player (F5 cycles 0 -> 1 -> 2 -> 0, matching
    // vanilla's thirdPersonView). The bool overloads stay for compatibility.
    void toggle_third_person();
    void set_third_person(bool on);
    bool get_third_person() const;
    void set_third_person_view(int view);
    int get_third_person_view() const;

    // Block-targeting ray — vanilla's eye-ray trace: the player's eye
    // position and look direction, independent of the camera, so every view
    // (first person, behind, in front) targets the same block.
    godot::Vector3 get_aim_origin() const;
    godot::Vector3 get_aim_direction() const;

    // Body state for the animated model (scripts/body_animator.gd), read once a
    // frame. The sim keeps the truth -- these are its own flags, not the body's
    // guesses from position deltas -- so a pose cannot lag a state change by a
    // frame. The velocity is in blocks per TICK (the sim's unit); a caller that
    // wants per-second scales it by TICK_RATE, the same convention as the sim.
    bool is_sneaking() const;
    bool is_sprinting() const;
    godot::Vector3 get_velocity() const;

protected:
    static void _bind_methods();
    // _bind_methods is one long table of ClassDB calls (58 methods, 8 signals, 4
    // properties); one function per area of the API keeps each list on a screen and
    // gives a new binding an obvious home. Signals and properties are added last,
    // in that order, as they have to be.
    static void bind_actions();
    static void bind_inventory_api();
    static void bind_ui_state();
    static void bind_tuning();
    static void bind_state_and_view();
    static void add_signals();
    static void add_properties();

private:
    void update_mouse_mode();
    // Accumulates break progress while LMB is held on a breakable block.
    void update_break_progress(float delta);

    // --- Pose-clone entity punching (vanilla 1.8.8) ---
    // The nearest node in the `pose_clone` group whose AABB the aim ray hits within punch
    // reach, or nullptr; `out_t` is its distance along the ray. The box is the body's own,
    // from its `body_size()` (a goblin's 0.6 x 1.4375, standing on its feet), and the
    // player's 0.6 x 1.8 for a body that reports none. Every spawned entity joins that group (the K-key dummy and the
    // spawn tool's goblins alike), so the pick is by DISTANCE rather than by group
    // order: the body under the crosshair is the one the click belongs to.
    Node* nearest_punch_target(float& out_t) const;
    // Distance along the aim ray to that body's AABB within punch reach, or -1 when
    // none is hit.
    float dummy_aim_hit_t() const;
    // True when a body is under the crosshair closer than the aimed block,
    // so LMB should punch it instead of mining (vanilla entity precedence).
    bool dummy_blocks_break_aim() const;
    // Punch it: viewmodel swing + vanilla knockback. Returns true on a hit.
    bool try_punch_dummy();
    // Writes `fluid_block` into the cell the crosshair is against (the cell a block
    // would be placed in). Returns true when it actually landed.
    bool pour_fluid_at_aim(VoxelEngine::BlockID fluid_block);
    // Empties the fluid SOURCE the crosshair is on into the held container,
    // swapping it for that fluid's filled bucket. Returns true when it landed.
    bool fill_bucket_at_aim();
    // Puts `partner` in the selected hotbar slot, keeping the stack's count: the
    // rod's cast/retract toggle (items.json "use" kind "swap"). Nothing in the
    // world is consulted — a swap has no target — and the change is announced with
    // `item_swapped` so the viewmodel can play the full punch. Returns true when
    // the slot actually changed.
    bool swap_held_item(VoxelEngine::BlockID partner);
    // The selected slot's item owns the player's dynamic light while it lights
    // one (items.json "light"); otherwise the light goes back to whatever the
    // scene's own toggle said before the item took it over.
    void update_held_light();
    // Re-attack interval while holding LMB on the dummy (vanilla attack cadence).
    float punch_cooldown_ = 0.0f;
    VoxelEngine::PlayerSim sim_;
    godot::Camera3D* camera_ = nullptr;
    VoxelEngine::CollisionResolver* collision_resolver_ = nullptr;
    // The ChunkManager is a sibling, not a child, so it is cached as an instance
    // ID and refreshed through refresh_cached_nodes() rather than trusted as a
    // raw pointer (see godot_bindings/cached_node.hpp). All three of these are
    // nulled in _exit_tree().
    VoxelEngine::ChunkManager* chunk_manager_ = nullptr;
    uint64_t chunk_manager_id_ = 0;
    VoxelEngine::Inventory inventory_;

    float pitch_ = 0.0f;
    float sensitivity_ = 0.003f;
    float fly_speed_ = 10.0f;
    bool fly_mode_ = false;
    bool inventory_open_ = false;
    bool table_menu_open_ = false;
    bool chat_open_ = false;
    bool settings_open_ = false;
    bool wand_menu_open_ = false;
    bool inventory_saved_ = false;
    float rendered_eye_height_ = 1.62f;
    int block_edit_counter_ = 0;
    // The held item currently driving the dynamic light, or AIR when the
    // selected slot does not light. `light_manual_enabled_` is the scene's own
    // player_light_enabled as it was when that item took the light over, so
    // putting the item away restores the setting instead of clobbering it.
    VoxelEngine::BlockID light_item_ = 0;
    bool light_manual_enabled_ = false;
    // Hold-to-break state. break_target_valid_ = a block is being mined (progress
    // may be paused); progress survives releasing LMB and resets on target change.
    bool break_target_valid_ = false;
    godot::Vector3i break_target_;
    int break_block_id_ = 0;
    float break_progress_ = 0.0f;
    static constexpr int MAX_HEALTH = 20;
    int health_ = MAX_HEALTH;
    // 0 peaceful .. 3 hard, vanilla's scale; the sim's DamageInputs.difficulty.
    int difficulty_ = 2;
    bool dead_ = false;
    bool needs_spawn_calc_ = true;
    int third_person_view_ = 0;
    godot::Node3D* model_ = nullptr;
    // Carries the player model's smoothed body yaw (Minecraft's
    // body-yaw): the body eases toward the travel direction while the
    // head stays glued to the camera, so the head visibly turns in third person.
    godot::Node3D* model_pivot_ = nullptr;
    float body_yaw_ = 0.0f;
    godot::Vector3 spawn_point_;
    // The bearing a registered hit shoves the body (world, horizontal, unit),
    // snapshotted the frame a hit lands and held for the whole hurt window, so
    // the lean the view draws recoils back along that shove. A hit with no
    // attacker (a fall, a drown) has no shove to take a bearing from, so one of
    // the two side axes is picked and the view rolls sideways instead.
    godot::Vector3 hurt_push_dir_ = godot::Vector3(0.0f, 0.0f, -1.0f);

    // Re-resolve the cached sibling nodes from their instance IDs, re-looking
    // them up when the ID no longer answers. Called once per frame before any of
    // them is touched.
    void refresh_cached_nodes();

    // The body Main.tscn instances as Player/PlayerModel, stood back up from
    // assets/models/player_model.tscn when the scene has lost the node. Null if the
    // scene cannot be loaded. Defined in godot_bindings/player_controller_body.cpp.
    godot::Node3D* build_body_from_model_file();
    // Position/orient the camera for the current view (0/1/2) with
    // Minecraft-style block collision (pull the third-person camera in before
    // it clips through terrain).
    void update_camera_transform(float eye_height, float delta);
    // Maximum camera distance along dir (from eye_world) that stays clear of
    // solid blocks; returns the pulled-in distance if the ray hits terrain.
    float camera_clear_distance(const godot::Vector3& eye_world,
                                const godot::Vector3& dir, float max_dist) const;
};

#endif // FARLANDS_PLAYER_CONTROLLER_NODE_HPP
