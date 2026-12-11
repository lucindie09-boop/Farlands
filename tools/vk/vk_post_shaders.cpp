// Brief 42's adapter: the three colour passes' defaults, the sheen and the section shadow, the
// world bend, and the two chat commands that drive them.
//
// The passes themselves are `tools/vk/shaders/invert.frag`, `sepia.frag` and `anime.frag`, run
// by the frame walk in `vk_post.cpp`; the arithmetic they share with the test binary is
// `render/screen_effect_passes.hpp`. The sheen and the shadow are quads the overlay pushes
// (`Overlay::add_sheen`, `Overlay::add_section_shadow`), and their rule is `ui/sheen_math.hpp`.
//
// This file is the part a run can see: `--brief42-demo` prints every number above, and the
// chat's `/squish` and `/testicons` answers come from here through the hooks a driver installs.

#include "tools/vk/vk_post_shaders.hpp"

#include "core/block_types.hpp"
#include "core/inventory.hpp"
#include "render/screen_effect_passes.hpp"
#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_chat.hpp"
#include "tools/vk/vk_chat_world.hpp"
#include "ui/sheen_math.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace passes = VoxelEngine::screen_effect_passes;
namespace sheen = farlands::ui::sheen;

// The three passes, in the order the frame walk draws them, with the numbers each one starts
// at. The defaults are `data/shaders.json`'s own, which `vk_post.cpp`'s `default_params`
// carries into the shader.
void print_passes() {
    std::printf("[v1] passes: %d -- invert, sepia, anime (the file's order)\n", passes::kPassCount);
    std::printf("[v1] invert: amount 1.00, a channel is mix(here, 1 - here, amount)\n");
    std::printf("[v1] sepia: amount 1.00, tone chroma %.1f, weights %.3f/%.3f/%.3f\n",
                static_cast<double>(passes::kToneChroma),
                static_cast<double>(passes::kSepiaRed[0]),
                static_cast<double>(passes::kSepiaGreen[1]),
                static_cast<double>(passes::kSepiaBlue[2]));
    std::printf("[v1] anime: flatten 0.80, window 2 px, %d bands, shading 1.00, outline 0.55 at "
                "1 px, punch 1.15\n",
                passes::band_count(5.0f));
    // One worked pixel a pass, so the line is a number and not a claim.
    const passes::Rgb here{0.2f, 0.6f, 0.4f};
    const passes::Rgb inverted = passes::invert(here, 1.0f);
    const passes::Rgb sepia = passes::sepia(here, 1.0f);
    const passes::Rgb anime = passes::inked(passes::punch(here, 1.15f), passes::ink(0.9f));
    std::printf("[v1] worked: 0.20,0.60,0.40 -> invert %.2f,%.2f,%.2f; sepia %.2f,%.2f,%.2f; "
                "anime %.2f,%.2f,%.2f\n",
                static_cast<double>(inverted.r), static_cast<double>(inverted.g),
                static_cast<double>(inverted.b), static_cast<double>(sepia.r),
                static_cast<double>(sepia.g), static_cast<double>(sepia.b),
                static_cast<double>(anime.r), static_cast<double>(anime.g),
                static_cast<double>(anime.b));
}

