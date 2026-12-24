#ifndef FARLANDS_VK_ENVIRONMENT_HPP
#define FARLANDS_VK_ENVIRONMENT_HPP

// -----------------------------------------------------------------------------
// The environment numbers V1's shaders are lit by: the time of day, the sun, the
// sky's two colours, the fog's range and colour, and the camera the fog is
// measured from.
//
// None of the numbers are decided here. `VoxelEngine::DayNightCycle`
// (world/day_night_cycle.hpp) is the game's own hour, and `render::fog_end` /
// `render::fog_scatter` (render/fog_math.hpp) are the game's own fog curve, both
// engine-free, so V1 computes the two the way the game does rather than with a
// second set of constants. What the game's `EnvironmentController` adds on top --
// pushing them into Godot materials -- is what this file replaces with one
// uniform buffer.
//
// The buffer's layout is the shaders' own: ten vec4s, declared again in
// environment.glslinc with a comment saying so. Change one and change the other.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "render/entity_lights.hpp"
#include "render/fog_math.hpp"
#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"
#include "world/day_night_cycle.hpp"
#include "world/player_light.hpp"

#include <algorithm>
#include <vulkan/vulkan.h>

namespace vk1 {

class Context;

namespace detail {

// Nine vec4s, in the order environment.glslinc declares them.
struct FrameEnvironment {
    float sun_direction[4] = {0.0f, 1.0f, 0.0f, 1.0f};  // xyz sun, w sky-light intens.
    float sky_light_color[4] = {1.0f, 1.0f, 1.0f, 0.25f};  // rgb light, w turbidity
    float sky_warmth[4] = {1.0f, 1.0f, 1.0f, 0.0f};  // rgb tint, w fog scatter
    float fog_color[4] = {0.7f, 0.8f, 0.95f, 0.0f};  // rgb, w fog begin
    float horizon_color[4] = {0.7f, 0.8f, 0.95f, 0.0f};  // rgb, w fog end
    float zenith_color[4] = {0.06f, 0.20f, 0.85f, 0.0f};  // rgb, w fog density
    float grade[4] = {1.0f, 1.0f, 0.35f, 0.012f};  // sat, contrast, aerial, height fog
    float camera[4] = {0.0f, 0.0f, 0.0f, 64.0f};  // xyz eye, w sea level
    float daylight[4] = {1.0f, 0.6f, 3.0f, 1.0f};  // blend, sun elev, fog mode, exposure
    float effects[4] = {25.0f, 1.0f, 0.0f, 1.0f};  // block noise 0..100, noise switch, seconds, textures_enabled
    // The moving lights -- a torch in a body's offhand -- as the chunk shader takes them:
    // xyz position and w radius, then the colour with its intensity already packed in.
    // `light_info[0]` is how many of the four are live; the rest is unused.
    float lights[4][4] = {};
    float light_colors[4][4] = {};
    float light_info[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    // The Horizon Curve and the moon: x on, y planet radius in blocks, z moon phase, w unused.
    // The defaults are `data/shaders.json`'s `horizon` entry -- 1500 blocks, off -- and the
    // phase the game opens on.
    float sky_extra[4] = {0.0f, 1500.0f, 0.5f, 0.0f};
    // The held item's glow on the world: rgb the block's light colour times its strength, and
    // w the reach in blocks. A reach of 0 is off, which is the game's own default for a hand
    // holding nothing that emits.
    float held_light[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    // The Advanced Rendering page's two AO rows and its darkness row, as the chunk shader takes
    // them: rgb the AO tint and w its strength, then rgb the floor a face falls to where no
    // light reaches. The defaults are the game's (a black tint at full strength, a black
    // floor), which is the same darkening the shader used to hard-code.
    float ao[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float darkness[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    // The player's own glow (`world/player_light.hpp`, the game's `player_light_*`
    // uniforms): xyz the position it hangs off, w its radius in blocks (half the
    // level); rgb the colour, w the level's share of 15 (0 = the light is off).
    float player_light[4] = {};
    float player_light_color[4] = {};
    // The sun's own warm colour (`DayNightCycle::get_sun_color`): cream at the
    // zenith warming to orange at the horizon. The game's fog scatter is tinted
    // by it (`fog_scatter_color`); the surfaces keep the neutral white above.
    float sun_warmth[4] = {};
    // The sky's two horizon colours, unblended, for the game's split grade:
    // `sky_controller` keeps `day_horizon_color` and `night_horizon_color` as
    // separate uniforms and mixes the day and night skies by the blend, while
    // `horizon_color` above stays the cycle's blended value for the fog.
    float day_horizon_color[4] = {};
    float night_horizon_color[4] = {};
    // The frame's world-to-clip matrix, column-major, appended last like the glslinc's
    // `view_projection`: the chunk and water shaders multiply it by the bent world
    // position, and the per-draw push constant carries only the drawable's origin.
    // Identity until the scene writes it, so a buffer update that skipped the setter
    // would draw an unprojected world rather than nothing.
    float view_projection[16] = {1.0f, 0.0f, 0.0f, 0.0f,
                                 0.0f, 1.0f, 0.0f, 0.0f,
                                 0.0f, 0.0f, 1.0f, 0.0f,
                                 0.0f, 0.0f, 0.0f, 1.0f};
};

// The hour and the fog settings, and the frame values they produce. The defaults
// are the game's own: a day opens in the morning (DayNightCycle's own `time`), the
// fog's density is 0.3 in exponential mode with 0.5 scatter
// (FogController's members), and the sun's zenith colour is the sky shader's.
class Environment {
public:
    // `render_distance_blocks` is the loaded world's own radius in blocks; the fog
    // ends inside it (render::fog_end), so the ring's edge is what it hides.
    // `block_noise` is the Shaders menu's grain, on the block makers' 0..100 scale.
    Environment(float render_distance_blocks, float block_noise);

    // One frame: moves the clock, then recomputes everything that hangs off it.
    // `eye` is the camera's world position, which is where the fog is measured
    // from and which the sky uses too.
    void update(double delta, const farlands::Vec3& eye);

    [[nodiscard]] const FrameEnvironment& frame() const { return frame_; }
    // The clock itself, for a run that wants to pin an hour (`--time 0.5`).
    [[nodiscard]] VoxelEngine::DayNightCycle& cycle() { return cycle_; }

    // The two settings the Shaders menu and the General page drive, changed live: a menu
    // row has to reach the next frame, not the next run. The grain is the block makers'
    // 0..100 scale, and zero is off -- that is the game's own rule for the switch.
    void set_block_noise(float amount) { block_noise_ = amount > 0.0f ? amount : 0.0f; }
    // The frame's moving lights, from the crowd's carried torches. The count is clamped to the
    // shader's array, and the list is nearest first, so the tail is what falls off.
    void set_entity_lights(const VoxelEngine::EntityLight* lights, int32_t count);
    // `/squish`: the world bend's amount, 0 off and 1 the full curve. The radius and the rise
    // are the game's own (256 blocks, 1.0) and ride in the same spare vec4 as the amount.
    // The shader's three bend numbers, from the Shaders page: amount 0..1, radius in blocks and
    // the rise the ground lifts by. An amount of 0 is the bend off, which the vertex shaders
    // read as a straight world.
    void set_bend(double amount, float radius, float rise);
    // The Horizon Curve: `data/shaders.json`'s `world_horizon_on` and `world_horizon_radius`.
    // The drop itself is `environment.glslinc`'s `horizon_world`, which the world's two vertex
    // shaders call beside the bend, so this only carries the two numbers.
    void set_horizon(bool on, float radius);
    // The moon's phase, 0 a new moon and 0.5 full: the game's `moon_phase`.
    void set_moon_phase(float phase) { frame_.sky_extra[2] = std::clamp(phase, 0.0f, 1.0f); }
    // The held item's glow on the world: the block's light colour times its strength, and the
    // reach in blocks. `strength` 0 turns the term off, which is a hand holding a plain block.
    void set_held_light(const farlands::Color& colour, float strength, float reach);
    // The player's own glow, the game's `PlayerLight`: on at `PlayerLight::DEFAULT_LEVEL`
    // in the default warm colour, and a held item with a "light" entry claims the level and
    // colour until it is put away (`PlayerController::update_held_light`). V1 has no toggle
    // row for it, so `enabled` is the claim's answer and the default is always on. The
    // position is `set_player_position`, written into the frame by `update`.
    void set_player_light(bool enabled, int32_t level, const farlands::Color& colour);
    // Where the glow hangs: the body's feet, which is what the game pushes
    // (`EnvironmentController::update` takes the controller's position, not the eye's).
    void set_player_position(const farlands::Vec3& position) { player_position_ = position; }
    // The frame's world-to-clip matrix for the chunk and water shaders, in the same
    // column-major order `set_view_projection` takes on the render device. Written
    // before `update_frame_environment`'s `buffer.update`, so it lands in the same
    // upload as the rest of the frame.
    void set_view_projection(const float view_projection[16]) {
        for (int i = 0; i < 16; ++i) {
            frame_.view_projection[i] = view_projection[i];
        }
    }
    // The radius the fog ends inside (`render::fog_end`), in blocks: the render distance
    // times the chunk width, which is what a changed render distance moves.
    void set_render_distance_blocks(float blocks) {
        render_distance_blocks_ =
            blocks > VoxelEngine::render::kMinRenderDistanceBlocks
                ? blocks
                : VoxelEngine::render::kMinRenderDistanceBlocks;
    }

    // Fog mode (0=Off, 1=Edge, 2=Linear, 3=Exponential) and texture switch.
    void set_fog_mode(int32_t mode) { fog_mode_ = std::clamp(mode, 0, 3); }
    [[nodiscard]] int32_t fog_mode() const { return fog_mode_; }
    void set_textures_enabled(bool enabled) { textures_enabled_ = enabled; }
    [[nodiscard]] bool textures_enabled() const { return textures_enabled_; }

    // Sky and horizon colours for day and night, matching the Lighting settings page.
    void set_day_zenith_color(const farlands::Color& c) { day_zenith_color_ = c; }
    void set_night_zenith_color(const farlands::Color& c) { night_zenith_color_ = c; }
    void set_day_horizon_color(const farlands::Color& c) { cycle_.set_day_horizon_color(c); }
    void set_night_horizon_color(const farlands::Color& c) { cycle_.set_night_horizon_color(c); }

    // The ground's own sky-light colour, which is the pair the game's Day/Night Ground Light
    // rows write: the cycle blends them by the hour, and `update` already sends that blend to
    // the shaders as `sky_light_color`.
    void set_day_sky_color(const farlands::Color& c) { cycle_.set_day_color(c); }
    void set_night_sky_color(const farlands::Color& c) { cycle_.set_night_color(c); }

    // The Advanced Rendering page's five picture rows: the AO tint and its strength, the
    // darkness floor, and the colour grade the fog chain ends in.
    void set_ao_color(const farlands::Color& c) { ao_color_ = c; }
    void set_ao_strength(float strength) { ao_strength_ = std::clamp(strength, 0.0f, 2.0f); }
    void set_darkness_color(const farlands::Color& c) { darkness_color_ = c; }
    void set_contrast(float contrast) { contrast_ = std::clamp(contrast, 0.0f, 2.0f); }
    void set_saturation(float saturation) { saturation_ = std::clamp(saturation, 0.0f, 2.0f); }

private:
    VoxelEngine::DayNightCycle cycle_;
    float render_distance_blocks_ = 512.0f;
    float fog_density_ = 0.3f;
    float fog_scatter_intensity_ = 0.5f;
    float height_fog_density_ = 0.012f;
    // The height fog's ceiling, which the game pushes as a literal 200.0f
    // (environment_controller.cpp's update_fog_parameters call), not the sea
    // level: below it the fog thickens into the valleys.
    float sea_level_ = 200.0f;
    float block_noise_ = 25.0f;
    int32_t fog_mode_ = 3;
    bool textures_enabled_ = true;
    farlands::Color day_zenith_color_{0.06f, 0.20f, 0.85f, 1.0f};
    farlands::Color night_zenith_color_{0.001f, 0.004f, 0.015f, 1.0f};
    farlands::Color ao_color_{0.0f, 0.0f, 0.0f, 1.0f};
    float ao_strength_ = 1.0f;
    farlands::Color darkness_color_{0.0f, 0.0f, 0.0f, 1.0f};
    // The file's defaults are 1 and 1: the grade is the identity until a row moves it.
    float contrast_ = 1.0f;
    float saturation_ = 1.0f;
    // The player's glow as last resolved: the claim's answer and where it hangs. The
    // defaults are `PlayerLight`'s own -- on, level 12, the warm white.
    bool player_light_enabled_ = true;
    int32_t player_light_level_ = VoxelEngine::PlayerLight::DEFAULT_LEVEL;
    farlands::Color player_light_colour_ = VoxelEngine::PlayerLight::default_color();
    farlands::Vec3 player_position_{};
    // Seconds since the run opened. The water's flow drifts by it (the game's
    // `TIME`), so it is the frame clock and not the hour.
    float elapsed_ = 0.0f;
    FrameEnvironment frame_{};
};

} // namespace detail

// The uniform buffer the frame values live in, and the descriptor sets the pipelines
// read them through: one buffer and one set per in-flight slot, so a frame records
// against the slot `Context::begin_frame` just waited on while the other slot's
// submission still reads its own. Rewritten once a frame.
class EnvironmentBuffer {
public:
    bool create(Context& context);
    void destroy();
    // Maps this slot's buffer and writes `frame` into it. Runs inside the frame
    // window, so `context_->frame_slot()` names the buffer nothing else is reading.
    void update(const detail::FrameEnvironment& frame);

    [[nodiscard]] VkDescriptorSetLayout descriptor_set_layout() const { return set_layout_; }
    [[nodiscard]] VkDescriptorSet descriptor_set(uint32_t slot) const { return set_[slot]; }
    // The values the last `update` wrote, for a pass that has to colour a surface the shaders do
    // not reach: the far-hole fill takes the frame's own fog colour from here, so the band it
    // paints is the colour a surface at that distance is already fogged to.
    [[nodiscard]] const detail::FrameEnvironment& last() const { return frame_; }

private:
    detail::FrameEnvironment frame_{};
    Context* context_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_[Context::kFrameSlots] = {};
    VkBuffer buffer_[Context::kFrameSlots] = {};
    VmaAllocation allocation_[Context::kFrameSlots] = {};
};

} // namespace vk1

#endif // FARLANDS_VK_ENVIRONMENT_HPP
