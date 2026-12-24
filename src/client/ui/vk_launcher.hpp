#ifndef FARLANDS_VK_LAUNCHER_HPP
#define FARLANDS_VK_LAUNCHER_HPP

// -----------------------------------------------------------------------------
// V1's title screen: drawn over the running world, through `vk_widgets` and V1's
// one UI batch.
//
// The screen itself is `ui/launcher_state.hpp` -- the rows, the Continue rule, the
// pointer and key rules. This file is the window half: the pointer arrives in
// framebuffer pixels and is converted here, the label and wordmark are painted with
// the settings screens' own widget painter, and the backdrop is the world the run is
// already streaming, drifting slowly rather than panning a picture.
//
// What it deliberately does not do: it does not load, build or reset a world. The
// world behind the title is the one the run started, so PLAY is not a load -- the doc's
// own point ("CONTINUE is literal"), and the reason no load screen is needed. Settings
// is the game's own screen (`vk_menu.hpp`), opened by the driver, so there is one
// settings screen rather than two.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_ui.hpp"

#include "ui/boot_phase.hpp"
#include "ui/changelog.hpp"
#include "ui/curtain_bodies.hpp"
#include "ui/curtain_math.hpp"
#include "ui/title_wind.hpp"
#include "ui/launcher_cards.hpp"
#include "ui/launcher_state.hpp"
#include "ui/v1_settings_file.hpp"
#include "ui/v1_settings_table.hpp"
#include "ui/widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace vk1 {

class Window;

namespace detail {

class Menu;
struct Camera;
struct Options;

class Launcher {
public:
    // The title comes up over this world. `open` is called once, after the world has
    // started, so the backdrop is already streaming and no frame shows an empty world.
    void open(const farlands::ui::launcher::World& world);
    [[nodiscard]] bool active() const { return active_; }
    void close();
    // Where the screen is laid out: framebuffer pixels, the units the cursor arrives in.
    void set_extent(VkExtent2D extent) { extent_ = extent; }
    // The screen's scale, set by the HUD each frame (`ui/ui_scale.hpp`): the title is laid out in
    // the same units as the hotbar and the menu, so a label is the same size on all three.
    void set_scale(float scale) { scale_ = scale > 0.0f ? scale : 1.0f; }
    [[nodiscard]] float scale() const { return scale_; }
    [[nodiscard]] VkExtent2D extent() const { return extent_; }

    // One frame of pointer and keys from the window. The button's edges are computed
    // here from the previous frame's state, which is the rule every other screen uses.
    farlands::ui::launcher::Action drive(Window& window);

    // The friends card's search field, for the HUD's text routing: a typed codepoint
    // goes here while the field has focus (the game's LineEdit), and Backspace deletes.
    // `text_focused` is what `Hud::on_text` asks before it spends a codepoint.
    [[nodiscard]] bool text_focused() const { return friends_search_focused_; }
    void type_char(uint32_t codepoint);
    void field_backspace();

    // One frame of input the caller built itself: the demo's path, and the one the tests
    // in launcher_state take. `input` is in the screen's own units (layout pixels).
    farlands::ui::launcher::Action update(const farlands::ui::Input& input, bool back);

    // The quads for this frame's UI batch. `seconds` is the run's clock for the cards' sheen: a
    // caller that has the run's own clock passes it, so `--clock` holds the band still. The
    // default is the title's own wall clock, which is what a run without one sees.
    void draw(UiRenderer& ui, float seconds = -1.0f) const;

    // The title's two clocks (`vk_launcher_scrim.cpp`): the plate's wind, whose squares lift off
    // and fade back in, and the curtain's lattice, which falls away as the cover eases down.
    // Called once a frame from the HUD's own tick, because the HUD owns the frame clock.
    void advance(double dt);
    [[nodiscard]] const farlands::ui::title_wind::Wind& wind() const { return wind_; }
    [[nodiscard]] int32_t curtain_cells() const { return curtain_cells_; }
    // The curtain's own phases outlive `cover_`'s 0.3 s fade by seconds: the draw gate has
    // to ask this, or the pile and the lattice are only ever seen for the fade itself.
    [[nodiscard]] bool curtain_active() const { return curtain_phase_ != 0; }
    // The plate behind the menu's column, a square at a time.
    void draw_scrim(UiRenderer& ui) const;
    // The cover: the pile of falling blocks (`ui/curtain_bodies.hpp`) while it drops and
    // seals, then the game's lattice of black squares for the hold and the reveal.
    void draw_curtain(UiRenderer& ui) const;
    // A press while the cover is up, the game's `_unhandled_input` skip: the wall comes
    // apart around `x`,`y` (framebuffer pixels; the lattice is thrown from there). Safe to
    // call every frame -- it answers only while a curtain phase is running.
    void curtain_press(double x, double y);

    [[nodiscard]] farlands::ui::launcher::State& state() { return state_; }
    [[nodiscard]] const farlands::ui::launcher::State& state() const { return state_; }

