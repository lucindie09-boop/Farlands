// The General page's apply hooks. See vk_apply.hpp.
//
// The page's four rows and where each one lands:
//
//   distance              -> the streamer's ring, and the fog's own radius.
//   scale                 -> the HUD's interface scale (`Hud::set_gui_scale_choice`).
//   fps_cap               -> the frame loop's limiter (`pace_frame` in vk_scene_setup.cpp).
//   fps_counter_interval  -> the HUD's readout period, kept here for the F3 counter Brief 22
//                            draws; the value is applied to the object that will read it.

#include "src/client/platform/vk_apply.hpp"

#include "src/client/render/vk_environment.hpp"
#include "src/client/app/vk_hud.hpp"
#include "src/client/render/vk_stream.hpp"

#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// `render/distance` in the settings file, the General page's slider: chunks, 2..64.
bool apply_distance(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.streamed == nullptr) {
        std::printf("[v1] settings: render distance %d needs a streamed world\n",
                    static_cast<int>(value.number));
        std::fflush(stdout);
        return false;
    }
    const int32_t chunks = static_cast<int32_t>(value.number);
    if (!knobs.streamed->set_render_distance(chunks)) return false;
    // The fog ends inside the ring (render::fog_end), so its radius is the new one: a fog
    // that still ended at the old distance would hide the wrong edge.
    if (knobs.environment != nullptr) {
        knobs.environment->set_render_distance_blocks(
            static_cast<float>(chunks) * static_cast<float>(VoxelEngine::CHUNK_WIDTH));
    }
    std::printf("[v1] settings: render distance %d chunks\n", chunks);
    std::fflush(stdout);
    return true;
}

bool apply_gui_scale(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.hud == nullptr) return false;
    knobs.hud->set_gui_scale_choice(value.choice);
    return true;
}

bool apply_fps_cap(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.fps_cap == nullptr) return false;
    *knobs.fps_cap = static_cast<int32_t>(value.number);
    std::printf("[v1] settings: fps cap %d\n", *knobs.fps_cap);
    std::fflush(stdout);
    return true;
}

bool apply_fps_counter_interval(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.hud == nullptr) return false;
    knobs.hud->set_fps_counter_interval(value.number);
    std::printf("[v1] settings: fps counter interval %.2f s\n", value.number);
    std::fflush(stdout);
    return true;
}

const ApplyHook kHooks[] = {
    {"distance", apply_distance},
    {"scale", apply_gui_scale},
    {"fps_cap", apply_fps_cap},
    {"fps_counter_interval", apply_fps_counter_interval},
};

} // namespace

const ApplyHook* general_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

} // namespace detail
} // namespace vk1
