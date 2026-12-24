// `--launcher-demo`: see vk_launcher.hpp. The title's pointer and key script through
// `Launcher::update`, printed step by step; no window and no GPU.

#include "src/client/ui/vk_launcher.hpp"
#include "src/client/render/vk_scene_title.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

using farlands::ui::launcher::Action;
using farlands::ui::launcher::Layout;
using farlands::ui::launcher::Screen;
using farlands::ui::launcher::State;

// One step of the demo: the state after a frame, on one line.
void print_step(const char* step, const Launcher& launcher, Action action) {
    const State& state = launcher.state();
    const char* screen = state.screen() == Screen::kTitle   ? "title"
                         : state.screen() == Screen::kWorlds ? "worlds"
                                                             : "settings";
    const char* action_name = action == Action::kStart          ? "start"
                              : action == Action::kOpenWorlds   ? "open-worlds"
                              : action == Action::kCloseWorlds  ? "close-worlds"
                              : action == Action::kOpenSettings ? "open-settings"
                              : action == Action::kQuit         ? "quit"
                              : action == Action::kNotice       ? "notice"
                                                                : "none";
    std::printf("[v1] launcher: %-14s screen=%s focus=%d rows=%d primary=%s action=%s\n", step,
                screen, state.focus(), state.row_count(), state.primary_label(), action_name);
    std::fflush(stdout);
}

} // namespace

void run_launcher_demo() {
    // The same path the frame loop takes, one scripted step at a time. The world is a
    // save with a seed, so the primary row is CONTINUE and the world list has a row.
    Launcher launcher;
    farlands::ui::launcher::World world;
    world.exists = true;
    world.seed = 12345;
    world.when = "2 h ago";
    launcher.set_extent(VkExtent2D{1152, 648});
    launcher.open(world);

    const Layout layout = launcher.state().layout();
    auto centre = [&layout](int32_t row, float& x, float& y) {
        x = layout.rows[row].x + layout.rows[row].w * 0.5f;
        y = layout.rows[row].y + layout.rows[row].h * 0.5f;
    };
    auto step = [&launcher](const char* name, farlands::ui::Input input, bool back) {
        const Action action = launcher.update(input, back);
        print_step(name, launcher, action);
    };

    farlands::ui::Input none;
    float x = 0.0f;
    float y = 0.0f;

    // 1. A point on SINGLEPLAYER: the hover moves the focus there.
    centre(1, x, y);
    farlands::ui::Input hover;
    hover.x = x;
    hover.y = y;
    step("hover-worlds", hover, false);

    // 2. Press and release on the same row: the world list.
    farlands::ui::Input down = hover;
    down.down = true;
    down.pressed = true;
    step("press-worlds", down, false);
    farlands::ui::Input up = hover;
    up.released = true;
    step("click-worlds", up, false);

    // 3. The save's own row starts the game.
    const Layout worlds = launcher.state().layout();
    x = worlds.rows[0].x + worlds.rows[0].w * 0.5f;
    y = worlds.rows[0].y + worlds.rows[0].h * 0.5f;
    farlands::ui::Input pick;
    pick.x = x;
    pick.y = y;
    pick.down = true;
    pick.pressed = true;
    step("press-world", pick, false);
    farlands::ui::Input picked = pick;
    picked.down = false;
    picked.pressed = false;
    picked.released = true;
    step("click-world", picked, false);

    // 4. MULTIPLAYER answers in the footer: no screen change, one status line.
    centre(2, x, y);
    farlands::ui::Input multi;
    multi.x = x;
    multi.y = y;
    multi.down = true;
    multi.pressed = true;
    step("press-multi", multi, false);
    farlands::ui::Input multi_up = multi;
    multi_up.down = false;
    multi_up.pressed = false;
    multi_up.released = true;
    step("click-multi", multi_up, false);

    // 5. SETTINGS, by keyboard: the focus is on MULTIPLAYER after the click above, so one
    // Down reaches SETTINGS and Enter opens it.
    launcher.state().set_extent(1152.0f, 648.0f);
    farlands::ui::Input next;
    next.focus_next = true;
    step("focus-down", next, false);
    farlands::ui::Input enter;
    enter.activate = true;
    step("enter-settings", enter, false);
    // The driver would open the settings screen here; the demo reports the escape that
    // closes it, which is the state's own rule.
    step("escape-settings", none, true);

    // 6. QUIT asks once and quits on the second press.
    centre(4, x, y);
    farlands::ui::Input quit;
    quit.x = x;
    quit.y = y;
    quit.down = true;
    quit.pressed = true;
    step("press-quit", quit, false);
    farlands::ui::Input quit_up = quit;
    quit_up.down = false;
    quit_up.pressed = false;
    quit_up.released = true;
    step("click-quit", quit_up, false);
    // The second press and release: the label says QUIT? until this one confirms.
    step("press-quit-again", quit, false);
    step("click-quit-again", quit_up, false);

    // 7. Escape on the title does nothing at all: it must not quit.
    step("escape-title", none, true);

    // 8. PLAY's reveal: the page the driver eases off the world, at three points of its
    // 0.30 s. Printed because this script cannot watch a fade, and a transition nobody
    // executes is a transition nobody checked.
    float fade = advance_title_cover(launcher, true, false, 0.0f, 0.0);
    std::printf("[v1] launcher: reveal %.2f", static_cast<double>(launcher.cover()));
    for (int32_t i = 0; i < 2; ++i) {
        fade = advance_title_cover(launcher, false, false, fade, 0.15);
        std::printf(" %.2f", static_cast<double>(launcher.cover()));
    }
    std::printf("\n");
    std::fflush(stdout);
    std::printf("[v1] launcher-demo: done, %d rows on the title\n",
                launcher.state().row_count());
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
