// The Advanced Rendering page's apply hooks. See vk_apply.hpp.
//
// The page is three sections (settings_table_advanced.hpp):
//
//   Light             -> the environment's ground lights, AO tint and strength, the darkness
//                        floor, the mesh builder's smooth-lighting switch.
//   Image             -> the environment's grade, which `fog.glslinc` ends in.
//   Level of Detail   -> the four tiers on the streamed world, and the far field's spacing,
//                        reach and switch.
//
// Each one is the game's own knob on the object that honours it, so a row moved here takes
// effect on the next frame or the next mesh -- not on the next run.
//
//   day_sky_color   -> Environment::set_day_sky_color     (the cycle's day ground light)
//   night_sky_color -> Environment::set_night_sky_color
//   ao_color        -> Environment::set_ao_color
//   ao_strength     -> Environment::set_ao_strength
//   darkness_color  -> Environment::set_darkness_color
//   contrast        -> Environment::set_contrast
//   saturation      -> Environment::set_saturation
//   smooth_lighting -> StreamedWorld::set_smooth_lighting
//   lod_distance    -> StreamedWorld::set_lod_distance
//   lod_detail_level      -> StreamedWorld::set_lod_detail_level
//   far_lod_distance      -> StreamedWorld::set_far_lod_distance
//   far_lod_detail_level  -> StreamedWorld::set_far_lod_detail_level
//   lod_grid_enabled      -> StreamedWorld::set_far_field
//   lod_grid_spacing      -> StreamedWorld::set_far_grid_spacing
//   lod_grid_outer_rings  -> StreamedWorld::set_far_grid_outer_rings

#include "tools/vk/vk_apply.hpp"

#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_stream.hpp"

#include <cstddef>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

// One colour row's line, the same shape the Lighting page prints.
void print_colour(const char* key, const farlands::Color& colour) {
    std::printf("[v1] settings: %s %.3f,%.3f,%.3f\n", key, static_cast<double>(colour.r),
                static_cast<double>(colour.g), static_cast<double>(colour.b));
    std::fflush(stdout);
}

bool require_environment(const MenuKnobs& knobs) {
    if (knobs.environment == nullptr) {
        std::printf("[v1] settings: the advanced lighting row needs the frame environment\n");
        std::fflush(stdout);
        return false;
    }
    return true;
}

bool require_streamed(const MenuKnobs& knobs) {
    if (knobs.streamed == nullptr) {
        std::printf("[v1] settings: the world row needs a streamed world\n");
        std::fflush(stdout);
        return false;
    }
    return true;
}

bool apply_day_ground(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_environment(knobs)) return false;
    knobs.environment->set_day_sky_color(value.colour);
    print_colour("day ground light", value.colour);
    return true;
}

bool apply_night_ground(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_environment(knobs)) return false;
    knobs.environment->set_night_sky_color(value.colour);
    print_colour("night ground light", value.colour);
    return true;
}

bool apply_ao_color(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_environment(knobs)) return false;
    knobs.environment->set_ao_color(value.colour);
    print_colour("ao colour", value.colour);
    return true;
}

bool apply_ao_strength(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_environment(knobs)) return false;
    knobs.environment->set_ao_strength(static_cast<float>(value.number));
    std::printf("[v1] settings: ao strength %.2f\n", value.number);
    std::fflush(stdout);
    return true;
}

bool apply_darkness(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_environment(knobs)) return false;
    knobs.environment->set_darkness_color(value.colour);
    print_colour("darkness colour", value.colour);
    return true;
}

bool apply_smooth_lighting(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_streamed(knobs)) return false;
    knobs.streamed->set_smooth_lighting(value.flag);
    return true;
}

bool apply_contrast(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_environment(knobs)) return false;
    knobs.environment->set_contrast(static_cast<float>(value.number));
    std::printf("[v1] settings: contrast %.2f\n", value.number);
    std::fflush(stdout);
    return true;
}

bool apply_saturation(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_environment(knobs)) return false;
    knobs.environment->set_saturation(static_cast<float>(value.number));
    std::printf("[v1] settings: saturation %.2f\n", value.number);
    std::fflush(stdout);
    return true;
}

bool apply_lod_distance(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_streamed(knobs)) return false;
    knobs.streamed->set_lod_distance(static_cast<int32_t>(value.number));
    return true;
}

bool apply_lod_detail(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_streamed(knobs)) return false;
    knobs.streamed->set_lod_detail_level(static_cast<float>(value.number));
    return true;
}

bool apply_far_lod_distance(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_streamed(knobs)) return false;
    knobs.streamed->set_far_lod_distance(static_cast<int32_t>(value.number));
    return true;
}

bool apply_far_lod_detail(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_streamed(knobs)) return false;
    knobs.streamed->set_far_lod_detail_level(static_cast<float>(value.number));
    return true;
}

// The page's Far Mode button: Off or Seed Grid, which is the far field's own switch. V1's
// `far_field` row (not the table's) is the same knob, so both rows read the same world.
bool apply_far_mode(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_streamed(knobs)) return false;
    if (!knobs.streamed->set_far_field(value.flag)) {
        std::printf("[v1] settings: far mode %s\n", value.flag ? "would not build" : "off");
        std::fflush(stdout);
        return false;
    }
    std::printf("[v1] settings: far mode %s\n", value.flag ? "seed grid" : "off");
    std::fflush(stdout);
    return true;
}

bool apply_far_spacing(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_streamed(knobs)) return false;
    knobs.streamed->set_far_grid_spacing(static_cast<int32_t>(value.number));
    return true;
}

bool apply_far_reach(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (!require_streamed(knobs)) return false;
    knobs.streamed->set_far_grid_outer_rings(static_cast<int32_t>(value.number));
    return true;
}

const ApplyHook kHooks[] = {
    {"day_sky_color", apply_day_ground},
    {"night_sky_color", apply_night_ground},
    {"ao_color", apply_ao_color},
    {"ao_strength", apply_ao_strength},
    {"darkness_color", apply_darkness},
    {"smooth_lighting", apply_smooth_lighting},
    {"contrast", apply_contrast},
    {"saturation", apply_saturation},
    {"lod_distance", apply_lod_distance},
    {"lod_detail_level", apply_lod_detail},
    {"far_lod_distance", apply_far_lod_distance},
    {"far_lod_detail_level", apply_far_lod_detail},
    {"lod_grid_enabled", apply_far_mode},
    {"lod_grid_spacing", apply_far_spacing},
    {"lod_grid_outer_rings", apply_far_reach},
};

} // namespace

const ApplyHook* advanced_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

} // namespace detail
} // namespace vk1
