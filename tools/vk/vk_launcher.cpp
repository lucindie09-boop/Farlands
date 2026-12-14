// V1's title screen. See vk_launcher.hpp for what it is and what it deliberately is not.

#include "tools/vk/vk_launcher.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_launcher_internal.hpp"
#include "tools/vk/vk_launcher_sheen.hpp"
#include "tools/vk/vk_look.hpp"
#include "tools/vk/vk_menu.hpp"
#include "tools/vk/vk_menu_shaders.hpp"
#include "tools/vk/vk_scene_title.hpp"
#include "tools/vk/vk_options.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_widgets.hpp"
#include "tools/vk/vk_window.hpp"

#include "core/platform.hpp"
#include "ui/title_wind.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

using farlands::ui::Rect;
using farlands::ui::launcher::Action;
using farlands::ui::launcher::Layout;
using farlands::ui::launcher::Screen;
using farlands::ui::launcher::State;

// The layout's units to pixels. The doc's geometry is in UI units and V1 draws in
// framebuffer pixels, so one number converts both the drawing and the hit test.
[[nodiscard]] Rect scaled(const Rect& rect, float scale) {
    return Rect{rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale};
}

// Little-endian u32, the order `chunk_world_persistence.cpp` writes.
[[nodiscard]] uint32_t read_u32(const std::vector<uint8_t>& bytes, size_t offset) {
    if (offset + 4 > bytes.size()) return 0;
    return static_cast<uint32_t>(bytes[offset]) |
           (static_cast<uint32_t>(bytes[offset + 1]) << 8) |
           (static_cast<uint32_t>(bytes[offset + 2]) << 16) |
           (static_cast<uint32_t>(bytes[offset + 3]) << 24);
}

// "2 h ago" and its coarser neighbours: a player reads the rough unit, never "1 h 58 m".
[[nodiscard]] std::string ago(int64_t seconds) {
    if (seconds < 60) return "just now";
    if (seconds < 3600) return std::to_string(seconds / 60) + " m ago";
    if (seconds < 86400) return std::to_string(seconds / 3600) + " h ago";
    return std::to_string(seconds / 86400) + " d ago";
}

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

std::string world_meta_path() { return "user://chunks/world.meta"; }

farlands::ui::launcher::World read_world() {
    farlands::ui::launcher::World world;
    farlands::Platform& platform = farlands::active_platform();
    const std::string path = world_meta_path();
    std::vector<uint8_t> bytes;
    if (!platform.read_bytes(path, bytes) || bytes.size() < 12) {
        return world;
    }
    const uint32_t magic = read_u32(bytes, 0);
    const uint32_t version = read_u32(bytes, 4);
    if (magic != 0x574F524C || version == 0 || version > 3) return world;
    const uint32_t raw = read_u32(bytes, 8);
    world.exists = true;
    world.seed = raw > 0x7FFFFFFFU ? static_cast<long long>(raw) - 0x100000000LL
                                   : static_cast<long long>(raw);
    const farlands::FileStat stat = platform.stat(path);
    if (stat.mtime_unix > 0) {
        world.when = ago(platform.wall_clock_unix() - stat.mtime_unix);
    }
    return world;
}

void Launcher::open(const farlands::ui::launcher::World& world) {
    state_.set_world(world);
    active_ = true;
    pending_ = Action::kNone;
    mouse_down_prev_ = false;
    // The patch card's body is the game's own changelog, read once. A missing file leaves the
    // card's art and its heading, which is the same answer the game gives.
    if (farlands::ui::load_changelog("data/changelog.json", changelog_)) {
        std::printf("[v1] changelog: %zu entries, v%s\n", changelog_.entries.size(),
                    changelog_.version.c_str());
    } else {
        changelog_ = farlands::ui::Changelog{};
        std::printf("[v1] changelog: data/changelog.json not read, the card has no entries\n");
    }
    const std::string when = world.when.empty() ? std::string() : ", " + world.when;
    std::printf("[v1] launcher: title over the live world, %s, seed %lld%s\n",
                world.exists ? "one save" : "no save yet", world.seed, when.c_str());
    std::fflush(stdout);
}

