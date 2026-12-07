#ifndef FARLANDS_GODOT_BINDINGS_TITLE_SCREEN_HPP
#define FARLANDS_GODOT_BINDINGS_TITLE_SCREEN_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include "godot_bindings/title_screen_internal.hpp"

#include <cstdint>

namespace godot {
class Button;
class Font;
class Label;
class LineEdit;
class StyleBox;
class StyleBoxFlat;
class VBoxContainer;
}  // namespace godot

// The title screen, native. Replaces scripts/title_screen.gd.
//
// The wordmark, the action column, the world's seed in the footer, and the three
// cards on the right (profile, friends, update log). Two pages share the screen:
// the title (five rows) and the world list SINGLEPLAYER opens. It is drawn in
// units (`UIScale`), so the whole screen grows with the rest of the interface.
//
// The screen only reports what was pressed: `MenuLayer` owns the state — the save
// that decides CONTINUE from PLAY, the transition, the player gate — because a
// title screen that freezes the game itself could not be used to test the game.
class TitleScreen : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(TitleScreen, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr int32_t kPageTitle = 0;
    static constexpr int32_t kPageWorlds = 1;
    static constexpr const char* kLogPath = "res://data/changelog.json";

    TitleScreen();
    ~TitleScreen() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _draw() override;
    void _unhandled_key_input(const godot::Ref<godot::InputEvent>& event) override;

    // The frame body, bound for probes: a native `_process` is not callable by
    // name, and the probe steps the wind by hand to keep its run deterministic.
    void step(double delta) { _process(delta); }

    // Show the screen for a given world. `world_exists` is whether a save was
    // there before this launch: false turns the primary action from CONTINUE
    // into PLAY. `live_seed` is the seed the running world is using (null on a
    // first run with nothing to show). `worlds` is the list SINGLEPLAYER opens,
    // handed in by the layer because it is the side that knows where a save
    // lives. `motion` is the still-plate form.
    void open(bool world_exists, const godot::Variant& live_seed,
              const godot::String& version_text, const godot::Variant& accent, bool motion = true,
              const godot::Array& worlds = godot::Array());
    // Focus the primary action: on open, and whenever this returns from the
    // settings menu.
    void refocus();
    bool has_world() const { return world_exists_; }

    void layout();

    // The scrim's questions, bound so a probe can ask them instead of
    // re-implementing the plate: one cell's side, one cell's tone, and the
    // plate's tone at a point.
    // The two design constants a probe holds the plate to, which used to be
    // script constants (`Title.COLUMN`, `Title.PLATE_TAIL`).
    double get_column();
    double get_plate_tail();
    // The grey the row texture is filled with, and how much darker a press draws
    // it: the two numbers a probe multiplies a row's stylebox back through to
    // read the colour the row was given. They were script constants
    // (`Title.BUTTON_FILL` and `Title.PRESSED_DARKEN`).
    godot::Color get_button_fill() { return title_ui::button_fill(); }
    double get_pressed_darken() { return title_ui::kPressedDarken; }

    double scrim_shade(double x);
    double cell_size() const;
    double cell_alpha(int32_t col, int32_t row);

    // --- the probe's view of the screen --------------------------------------
    godot::Array get_buttons() const { return buttons_; }
    godot::Label* get_footer() const { return footer_; }
    int32_t get_quit_index() const { return quit_index_; }
    double get_margin() const { return margin_; }
    void set_margin(double value) { margin_ = value; }
    godot::Dictionary get_lifted() const { return lifted_; }
    godot::Dictionary get_healing() const { return healing_; }
    godot::PackedFloat32Array get_jitter() const { return jitter_; }
    bool get_motion() const { return motion_; }
    void set_motion(bool value) { motion_ = value; }
    int32_t get_page() const { return page_; }
    godot::Array get_worlds() const { return worlds_; }
    double get_rows_y() const { return rows_y_; }
    double get_mark_rule_y() const { return mark_rule_y_; }

private:
    void fit();
    void build_page();
    void build_profile_rows();
    void build_friends();
    void add_row(const godot::String& text, const godot::Callable& handler, const godot::Color& tint);
    godot::Button* flat_button(const godot::String& text);
    void style_flat(godot::Button* button, double s, double left_inset, double font_units);
    static godot::Color tint_of(const godot::Color& target);
    void set_row_text(int32_t index, const godot::String& text);
    double wordmark_size(double s);
    void position_profile();
    void position_friends();
    godot::Rect2 friends_box(const godot::Rect2& local) const;
    void hide_friends();
    void position_log();
    void place_card_sheen();

    void set_page(int32_t page);
    void refresh_footer();
    static godot::String world_detail(const godot::Dictionary& world);
    static godot::String format_age(int64_t modified_unix);
    void load_log();
    void flash(const godot::String& text);

    // GDScript lambdas, as members.
    void on_profile_row(int32_t index);
    void on_friends_tab(int32_t index);
    void on_friends_add();
    void on_friends_search_changed(const godot::String& text);
    void redraw();
    void on_row_focus(int32_t index);
    void on_row_hover(godot::Button* button);
    void on_start();
    void on_singleplayer();
    void on_multiplayer();
    void on_back();
    void on_world(int32_t index);
    void on_settings();
    void on_quit();
    void disarm_quit();

    // The scrim.
    void draw_scrim();
    void build_grid();
    void advance(double delta);
    void launch_one();
    static double hash01(int32_t x, int32_t y);

    void draw_profile();
    void draw_friends();
    void draw_log();

    godot::Ref<godot::Font> font_;

    godot::Label* wordmark_ = nullptr;
    // The word's border: one black copy of it per direction, behind the white word.
    godot::Array wordmark_border_;
    godot::VBoxContainer* rows_ = nullptr;
    godot::Label* footer_ = nullptr;
    godot::Array buttons_;
    // One Control over each right-hand card's frame, grown once and re-placed.
    godot::Array card_sheen_;

    // The grid the scrim is drawn on, and the per-square darkness offset on it.
    double cell_ = 27.0;
    int32_t grid_w_ = 1;
    int32_t grid_h_ = 1;
    godot::PackedFloat32Array jitter_;
    // Squares in the air, by cell index, and the holes they leave behind.
    godot::Dictionary lifted_;
    godot::Dictionary healing_;
    double emit_ = 0.0;
    bool motion_ = true;
    godot::Ref<godot::RandomNumberGenerator> rng_;
    godot::Color accent_;
    int32_t focus_index_ = 0;
    bool world_exists_ = false;

    int32_t page_ = kPageTitle;
    godot::Array worlds_;
    int32_t quit_index_ = 4;

    godot::String log_version_;
    godot::Array log_entries_;
    godot::Rect2 log_rect_;

    godot::String footer_default_;
    godot::String note_;
    double note_timer_ = 0.0;

    godot::Rect2 profile_rect_;
    godot::Array profile_rows_;

    godot::Rect2 friends_rect_;
    godot::Array friends_tabs_;
    godot::LineEdit* friends_search_ = nullptr;
    godot::Button* friends_add_ = nullptr;
    int32_t friends_tab_ = 0;

    // Layout values that depend on the window, resolved in layout() and read
    // back by _draw(): a small window must not push the column off the bottom.
    double margin_ = 40.0;
    double wordmark_y_ = 54.0;
    double mark_rule_y_ = 0.0;
    double rows_y_ = 120.0;

    bool quit_armed_ = false;
    double quit_timer_ = 0.0;
};

#endif  // FARLANDS_GODOT_BINDINGS_TITLE_SCREEN_HPP
