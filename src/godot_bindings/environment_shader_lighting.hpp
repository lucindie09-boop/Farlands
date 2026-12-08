#ifndef FARLANDS_ENVIRONMENT_SHADER_LIGHTING_HPP
#define FARLANDS_ENVIRONMENT_SHADER_LIGHTING_HPP

// The engine's half of the item-material lighting: the values `EnvironmentController`
// keeps (a core struct now, `ItemShaderLighting`) pushed into one `ShaderMaterial`.
//
// It lives here rather than on the controller because it is the only part of that class
// that names a godot class, and `src/engine` includes the controller's header. Engine-side
// only: nothing under src/core or src/engine includes this.

#include "render/environment_controller.hpp"

#include "godot_bindings/convert.hpp"

#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

namespace VoxelEngine {

// Pushes the world's lighting state into one ITEM material -- a held block, a dropped
// item, the first-person arm. The values are the ones last sent to the terrain material,
// so an item can never disagree with the ground it is standing on; the item shader runs
// the terrain's own light model (assets/shaders/item_lighting.gdshaderinc) instead of the
// engine's sky/ambient.
inline void apply_item_shader_lighting(const EnvironmentController& environment,
                                       const godot::Ref<godot::ShaderMaterial>& material) {
    if (material.is_null()) return;
    const ItemShaderLighting light = environment.item_lighting();
    material->set_shader_parameter("sky_light_intensity", light.sky_intensity);
    material->set_shader_parameter("sky_light_color", convert::to_godot(light.sky_color));
    material->set_shader_parameter("sky_light_warmth", convert::to_godot(light.sky_warmth));
    // No AO: an item is a convex body in open air, and the item shader's own
    // face shading is all the occlusion it has (see the include).
    material->set_shader_parameter("darkness_color", convert::to_godot(light.darkness_color));
    material->set_shader_parameter("saturation", light.saturation);
    material->set_shader_parameter("contrast", light.contrast);
    material->set_shader_parameter("player_light_position", convert::to_godot(light.player_light_position));
    material->set_shader_parameter("player_light_radius", light.player_light_radius);
    material->set_shader_parameter("player_light_intensity", light.player_light_intensity);
    material->set_shader_parameter("player_light_color", convert::to_godot(light.player_light_color));
    // A fixed-size uniform array is read as a whole, so both arrays are always the full
    // length: the controller keeps the tail zeroed, and the count says how much is live.
    godot::PackedVector3Array positions;
    godot::PackedVector3Array colors;
    positions.resize(kMaxEntityLights);
    colors.resize(kMaxEntityLights);
    for (int32_t i = 0; i < kMaxEntityLights; ++i) {
        const EntityLight& one = light.entity_lights[static_cast<std::size_t>(i)];
        positions.set(i, godot::Vector3(one.x, one.y, one.z));
        colors.set(i, godot::Vector3(one.r, one.g, one.b));
    }
    material->set_shader_parameter("entity_light_positions", positions);
    material->set_shader_parameter("entity_light_colors", colors);
    material->set_shader_parameter("entity_light_count", light.entity_light_count);
    material->set_shader_parameter("entity_light_radius", kEntityLightRadius);
}

} // namespace VoxelEngine

#endif // FARLANDS_ENVIRONMENT_SHADER_LIGHTING_HPP
