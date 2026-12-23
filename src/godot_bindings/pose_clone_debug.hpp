#ifndef FARLANDS_GODOT_BINDINGS_POSE_CLONE_DEBUG_HPP
#define FARLANDS_GODOT_BINDINGS_POSE_CLONE_DEBUG_HPP

#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/multi_mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <cstdint>

// The `dummy_egg` tool: a standing clone of the player model on top of the aimed block, frozen
// (`skip_head_look`), with a small bright cube at each of the model's own pivots, plus the path
// debug (P asks the planner for a route from the clone to the player, L toggles raw grid /
// string-pulled waypoints, P again clears).
//
// Ported from the old pose-clone tool script. The clone host stays a native `Dummy` body on
// purpose: its physics is the simulation the punch and the fall tests are read against, and the
// host has no movement of its own. What changed is the route: the overlay now drains `NavRouteCache` natively,
// so the once-per-frame poll is not a GDScript static call through a preloaded script.
class PoseCloneDebug : public godot::Node {
    // NOLINTNEXTLINE(bugprone-unhandled-self-assignment) - GDCLASS's copy assignment is an intentional no-op; a self-assign is a no-op either way
    GDCLASS(PoseCloneDebug, godot::Node)

public:
    static constexpr const char* kPathAction = "pose_clone_path";
    static constexpr const char* kPathToggleAction = "pose_clone_path_toggle";
    // Matches the transform Main.tscn applies to Player/PlayerModel: the glb is 0.05625-scaled (1
    // glb unit = 1/17.78 blocks) with a 180-degree yaw flip and a slight sink so the model's feet
    // sit on the stand point.
    static constexpr double kModelScale = 0.05625;
    static constexpr double kModelYOffset = -0.0844;
    // The glb's geometry is centred on glb z=1.5 while the node origin sits at z=0, so the model
    // lies 1.5 glb units toward its face from the origin; this puts the rotation axis on the host.
    static constexpr double kModelZOffset = 0.0844;
    // Marker size in glb units (world size = this * kModelScale).
    static constexpr double kPivotMarkerGlb = 2.0;

    PoseCloneDebug() = default;
    ~PoseCloneDebug() override = default;

    static void _bind_methods();

    void _unhandled_input(const godot::Ref<godot::InputEvent>& event) override;
    void _process(double delta) override;

    // The dummy_egg's entry point: a clone already standing is replaced rather than orphaned,
    // since `clone` is what the K toggle and the path debug refer to.
    void spawn();
    void despawn();
    // One line per MeshInstance3D: its model-local and world pivot, which is what the markers are
    // checked against.
    void print_pivots(godot::Node3D* model);

    [[nodiscard]] godot::Node3D* get_clone() const { return clone_; }
    [[nodiscard]] godot::MultiMeshInstance3D* get_overlay() const { return overlay_; }
    [[nodiscard]] int32_t get_path_job() const { return path_job_; }
    [[nodiscard]] godot::PackedVector3Array get_path_nodes() const { return path_nodes_; }
    [[nodiscard]] godot::PackedVector3Array get_path_waypoints() const { return path_waypoints_; }
    [[nodiscard]] bool get_path_truncated() const { return path_truncated_; }
    [[nodiscard]] bool get_show_waypoints() const { return show_waypoints_; }

private:
    void load_clone_assets();
    void spawn_at_aim();
    void plan_path();
    void clear_path();
    void rebuild_overlay();
    [[nodiscard]] godot::Node* chunk_manager() const;
    [[nodiscard]] godot::Transform3D clone_model_transform() const;
    void add_pivot_markers(godot::Node3D* model);

    // Loaded on first use, not at boot: the native body scene and the skin/texture set behind it
    // are ~40-50 ms of the launch, and this is a debug tool reached with K.
    godot::Ref<godot::PackedScene> player_scene_;
    godot::Ref<godot::Shader> pivot_shader_;

    godot::Node3D* clone_ = nullptr;

    // Path debug state: the job being awaited (0 = idle), the two point sets the engine returned,
    // and the overlay instance built from the selected set.
    int32_t path_job_ = 0;
    godot::MultiMeshInstance3D* overlay_ = nullptr;
    godot::Ref<godot::StandardMaterial3D> overlay_material_;
    godot::PackedVector3Array path_nodes_;
    godot::PackedVector3Array path_waypoints_;
    bool path_truncated_ = false;
    bool show_waypoints_ = false;
};

#endif // FARLANDS_GODOT_BINDINGS_POSE_CLONE_DEBUG_HPP