void Launcher::close() {
    if (!active_) return;
    active_ = false;
    std::printf("[v1] launcher: into the world\n");
    std::fflush(stdout);
}

farlands::ui::launcher::Action Launcher::take_action() {
    const Action action = pending_;
    pending_ = Action::kNone;
    return action;
}

farlands::ui::launcher::Action Launcher::update(const farlands::ui::Input& input, bool back) {
    if (!active_) return Action::kNone;
    const Action action = state_.update(input, back);
    if (action != Action::kNone) pending_ = action;
    return action;
}

farlands::ui::launcher::Action Launcher::drive(Window& window) {
    if (!active_) return Action::kNone;
    uint32_t win_w = 0;
    uint32_t win_h = 0;
    window.window_size(win_w, win_h);
    if (win_w == 0 || win_h == 0 || extent_.width == 0 || extent_.height == 0) {
        return Action::kNone;
    }
    const float scale = scale_;
    // `draw` is handed no clock: the window's own time is the sheen's fallback.
    sheen_seconds_ = static_cast<float>(window.now());
    // The layout lives in UI units and the pointer arrives in framebuffer pixels, so the
    // extent is converted once and every rect below is the layout's own.
    state_.set_extent(static_cast<float>(extent_.width) / scale,
                      static_cast<float>(extent_.height) / scale);

    double mouse_x = 0.0;
    double mouse_y = 0.0;
    window.cursor_pos(mouse_x, mouse_y);
    farlands::ui::Input input;
    input.x = static_cast<float>(mouse_x) * static_cast<float>(extent_.width) /
              static_cast<float>(win_w) / scale;
    input.y = static_cast<float>(mouse_y) * static_cast<float>(extent_.height) /
              static_cast<float>(win_h) / scale;
    const bool down = window.mouse_down(MouseButton::kLeft);
    input.down = down;
    input.pressed = down && !mouse_down_prev_;
    input.released = !down && mouse_down_prev_;
    mouse_down_prev_ = down;

    // Up and Down move the focus, Enter presses: the same list every console menu is,
    // through the widget layer's own fields rather than a second set of keys.
    const bool up = window.key_down(Key::kUp);
    const bool down_key = window.key_down(Key::kDown);
    if (down_key && !arrow_prev_[1]) input.wheel = -1.0f;   // down is one row further
    if (up && !arrow_prev_[0]) input.wheel = 1.0f;
    arrow_prev_[0] = up;
    arrow_prev_[1] = down_key;

    const bool enter = window.key_down(Key::kEnter);
    input.activate = enter && !enter_prev_;
    enter_prev_ = enter;

    const bool escape = window.key_down(Key::kEscape);
    const bool back = escape && !escape_prev_;
    escape_prev_ = escape;
    return update(input, back);
}

void Launcher::set_cover(float cover) {
    cover_ = cover < 0.0f ? 0.0f : (cover > 1.0f ? 1.0f : cover);
}

