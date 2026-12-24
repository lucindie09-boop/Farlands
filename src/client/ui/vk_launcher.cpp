// V1's title screen. See vk_launcher.hpp for what it is and what it deliberately is not.

#include "src/client/ui/vk_launcher.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_launcher_internal.hpp"
#include "src/client/player/vk_look.hpp"
#include "src/client/ui/vk_menu.hpp"
#include "src/client/makers/vk_maker_rows.hpp"
#include "src/client/ui/vk_menu_shaders.hpp"
#include "src/client/platform/vk_options.hpp"
#include "src/client/render/vk_scene.hpp"
#include "src/client/ui/vk_widgets.hpp"
#include "src/client/platform/vk_window.hpp"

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
    // The cards' own state starts fresh with the title: no tab chosen but the first, an
    // empty search field, and no armed control.
    friends_tab_ = 0;
    friends_query_.clear();
    friends_search_focused_ = false;
    card_hover_ = -1;
    card_held_ = -1;
    card_armed_ = -1;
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

    // A focused search field eats Enter the way the game's LineEdit does: it submits
    // nothing, and it must not reach the row underneath as a press.
    if (friends_search_focused_) input.activate = false;
    const Action action = update(input, back);
    drive_cards(window, input);
    return action;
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

    // The accent bar on the focused row, just left of the column -- the game's selection
    // mark, which hover moves the focus onto just as it does in `TitleScreen::add_row`.
    if (layout.count > 0) {
        draw_focus_bar(ui, scaled(layout.rows[state_.focus()], scale), layout.margin, scale,
                       accent());
    }
    // The rows: the pointer's row and the focused row are the same one, because the
    // state's hover moves the focus, so `selected` and `hovered` are both the focus. Each
    // row's hover is its own tint, the game's per-row modulate.
    const bool worlds = state_.screen() == Screen::kWorlds;
    for (int32_t i = 0; i < layout.count; ++i) {
        const Rect rect = scaled(layout.rows[i], scale);
        const bool focused = i == state_.focus();
        const std::string label = worlds ? state_.world_label(i)
                                         : std::string(state_.label(i));
        const farlands::ui::launcher::RowTint tint =
            worlds ? farlands::ui::launcher::worlds_row_tint(i, state_.world().exists)
                   : farlands::ui::launcher::item_tint(
                         farlands::ui::launcher::State::item_at(i));
        draw_title_row(ui, rect, scale, label.c_str(), focused, tint);
    }

    // The footer: the version or the selected world's seed, outside the reading path.
    draw_line(ui, footer.x, footer.y, state_.footer(), colours.hint,
              scale * hud_detail::font_scale(farlands::ui::launcher::kFooterUnits));

    // The right-hand rail, right-aligned to the window's own margin: the art is drawn 1:1, so
    // the rail's numbers are pixels and not the title column's units.
    // The rail in the game's units: its top on the wordmark's line, one scrim cell between two
    // cards, then scaled like everything else (at 2x a 240-unit card is 480 px). The controls
    // the cards carry scale with it, so the hit test `drive` made in units is the same
    // rectangle the draw paints in pixels.
    farlands::ui::launcher::CardLayout cards = farlands::ui::launcher::compute_cards(
        static_cast<float>(extent_.width) / scale,
        static_cast<float>(extent_.height) / scale, layout.margin,
        (wordmark.x + wordmark.w) / scale, layout.wordmark.y,
        farlands::ui::title_wind::cell_size(static_cast<float>(extent_.height)) / scale);
    if (changelog_.entries.empty()) cards.log = farlands::ui::Rect{};
    CardView view;
    const farlands::ui::launcher::CardControls controls_gui =
        farlands::ui::launcher::compute_card_controls(cards);
    for (int32_t i = 0; i < farlands::ui::launcher::kCardControlCount; ++i) {
        view.controls.rects[i] = scaled(controls_gui.rects[i], scale);
    }
    view.controls.visible = controls_gui.visible;
    view.hover = card_hover_;
    view.held = card_held_;
    view.friends_tab = friends_tab_;
    view.friends_query = &friends_query_;
    view.search_focused = friends_search_focused_;
    view.accent = accent();
    view.seconds = sheen_seconds;
    cards.profile = scaled(cards.profile, scale);
    cards.friends = scaled(cards.friends, scale);
    cards.log = scaled(cards.log, scale);
    draw_title_cards(ui, cards, view, changelog_, scale);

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

} // namespace detail
} // namespace vk1
