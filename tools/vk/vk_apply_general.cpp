// The General page's apply hooks. See vk_apply.hpp.
//
// The page's four rows and what V1 can do with each:
//
//   distance              -> the streamer's ring, and the fog's own radius: APPLIED here.
//   scale                 -> the game's interface scale. V1's menu keeps such a value but lays
//                            its own page out from the window's height, so a stored scale
//                            reaches no drawn element: no hook until the menu reads it.
//   fps_cap               -> a frame limiter V1 does not have: no hook.
//   fps_counter_interval  -> the readout V1's HUD does not draw: no hook.

#include "tools/vk/vk_apply.hpp"

#include "tools/vk/vk_environment.hpp"
#include "tools/vk/vk_stream.hpp"

#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

// `render/distance` in the game's file, the General page's slider: chunks, 2..64.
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

const ApplyHook kHooks[] = {
    {"distance", apply_distance},
};

} // namespace

const ApplyHook* general_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

} // namespace detail
} // namespace vk1
