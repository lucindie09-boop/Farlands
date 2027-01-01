// The Sky page's apply hooks. See vk_apply.hpp.
//
//   godrays          -> the god-ray pass's switch. The pass is `GodRaysOverlay`, a
//                       node of its own rather than a `data/shaders.json` entry, so the chain
//                       adds and removes it by name (`PostChain::set_godrays`).
//   godrays_quality  -> the same pass's tap count. The row is a percent (25..200) and
//                       `ui/godrays_math.hpp`'s `ray_samples` turns it into taps for the frame's
//                       own height, so a smaller window gets more taps and the march stays
//                       smooth. The number buys smoothness, not brightness.
//   sun_haze         -> the haze pass's switch (`PostChain::set_sun_haze`).
//
// The rest of the page's rows -- the sky and cloud colours, the two cloud numbers -- are in
// vk_apply_lighting.cpp, which is where the environment and the cloud pass live.

#include "src/client/platform/vk_apply.hpp"

#include "src/client/render/vk_post.hpp"

#include <cstddef>
#include <cstdio>
#include <cstdlib>

namespace vk1 {
namespace detail {
namespace {

bool apply_godrays(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.post == nullptr) return false;
    knobs.post->set_godrays(value.flag);
    std::printf("[v1] settings: god rays %s\n", value.flag ? "on" : "off");
    std::fflush(stdout);
    return true;
}

bool apply_godrays_quality(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.post == nullptr) return false;
    const int percent = static_cast<int>(value.number);
    knobs.post->set_godrays_quality(percent);
    std::printf("[v1] settings: god ray quality %d%%\n", percent);
    std::fflush(stdout);
    return true;
}

bool apply_sun_haze(const farlands::ui::Value& value, const MenuKnobs& knobs) {
    if (knobs.post == nullptr) return false;
    knobs.post->set_sun_haze(value.flag);
    std::printf("[v1] settings: sun haze %s\n", value.flag ? "on" : "off");
    std::fflush(stdout);
    return true;
}

const ApplyHook kHooks[] = {
    {"godrays", apply_godrays},
    {"godrays_quality", apply_godrays_quality},
    {"sun_haze", apply_sun_haze},
};

} // namespace

const ApplyHook* sky_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

} // namespace detail
} // namespace vk1
