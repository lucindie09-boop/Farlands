// The environment's numbers and the buffer they reach the shaders through.
//
// See vk_environment.hpp for what is reused and what is replaced. The short
// version: the hour is `DayNightCycle`'s, the fog's range and scatter are
// `render/fog_*`'s, and the rest are the game's own defaults for the settings a
// player would find in the Shaders menu.

#include "src/client/render/vk_environment.hpp"

#include "render/fog_math.hpp"
#include "src/client/render/vk_context.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vk1 {
namespace detail {
namespace {

void store3(float out[4], const farlands::Color& colour) {
    out[0] = colour.r;
    out[1] = colour.g;
    out[2] = colour.b;
}

void store3(float out[4], const farlands::Vec3& vector) {
    out[0] = vector.x;
    out[1] = vector.y;
    out[2] = vector.z;
}

// The two Lighting rows replace the sky's zenith colour; the defaults name the game's own.
[[nodiscard]] farlands::Color mix_colour(const farlands::Color& night,
                                         const farlands::Color& day, float blend) {
    return farlands::Color{night.r + (day.r - night.r) * blend,
                           night.g + (day.g - night.g) * blend,
                           night.b + (day.b - night.b) * blend,
                           night.a + (day.a - night.a) * blend};
}

} // namespace

Environment::Environment(float render_distance_blocks, float block_noise)
    : render_distance_blocks_(std::max(render_distance_blocks,
                                       VoxelEngine::render::kMinRenderDistanceBlocks)),
      block_noise_(std::max(block_noise, 0.0f)) {}

void Environment::set_entity_lights(const VoxelEngine::EntityLight* lights, int32_t count) {
    const int32_t live = VoxelEngine::clamp_entity_light_count(count);
    for (int32_t i = 0; i < VoxelEngine::kMaxEntityLights; ++i) {
        for (int32_t k = 0; k < 4; ++k) {
            frame_.lights[i][k] = 0.0f;
            frame_.light_colors[i][k] = 0.0f;
        }
        if (i >= live || lights == nullptr) continue;
        frame_.lights[i][0] = lights[i].x;
        frame_.lights[i][1] = lights[i].y;
        frame_.lights[i][2] = lights[i].z;
        frame_.lights[i][3] = VoxelEngine::kEntityLightRadius;
        frame_.light_colors[i][0] = lights[i].r;
        frame_.light_colors[i][1] = lights[i].g;
        frame_.light_colors[i][2] = lights[i].b;
    }
    frame_.light_info[0] = static_cast<float>(live);
    // One line when the count moves, so a run can say a torch reached the world's light.
    static int32_t reported = -1;
    if (live != reported) {
        reported = live;
        if (live > 0) {
            std::printf("[v1] lights: %d entity light(s), first at %.2f,%.2f,%.2f radius %.1f\n",
                        live, static_cast<double>(frame_.lights[0][0]),
                        static_cast<double>(frame_.lights[0][1]),
                        static_cast<double>(frame_.lights[0][2]),
                        static_cast<double>(VoxelEngine::kEntityLightRadius));
        } else {
            std::printf("[v1] lights: no entity light this frame\n");
        }
        std::fflush(stdout);
    }
}

void Environment::set_bend(double amount, float radius, float rise) {
    const float clamped = static_cast<float>(amount < 0.0 ? 0.0 : (amount > 1.0 ? 1.0 : amount));
    frame_.light_info[1] = clamped;
    frame_.light_info[2] = radius > 0.0f ? radius : 0.0f;
    frame_.light_info[3] = rise;
    std::printf("[v1] bend: amount %.2f, radius %.0f blocks, rise %.2f%s\n",
                static_cast<double>(clamped), static_cast<double>(frame_.light_info[2]),
                static_cast<double>(rise), clamped > 0.0f ? "" : " (straight world)");
    std::fflush(stdout);
}

void Environment::set_horizon(bool on, float radius) {
    frame_.sky_extra[0] = on ? 1.0f : 0.0f;
    frame_.sky_extra[1] = radius > 0.0f ? radius : 0.0f;
    std::printf("[v1] horizon: radius %.0f blocks, %s\n", static_cast<double>(frame_.sky_extra[1]),
                on && radius > 0.0f ? "on" : "off");
    std::fflush(stdout);
}

void Environment::set_held_light(const farlands::Color& colour, float strength, float reach) {
    const float amount = strength > 0.0f ? strength : 0.0f;
    frame_.held_light[0] = colour.r * amount;
    frame_.held_light[1] = colour.g * amount;
    frame_.held_light[2] = colour.b * amount;
    frame_.held_light[3] = amount > 0.0f && reach > 0.0f ? reach : 0.0f;
    // Called every frame, so the line is for a change of hand, not a frame: the same three
    // values repeating would bury the run's real output.
    static float last_colour[3] = {-1.0f, -1.0f, -1.0f};
    static float last_amount = -1.0f;
    static float last_reach = -1.0f;
    const float now_reach = frame_.held_light[3];
    if (last_amount != amount || last_reach != now_reach || last_colour[0] != colour.r ||
        last_colour[1] != colour.g || last_colour[2] != colour.b) {
        last_amount = amount;
        last_reach = now_reach;
        last_colour[0] = colour.r;
        last_colour[1] = colour.g;
        last_colour[2] = colour.b;
        std::printf("[v1] glow: held light %.2f,%.2f,%.2f reach %.1f blocks, strength %.2f\n",
                    static_cast<double>(colour.r), static_cast<double>(colour.g),
                    static_cast<double>(colour.b), static_cast<double>(now_reach),
                    static_cast<double>(amount));
        std::fflush(stdout);
    }
}

void Environment::set_player_light(bool enabled, int32_t level, const farlands::Color& colour) {
    player_light_enabled_ = enabled;
    player_light_level_ = std::clamp(level, 0, 15);
    player_light_colour_ = colour;
}

void Environment::update(double delta, const farlands::Vec3& eye) {
    cycle_.update(delta);
    elapsed_ += static_cast<float>(delta);

    const float blend = cycle_.get_blend();
    const float elevation = cycle_.get_sun_elevation();
    const float intensity = cycle_.get_sky_intensity();

    // The sun's direction and its light, from the cycle: the tint the ground is
    // lit by is the neutral curve (white at every hour) while the sky keeps the
    // warm one, which is the split the game's own comment records.
    store3(frame_.sun_direction, cycle_.get_sun_direction());
    frame_.sun_direction[3] = intensity;
    store3(frame_.sky_light_color, cycle_.get_sky_color());
    frame_.sky_light_color[3] = cycle_.get_sky_turbidity();
    store3(frame_.sky_warmth, cycle_.get_sun_color_neutral());
    frame_.sky_warmth[3] = VoxelEngine::render::fog_scatter(
        blend, elevation, true, fog_density_, fog_scatter_intensity_);

    // The fog's base colour is the sky's raw horizon: the shader adds the sun's
    // scatter on top, and a tinted base would make the fog disagree with the sky
    // it fades into (render/fog_controller.hpp's own note).
    store3(frame_.fog_color, cycle_.get_horizon_color());
    frame_.fog_color[3] = 0.0f;  // fog_begin: the game's own is 0
    store3(frame_.horizon_color, cycle_.get_horizon_color());
    frame_.horizon_color[3] = VoxelEngine::render::fog_end(fog_density_, render_distance_blocks_);
    const farlands::Color zenith = mix_colour(night_zenith_color_, day_zenith_color_, blend);
    frame_.zenith_color[0] = zenith.r;
    frame_.zenith_color[1] = zenith.g;
    frame_.zenith_color[2] = zenith.b;
    // The shader's density is the game's own constant, not the setting: the setting
    // already scaled `fog_end` above, and FogController pushes this same 0.7
    // (render/fog_math.hpp's shader_fog_density). Feeding it the 0.3 setting instead
    // left exponential fog peaking near 0.45 -- visible terrain at the ring's edge.
    frame_.zenith_color[3] = VoxelEngine::render::shader_fog_density(fog_density_);

    // The sky's split grade reads the cycle's own day and night horizons,
    // unblended, exactly as `sky_controller`'s two uniforms are; the blended
    // `horizon_color` above is still what the fog fades into.
    store3(frame_.day_horizon_color, cycle_.get_day_horizon_color());
    frame_.day_horizon_color[3] = 0.0f;
    store3(frame_.night_horizon_color, cycle_.get_night_horizon_color());
    frame_.night_horizon_color[3] = 0.0f;

    frame_.grade[0] = saturation_;
    frame_.grade[1] = contrast_;
    frame_.grade[2] = 0.35f;  // aerial strength, the shader's default
    frame_.grade[3] = height_fog_density_;

    frame_.camera[0] = eye.x;
    frame_.camera[1] = eye.y;
    frame_.camera[2] = eye.z;
    frame_.camera[3] = sea_level_;

    frame_.daylight[0] = blend;
    frame_.daylight[1] = elevation;
    frame_.daylight[2] = static_cast<float>(fog_mode_);
    frame_.daylight[3] = 1.0f;  // exposure

    frame_.effects[0] = block_noise_;
    frame_.effects[1] = block_noise_ > 0.0f ? 1.0f : 0.0f;
    frame_.effects[2] = elapsed_;  // seconds, the water's flow clock
    frame_.effects[3] = textures_enabled_ ? 1.0f : 0.0f;  // the checker when off

    // The Advanced Rendering page's AO and darkness rows, which the chunk shader reads rather
    // than carrying as constants.
    store3(frame_.ao, ao_color_);
    frame_.ao[3] = ao_strength_;
    store3(frame_.darkness, darkness_color_);
    frame_.darkness[3] = 0.0f;

    // The player's glow, the game's own arithmetic (`EnvironmentController::update`):
    // half the level as the radius, the level over 15 as the intensity, and the
    // colour whatever the light is set to -- a held torch owns both.
    const float light_level = static_cast<float>(player_light_level_);
    frame_.player_light[0] = player_position_.x;
    frame_.player_light[1] = player_position_.y;
    frame_.player_light[2] = player_position_.z;
    frame_.player_light[3] = light_level * 0.5f;
    frame_.player_light_color[0] = player_light_colour_.r;
    frame_.player_light_color[1] = player_light_colour_.g;
    frame_.player_light_color[2] = player_light_colour_.b;
    frame_.player_light_color[3] =
        player_light_enabled_ && player_light_level_ > 0
            ? light_level / 15.0f
            : 0.0f;

    // The fog's forward scatter is tinted by the sun's own warm colour -- the
    // game's `fog_scatter_color` -- while the surfaces keep the neutral white.
    store3(frame_.sun_warmth, cycle_.get_sun_color());

    // The moon's phase is the cycle's own, so the sky follows the hour without a second clock.
    frame_.sky_extra[2] = cycle_.get_moon_phase();
    static bool said_moon = false;
    if (!said_moon) {
        said_moon = true;
        std::printf("[v1] sky: moon at phase %.2f, opposite the sun, %.0f%% lit\n",
                    static_cast<double>(frame_.sky_extra[2]),
                    static_cast<double>(50.0 * (1.0 - std::cos(
                        6.28318530718 * static_cast<double>(frame_.sky_extra[2])))));
        std::fflush(stdout);
    }
}

} // namespace detail

