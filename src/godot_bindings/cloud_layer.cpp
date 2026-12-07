// The native CloudLayer node (the GDScript original is deleted): the bindings and properties
// the settings menu uses, the three layers and their materials, the frame body (wind,
// tile snap, day/night tint) and the main-thread half of generation. The lattice,
// mask and greedy mesh are in cloud_layer_generation.cpp and cloud_layer_mesh.cpp.

#include "godot_bindings/cloud_layer.hpp"

#include "godot_bindings/cached_node.hpp"

#include <godot_cpp/classes/geometry_instance3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace godot;
using namespace CloudLayerDetail;

namespace {

constexpr const char* kShaderPath = "res://assets/shaders/clouds.gdshader";

}  // namespace

CloudLayer::~CloudLayer() {
    if (generate_thread_.joinable()) {
        generate_thread_.join();
    }
}

void CloudLayer::_bind_methods() {
    ClassDB::bind_method(D_METHOD("get_day_color"), &CloudLayer::get_day_color);
    ClassDB::bind_method(D_METHOD("set_day_color", "color"), &CloudLayer::set_day_color);
    ClassDB::bind_method(D_METHOD("get_night_color"), &CloudLayer::get_night_color);
    ClassDB::bind_method(D_METHOD("set_night_color", "color"), &CloudLayer::set_night_color);
    ClassDB::bind_method(D_METHOD("get_cloud_layers"), &CloudLayer::get_cloud_layers);
    ClassDB::bind_method(D_METHOD("set_cloud_layers", "value"), &CloudLayer::set_cloud_layers);
    ClassDB::bind_method(D_METHOD("get_cloud_layer_spacing"),
                         &CloudLayer::get_cloud_layer_spacing);
    ClassDB::bind_method(D_METHOD("set_cloud_layer_spacing", "value"),
                         &CloudLayer::set_cloud_layer_spacing);

    // Names kept from the script: probe_cloud_boot.gd calls these directly to time
    // each stage and to hash the mask and the mesh.
    ClassDB::bind_method(D_METHOD("_cloud_values", "seed_value"), &CloudLayer::cloud_values);
    ClassDB::bind_method(D_METHOD("_count_above", "values", "threshold"),
                         &CloudLayer::count_above);
    ClassDB::bind_method(D_METHOD("_threshold_for_count", "values", "target_count"),
                         &CloudLayer::threshold_for_count);
    ClassDB::bind_method(D_METHOD("_generate_cloud_mask", "values", "threshold"),
                         &CloudLayer::generate_cloud_mask);
    ClassDB::bind_method(D_METHOD("_mask_to_texture", "mask"), &CloudLayer::mask_to_texture);
    ClassDB::bind_method(D_METHOD("_build_cloud_arrays", "mask"),
                         &CloudLayer::build_cloud_arrays);
    ClassDB::bind_method(D_METHOD("_arrays_to_mesh", "arrays"), &CloudLayer::arrays_to_mesh);
    ClassDB::bind_method(D_METHOD("step", "delta"), &CloudLayer::step);

    ADD_PROPERTY(PropertyInfo(Variant::COLOR, "day_color"), "set_day_color",
                 "get_day_color");
    ADD_PROPERTY(PropertyInfo(Variant::COLOR, "night_color"), "set_night_color",
                 "get_night_color");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "cloud_layers", PROPERTY_HINT_RANGE, "0,3,1"),
                 "set_cloud_layers", "get_cloud_layers");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "cloud_layer_spacing",
                              PROPERTY_HINT_RANGE, "16.0,512.0,16.0"),
                 "set_cloud_layer_spacing", "get_cloud_layer_spacing");
}

