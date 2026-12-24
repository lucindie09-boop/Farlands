// The Lighting page's apply hooks. See vk_apply.hpp.
//
// The page carries the six sky and cloud colours and the two cloud numbers. The six colours
// go to the environment (sky and horizon) and to the cloud pass (day and night tint); the
// two numbers decide how many cloud sheets are drawn and how far apart they sit.

#include "src/client/platform/vk_apply.hpp"

#include "src/client/render/vk_clouds.hpp"
#include "src/client/render/vk_environment.hpp"

#include <cstddef>
#include <cstdio>
#include <string_view>

namespace vk1 {
namespace detail {
namespace {

bool require_environment(const MenuKnobs& knobs) {
    if (knobs.environment == nullptr) {
        std::printf("[v1] settings: the lighting row needs the frame environment\n");
        std::fflush(stdout);
        return false;
    }
    return true;
}

bool apply_sky_colour(const farlands::ui::Value& value, const MenuKnobs& knobs,
                      std::string_view key) {
    if (!require_environment(knobs)) return false;
    Environment& env = *knobs.environment;
    if (key == "day_zenith_color") env.set_day_zenith_color(value.colour);
    else if (key == "night_zenith_color") env.set_night_zenith_color(value.colour);
    else if (key == "day_horizon_color") env.set_day_horizon_color(value.colour);
    else if (key == "night_horizon_color") env.set_night_horizon_color(value.colour);
    std::printf("[v1] settings: %s %.3f,%.3f,%.3f\n", std::string(key).c_str(),
                static_cast<double>(value.colour.r), static_cast<double>(value.colour.g),
                static_cast<double>(value.colour.b));
    std::fflush(stdout);
    return true;
}

bool apply_cloud_colour(const farlands::ui::Value& value, const MenuKnobs& knobs,
                        std::string_view key) {
    if (knobs.clouds == nullptr) return false;
    if (key == "day_cloud_color") knobs.clouds->set_day_cloud_color(value.colour);
    else if (key == "night_cloud_color") knobs.clouds->set_night_cloud_color(value.colour);
    std::printf("[v1] settings: %s %.3f,%.3f,%.3f\n", std::string(key).c_str(),
                static_cast<double>(value.colour.r), static_cast<double>(value.colour.g),
                static_cast<double>(value.colour.b));
    std::fflush(stdout);
    return true;
}

bool apply_cloud_layers(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.clouds == nullptr) return false;
    knobs.clouds->set_cloud_layers(static_cast<int32_t>(value.number));
    std::printf("[v1] settings: cloud layers %d\n", static_cast<int>(value.number));
    std::fflush(stdout);
    return true;
}

bool apply_cloud_spacing(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.clouds == nullptr) return false;
    knobs.clouds->set_cloud_layer_spacing(static_cast<float>(value.number));
    std::printf("[v1] settings: cloud layer spacing %d blocks\n",
                static_cast<int>(value.number));
    std::fflush(stdout);
    return true;
}

bool apply_day_zenith(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_sky_colour(v, k, "day_zenith_color");
}
bool apply_night_zenith(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_sky_colour(v, k, "night_zenith_color");
}
bool apply_day_horizon(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_sky_colour(v, k, "day_horizon_color");
}
bool apply_night_horizon(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_sky_colour(v, k, "night_horizon_color");
}
bool apply_day_cloud(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cloud_colour(v, k, "day_cloud_color");
}
bool apply_night_cloud(const farlands::ui::Value& v, const MenuKnobs& k) {
    return apply_cloud_colour(v, k, "night_cloud_color");
}

const ApplyHook kHooks[] = {
    {"day_zenith_color", apply_day_zenith},
    {"day_horizon_color", apply_day_horizon},
    {"night_zenith_color", apply_night_zenith},
    {"night_horizon_color", apply_night_horizon},
    {"day_cloud_color", apply_day_cloud},
    {"night_cloud_color", apply_night_cloud},
    {"cloud_layers", apply_cloud_layers},
    {"cloud_layer_spacing", apply_cloud_spacing},
};

} // namespace

const ApplyHook* lighting_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

} // namespace detail
} // namespace vk1
