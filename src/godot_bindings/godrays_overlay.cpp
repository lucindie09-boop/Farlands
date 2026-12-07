#include "godot_bindings/godrays_overlay.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "ui/godrays_math.hpp"

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>

using namespace godot;

namespace {

constexpr const char* kShaderPath = "res://assets/shaders/godrays.gdshader";
constexpr const char* kChunkManagerPath = "/root/Main/ChunkManager";
// How far out the sun is projected from; only its direction matters, and this keeps the
// point well outside anything the camera could be inside of.
constexpr double kSunDistance = 5000.0;
// Real depth along the view axis before unprojecting: the camera plane itself is where
// `facing` crosses zero, and unprojecting a point on it is undefined.
constexpr double kMinDepth = 0.5;

} // namespace

void GodRaysOverlay::set_chunk_manager(Node* value) {
    chunk_manager_ = value;
    // `cast_to` does not take a null: nothing in the tree means no sun, not a crash.
    sun_source_ = value == nullptr ? nullptr : Object::cast_to<VoxelEngine::ChunkManager>(value);
}

void GodRaysOverlay::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    set_anchors_preset(Control::PRESET_FULL_RECT);
    if (get_material().is_null()) {
        const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(kShaderPath);
        const Ref<Shader> shader = loaded;
        if (shader.is_valid()) {
            material_.instantiate();
            material_->set_shader(shader);
            set_material(material_);
        }
    } else {
        material_ = get_material();
    }
}

void GodRaysOverlay::_process(double delta) {
    (void)delta;
    // Out of the tree there is no camera to unproject through, and this body is bound
    // for probes that may step a node before it is added.
    if (get_viewport() == nullptr) {
        return;
    }
    if (camera_ == nullptr) {
        camera_ = get_viewport()->get_camera_3d();
    }
    if (chunk_manager_ == nullptr) {
        set_chunk_manager(get_node_or_null(kChunkManagerPath));
    }
    if (camera_ == nullptr || sun_source_ == nullptr || material_.is_null()) {
        return;
    }

    const Vector3 raw = sun_source_->get_sun_direction();
    if (raw.length_squared() < 0.0001) {
        return;
    }
    const Vector3 sun = raw.normalized();
    const Vector2 viewport = get_viewport_rect().size;
    if (viewport.x <= 0.0 || viewport.y <= 0.0) {
        return;
    }

    last_samples_ = VoxelEngine::ray_samples(viewport.y, quality_, samples_override_);
    material_->set_shader_parameter("num_samples", last_samples_);

    project_body(sun, true, "sun_screen_uv", "sun_visibility");
    project_body(-sun, false, "moon_screen_uv", "moon_visibility");
}

void GodRaysOverlay::project_body(const Vector3& direction, bool low_sun_ramp,
                                  const char* uv_parameter, const char* visibility_parameter) {
    const Vector3 cam_forward = -camera_->get_global_transform().basis.get_column(2);
    const Vector2 viewport = get_viewport_rect().size;
    const Vector3 eye = camera_->get_global_position();
    double visibility = VoxelEngine::ray_visibility(cam_forward.dot(direction), direction.y,
                                                    low_sun_ramp);
    if (visibility > 0.0) {
        const Vector3 world = eye + direction * kSunDistance;
        // The guard that keeps a point on the camera plane from being unprojected; the
        // script left the visibility as it stood when the guard failed, and so does this.
        if ((world - eye).dot(cam_forward) > kMinDepth) {
            const Vector2 uv = camera_->unproject_position(world) / viewport;
            visibility *= VoxelEngine::ray_edge_fade(uv.x) * VoxelEngine::ray_edge_fade(uv.y);
            material_->set_shader_parameter(uv_parameter, uv);
        }
    }
    material_->set_shader_parameter(visibility_parameter, visibility);
}

void GodRaysOverlay::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &GodRaysOverlay::step);
    ClassDB::bind_method(D_METHOD("set_camera", "value"), &GodRaysOverlay::set_camera);
    ClassDB::bind_method(D_METHOD("get_camera"), &GodRaysOverlay::get_camera);
    ClassDB::bind_method(D_METHOD("set_chunk_manager", "value"), &GodRaysOverlay::set_chunk_manager);
    ClassDB::bind_method(D_METHOD("get_chunk_manager"), &GodRaysOverlay::get_chunk_manager);
    ClassDB::bind_method(D_METHOD("get_samples"), &GodRaysOverlay::get_samples);
    ClassDB::bind_method(D_METHOD("set_quality", "value"), &GodRaysOverlay::set_quality);
    ClassDB::bind_method(D_METHOD("get_quality"), &GodRaysOverlay::get_quality);
    ClassDB::bind_method(D_METHOD("set_samples_override", "value"),
                         &GodRaysOverlay::set_samples_override);
    ClassDB::bind_method(D_METHOD("get_samples_override"), &GodRaysOverlay::get_samples_override);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "quality"), "set_quality", "get_quality");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "samples_override"), "set_samples_override",
                 "get_samples_override");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "camera", PROPERTY_HINT_NODE_TYPE, "Camera3D"),
                 "set_camera", "get_camera");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "chunk_manager", PROPERTY_HINT_NODE_TYPE),
                 "set_chunk_manager", "get_chunk_manager");
}