    // The world's boot, as the title reports it: the phase the streamer is in and whether it
    // is done. The driver owns both answers; the screen only draws them.
    void set_boot_phase(farlands::ui::BootPhase phase) { boot_phase_ = phase; }
    [[nodiscard]] farlands::ui::BootPhase boot_phase() const { return boot_phase_; }
    void set_world_ready(bool ready) { world_ready_ = ready; }
    [[nodiscard]] bool world_ready() const { return world_ready_; }

    // The menu layer's cover: 1 is a black page over the world, 0 is the world. The driver
    // eases it down when the title closes, so the reveal is one screen over the other rather
    // than a cut.
    void set_cover(float cover);
    [[nodiscard]] float cover() const { return cover_; }

    // The accent the focus bar takes: the game's `open` mixes `accent_color` with the body's
    // sky warmth (`title_screen.cpp:281-285`), which the driver feeds each frame the title
    // is up. `r`,`g`,`b` are the warmth, linear 0..1.
    void set_sky_warmth(float r, float g, float b) {
        accent_[0] = 1.0f + (r - 1.0f) * 0.35f;
        accent_[1] = 0.76f + (g - 0.76f) * 0.35f;
        accent_[2] = 0.42f + (b - 0.42f) * 0.35f;
    }
    [[nodiscard]] UiColour accent() const {
        return {static_cast<uint8_t>(std::clamp(std::lround(accent_[0] * 255.0f), 0l, 255l)),
                static_cast<uint8_t>(std::clamp(std::lround(accent_[1] * 255.0f), 0l, 255l)),
                static_cast<uint8_t>(std::clamp(std::lround(accent_[2] * 255.0f), 0l, 255l)),
                255};
    }

    // `data/changelog.json`, read once when the title opens; the patch card draws it.
    [[nodiscard]] const farlands::ui::Changelog& changelog() const { return changelog_; }

    // The action of the last frame that produced one, taken once by the driver.
    [[nodiscard]] farlands::ui::launcher::Action take_action();

private:
    farlands::ui::launcher::State state_;
    farlands::ui::Changelog changelog_{};
    farlands::ui::BootPhase boot_phase_ = farlands::ui::BootPhase::kConfig;
    bool world_ready_ = false;
    float cover_ = 0.0f;
    VkExtent2D extent_{1152, 648};
    float scale_ = 2.0f;
    bool active_ = false;
    // The title's own clock for the cards' sheen, read from the window each frame `drive` runs:
    // the fallback for a caller that does not pass the run's clock.
    float sheen_seconds_ = 0.0f;
    bool mouse_down_prev_ = false;
    bool enter_prev_ = false;
    bool escape_prev_ = false;
    bool arrow_prev_[2] = {false, false};
    farlands::ui::launcher::Action pending_ = farlands::ui::launcher::Action::kNone;
    // The curtain's own clock (`vk_launcher_scrim.cpp`): 0 off, 1 the drop, 2 the hold with
    // the lattice closed over the pile, 3 the lattice falling away. It is the curtain's and
    // not `cover_`'s, because the driver's reveal is 0.30 s and the game's cover is longer:
    // the cover starts the drop and the curtain then runs on this clock.
    int32_t curtain_phase_ = 0;
    double curtain_clock_ = 0.0;
    // Seconds the curtain has been up across all its phases: the game's 80 ms guard, so
    // the click that started the transition cannot read as a skip.
    double curtain_wall_ = 0.0;
    // True once a cover has been shown and revealed, so a `cover_` that stays up does not drop
    // the pile again; a cover that falls back to zero clears it for the next one.
    bool curtain_done_ = false;
    farlands::ui::curtain::BodySim bodies_{};
    // The plate's wind and the curtain's lattice, rebuilt when the window changes size.
    farlands::ui::title_wind::Wind wind_{};
    float wind_width_ = 0.0f;
    float wind_height_ = 0.0f;
    farlands::ui::curtain::Cell curtain_[12 * 96]{};
    int32_t curtain_cells_ = 0;
    float curtain_width_ = 0.0f;
    float curtain_height_ = 0.0f;
    bool curtain_reported_ = false;
    // The focus bar's colour: `title_ui::accent_color` until the driver's first warmth feed.
    float accent_[3] = {1.0f, 0.76f, 0.42f};
    // The cards' own state: the friends card's tab and search field, and the pointer's
    // position over the card controls (`drive` fills them, `draw` reads them).
    int32_t friends_tab_ = 0;
    std::string friends_query_;
    bool friends_search_focused_ = false;
    int32_t card_hover_ = -1;
    int32_t card_held_ = -1;
    int32_t card_armed_ = -1;
    bool backspace_prev_ = false;