void Launcher::draw(UiRenderer& ui, float seconds) const {
    const float sheen_seconds = seconds >= 0.0f ? seconds : sheen_seconds_;
    // The cover outlives the title: a PLAY sets it to 1 and the driver eases it down, so the
    // world arrives through a page of black. With the title gone and the page gone there is
    // nothing to draw.
    draw_curtain(ui);
    if (!active_) return;
    const float scale = scale_;
    // While the settings screen is up it draws itself; the title adds nothing.
    if (state_.screen() == Screen::kSettings) return;

    const Layout layout = state_.layout();
    WidgetColours colours;
    const Rect footer = scaled(layout.footer, scale);
    const Rect wordmark = scaled(layout.wordmark, scale);

    // The quiet zone: the game's plate, a square at a time, with its wind (`vk_launcher_scrim.cpp`).
    draw_scrim(ui);

    // The wordmark at the size the game fits it to (`TitleScreen::wordmark_size`), with its
    // eight black borders, and the steel rule under the letters' BASELINE.
    draw_wordmark(ui, wordmark.x, wordmark.y, scale);
    draw_title_rule(ui, wordmark.x, layout.rule_y * scale, wordmark.w, scale);

    // The rows: the pointer's row and the focused row are the same one, because the
    // state's hover moves the focus, so `selected` and `hovered` are both the focus.
    for (int32_t i = 0; i < layout.count; ++i) {
        const Rect rect = scaled(layout.rows[i], scale);
        const bool focused = i == state_.focus();
        const std::string label = state_.screen() == Screen::kWorlds
                                      ? state_.world_label(i)
                                      : std::string(state_.label(i));
        draw_title_row(ui, rect, scale, label.c_str(), focused);
    }

    // The footer: the version or the selected world's seed, outside the reading path.
    draw_line(ui, footer.x, footer.y, state_.footer(), colours.hint,
              scale * hud_detail::font_scale(farlands::ui::launcher::kFooterUnits));

    // The right-hand rail, right-aligned to the window's own margin: the art is drawn 1:1, so
    // the rail's numbers are pixels and not the title column's units.
    // The rail in the game's units: its top on the wordmark's line, one scrim cell between two
    // cards, then scaled like everything else (at 2x a 240-unit card is 480 px).
    farlands::ui::launcher::CardLayout cards = farlands::ui::launcher::compute_cards(
        static_cast<float>(extent_.width) / scale,
        static_cast<float>(extent_.height) / scale, layout.margin,
        (wordmark.x + wordmark.w) / scale, layout.wordmark.y,
        farlands::ui::title_wind::cell_size(static_cast<float>(extent_.height)) / scale);
    cards.profile = scaled(cards.profile, scale);
    cards.friends = scaled(cards.friends, scale);
    cards.log = scaled(cards.log, scale);
    draw_title_cards(ui, cards, changelog_, scale);
    // The cards' sheen: the band the game sweeps across each card's face (`ui_sheen.gdshader`),
    // on the run's clock when the caller has one (`vk_launcher_sheen.hpp`).
    draw_title_sheen(ui, cards, sheen_seconds, scale);

    // The world's phase, while there is one to wait for: the title is what is drawn, so the
    // line says what the streamer is doing instead of leaving a still world unexplained.
    draw_title_status(ui, footer, scale, world_ready_, boot_phase_);
}

bool launcher_step(Launcher& launcher, Window& window, Menu& menu) {
    if (!launcher.active()) return false;
    switch (launcher.take_action()) {
        case Action::kQuit:
            window.request_close();
            return true;
        case Action::kStart:
            launcher.close();
            return false;
        case Action::kOpenSettings:
            // One settings screen, not two: the game's own page, on its pause section.
            menu.open();
            break;
        case Action::kOpenWorlds:
        case Action::kCloseWorlds:
        case Action::kCloseSettings:
        case Action::kNotice:
        case Action::kNone:
            break;
    }
    // Escape closed the settings screen: back to the title, focus on the primary action.
    if (launcher.active() && launcher.state().screen() == Screen::kSettings && !menu.is_open()) {
        launcher.state().close_settings();
    }
    return launcher.active();
}

void launcher_orbit(Camera& camera, double dt) {
    if (dt <= 0.0) return;
    camera.yaw += farlands::ui::launcher::kOrbitRadPerSecond * static_cast<float>(dt);
    // A turn, not a spin: the horizon stays in the frame so the world reads as a place.
    if (camera.yaw > 6.2831853f) camera.yaw -= 6.2831853f;
}

