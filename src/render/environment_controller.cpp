#include "render/environment_controller.hpp"

// The engine's half of the environment: the three shader-facing objects this class holds
// behind pointers, and the conversions every push needs. The header names none of these,
// which is what lets an engine-free caller (src/engine) include it.
#include "render/fog_controller.hpp"
#include "render/material_manager.hpp"
#include "render/sky_controller.hpp"

#include "godot_bindings/convert.hpp"

#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>

namespace VoxelEngine {

namespace {

// The core types carry no comparison operators -- `base_types.hpp` is frozen for this
// wave -- so the dirty gate compares fields, which is what godot::Color's own `!=` did.
inline bool same_color(const farlands::Color& a, const farlands::Color& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

inline bool same_vec(const farlands::Vec3& a, const farlands::Vec3& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

} // namespace

EnvironmentController::EnvironmentController()
    : material_manager(std::make_unique<MaterialManager>()),
      sky_controller(std::make_unique<SkyController>()),
      fog_controller(std::make_unique<FogController>()) {}

EnvironmentController::~EnvironmentController() = default;

EnvironmentController::EnvironmentController(EnvironmentController&&) noexcept = default;
EnvironmentController& EnvironmentController::operator=(EnvironmentController&&) noexcept =
    default;

MaterialManager& EnvironmentController::get_material_manager() { return *material_manager; }
const MaterialManager& EnvironmentController::get_material_manager() const {
    return *material_manager;
}
SkyController& EnvironmentController::get_sky_controller() { return *sky_controller; }
FogController& EnvironmentController::get_fog_controller() { return *fog_controller; }
const FogController& EnvironmentController::get_fog_controller() const { return *fog_controller; }

ItemShaderLighting EnvironmentController::item_lighting() const {
    ItemShaderLighting out;
    out.sky_intensity = item_sky_intensity;
    out.sky_color = item_sky_color;
    out.sky_warmth = item_sky_warmth;
    out.darkness_color = darkness_color;
    out.saturation = saturation;
    out.contrast = contrast;
    out.player_light_position = item_player_light_position;
    out.player_light_radius = item_player_light_radius;
    out.player_light_intensity = item_player_light_intensity;
    out.player_light_color = item_player_light_color;
    out.entity_lights = item_entity_lights;
    out.entity_light_count = item_entity_light_count;
    return out;
}

void EnvironmentController::update(double delta, const farlands::Vec3& player_pos) {
    day_night.update(delta);
    update_shader_parameters();

    // The colour is whatever the light is set to, not a constant: a held torch
    // owns both the level and the tint (see PlayerController::update_held_light),
    // so the glow around the player matches the item being carried.
    const float player_light_intensity = player_light.get_enabled() ? player_light.get_level() / 15.0f : 0.0f;
    // Half the light's level, and the same rule the goblin's torch follows
    // (render/entity_lights.hpp): 6 blocks for the scene's own glow, 7 for a torch in either
    // hand. The two halves are one number in two places -- a torch has to light the same pool
    // in the player's hand as in a goblin's, and it was a flat 8 for the player against a mob's
    // 14 that first made a goblin's torch read as the bigger light.
    const float player_light_radius = static_cast<float>(player_light.get_level()) * 0.5f;
    material_manager->update_player_light(convert::to_godot(player_pos), player_light_radius,
                                          player_light_intensity,
                                          convert::to_godot(player_light.get_color()));

    // The same glow for the object-level lighting (items held or dropped near
    // the player are inside this radius), kept so an item material is handed
    // exactly what the terrain just got.
    item_player_light_position = player_pos;
    item_player_light_radius = player_light_radius;
    item_player_light_intensity = player_light_intensity;
    item_player_light_color = player_light.get_color();
}

void EnvironmentController::set_entity_lights(const std::array<EntityLight, kMaxEntityLights>& lights,
                                              int32_t count) {
    item_entity_light_count = clamp_entity_light_count(count);
    // Padded to the shaders' own array length: a fixed-size uniform array is read as a
    // whole, and a short one leaves the tail holding whatever the last frame put there.
    item_entity_lights = lights;
    for (int32_t i = item_entity_light_count; i < kMaxEntityLights; ++i) {
        item_entity_lights[static_cast<std::size_t>(i)] = EntityLight{};
    }
    // The terrain materials take the packed pair directly; the item materials are fed from
    // `item_lighting()` and the bindings pack that themselves.
    godot::PackedVector3Array positions;
    godot::PackedVector3Array colors;
    positions.resize(kMaxEntityLights);
    colors.resize(kMaxEntityLights);
    for (int32_t i = 0; i < kMaxEntityLights; ++i) {
        const EntityLight& light = item_entity_lights[static_cast<std::size_t>(i)];
        positions.set(i, godot::Vector3(light.x, light.y, light.z));
        colors.set(i, godot::Vector3(light.r, light.g, light.b));
    }
    material_manager->update_entity_lights(positions, colors, item_entity_light_count,
                                           kEntityLightRadius);
}

void EnvironmentController::set_day_zenith_color(const farlands::Color& color) {
    sky_controller->set_day_zenith_color(convert::to_godot(color));
    update_shader_parameters();
}

farlands::Color EnvironmentController::get_day_zenith_color() const {
    return convert::to_farlands(sky_controller->get_day_zenith_color());
}

void EnvironmentController::set_night_zenith_color(const farlands::Color& color) {
    sky_controller->set_night_zenith_color(convert::to_godot(color));
    update_shader_parameters();
}

farlands::Color EnvironmentController::get_night_zenith_color() const {
    return convert::to_farlands(sky_controller->get_night_zenith_color());
}

void EnvironmentController::set_day_horizon_color(const farlands::Color& color) {
    sky_controller->set_day_horizon_color(convert::to_godot(color));
    day_night.set_day_horizon_color(color);
    update_shader_parameters();
}

farlands::Color EnvironmentController::get_day_horizon_color() const {
    return convert::to_farlands(sky_controller->get_day_horizon_color());
}

void EnvironmentController::set_night_horizon_color(const farlands::Color& color) {
    sky_controller->set_night_horizon_color(convert::to_godot(color));
    day_night.set_night_horizon_color(color);
    update_shader_parameters();
}

farlands::Color EnvironmentController::get_night_horizon_color() const {
    return convert::to_farlands(sky_controller->get_night_horizon_color());
}

void EnvironmentController::set_fog_density(double density) {
    fog_controller->set_fog_density(static_cast<float>(density));
    update_shader_parameters();
}

double EnvironmentController::get_fog_density() const {
    return static_cast<double>(fog_controller->get_fog_density());
}

void EnvironmentController::set_render_distance_blocks(float blocks) {
    fog_controller->set_render_distance_blocks(blocks);
    update_shader_parameters();
}

float EnvironmentController::get_render_distance_blocks() const {
    return fog_controller->get_render_distance_blocks();
}

void EnvironmentController::set_fog_mode(int32_t mode) {
    fog_controller->set_fog_mode(static_cast<FogController::FogMode>(mode));
    update_shader_parameters();
}

int32_t EnvironmentController::get_fog_mode() const {
    return static_cast<int32_t>(fog_controller->get_fog_mode());
}

void EnvironmentController::set_lod_grid_fog_active(bool active) {
    if (lod_grid_fog_active == active) return;
    lod_grid_fog_active = active;
    // The world's fog range changes with it, and the gate below compares the range
    // it will push, so a plain repush is what makes the change land.
    update_shader_parameters();
}

void EnvironmentController::set_lod_grid_fog_range(int32_t begin_blocks, int32_t end_blocks) {
    const float begin = static_cast<float>(begin_blocks);
    const float end = static_cast<float>(std::max(begin_blocks + 1, end_blocks));
    if (std::abs(begin - lod_grid_fog_begin) <= PARAM_EPSILON &&
        std::abs(end - lod_grid_fog_end) <= PARAM_EPSILON) {
        return;
    }
    lod_grid_fog_begin = begin;
    lod_grid_fog_end = end;
    // Straight to the material: this is a range change, and the dirty gate below
    // would otherwise swallow it (none of its other inputs move when the mode's
    // radius does) -- the same reason the sky tint pushes here.
    update_shader_parameters();
}

void EnvironmentController::apply_lod_grid_lighting(float sky_intensity,
                                                    const farlands::Color& sky_color,
                                                    const farlands::Color& sky_warmth,
                                                    const farlands::Color& fog_color) {
    const godot::Ref<godot::ShaderMaterial> material = material_manager->get_lod_grid_material();
    if (material.is_null()) return;
    material->set_shader_parameter("sky_light_intensity", sky_intensity);
    material->set_shader_parameter("sky_light_color",
                                   godot::Vector3(sky_color.r, sky_color.g, sky_color.b));
    material->set_shader_parameter("sky_light_warmth",
                                   godot::Vector3(sky_warmth.r, sky_warmth.g, sky_warmth.b));
    material->set_shader_parameter("darkness_color",
                                   godot::Vector3(darkness_color.r, darkness_color.g, darkness_color.b));
    material->set_shader_parameter("saturation", saturation);
    material->set_shader_parameter("contrast", contrast);
    material->set_shader_parameter("fog_color",
                                   godot::Vector3(fog_color.r, fog_color.g, fog_color.b));
    material->set_shader_parameter("fog_begin", lod_grid_fog_begin);
    material->set_shader_parameter("fog_end", lod_grid_fog_end);
    material->set_shader_parameter("mipmap_bias", mipmaps_enabled ? mipmap_bias : 0.0f);
}

void EnvironmentController::set_mipmaps_enabled(bool enabled) {
    if (mipmaps_enabled == enabled) return;
    mipmaps_enabled = enabled;
    material_manager->set_texture_filter_mode(enabled ? static_cast<int>(TextureFilterMode::NearestMipmap) : static_cast<int>(TextureFilterMode::Nearest));
    update_shader_parameters();
}

void EnvironmentController::set_textures_enabled(bool enabled) {
    if (textures_enabled == enabled) return;
    textures_enabled = enabled;
    material_manager->set_textures_enabled(enabled);
}

void EnvironmentController::set_compression_enabled(bool enabled) {
    material_manager->set_compression_enabled(enabled);
}

bool EnvironmentController::get_compression_enabled() const {
    return material_manager->get_compression_enabled();
}

void EnvironmentController::update_shader_parameters() {
    const float blend = day_night.get_blend();
    const float sky_intensity = day_night.get_sky_intensity();
    const farlands::Color sky_color = day_night.get_sky_color();
    const farlands::Vec3 sun_dir = day_night.get_sun_direction();

    const float elevation = day_night.get_sun_elevation();
    const godot::Color sun_color = convert::to_godot(day_night.get_sun_color());
    // The ground's sky-light tint is white at every hour: the sun's height no
    // longer multiplies the surfaces toward orange at sunrise and sunset (see
    // DayNightCycle::get_sun_color_neutral). The sky, the sun's disc and the fog's
    // glow keep the warm get_sun_color().
    const farlands::Color sky_warmth = day_night.get_sun_color_neutral();
    const float sky_turbidity = day_night.get_sky_turbidity();

    // Item materials are fed from these every frame, independent of the dirty
    // gate below: it only exists to keep Godot API calls off redundant frames,
    // and the item pushes are the caller's own decision. The body uses the same
    // tint as every other item, so an item and the ground it lies on cannot
    // disagree about it; get_body_sky_warmth remains for the menu accent.
    item_sky_intensity = sky_intensity;
    item_sky_color = sky_color;
    item_sky_warmth = sky_warmth;

    const godot::Vector3 sky_horizon_color = sky_controller->get_raw_horizon_color(blend);
    const godot::Vector3 sky_zenith_color = sky_controller->get_zenith_color(blend);

    // Check if any values changed meaningfully (epsilon-gated dirty check)
    bool needs_update = false;

    if (std::abs(blend - cached_blend) > PARAM_EPSILON) needs_update = true;
    if (!same_color(sky_color, cached_sky_color)) needs_update = true;
    if (!same_color(sky_warmth, cached_sky_warmth)) needs_update = true;
    if (!same_vec(sun_dir, cached_sun_dir)) needs_update = true;
    if (std::abs(contrast - cached_contrast) > PARAM_EPSILON) needs_update = true;
    if (std::abs(saturation - cached_saturation) > PARAM_EPSILON) needs_update = true;
    if (!same_color(ao_color, cached_ao_color)) needs_update = true;
    if (std::abs(ao_strength - cached_ao_strength) > PARAM_EPSILON) needs_update = true;
    if (!same_color(darkness_color, cached_darkness_color)) needs_update = true;
    if (std::abs(mipmap_bias - cached_mipmap_bias) > PARAM_EPSILON) needs_update = true;

    // Fog parameters
    const float fog_begin = fog_controller->get_fog_begin();
    const float fog_end = fog_controller->get_fog_end();
    // With the far mode on, the world's terrain is fogged over the same range as
    // the field that continues it, so the world's own border is not the one place
    // the fog disagrees. Off, the world keeps the range its render distance implies.
    const float world_fog_begin = lod_grid_fog_active ? lod_grid_fog_begin : fog_begin;
    const float world_fog_end = lod_grid_fog_active ? lod_grid_fog_end : fog_end;
    const farlands::Color fog_color = convert::to_farlands(fog_controller->get_fog_color(
        godot::Color(sky_horizon_color.x, sky_horizon_color.y, sky_horizon_color.z)));
    const float fog_scatter = fog_controller->get_fog_scatter(blend, elevation);
    const int32_t fog_mode = static_cast<int32_t>(fog_controller->get_fog_mode());

    if (std::abs(fog_begin - cached_fog_begin) > PARAM_EPSILON) needs_update = true;
    if (std::abs(fog_end - cached_fog_end) > PARAM_EPSILON) needs_update = true;
    if (!same_color(fog_color, cached_fog_color)) needs_update = true;
    if (std::abs(fog_scatter - cached_fog_scatter) > PARAM_EPSILON) needs_update = true;
    if (fog_mode != cached_fog_mode) needs_update = true;
    if (std::abs(lod_grid_fog_begin - cached_lod_grid_fog_begin) > PARAM_EPSILON) needs_update = true;
    if (std::abs(lod_grid_fog_end - cached_lod_grid_fog_end) > PARAM_EPSILON) needs_update = true;
    // The gate compares what is pushed, so the world's own range is what is cached.
    if (std::abs(world_fog_begin - cached_fog_begin) > PARAM_EPSILON) needs_update = true;
    if (std::abs(world_fog_end - cached_fog_end) > PARAM_EPSILON) needs_update = true;

    if (!needs_update) return;

    // Update cached values
    cached_blend = blend;
    cached_sky_color = sky_color;
    cached_sky_warmth = sky_warmth;
    cached_sun_dir = sun_dir;
    cached_contrast = contrast;
    cached_saturation = saturation;
    cached_ao_color = ao_color;
    cached_ao_strength = ao_strength;
    cached_darkness_color = darkness_color;
    cached_mipmap_bias = mipmap_bias;
    cached_fog_begin = world_fog_begin;
    cached_fog_end = world_fog_end;
    cached_fog_color = fog_color;
    cached_fog_scatter = fog_scatter;
    cached_fog_mode = fog_mode;
    cached_lod_grid_fog_begin = lod_grid_fog_begin;
    cached_lod_grid_fog_end = lod_grid_fog_end;

    material_manager->update_shader_parameters(sky_intensity, convert::to_godot(sky_color),
                                               convert::to_godot(sun_dir),
                                               convert::to_godot(sky_warmth), sky_horizon_color,
                                               sky_zenith_color, sky_turbidity);
    material_manager->update_color_parameters(contrast, saturation, convert::to_godot(ao_color),
                                              ao_strength, convert::to_godot(darkness_color));
    material_manager->set_mipmap_bias(mipmaps_enabled ? mipmap_bias : 0.0f);

    material_manager->update_fog_parameters(world_fog_begin, world_fog_end,
                                            convert::to_godot(fog_color),
                                            fog_controller->get_shader_fog_density(), 0.012f,
                                            200.0f, convert::to_godot(fog_color), 0.35f,
                                            fog_scatter, sun_color, fog_mode);

    // The far mode is lit and faded by the same instant as everything else, and
    // pushed here so the two can never disagree about the time of day.
    apply_lod_grid_lighting(sky_intensity, sky_color, sky_warmth, fog_color);
}

} // namespace VoxelEngine