    // The card half of `drive`, in `vk_launcher_cards_input.cpp`: the controls' hit test,
    // the press-and-release rule, the friends field's focus and text, and Backspace.
    void drive_cards(Window& window, const farlands::ui::Input& input);
    [[nodiscard]] bool over_row(const farlands::ui::Input& input) const;
    void activate_card(int32_t control);
};

// The save behind the title, read from `user://chunks/world.meta` through the platform
// the run installed: its first three u32s are magic, version and seed, the same header
// `src/world/chunk_world_persistence.cpp` writes. A missing or foreign file is
// `exists == false`, which is what a first run looks like.
[[nodiscard]] farlands::ui::launcher::World read_world();

// The filename on its own, for a log line that says which world is being continued.
[[nodiscard]] std::string world_meta_path();

// Applies one frame's launcher action: QUIT closes the window, START drops the title,
// SETTINGS opens the game's own settings screen. The settings screen closing comes back
// to the title with focus on the primary action. Returns true while the title is up.
bool launcher_step(Launcher& launcher, Window& window, Menu& menu);

// The backdrop's drift: the camera turns at the game's own title rate
// (`MenuLayer::kDriftRadPerSec`). No player, no input: the point is a moving world.
void launcher_orbit(Camera& camera, double dt);

// V1's own settings, read over `values` (which the run filled from its flags) through
// the platform the run installed. A missing file changes nothing; every line it could
// not use is printed once, and the value it stood for keeps its default.
void load_settings_for_run(farlands::ui::launcher::V1Settings& values);

// Writes V1's own four keys and every row of the game's table to `user://v1_settings.cfg`, in
// one atomic write. False with a reason on a platform that could not write; a settings file
// is not worth failing a launch over.
// The menu is the Shaders page's home: its rows are written after the table's own, which is the
// one part of the file the table does not own.
// The store is taken by reference rather than read: the makers' two rows (`gui/skin_dark_mode`,
// `gui/block_noise`) are written into it from their screens first, which is `vk_maker_rows.hpp`.
[[nodiscard]] bool save_settings_for_run(const farlands::ui::launcher::V1Settings& values,
                                         farlands::ui::table_file::Store& table,
                                         const Menu& menu);

// Saves only when the menu marked one of V1's own rows changed, and clears the mark.
// Called once a frame after the menu's changes have been applied.
void save_settings_if_changed(const farlands::ui::launcher::V1Settings& values,
                              farlands::ui::table_file::Store& table, bool& dirty,
                              const Menu& menu);

// The title and V1's own settings as the frame loop sees them: the values the run
// started with (overridden by the file), whether the title is up, and the two calls a
// frame needs. It exists so `vk_scene.cpp` -- which is at its line cap -- says
// "begin", "frame" and "save" instead of carrying the wiring itself.
struct RunLauncher {
    farlands::ui::launcher::V1Settings settings{};
    // The game's own settings table as the same file holds it (`section/key`, one a line).
    // Loaded with V1's four keys and written back with them, so one file carries the run.
    farlands::ui::table_file::Store table{};
    bool title_up = false;
    bool settings_dirty = false;
    // `--launcher-start`: the primary row is pressed once, when the world is ready or after
    // the run's own wait.
    bool start_requested = false;
    bool start_sent = false;
    int32_t start_frames = 0;
    int32_t frames_up = 0;
    // Set on the first frame the knobs exist: the saved rows V1 can honour are applied then.
    bool table_applied = false;

    // Once, after the platform is installed: this run's flags are the defaults, the file
    // overrides them, and the title opens over the world when the run asked for it.
    void begin(const Options& options, Launcher& launcher);
    // One frame, after the HUD has read the input. Applies the title's action; false once
    // the title is gone and the world has the input.
    bool frame(Launcher& launcher, Window& window, Menu& menu);
    // Writes the settings file when a row of V1's own moved this frame.
    void save_if_dirty(const Menu& menu);
};

// The title's right-hand rail: the three cards at one art pixel per pixel, the words the
// artwork cannot know, the cards' controls, and the changelog's lines in the patch card.
// `cards` and `view.controls` are `launcher::compute_cards`/`compute_card_controls`'s
// answers for this frame; an invisible rail draws nothing.
struct CardView {
    farlands::ui::launcher::CardControls controls{};
    // The card control the pointer is on (-1 none) and the one held down, for the flat
    // rows' hover and press tints. Both are `CardControl` ordinals.
    int32_t hover = -1;
    int32_t held = -1;
    // The friends card's tab (0 Friends, 1 Requests, 2 Blocked) and the search field's
    // text and focus, so the draw can show the field's accent frame and the query.
    int32_t friends_tab = 0;
    const std::string* friends_query = nullptr;
    bool search_focused = false;
    // The accent the controls' press and the search frame take, warmed by the sky like
    // the focus bar's.
    UiColour accent{255, 194, 107, 255};
    // The run's clock for the cards' sheen and the search caret's blink; negative means
    // the title's own wall clock, which `drive` keeps.
    float seconds = -1.0f;
};

void draw_title_cards(UiRenderer& ui, const farlands::ui::launcher::CardLayout& cards,
                      const CardView& view, const farlands::ui::Changelog& changelog,
                      float unit);

// The boot phase under the footer, while the world is still coming up. Drawn by the same
// file as the cards, because both are the title's status rather than its menu.
void draw_title_status(UiRenderer& ui, const farlands::ui::Rect& footer, float scale,
                       bool world_ready, farlands::ui::BootPhase phase);

// `--launcher-demo`: the pointer and key script through `Launcher::update`, printing
// the screen, the focus and the action after every step. No window and no GPU, so a
// click can be checked on a machine with no display.
void run_launcher_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_LAUNCHER_HPP
