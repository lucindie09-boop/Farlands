// The makers' rows: what honours a stored value when a run starts. See vk_apply.hpp.
//
// Two of the three keys `src/ui/v1_settings_table.hpp` adds under `[gui]` are rows V1's screens
// draw, so the file's value goes straight into the screen before anything is opened: the Skin
// Maker's dark mode and the block maker's noise. The third, `gui/skin_noise`, is the game's skin
// page slider and V1's canvas has no noise generator behind it, so it is stored and left for the
// game; `print_not_applied` says so once.

#include "tools/vk/vk_apply.hpp"

#include "tools/vk/vk_block_gallery.hpp"
#include "tools/vk/vk_skin_maker.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

bool apply_skin_dark_mode(const farlands::ui::Value& value, const MenuKnobs&) {
    skin_maker().set_dark(value.flag);
    std::printf("[v1] settings: skin maker dark mode %s\n", value.flag ? "on" : "off");
    std::fflush(stdout);
    return true;
}

bool apply_block_noise(const farlands::ui::Value& value, const MenuKnobs&) {
    block_gallery().set_noise(static_cast<float>(value.number));
    std::printf("[v1] settings: block maker noise %.0f\n", value.number);
    std::fflush(stdout);
    return true;
}

const ApplyHook kHooks[] = {
    {"skin_dark_mode", apply_skin_dark_mode},
    {"block_noise", apply_block_noise},
};

}  // namespace

const ApplyHook* maker_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

}  // namespace detail
}  // namespace vk1
