#ifndef FARLANDS_GODOT_BINDINGS_HITBOX_OVERLAY_HPP
#define FARLANDS_GODOT_BINDINGS_HITBOX_OVERLAY_HPP

#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>

// Every body's collision box, drawn as world-space wireframe in X-ray, like the chunk grid beside
// it: the player's and each mob's.
//
// Ported from scripts/hitbox_overlay.gd. Three decisions came over with it and each is load-bearing:
// the box is the SIM's own (a body that reports `body_size()` is drawn with that; the player's
// standing/sneaking sizes are the fallback), a body's node is the centre of its footprint and its
// FEET (so the box stands from `position.y` up by `size.y` and reaches half a body each way in x and
// z), and it is rebuilt every frame because a body moves continuously. Only BODIES are drawn: a
// dropped pile's art already says where a pile is.
class HitboxOverlay : public godot::Node {
    GDCLASS(HitboxOverlay, godot::Node)

public:
    static constexpr const char* kToggleAction = "toggle_hitboxes";
    // The sim's sizes (src/engine/player_controller.cpp, PlayerSim::STANDING_SIZE/SNEAKING_SIZE).
    static constexpr double kStandingX = 0.6;
    static constexpr double kStandingY = 1.8;
    static constexpr double kSneakingY = 1.5;
    // How far from the player a body is still worth drawing, and how many in total.
    static constexpr double kRadius = 48.0;
    static constexpr int32_t kMaxBodies = 64;

    HitboxOverlay() = default;
    ~HitboxOverlay() override = default;

    static void _bind_methods();

    void _ready() override;
    void _unhandled_input(const godot::Ref<godot::InputEvent>& event) override;
    void _process(double delta) override;

    // Toggle from code as well as from the key (the probe drives this).
    void set_enabled(bool on);
    [[nodiscard]] bool is_enabled() const { return enabled_; }
    [[nodiscard]] godot::MeshInstance3D* get_mesh_instance() { return instance(); }
    // The boxes the last build drew, in world space: {"centre", "size", "kind"} per body.
    [[nodiscard]] godot::Array get_drawn_boxes() const { return drawn_; }

private:
    void build();
    [[nodiscard]] godot::Vector3 body_centre(const godot::Vector3& at,
                                             const godot::Vector3& size) const;
    [[nodiscard]] godot::Vector3 size_of(godot::Node* body,
                                         const godot::Vector3& standing) const;
    void cube(const godot::Vector3& centre, const godot::Vector3& size,
              const godot::Color& color);
    void line(const godot::Vector3& a, const godot::Vector3& b, const godot::Color& color);
    void ensure_instance();
    void apply_material();
    // The drawn node, resolved from its instance ID: a scene reload frees the instance while this
    // binding lives on, and a raw pointer to a freed node is a use-after-free, not a miss.
    [[nodiscard]] godot::MeshInstance3D* instance();
    [[nodiscard]] godot::Node3D* player() const;

    bool enabled_ = false;
    godot::Ref<godot::ImmediateMesh> mesh_;
    uint64_t mesh_id_ = 0;
    godot::Ref<godot::StandardMaterial3D> material_;
    godot::Array drawn_;
};

#endif // FARLANDS_GODOT_BINDINGS_HITBOX_OVERLAY_HPP
