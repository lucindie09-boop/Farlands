// The makers' rows: what honours a stored value when a run starts. See vk_apply.hpp.
//
// The three keys `src/ui/v1_settings_table.hpp` adds under `[gui]` are rows V1's screens draw, so
// the file's value goes straight into the screen before anything is opened: the Skin Maker's
// dark mode and noise, and the block maker's noise.

#include "src/client/platform/vk_apply.hpp"

#include "src/client/makers/vk_block_maker.hpp"
#include "src/client/makers/vk_skin_maker.hpp"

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
    block_maker().set_noise(static_cast<float>(value.number));
    std::printf("[v1] settings: block maker noise %.0f\n", value.number);
    std::fflush(stdout);
    return true;
}

// The Skin Maker's own noise slider, which the game's page saves under `gui/skin_noise`. V1's
// canvas grain with it, so the row is not a value nothing reads.
bool apply_skin_noise(const farlands::ui::Value& value, const MenuKnobs&) {
    skin_maker().set_noise(static_cast<float>(value.number));
    std::printf("[v1] settings: skin maker noise %.0f\n", value.number);
    std::fflush(stdout);
    return true;
}

const ApplyHook kHooks[] = {
    {"skin_dark_mode", apply_skin_dark_mode},
    {"skin_noise", apply_skin_noise},
    {"block_noise", apply_block_noise},
};

}  // namespace

const ApplyHook* maker_hooks(size_t& count) {
    count = sizeof(kHooks) / sizeof(kHooks[0]);
    return kHooks;
}

}  // namespace detail
}  // namespace vk1