// The sheen band at four points of its cycle, and the shadow's panel for a section.
void print_sheen() {
    const float unit = 2.0f;
    const float size = 200.0f;
    std::printf("[v1] sheen: period %.0f units, duty %.2f, travel %.0f a second, tilt %.2f, "
                "warp %.0f, strength %.2f\n",
                static_cast<double>(sheen::kPeriod), static_cast<double>(sheen::kDuty),
                static_cast<double>(sheen::kTravel), static_cast<double>(sheen::kTilt),
                static_cast<double>(sheen::kWarp), static_cast<double>(sheen::kStrength));
    for (int32_t i = 0; i < 4; ++i) {
        const float seconds = static_cast<float>(i) * 0.5f;
        const float weight = sheen::band_at(0.0f, size * 0.5f, size, seconds, unit,
                                            sheen::kWarp * unit);
        float rgb[3] = {};
        sheen::band_tone(weight, rgb);
        std::printf("[v1] sheen: at %.1f s the card's middle is %.2f light, tone "
                    "%.2f,%.2f,%.2f\n",
                    static_cast<double>(seconds), static_cast<double>(weight),
                    static_cast<double>(rgb[0]), static_cast<double>(rgb[1]),
                    static_cast<double>(rgb[2]));
    }
    const sheen::Rect section{40.0f, 120.0f, 320.0f, 180.0f};
    const sheen::Rect panel = sheen::shadow_panel(section, sheen::kShadowBlur,
                                                  sheen::kShadowOffset);
    std::printf("[v1] shadow: section 320x180 at 40,120 -> panel %.0fx%.0f at %.0f,%.0f, "
                "alpha %.4f inside, 0 at %.0f px out\n",
                static_cast<double>(panel.w), static_cast<double>(panel.h),
                static_cast<double>(panel.x), static_cast<double>(panel.y),
                static_cast<double>(sheen::kShadowAlpha),
                static_cast<double>(sheen::kShadowBlur));
}

// The bend at four distances from the eye, at the registry's own defaults.
void print_bend() {
    namespace bend = passes::bend;
    const bend::Point eye{0.0f, 254.0f, 0.0f};
    std::printf("[v1] bend: amount %.2f, radius %.0f blocks, rise %.2f, sway %.2f a second\n",
                static_cast<double>(bend::kDefaultAmount),
                static_cast<double>(bend::kDefaultRadius),
                static_cast<double>(bend::kDefaultRise), static_cast<double>(bend::kSwayRate));
    for (const float distance : {8.0f, 64.0f, 256.0f, 1024.0f}) {
        const bend::Point far{distance, 254.0f, 0.0f};
        const bend::Point moved = bend::position(far, eye, bend::kDefaultRadius,
                                                 bend::kDefaultAmount, bend::kDefaultRise, 0.0f,
                                                 0.0f);
        std::printf("[v1] bend: %4.0f blocks out -> %.1f out, %.1f up\n",
                    static_cast<double>(distance), static_cast<double>(moved.x),
                    static_cast<double>(moved.y - far.y));
    }
}

// One chat line through the box's own input and submit, and the answer it logged.
void say_line(ChatBox& chat, VoxelEngine::Inventory& inventory, const std::string& line) {
    // The box takes characters only while it is open, which is the game's own rule: a line is
    // typed into an open chat and submitted with Enter.
    chat.open();
    for (const char c : line) {
        chat.on_char(static_cast<uint32_t>(static_cast<unsigned char>(c)));
    }
    chat.submit(inventory);
    const std::vector<ChatMessage>& messages = chat.messages();
    if (!messages.empty()) {
        std::printf("[v1] chat> %s\n       %s\n", line.c_str(),
                    messages.back().text.c_str());
    }
}

} // namespace

int run_brief42_demo() {
    load_block_table();
    print_passes();
    print_sheen();
    print_bend();

    // The two commands, through the chat's own parse and dispatch: the hooks are this demo's,
    // because a headless run has no frame loop to install the driver's.
    ChatHooks hooks;
    hooks.squish = [](double amount) { return chat_world::squished(amount); };
    hooks.test_icons = []() {
        std::string why;
        const int32_t written = chat_world::write_block_icons("user/icons", why);
        return written > 0 ? chat_world::icons_written(written, "user://icons/")
                           : chat_world::icons_failed(why);
    };
    ChatBox chat;
    chat.set_hooks(&hooks);
    VoxelEngine::Inventory inventory;
    say_line(chat, inventory, "/squish 0.4");
    say_line(chat, inventory, "/squish 0");
    say_line(chat, inventory, "/squish 2");
    say_line(chat, inventory, "/testicons");
    std::fflush(stdout);
    return 0;
}

} // namespace detail
} // namespace vk1
