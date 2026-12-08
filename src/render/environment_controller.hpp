#ifndef FARLANDS_ENVIRONMENT_CONTROLLER_HPP
#define FARLANDS_ENVIRONMENT_CONTROLLER_HPP
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>

#include "core/base_types.hpp"
#include "world/day_night_cycle.hpp"
#include "world/player_light.hpp"
#include "render/entity_lights.hpp"

// The environment's values and its push to the materials, in two halves.
//
// THIS header is engine-free: everything it stores and takes is a core type, so
// `src/engine/voxel_engine_controller.hpp` can include it and stay engine-free itself. The
// three shader-facing halves -- the terrain/water materials, the sky shader and the fog --
// are engine objects, so they are held behind `std::unique_ptr`s of forward-declared types
// and only the .cpp knows what they are. What reaches the engine from here is one seam:
// `item_lighting()`, a plain struct of the values item materials are fed, which the
// bindings push into a `ShaderMaterial` (`godot_bindings/environment_shader_lighting.hpp`).
namespace VoxelEngine {

class MaterialManager;
class SkyController;
class FogController;

// The values one ITEM material is lit with: a held block, a dropped item, the first-person
// arm. They are the values last sent to the terrain material, so an item can never disagree
// with the ground it stands on; the item shader runs the terrain's own light model
// (assets/shaders/item_lighting.gdshaderinc) instead of the engine's sky/ambient.
struct ItemShaderLighting {
    float sky_intensity = 1.0f;
    farlands::Color sky_color{1.0f, 1.0f, 1.0f, 1.0f};
    farlands::Color sky_warmth{1.0f, 1.0f, 1.0f, 1.0f};
    // No AO: an item is a convex body in open air, and the item shader's own face shading
    // is all the occlusion it has (see the include).
    farlands::Color darkness_color{0.0f, 0.0f, 0.0f, 1.0f};
    float saturation = 1.0f;
    float contrast = 1.0f;
    farlands::Vec3 player_light_position;
    float player_light_radius = 8.0f;
    float player_light_intensity = 0.0f;
    farlands::Color player_light_color;
    // Padded to the shaders' own array length: a fixed-size uniform array is read as a
    // whole, and a short one leaves the tail holding whatever the last frame put there.
    std::array<EntityLight, kMaxEntityLights> entity_lights{};
    int32_t entity_light_count = 0;
};

class EnvironmentController {
public:
    EnvironmentController();
    ~EnvironmentController();
    // The three shader halves are held behind pointers now, so this object moves rather
    // than copies: two owners of one material manager is not a state to allow.
    EnvironmentController(EnvironmentController&&) noexcept;
    EnvironmentController& operator=(EnvironmentController&&) noexcept;
    EnvironmentController(const EnvironmentController&) = delete;
    EnvironmentController& operator=(const EnvironmentController&) = delete;

    // Pushes the time of day and the player-follow glow into the materials. The world
    // objects the voxel player-light used to be marched through are gone with that path
    // (see world/player_light.hpp), so this needs no chunk map, light propagator or mesh
    // manager.
    void update(double delta, const farlands::Vec3& player_pos);

    // The engine's own handles. A caller that changes the sky, the fog or a material
    // includes that half's header itself; this one names none of them.
    MaterialManager& get_material_manager();
    const MaterialManager& get_material_manager() const;
    SkyController& get_sky_controller();
    FogController& get_fog_controller();
    const FogController& get_fog_controller() const;

    // What an item material is fed this frame, for the bindings to push.
    [[nodiscard]] ItemShaderLighting item_lighting() const;

    // The world's sky-light tint, which the player's body and the menu accent use too:
    // white at every hour now that the sunrise/sunset ground tint is gone, and the same
    // value item materials are fed.
    farlands::Color get_body_sky_warmth() const { return item_sky_warmth; }

    DayNightCycle& get_day_night_cycle() { return day_night; }
    const DayNightCycle& get_day_night_cycle() const { return day_night; }

    void set_day_time(double t) { day_night.set_time(t); update_shader_parameters(); }
    double get_day_time() const { return day_night.get_time(); }
    farlands::Vec3 get_sun_direction() const { return day_night.get_sun_direction(); }