void CloudLayer::_ready() {
    VoxelEngine::cache_object(player_id_,
                              Object::cast_to<Node3D>(get_node_or_null("../Player")));
    VoxelEngine::cache_object(chunk_manager_id_, get_node_or_null("../ChunkManager"));

    // The layers are created empty and filled when generation returns: building them
    // here cost seconds of the first frame, which was the whole boot delay.
    const Ref<Shader> shader = ResourceLoader::get_singleton()->load(kShaderPath);
    for (int index = 0; index < kLayerCount; ++index) {
        MeshInstance3D* layer = index == 0 ? this : memnew(MeshInstance3D);
        if (index > 0) {
            layer->set_name(String("CloudLayerUpper") + String::num_int64(index));
            add_child(layer);
        }
        layer->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);

        Ref<ShaderMaterial> material;
        material.instantiate();
        material->set_shader(shader);
        material->set_shader_parameter("cloud_span", kCloudSpan);
        material->set_shader_parameter("opacity", kOpacity * kOpacityScale[index]);
        // The water material is priority 1 and writes depth. Every cloud layer is
        // drawn after it; the upper layers are ordered after the base so their
        // transparency composites over it.
        material->set_render_priority(2 + index);
        layer->set_material_override(material);
        layer_nodes_.push_back(layer);
        layer_materials_.push_back(material);
    }

    apply_layer_count();
    apply_layer_positions();
    set_global_position(Vector3(0.0, static_cast<float>(kCloudHeight), 0.0));
    place_cloud_tile();
    // The script started this at Thread.PRIORITY_LOW; generate_layers_thread asks
    // for the same lowest priority on Windows. The main thread does not wait for it
    // until the work is done.
    generate_thread_ = std::thread(&CloudLayer::generate_layers_thread, this);
}

void CloudLayer::_exit_tree() {
    if (generate_thread_.joinable()) {
        generate_thread_.join();
    }
}

void CloudLayer::_process(double delta) {
    if (generate_thread_.joinable() &&
        generated_ready_.load(std::memory_order_acquire)) {
        generate_thread_.join();
        attach_generated();
    }
    wind_offset_ = std::fmod(wind_offset_ + kWindSpeed * delta, kCloudTile);
    place_cloud_tile();
    update_cloud_color();
}

void CloudLayer::set_cloud_layers(int value) {
    // 0 means no cloud at all: every layer hides, sky only.
    cloud_layers_ = std::clamp(value, 0, kLayerCount);
    apply_layer_count();
}

void CloudLayer::set_cloud_layer_spacing(double value) {
    cloud_layer_spacing_ = std::clamp(value, 16.0, 512.0);
    apply_layer_positions();
}

void CloudLayer::generate_layers_thread() {
#ifdef _WIN32
    // The script started this thread at Thread.PRIORITY_LOW; std::thread has no
    // priority argument, so ask the platform for the same lowest priority.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#endif
    std::vector<std::vector<float>> values;
    values.push_back(CloudLayerDetail::cloud_values(kNoiseSeed));
    int base_count = CloudLayerDetail::count_above(values[0], kCloudThreshold);
    std::vector<double> thresholds;
    thresholds.push_back(kCloudThreshold);
    for (int index = 1; index < kLayerCount; ++index) {
        std::vector<float> layer_values =
            CloudLayerDetail::cloud_values(
                kNoiseSeed + static_cast<int64_t>(kLayerSeedStep) * index);
        const int target = static_cast<int>(
            std::round(static_cast<double>(base_count) * kCoverageScale[index]));
        thresholds.push_back(CloudLayerDetail::threshold_for_count(layer_values, target));
        values.push_back(std::move(layer_values));
    }
    std::vector<GeneratedLayer> generated;
    generated.reserve(kLayerCount);
    for (int index = 0; index < kLayerCount; ++index) {
        GeneratedLayer layer;
        layer.mask = CloudLayerDetail::generate_mask(values[index], thresholds[index]);
        layer.mesh = CloudLayerDetail::build_cloud_mesh(layer.mask);
        generated.push_back(std::move(layer));
    }
    generated_ = std::move(generated);
    generated_ready_.store(true, std::memory_order_release);
}

