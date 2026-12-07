#ifndef FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_HPP
#define FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_HPP

#include "godot_bindings/cloud_layer_internal.hpp"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

// The world-space cloud volume, ported from the GDScript original (now deleted).
//
// A tileable 512x512 alpha mask is generated from a periodic lattice, extruded four
// blocks, and covered greedily for the top and bottom with a wall on every edge that
// meets empty space. The mask, the mesh and the upper layers' thresholds are produced
// on a low-priority thread (no engine object is touched there) and turned into
// ImageTextures and ArrayMeshes on the main thread in `_process`. The node snaps to
// the 3,072-block tile grid and carries the wind offset, so the whole volume drifts
// together instead of the walls sliding with the player.
//
// The public surface is the script's: `day_color`, `night_color`, `cloud_layers` and
// `cloud_layer_spacing` are properties the settings menu reads and writes, the two
// `set_cloud_*` methods are what the sliders call, and the `_cloud_values`-family
// methods are what probes/probe_cloud_boot.gd times and hashes. `step` is the frame
// body, bound for probes because a native `_process` is not callable by name.
class CloudLayer : public godot::MeshInstance3D {
    GDCLASS(CloudLayer, godot::MeshInstance3D)

public:
    CloudLayer() = default;
    ~CloudLayer() override;

    static void _bind_methods();

    void _ready() override;
    void _exit_tree() override;
    void _process(double delta) override;
    void step(double delta) { _process(delta); }

    godot::Color get_day_color() const { return day_color_; }
    void set_day_color(const godot::Color& color) { day_color_ = color; }
    godot::Color get_night_color() const { return night_color_; }
    void set_night_color(const godot::Color& color) { night_color_ = color; }

    int get_cloud_layers() const { return cloud_layers_; }
    void set_cloud_layers(int value);
    double get_cloud_layer_spacing() const { return cloud_layer_spacing_; }
    void set_cloud_layer_spacing(double value);

    // The probe-facing generation steps. They are stateless and safe on a bare node,
    // which is how probe_cloud_boot.gd times them.
    godot::PackedFloat32Array cloud_values(int64_t seed_value) const;
    int count_above(const godot::PackedFloat32Array& values, double threshold) const;
    double threshold_for_count(const godot::PackedFloat32Array& values,
                               int64_t target_count) const;
    godot::PackedByteArray generate_cloud_mask(const godot::PackedFloat32Array& values,
                                               double threshold) const;
    godot::Ref<godot::ImageTexture> mask_to_texture(
        const godot::PackedByteArray& mask) const;
    godot::Array build_cloud_arrays(const godot::PackedByteArray& mask) const;
    godot::Ref<godot::ArrayMesh> arrays_to_mesh(const godot::Array& arrays) const;

private:
    void generate_layers_thread();
    void attach_generated();
    void apply_layer_count();
    void apply_layer_positions();
    void place_cloud_tile();
    void update_cloud_color();

    godot::Ref<godot::ImageTexture> mask_to_texture_from_bytes(
        const std::vector<uint8_t>& mask) const;
    godot::Array build_cloud_arrays_from_mesh(
        const CloudLayerDetail::MeshData& data) const;

    godot::Color day_color_ = godot::Color(1.0f, 1.0f, 1.0f, 1.0f);
    godot::Color night_color_ = godot::Color(0.0f, 0.0f, 0.0f, 1.0f);
    int cloud_layers_ = CloudLayerDetail::kLayerCount;
    double cloud_layer_spacing_ = CloudLayerDetail::kLayerSpacing;

    // The three layers (the first is this node) and the material each is drawn with.
    // The nodes are created here and owned by this node, so they cannot be freed
    // independently in normal use; the animation of the upper layers is a visibility
    // and a position, never a replaced node.
    std::vector<godot::MeshInstance3D*> layer_nodes_;
    std::vector<godot::Ref<godot::ShaderMaterial>> layer_materials_;

    // The player and the world's engine, cached by instance ID (a raw pointer would
    // dangle when either is rebuilt).
    uint64_t player_id_ = 0;
    uint64_t chunk_manager_id_ = 0;

    double wind_offset_ = 0.0;

    // The generation thread writes only plain vectors, then flips `generated_ready_`;
    // the main thread joins and converts. One thread, started in `_ready`.
    std::thread generate_thread_;
    std::atomic<bool> generated_ready_{false};
    std::vector<CloudLayerDetail::GeneratedLayer> generated_;
};

#endif  // FARLANDS_GODOT_BINDINGS_CLOUD_LAYER_HPP