    void set_player_light_enabled(bool enabled) { player_light.set_enabled(enabled); }
    bool get_player_light_enabled() const { return player_light.get_enabled(); }
    void set_player_light_level(int32_t level) { player_light.set_level(static_cast<uint8_t>(std::clamp(level, 0, 15))); }
    int32_t get_player_light_level() const { return static_cast<int32_t>(player_light.get_level()); }
    void set_player_light_color(const farlands::Color& color) { player_light.set_color(color); }
    farlands::Color get_player_light_color() const { return player_light.get_color(); }

    // The moving entity lights drawn this frame (the goblin's offhand torch). Resolved
    // from item ids by ChunkManager::set_entity_lights, then pushed to the world here
    // and CACHED so every item and body material is lit by the same set -- an item inside
    // a torch's glow has to be lit by it too.
    void set_entity_lights(const std::array<EntityLight, kMaxEntityLights>& lights,
                           int32_t count);
    int32_t get_entity_light_count() const { return item_entity_light_count; }

    void set_day_night_cycle_enabled(bool enabled) { day_night.set_enabled(enabled); update_shader_parameters(); }
    bool get_day_night_cycle_enabled() const { return day_night.get_enabled(); }
    void set_day_duration(double duration) { day_night.set_duration(duration); }
    double get_day_duration() const { return day_night.get_duration(); }
    void set_day_sky_intensity(double intensity) { day_night.set_day_intensity(static_cast<float>(intensity)); update_shader_parameters(); }
    double get_day_sky_intensity() const { return day_night.get_day_intensity(); }
    void set_night_sky_intensity(double intensity) { day_night.set_night_intensity(static_cast<float>(intensity)); update_shader_parameters(); }
    double get_night_sky_intensity() const { return day_night.get_night_intensity(); }
    // The ground's own sky-light colour, not the sky overhead. These are the
    // Day/Night Ground Light rows: they tint the terrain, water and items together.
    void set_day_sky_color(const farlands::Color& color) {
        day_night.set_day_color(color);
        update_shader_parameters();
    }
    farlands::Color get_day_sky_color() const { return day_night.get_day_color(); }
    void set_night_sky_color(const farlands::Color& color) {
        day_night.set_night_color(color);
        update_shader_parameters();
    }
    farlands::Color get_night_sky_color() const { return day_night.get_night_color(); }

    // The actual sky zenith, as editable day and night colours. The sky shader
    // blends these by the same day/night blend as the horizons.
    void set_day_zenith_color(const farlands::Color& color);
    farlands::Color get_day_zenith_color() const;
    void set_night_zenith_color(const farlands::Color& color);
    farlands::Color get_night_zenith_color() const;

    // Both horizon colours are carried by the sky shader AND by the day/night
    // cycle: the shader paints them, while the cycle is what the engine's own
    // fog uses, so the two horizons cannot disagree about the same instant.
    void set_day_horizon_color(const farlands::Color& color);
    farlands::Color get_day_horizon_color() const;
    void set_night_horizon_color(const farlands::Color& color);
    farlands::Color get_night_horizon_color() const;

    void set_contrast(double value) { contrast = static_cast<float>(value); update_shader_parameters(); }
    double get_contrast() const { return contrast; }
    void set_saturation(double value) { saturation = static_cast<float>(value); update_shader_parameters(); }
    double get_saturation() const { return saturation; }
    void set_ao_color(const farlands::Color& color) { ao_color = color; update_shader_parameters(); }
    farlands::Color get_ao_color() const { return ao_color; }
    void set_ao_strength(double value) { ao_strength = static_cast<float>(value); update_shader_parameters(); }
    double get_ao_strength() const { return ao_strength; }
    void set_darkness_color(const farlands::Color& color) { darkness_color = color; update_shader_parameters(); }
    farlands::Color get_darkness_color() const { return darkness_color; }

    void set_fog_density(double density);
    double get_fog_density() const;
    void set_render_distance_blocks(float blocks);
    float get_render_distance_blocks() const;
    // The far mode's fog range: begin at the loaded world's edge, end at the outer
    // tile ring. Set by the controller each frame the mode is on, because the fog
    // the world uses is tuned to the loaded radius and would erase the horizon this
    // mode exists to draw.
    void set_lod_grid_fog_range(int32_t begin_blocks, int32_t end_blocks);
    // While the far mode is on, the WORLD's terrain wears that range too. Its own
    // fog is tuned to the loaded radius, which with the mode on means the loaded
    // chunks fade out at their border while the seed-grid field beyond them does
    // not -- a bright ring around the near world, which is the one place the two
    // halves of the same terrain should agree about distance.
    void set_lod_grid_fog_active(bool active);
    [[nodiscard]] bool get_lod_grid_fog_active() const { return lod_grid_fog_active; }
    void set_fog_mode(int32_t mode);
    int32_t get_fog_mode() const;

