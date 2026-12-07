#ifndef FARLANDS_GODOT_BINDINGS_GODRAYS_OVERLAY_HPP
#define FARLANDS_GODOT_BINDINGS_GODRAYS_OVERLAY_HPP

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/vector3.hpp>

namespace VoxelEngine {
class ChunkManager;
} // namespace VoxelEngine

// Drives assets/shaders/godrays.gdshader, native. Replaces scripts/godrays_overlay.gd.
//
// Projects the sun's world-space direction (from the world's own day/night clock) into
// screen space every frame and fades the effect out when the sun swings behind the
// camera, sits on the horizon or leaves the frame — so the radial-scatter shader never
// gets a degenerate point to smear from. The arithmetic is pure in ui/godrays_math.hpp.
//
// `quality` is the settings menu's God Ray Quality row (percent of the
// resolution-derived tap count); `samples_override` is the probes' own tap count.
class GodRaysOverlay : public godot::ColorRect {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(GodRaysOverlay, godot::ColorRect)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    GodRaysOverlay() = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    // The frame body, bound for probes: a native `_process` is not callable by name.
    void step(double delta) { _process(delta); }

    godot::Camera3D* get_camera() const { return camera_; }
    void set_camera(godot::Camera3D* value) { camera_ = value; }
    godot::Node* get_chunk_manager() const { return chunk_manager_; }
    void set_chunk_manager(godot::Node* value);
    int32_t get_quality() const { return quality_; }
    void set_quality(int32_t value) { quality_ = value; }
    int32_t get_samples_override() const { return samples_override_; }
    void set_samples_override(int32_t value) { samples_override_ = value; }

    // Probe surface: the tap count the last frame actually asked the shader for.
    int32_t get_samples() const { return last_samples_; }

private:
    // One body (sun or moon): its screen position and how much of it to draw.
    void project_body(const godot::Vector3& direction, bool low_sun_ramp, const char* uv_parameter,
                      const char* visibility_parameter);

    godot::Camera3D* camera_ = nullptr;
    godot::Node* chunk_manager_ = nullptr;
    VoxelEngine::ChunkManager* sun_source_ = nullptr;
    godot::Ref<godot::ShaderMaterial> material_;
    int32_t quality_ = 100;
    int32_t samples_override_ = -1;
    int32_t last_samples_ = 0;
};

#endif // FARLANDS_GODOT_BINDINGS_GODRAYS_OVERLAY_HPP