void load_settings_for_run(farlands::ui::launcher::V1Settings& values) {
    const farlands::ui::launcher::SettingsLoad loaded = farlands::ui::launcher::load_v1_settings(
        farlands::active_platform(), farlands::ui::launcher::kV1SettingsPath, values);
    values = loaded.values;
    for (const std::string& message : loaded.messages) {
        // One line each, and the default stands: a file a future build wrote is worth a
        // note, not a failed launch.
        std::printf("[v1] settings: %s\n", message.c_str());
    }
    std::printf("[v1] settings: %d of V1's own rows read from %s\n", loaded.known,
                farlands::ui::launcher::kV1SettingsPath);
    std::fflush(stdout);
}

bool save_settings_for_run(const farlands::ui::launcher::V1Settings& values,
                           const farlands::ui::table_file::Store& table, const Menu& menu) {
    // One file, one write: V1's four keys, the table's rows, then the Shaders page's block.
    std::string text = farlands::ui::launcher::format_v1_settings(values);
    text += farlands::ui::table_file::format_body(table);
    text += shader_cfg_block(menu);
    if (!farlands::active_platform().atomic_write_text(farlands::ui::launcher::kV1SettingsPath,
                                                       text)) {
        std::printf("[v1] settings: could not write %s\n", farlands::ui::launcher::kV1SettingsPath);
        std::fflush(stdout);
        return false;
    }
    int32_t rows = 0;
    for (const farlands::ui::table_file::Entry& entry : table.entries) {
        if (entry.stored) ++rows;
    }
    std::printf("[v1] settings: saved look %.4f, culling %d, noise %.0f, far field %d, "
                "%d stored rows\n",
                static_cast<double>(values.look_sensitivity), values.frustum_culling ? 1 : 0,
                static_cast<double>(values.noisy_blocks), values.far_field ? 1 : 0, rows);
    std::fflush(stdout);
    return true;
}

void save_settings_if_changed(const farlands::ui::launcher::V1Settings& values,
                              const farlands::ui::table_file::Store& table, bool& dirty,
                              const Menu& menu) {
    if (!dirty) return;
    dirty = false;
    (void)save_settings_for_run(values, table, menu);
}

void RunLauncher::begin(const Options& options, Launcher& launcher) {
    // The run's own flags are the defaults, so `--noise` and `--far` still mean what they
    // meant; the file is what a previous session chose. `--nocull` is not one of them: it is a
    // diagnostic override for this run, applied by the frame loop (`vk_scene.cpp`), and
    // writing it into the file would leave the next session with culling off and no trace of
    // why it got that way.
    settings.look_sensitivity = kDefaultLookSensitivity;
    settings.frustum_culling = true;
    settings.noisy_blocks = options.noise;
    settings.far_field = options.far;
    load_settings_for_run(settings);
    table = farlands::ui::table_file::load_file(
                farlands::active_platform(), farlands::ui::launcher::kV1SettingsPath,
                farlands::ui::table_file::default_store())
                .store;
    title_up = options.launcher;
    start_requested = options.launcher_start;
    start_frames = options.launcher_start_frames;
    if (title_up) launcher.open(read_world());
}

bool RunLauncher::frame(Launcher& launcher, Window& window, Menu& menu) {
    if (!title_up) return false;
    // `--launcher-start`: the same press the primary row takes from Enter, once, so a run
    // can enter the world with no keyboard at all. It waits for the world behind the title,
    // which is when a person presses CONTINUE: the title has been drawn by then.
    ++frames_up;
    const bool waited = start_frames > 0 ? frames_up >= start_frames : launcher.world_ready();
    if (start_requested && !start_sent && waited) {
        start_sent = true;
        farlands::ui::Input press;
        press.activate = true;
        launcher.update(press, false);
    }
    title_up = launcher_step(launcher, window, menu);
    return title_up;
}

void RunLauncher::save_if_dirty(const Menu& menu) {
    save_settings_if_changed(settings, table, settings_dirty, menu);
}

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