void CloudLayer::attach_generated() {
    const size_t count = std::min(generated_.size(), layer_nodes_.size());
    for (size_t index = 0; index < count; ++index) {
        layer_nodes_[index]->set_mesh(arrays_to_mesh(
            build_cloud_arrays_from_mesh(generated_[index].mesh)));
        layer_materials_[index]->set_shader_parameter(
            "cloud_texture", mask_to_texture_from_bytes(generated_[index].mask));
    }
    // The vectors are the copy the worker handed over; the meshes and textures now
    // own their bytes, so holding this would retain ~32 MB for the node's lifetime.
    generated_.clear();
    apply_layer_count();
}

void CloudLayer::apply_layer_count() {
    for (size_t index = 0; index < layer_nodes_.size(); ++index) {
        layer_nodes_[index]->set_visible(static_cast<int>(index) < cloud_layers_);
    }
}

void CloudLayer::apply_layer_positions() {
    for (size_t index = 0; index < layer_nodes_.size(); ++index) {
        layer_nodes_[index]->set_position(
            Vector3(0.0, static_cast<float>(cloud_layer_spacing_ * static_cast<double>(index)),
                    0.0));
    }
}

void CloudLayer::place_cloud_tile() {
    Node3D* player = VoxelEngine::resolve_cached<Node3D>(player_id_);
    if (player == nullptr) {
        return;
    }
    const double player_x = player->get_global_position().x;
    const double player_z = player->get_global_position().z;
    // Snap to the mask's tile grid, then carry the wind: the player stays inside the
    // volume, and both the mask and the extruded walls move by the same amount.
    const double tile_x =
        std::round((player_x - wind_offset_) / kCloudTile) * kCloudTile;
    const double tile_z = std::round(player_z / kCloudTile) * kCloudTile;
    set_global_position(Vector3(static_cast<float>(tile_x + wind_offset_),
                                static_cast<float>(kCloudHeight),
                                static_cast<float>(tile_z)));
}

void CloudLayer::update_cloud_color() {
    if (layer_materials_.empty()) {
        return;
    }
    // Match the environment's blend exactly. Its cycle reports day while it is
    // disabled, even if the stored time is midnight.
    double sun_elevation = 1.0;
    Node* chunk_manager = VoxelEngine::resolve_cached<Node>(chunk_manager_id_);
    if (chunk_manager != nullptr && chunk_manager->has_method("get_sun_direction")) {
        const Variant cycle_value = chunk_manager->get("day_night_cycle_enabled");
        bool cycle_enabled = true;
        if (cycle_value.get_type() != Variant::NIL) {
            cycle_enabled = bool(cycle_value);
        }
        if (cycle_enabled) {
            const Vector3 sun_direction = chunk_manager->call("get_sun_direction");
            sun_elevation = sun_direction.normalized().y;
        }
    }
    const double blend = std::clamp(
        (sun_elevation - kNightElevation) / (kDayElevation - kNightElevation), 0.0, 1.0);
    const Color color = night_color_.lerp(day_color_, static_cast<float>(blend));
    for (const Ref<ShaderMaterial>& material : layer_materials_) {
        material->set_shader_parameter("cloud_color", color);
    }
}

PackedFloat32Array CloudLayer::cloud_values(int64_t seed_value) const {
    const std::vector<float> values = CloudLayerDetail::cloud_values(seed_value);
    PackedFloat32Array packed;
    packed.resize(static_cast<int>(values.size()));
    std::memcpy(packed.ptrw(), values.data(), values.size() * sizeof(float));
    return packed;
}

int CloudLayer::count_above(const PackedFloat32Array& values, double threshold) const {
    int count = 0;
    for (int i = 0; i < values.size(); ++i) {
        if (values[i] > threshold) {
            ++count;
        }
    }
    return count;
}