bool EnvironmentBuffer::create(Context& context) {
    context_ = &context;
    const VkDevice device = context.device();

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layout_info{};
    layout_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout_info.bindingCount = 1;
    layout_info.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(device, &layout_info, nullptr, &set_layout_) != VK_SUCCESS) {
        std::fprintf(stderr, "environment: vkCreateDescriptorSetLayout failed\n");
        return false;
    }

    VkDescriptorPoolSize size{};
    size.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    // One buffer binding per slot's set: kFrameSlots sets of one binding each.
    size.descriptorCount = Context::kFrameSlots;
    VkDescriptorPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool_info.maxSets = Context::kFrameSlots;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &size;
    if (vkCreateDescriptorPool(device, &pool_info, nullptr, &pool_) != VK_SUCCESS) {
        std::fprintf(stderr, "environment: vkCreateDescriptorPool failed\n");
        return false;
    }

    VkDescriptorSetLayout layouts[Context::kFrameSlots];
    for (VkDescriptorSetLayout& layout : layouts) {
        layout = set_layout_;
    }
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = Context::kFrameSlots;
    allocate.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(device, &allocate, set_) != VK_SUCCESS) {
        std::fprintf(stderr, "environment: vkAllocateDescriptorSets failed\n");
        return false;
    }

    VkBufferCreateInfo buffer_info{};
    buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer_info.size = sizeof(detail::FrameEnvironment);
    buffer_info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VmaAllocationCreateInfo allocation_info{};
    allocation_info.usage = VMA_MEMORY_USAGE_AUTO;
    allocation_info.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    // One buffer a slot: the frame being recorded writes its own while the other
    // slot's submission may still be reading its.
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (vmaCreateBuffer(context.allocator(), &buffer_info, &allocation_info,
                            &buffer_[slot], &allocation_[slot], nullptr) != VK_SUCCESS) {
            std::fprintf(stderr, "environment: vmaCreateBuffer failed\n");
            return false;
        }
        VkDescriptorBufferInfo buffer_write{};
        buffer_write.buffer = buffer_[slot];
        buffer_write.offset = 0;
        buffer_write.range = sizeof(detail::FrameEnvironment);
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = set_[slot];
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        write.pBufferInfo = &buffer_write;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }
    return true;
}

