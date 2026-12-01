// The world light the viewmodel's shaders run on: the day/night uniforms pushed onto
// every material, and the light of the cell the eye is in, eased over a few frames.
// Ported from scripts/viewmodel.gd's `_push_world_lighting`, `_ease_light` and
// `_eye_position`. dropped_items.cpp runs the same ease per item.

#include "godot_bindings/viewmodel.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/player_controller.hpp"
#include "godot_bindings/viewmodel_internal.hpp"

#include <godot_cpp/classes/camera3d.hpp>

#include <cmath>

using namespace godot;

using namespace viewmodel;

void Viewmodel::push_world_lighting(double delta) {
    if (chunks_ == nullptr) {
        return;
    }
    chunks_->apply_item_lighting(material_);
    for (const Ref<ShaderMaterial>& arm_mat : arm_materials_) {
        chunks_->apply_item_lighting(arm_mat);
    }
    const Vector3 eye = eye_position();
    const Vector4 light =
        chunks_->get_light_at(static_cast<int32_t>(std::floor(eye.x)),
                             static_cast<int32_t>(std::floor(eye.y)),
                             static_cast<int32_t>(std::floor(eye.z)));
    if (!eye_light_ready_) {
        // The first frame has nothing to ease FROM: land on the cell's own value
        // instead of fading in from a black that was never on screen.
        eye_light_ = light;
        eye_light_ready_ = true;
    } else if (kLightEaseTime <= 0.0) {
        eye_light_ = light;
    } else {
        // Framerate-independent exponential ease: kLightEaseTime is the time constant,
        // so a step takes the same time to play out at any frame rate.
        eye_light_ = eye_light_.lerp(light, 1.0 - std::exp(-delta / kLightEaseTime));
    }
    if (item_ != nullptr) {
        item_->set_instance_shader_parameter("item_light", eye_light_);
    }
    for (MeshInstance3D* mi : arm_instances_) {
        mi->set_instance_shader_parameter("item_light", eye_light_);
    }
}

Vector3 Viewmodel::eye_position() const {
    const Camera3D* cam = Object::cast_to<Camera3D>(get_parent());
    if (cam != nullptr) {
        return cam->get_global_position();
    }
    if (player_ != nullptr) {
        return player_->get_global_position();
    }
    return get_global_position();
}