double CloudLayer::threshold_for_count(const PackedFloat32Array& values,
                                       int64_t target_count) const {
    if (target_count <= 0 || values.is_empty()) {
        return 2.0;
    }
    std::vector<float> sorted(static_cast<size_t>(values.size()));
    if (values.size() > 0) {
        std::memcpy(sorted.data(), values.ptr(), sorted.size() * sizeof(float));
    }
    std::sort(sorted.begin(), sorted.end());
    const int last = static_cast<int>(sorted.size()) - 1;
    const int index = std::clamp(
        static_cast<int>(static_cast<int64_t>(sorted.size()) - target_count), 0, last);
    return static_cast<double>(sorted[static_cast<size_t>(index)]);
}

PackedByteArray CloudLayer::generate_cloud_mask(const PackedFloat32Array& values,
                                                double threshold) const {
    PackedByteArray mask;
    mask.resize(values.size());
    for (int i = 0; i < values.size(); ++i) {
        mask.set(i, values[i] > threshold ? 1 : 0);
    }
    return mask;
}

Ref<ImageTexture> CloudLayer::mask_to_texture(const PackedByteArray& mask) const {
    ERR_FAIL_COND_V_MSG(mask.size() != kMaskTexels, Ref<ImageTexture>(),
                        "Cloud mask must be 512x512.");
    return mask_to_texture_from_bytes(std::vector<uint8_t>(
        mask.ptr(), mask.ptr() + mask.size()));
}

Array CloudLayer::build_cloud_arrays(const PackedByteArray& mask) const {
    ERR_FAIL_COND_V_MSG(mask.size() != kMaskTexels, Array(),
                        "Cloud mask must be 512x512.");
    const std::vector<uint8_t> bytes(mask.ptr(), mask.ptr() + mask.size());
    return build_cloud_arrays_from_mesh(build_cloud_mesh(bytes));
}

Ref<ArrayMesh> CloudLayer::arrays_to_mesh(const Array& arrays) const {
    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    if (mesh.is_valid()) {
        mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    }
    return mesh;
}

Ref<ImageTexture> CloudLayer::mask_to_texture_from_bytes(
    const std::vector<uint8_t>& mask) const {
    const Ref<Image> image =
        Image::create(kTextureSize, kTextureSize, false, Image::FORMAT_RGBA8);
    for (int y = 0; y < kTextureSize; ++y) {
        for (int x = 0; x < kTextureSize; ++x) {
            const bool cloud = mask[static_cast<size_t>(y) * kMaskSize + x] == 1;
            image->set_pixel(x, y,
                             cloud ? Color(1.0f, 1.0f, 1.0f, 1.0f)
                                   : Color(1.0f, 1.0f, 1.0f, 0.0f));
        }
    }
    return ImageTexture::create_from_image(image);
}

Array CloudLayer::build_cloud_arrays_from_mesh(const MeshData& data) const {
    PackedVector3Array vertices;
    vertices.resize(static_cast<int>(data.vertices.size()));
    if (!data.vertices.empty()) {
        std::memcpy(vertices.ptrw(), data.vertices.data(),
                    data.vertices.size() * sizeof(Vector3));
    }
    PackedColorArray colors;
    colors.resize(static_cast<int>(data.colors.size()));
    if (!data.colors.empty()) {
        std::memcpy(colors.ptrw(), data.colors.data(),
                    data.colors.size() * sizeof(Color));
    }
    PackedVector3Array normals;
    normals.resize(static_cast<int>(data.normals.size()));
    if (!data.normals.empty()) {
        std::memcpy(normals.ptrw(), data.normals.data(),
                    data.normals.size() * sizeof(Vector3));
    }
    PackedInt32Array indices;
    indices.resize(static_cast<int>(data.indices.size()));
    if (!data.indices.empty()) {
        std::memcpy(indices.ptrw(), data.indices.data(),
                    data.indices.size() * sizeof(int32_t));
    }
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = vertices;
    arrays[Mesh::ARRAY_COLOR] = colors;
    arrays[Mesh::ARRAY_NORMAL] = normals;
    arrays[Mesh::ARRAY_INDEX] = indices;
    return arrays;
}