void EnvironmentBuffer::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), buffer_[slot], allocation_[slot]);
            buffer_[slot] = VK_NULL_HANDLE;
            allocation_[slot] = VK_NULL_HANDLE;
        }
    }
    if (pool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
        for (VkDescriptorSet& set : set_) {
            set = VK_NULL_HANDLE;
        }
    }
    if (set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
        set_layout_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

void EnvironmentBuffer::update(const detail::FrameEnvironment& frame) {
    // Kept on the CPU as well as written to the buffer: a pass that has to paint the fog's own
    // colour (the far-hole fill) reads it from here.
    frame_ = frame;
    // Inside the frame window `frame_slot()` names the slot whose fence
    // `begin_frame` just waited on; outside it the answer is stale, so the write
    // is skipped rather than landing in a buffer a submission may still read.
    if (context_ == nullptr) {
        return;
    }
    const uint32_t slot = context_->frame_slot();
    if (slot >= Context::kFrameSlots || buffer_[slot] == VK_NULL_HANDLE) {
        return;
    }
    void* mapped = nullptr;
    if (vmaMapMemory(context_->allocator(), allocation_[slot], &mapped) != VK_SUCCESS ||
        mapped == nullptr) {
        return;
    }
    std::memcpy(mapped, &frame, sizeof(frame));
    vmaUnmapMemory(context_->allocator(), allocation_[slot]);
}

} // namespace vk1