    void set_mipmaps_enabled(bool enabled);
    bool get_mipmaps_enabled() const { return mipmaps_enabled; }
    void set_mipmap_bias(double bias) { mipmap_bias = static_cast<float>(bias); update_shader_parameters(); }
    double get_mipmap_bias() const { return static_cast<double>(mipmap_bias); }
    void set_textures_enabled(bool enabled);
    bool get_textures_enabled() const { return textures_enabled; }
    void set_compression_enabled(bool enabled);
    bool get_compression_enabled() const;

private:
    DayNightCycle day_night;
    PlayerLight player_light;
    // Incomplete here on purpose: see the namespace comment above.
    std::unique_ptr<MaterialManager> material_manager;
    std::unique_ptr<SkyController> sky_controller;
    std::unique_ptr<FogController> fog_controller;

    float contrast = 1.0f;
    float saturation = 1.0f;
    farlands::Color ao_color{0.0f, 0.0f, 0.0f, 1.0f};
    float ao_strength = 1.0f;
    farlands::Color darkness_color{0.0f, 0.0f, 0.0f, 1.0f};

    // The copy of the world lighting that item materials are fed from. Kept beside the
    // pushes to the terrain material rather than recomputed, so the two can never drift:
    // whatever the ground was last lit with is what the item next to it is lit with.
    float item_sky_intensity = 1.0f;
    farlands::Color item_sky_color{1.0f, 1.0f, 1.0f, 1.0f};
    farlands::Color item_sky_warmth{1.0f, 1.0f, 1.0f, 1.0f};
    farlands::Vec3 item_player_light_position;
    float item_player_light_radius = 8.0f;
    float item_player_light_intensity = 0.0f;
    farlands::Color item_player_light_color = PlayerLight::default_color();
    std::array<EntityLight, kMaxEntityLights> item_entity_lights{};
    int32_t item_entity_light_count = 0;

    bool mipmaps_enabled = true;
    float mipmap_bias = 0.1f;
    bool textures_enabled = true;
    void apply_lod_grid_lighting(float sky_intensity, const farlands::Color& sky_color,
                                 const farlands::Color& sky_warmth, const farlands::Color& fog_color);

    // The material's own defaults until the controller sets a range: a fog range of
    // zero would erase every far tile, so an unset one must not mean "fade out at
    // the player's feet".
    float lod_grid_fog_begin = 512.0f;
    float lod_grid_fog_end = 4096.0f;
    float cached_lod_grid_fog_begin = -1.0f;
    float cached_lod_grid_fog_end = -1.0f;
    bool lod_grid_fog_active = false;

    // Dirty tracking for shader parameters (avoid redundant Godot API calls)
    float cached_blend = -1.0f;
    farlands::Color cached_sky_color{0.0f, 0.0f, 0.0f, 1.0f};
    farlands::Color cached_sky_warmth{1.0f, 1.0f, 1.0f, 1.0f};
    farlands::Vec3 cached_sun_dir{0.0f, 1.0f, 0.0f};
    float cached_contrast = -1.0f;
    float cached_saturation = -1.0f;
    farlands::Color cached_ao_color{0.0f, 0.0f, 0.0f, 1.0f};
    float cached_ao_strength = -1.0f;
    farlands::Color cached_darkness_color{0.0f, 0.0f, 0.0f, 1.0f};
    float cached_mipmap_bias = -1.0f;
    float cached_fog_begin = -1.0f;
    float cached_fog_end = -1.0f;
    farlands::Color cached_fog_color{0.0f, 0.0f, 0.0f, 1.0f};
    float cached_fog_scatter = -1.0f;
    int32_t cached_fog_mode = -1;

    // Epsilon threshold for detecting meaningful changes (sky/fog transitions are smooth)
    static constexpr float PARAM_EPSILON = 0.001f;

    void update_shader_parameters();
};

} // namespace VoxelEngine

#endif // FARLANDS_ENVIRONMENT_CONTROLLER_HPP
