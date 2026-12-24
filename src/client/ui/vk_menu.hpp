#ifndef FARLANDS_VK_MENU_HPP
#define FARLANDS_VK_MENU_HPP

// The pause menu: V1's settings screen.
//
// The rows are `farlands::ui::Row`s from `src/ui/settings_schema.hpp` -- the game's own
// type, with its kinds, ranges, steps, defaults and `clamp_to_row` -- and the list comes
// from `src/ui/settings_table.hpp`, which is the game's settings page pulled out of
// `src/godot_bindings` into plain data (one header a page group: General and Sky, Render,
// Controls and Gui). V1 keeps one small page of its own for the rows that are this driver's
// and not the game's: `frustum_culling`, the Hi-Z switch, the block grain, the mouse's
// rate and the Quit button.
//
// The page is a page, not one long list: the game's rows are 69 of them, and a panel that
// drew them all would draw past its own frame. The body scrolls -- the wheel moves it, and
// Up/Down keeps the selection inside it -- with its offset clamped to the list's height and
// every row clipped by the body, so neither the painter nor a click can reach a hidden row.
//
// The screen draws itself only: it owns no state the world reads. The parent asks
// `value(row)` after `adjust` and applies it to the thing the knob drives.

#include "core/base_types.hpp"
#include "src/client/ui/vk_ui.hpp"

#include "ui/menu_screen.hpp"
#include "ui/settings_schema.hpp"
#include "ui/shaders_page.hpp"
#include "ui/widgets.hpp"

#include <cstddef>
#include <string_view>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace farlands {
namespace ui {
namespace table_file {
struct Store;
}
} // namespace ui
} // namespace farlands

namespace vk1 {
class ActionMap;

namespace detail {

class Menu {
public:
    // The screen's own state machine is engine-free (`ui/menu_screen.hpp`); the names
    // stay the menu's so its callers read the same.
    using ScreenMode = farlands::ui::menu_screen::ScreenMode;
    using PauseAction = farlands::ui::menu_screen::PauseAction;

    Menu();

    void open();
    void open_pause();
    void open_settings();
    void open_controls();
    void close();
    [[nodiscard]] bool is_open() const { return flow_.is_open(); }
    [[nodiscard]] bool is_pause() const {
        return flow_.is_open() && flow_.mode() == ScreenMode::kPause;
    }
    [[nodiscard]] PauseAction take_pause_action();
    // True when the settings screen was opened from the pause column: Escape then goes back
    // to the pause list instead of closing the menu onto the world.
    [[nodiscard]] bool settings_from_pause() const { return flow_.pause_back(); }
    void back_to_pause();

    // `[` and `]`: the next or previous page, clamped at the ends. The selection goes to
    // the first row of the page it lands on, because a row index means nothing across
    // pages -- and the value the last page's row had is kept, since `values_` is flat.
    void next_page(int32_t direction);
    [[nodiscard]] int32_t page_count() const;
    [[nodiscard]] const char* page_title() const;
    [[nodiscard]] int32_t page_index() const { return page_; }

    // Up/Down: one row, clamped at both ends. The selection never leaves the list.
    void move_selection(int32_t direction);
    // Left/Right: the selected row's own kind decides -- a toggle flips, a slider moves a
    // step, a choice moves an option and wraps at both ends, as the game's buttons cycle.
    void adjust(int32_t direction);
    // Enter: runs the selected row when it is a button (`RowKind::kAction`), which is V1's
    // Quit. Every other kind ignores it: it has already acted on its own arrows.
    void activate();

    // The pointer, in UI pixels (the caller converts from window pixels). A hover moves the
    // selection, a click flips a toggle or presses a button, and a slider follows the pointer
    // while the button is down. This is the widget layer's way into the same rows the keys
    // move: nothing about the keyboard's rule changes.
    void pointer(float x, float y, bool down, bool pressed, bool released);
    // The wheel over the body: it moves the view by one row a notch, and the selection is
    // pulled to the nearest visible row so Enter never fires on a row nobody can see. The
    // offset is clamped to the list's own height, so the body cannot be scrolled past its end.
    void wheel(float notches);
    // The body's current offset in UI pixels, for a scrollbar or a probe.
    [[nodiscard]] float scroll_px() const { return scroll_; }
    // The selection follows the view after the wheel or the bar moved it: the row nearest the
    // body's middle. `clamped_scroll` keeps the selection on screen, so without this the two
    // would fight and a drag would stop moving the list.
    void follow_view();
    // `--menu-scroll px`, `--menu-select n` and `--menu-shader n`: the offset, the row and the
    // shader's own page a shot opens at, so a picture can show a part of the page below the fold.
    void apply_shot_setup(float px, int32_t row, int32_t shader = -1) {
        if (shader >= 0) open_shader_page(shader);
        scroll_ = px;
        if (row >= 0) selected_ = row;
    }
    // The offset the page is drawn at: the stored one, shifted only to keep the selection on
    // screen. A probe compares it with `scroll_px` to catch a view that does not follow the bar.
    [[nodiscard]] float view_scroll_px() const { return clamped_scroll(); }
    // The body's height and how far the list may travel, in pixels: what a scrollbar drag and
    // a probe need, without opening the layout itself.
    [[nodiscard]] float body_height_px() const { return body_rect().h; }
    [[nodiscard]] float scroll_limit_px() const { return max_scroll(); }
    // The game's scrollbar: a 6-unit track inside the scroll's right edge and the grabber
    // inside it. The pointer drags the grabber and pages on a press on the track, which is
    // what a Godot VScrollBar does.
    [[nodiscard]] farlands::ui::Rect scrollbar_rect() const;
    [[nodiscard]] farlands::ui::Rect scroll_grabber_rect() const;
    // Where a visible row sits, in UI pixels; an empty rect when it is scrolled out. The
    // pointer's hit test and a probe both read this one answer.
    [[nodiscard]] farlands::ui::Rect row_rect(int32_t index) const;
    [[nodiscard]] int32_t hover_row() const { return hover_row_; }
    // The tooltip for what the pointer is over, or an empty string. The game hangs one on only
    // a few controls: a section's three heading buttons (reset, export, import) and the Day
    // Horizon picker, whose tooltip lists its saved variants. A plain settings row has none, so
    // pointing at a row must not repeat its own `Label: value` in a box. The box is the caller's.
    [[nodiscard]] std::string hovered_tooltip() const;
    // A row's value as the page prints it, for a probe or `--ui-demo`.
    [[nodiscard]] std::string display_row(int32_t index) const { return display(index); }
    // How many rows the panel shows at once.
    static constexpr int32_t kVisibleRows = 8;

    // Lay the panel out for this frame: where it sits and where each row's line goes.
    void begin(VkExtent2D extent, float scale);
    // Add the panel's quads. `hud_scale` is the HUD's own pixels-per-unit scale, so the menu
    // grows with the window the way the hotbar does.
    void draw(UiRenderer& ui, VkExtent2D extent, float hud_scale) const;

    // The selected row's value as one number, for the parent's knobs: a toggle reads 0 or
    // 1, a slider its number, a choice its index.
    [[nodiscard]] double value(int32_t row) const;
    // The value of a row by name (`render_distance`, `fog`), or NaN when there is no such
    // row: the parent wires a knob to a key, not to the order of a list.
    [[nodiscard]] double value_of(const char* key) const;
    // Start a row at the value the run was given -- a run with `--chunks 13` must not open
    // a menu that says 6. Clamped by the row's own rule, and unknown keys are ignored. A set
    // is a change like any other, so `--set render_distance=12` reaches the world through the
    // same path the arrow keys use. `record` false only shows the value: a row seeded from the
    // run's own state must not be applied back over it.
    void set_number(const char* key, double value, bool record = true);
    // The rows a previous run stored, shown on the screen: the menu opens on the values the run
    // is using rather than on the table's defaults, which is what a saved render distance or LOD
    // tier is worth. Nothing is recorded, so this is a display and not a second apply.
    void seed_from_store(const farlands::ui::table_file::Store& store);
    // The Shaders page's rows as the settings file's `[shaders]` block, and the restore of one
    // (`vk_menu_shaders.cpp`). A member because the page's rows are the menu's own; the free
    // functions beside it are what the save and load call.
    [[nodiscard]] std::string shader_cfg_block() const;
    int32_t restore_shader_cfg(std::string_view text);
    // Whether a key names a row of the Shaders page: such a row is the page's own, saved in the
    // stack's own block, and the parent marks the file dirty for it.
    [[nodiscard]] bool is_shader_row(const char* key) const;
    // One of a shader's own rows by key: those rows are the shader's page and not a page of the
    // menu's, so `value_of` does not see them. NaN for a key the page does not hold.
    [[nodiscard]] double shader_param_value(const char* key) const;
    void set_colour(const char* key, const farlands::Color& colour);
    void set_value_from_text(const char* key, const std::string& text);
    [[nodiscard]] int32_t row_count() const;
    [[nodiscard]] int32_t selected() const { return selected_; }
    // The page index of a row by key, or -1: a probe and the demo name a row by its key, not by
    // the order a table happens to be in.
    [[nodiscard]] int32_t index_of(const char* key) const;

    // One row that moved, by the key the parent wires its knob to.
    struct Change {
        std::string key;
        double value = 0.0;
        farlands::Color colour{1.0f, 1.0f, 1.0f, 1.0f};
        bool has_colour = false;
        // True when the row belongs to a shader's own page. A shader parameter may carry a key
        // the game's table also uses -- the CRT shader's `contrast` and `saturation` are the
        // game's Image rows' keys -- so the page it came from decides where the change goes.
        bool shader = false;
    };
    // Takes and clears the changes since the last call: every `adjust` and every
    // `set_number`, in the order they happened. The screen owns no knob, so this is how a
    // change reaches one -- and a value applied twice is idempotent, which is why the list
    // does not try to deduplicate.
    void take_changes(std::vector<Change>& out);
    // The row's key and label, for a probe or a message about what is selected.
    [[nodiscard]] const char* row_key(int32_t row) const;
    [[nodiscard]] const char* selected_label() const;

    // Where the binding rows read the name they show. The screen still owns no knob: it shows
    // what the map says and hands a press back through `activate`, exactly like every other row.
    void set_actions(ActionMap* actions) { actions_ = actions; }
    // The binding row waiting for a key, by its row key: it prints the game's own `<Press>`
    // while it waits, and a bind, a cancel or a refusal clears it.
    void set_armed_binding(std::string_view key) { armed_binding_.assign(key); }
    // A row pressed with the pointer asked to arm its capture. The HUD owns the next key, so the
    // screen only hands the row's key back and arms nothing itself.
    [[nodiscard]] bool take_arm_request(std::string& out);
    // One line under the search field, where the game prints its own answer -- a refused key is
    // named here rather than only in the log.
    void set_note(std::string text) { share_note_ = std::move(text); }
    // Whether a row carries the game's undo button: every row with a value, and a binding row,
    // which is a button with a value of its own. Reset All and Quit are buttons and have none.
    [[nodiscard]] bool row_has_reset(int32_t index) const;

    // --- The filter, the section rail and the Shaders page (brief 41) ---
    //
    // The Shaders page is `data/shaders.json` read into rows and appended after the last page, so
    // the file is the page and no shader is listed twice. False when the file is missing or not the
    // shape the loader expects, and the menu then has its own pages only.
    bool load_shaders_page(const std::string& path);
    [[nodiscard]] bool has_shaders_page() const { return has_shaders_page_; }
    // A shader's own page: the list holds one row a shader, and the settings square on that row
    // opens the page its uniforms live on (`build_shader_page`). Back there returns to the list.
    [[nodiscard]] bool shader_open() const { return shader_open_ >= 0; }
    // The shader a list row stands for, or -1: the row that carries a settings square.
    [[nodiscard]] int32_t shader_row_page(int32_t index) const;
    void open_shader_page(int32_t which);
    void close_shader_page();
    // The square's own rect on a row: the painter and the pointer share one place.
    [[nodiscard]] farlands::ui::Rect shader_icon_rect(int32_t index) const;
    // The filter: the needle is trimmed and lowercased, and a row is shown when its label holds
    // it. An empty needle shows every row, which is the page as it was built.
    void set_search(const std::string& text);
    [[nodiscard]] const std::string& search_text() const { return search_; }

    // --- The search field (brief 49) ---
    // The field above the page takes the keyboard's characters while the Settings page is up.
    // It starts focused, so typing filters without a click, and a click on it focuses it again.
    void set_search_focused(bool focused) { search_focused_ = focused; }
    [[nodiscard]] bool search_focused() const { return search_focused_; }
    // One typed character: appended when it is printable ASCII and the field is focused. The
    // font is ASCII, so anything else has no glyph and is dropped at the door.
    void type_char(uint32_t codepoint);
    void search_backspace();
    [[nodiscard]] farlands::ui::Rect search_rect() const;
    // A hover pinned to one row for a still picture (`--menu-hover`): a shot has no pointer in it,
    // so the hover state the brief asks to see would otherwise be invisible. Negative clears it.
    void set_hover_pin(int32_t row) { hover_pin_ = row; }
    [[nodiscard]] int32_t hover_pin() const { return hover_pin_; }
    // The frame cap the loop should pace this frame to. A menu draws no world, so the cap the
    // world's `fps_cap` row sets must not make the screens unusable: with a menu open the cap
    // is raised to a floor of 60, and a cap of zero stays uncapped. The game has no such floor
    // -- `Engine::set_max_fps` slows its menus with the world -- so this is V1's own rule.
    [[nodiscard]] int32_t frame_cap(int32_t fps_cap) const;

    // --- Reset, Back and Done (brief 49) ---
    // The reset arrow at a row's right end: the row back to its schema default, as one change.
    // Every kind but a button carries a value, so every kind but a button has an arrow.
    void reset_row(int32_t index);
    [[nodiscard]] farlands::ui::Rect reset_rect(int32_t index) const;
    // A row drawn dim because a switch it depends on is off (`ui/settings_dim.hpp`). Dim is a
    // hint: the row stays usable.
    [[nodiscard]] bool row_dimmed(int32_t index) const;
    // Back and Done, under the page. Back is the game's: to the pause column. Done closes the
    // screen onto the world. The driver reads the press (`take_footer`) after acting on it.
    using Footer = farlands::ui::menu_screen::Footer;
    void press_footer(Footer button);
    [[nodiscard]] Footer take_footer();
    [[nodiscard]] farlands::ui::Rect footer_rect(Footer button) const;
    // The game's buttons are focusable, so Tab reaches Back and Done and Space or Enter presses
    // the one it holds. kNone leaves the rows in charge, which is where the page starts.
    // The round trip is none -> Back -> Done -> none, which is the order the buttons stand in.
    void cycle_footer_focus(int32_t direction) {
        if (flow_.mode() == ScreenMode::kPause) {
            return;  // the pause column has no footer to hold
        }
        footer_focus_ = farlands::ui::menu_screen::cycle_footer(footer_focus_, direction);
    }
    void set_footer_focus(Footer button) { footer_focus_ = button; }
    [[nodiscard]] Footer footer_focus() const { return footer_focus_; }
    // The Tab and Space edges live here, beside the focus they serve: the HUD's own edge array
    // has one slot a key and both keys are new to it.
    [[nodiscard]] bool take_tab_edge(bool down) { return tab_edge_.pressed(down); }
    [[nodiscard]] bool take_space_edge(bool down) { return space_edge_.pressed(down); }
    [[nodiscard]] bool row_visible(int32_t index) const;
    [[nodiscard]] int32_t visible_rows() const;
    // The rail: the current page's sections, the one the body is standing in, and a jump.
    [[nodiscard]] int32_t section_count() const;
    [[nodiscard]] const char* section_title(int32_t index) const;
    [[nodiscard]] int32_t active_section() const;
    void jump_to_section(int32_t index);
    // The rail itself: one labelled button a category down the panel's right side, the lit one
    // brighter, each one clickable. `vk_menu_draw.cpp` calls it after the rows; a page with one
    // section draws nothing, which is the game's own rule for a page that fits its pane.
    void draw_rail(UiRenderer& ui, VkExtent2D extent, float hud_scale) const;
    // The one plate the whole rail stands on, before its buttons: the game gives the jump
    // column the same section shadow a section gets (`build_section_jumps`).
    void draw_rail_shadow(UiRenderer& ui, VkExtent2D extent, float hud_scale) const;
    [[nodiscard]] farlands::ui::Rect rail_rect(int32_t index) const;
    // The body's line grid: a heading a category, then a line a row pair. A page of sections
    // has one row a line, so its line is its index.
    [[nodiscard]] int32_t line_of(int32_t index) const;
    // True for a page the game builds as its two-column grid with a heading a section: the
    // Settings page, and the file's Shaders page (`build_shaders_page` passes `columns = 2`).
    // The Controls page is V1's own one-column list, so it is not one.
    [[nodiscard]] bool grid_page() const;
    [[nodiscard]] int32_t line_count() const;

    // --- The share codes (brief 51) ---
    //
    // The crosshair's `FC-` code and the block outline's `FO-`, in the game's own byte layout
    // (`vk_menu_codes.cpp`): a version byte, the area's fields, base32 in fives. The heading's
    // export and import buttons write and read them; the import goes in as row changes, so it
    // reaches the world on the same path an arrow key does.
    [[nodiscard]] std::string export_share_code(bool outline) const;
    bool import_share_code(const std::string& text);
    // The last export or import's message for the page, or an empty string.
    [[nodiscard]] const std::string& share_note() const { return share_note_; }
    // A row's colour by key, for a caller that has to read one back (the codes above).
    [[nodiscard]] farlands::Color colour_of(const char* key) const;

private:
    // The row at an index in the page's flattened order (sections one after another).
    [[nodiscard]] const farlands::ui::Row* row_at(int32_t index) const;
    // The same two answers for any page, including the runtime Shaders page the static table
    // cannot hold: a page's rows are read through here, never through the table directly.
    [[nodiscard]] const farlands::ui::Row* page_row_at(int32_t page, int32_t index) const;
    [[nodiscard]] int32_t page_row_count(int32_t page) const;
    [[nodiscard]] int32_t page_first_value_of(int32_t page) const;
    // The filter's answer for the current page, rebuilt when the needle or the page moves.
    // Const because a read is what asks for it: `row_visible` never answers from a stale page.
    void refresh_filter() const;
    // The current page as the rail walks it: the static table's page, or the Shaders page.
    [[nodiscard]] const farlands::ui::table::Page* current_page() const;
    // The body the rows live in, in UI pixels: below the heading band, above the footer.
    [[nodiscard]] farlands::ui::Rect body_rect() const;
    // The section a row belongs to on the page being drawn, or 0 for a page of one section.
    [[nodiscard]] int32_t section_of_row(int32_t index) const;
    // How far the body may scroll: the list's height less the body's, or zero.
    [[nodiscard]] float max_scroll() const;
    // The stored offset, clamped to the body and shifted so the selected row is inside it.
    // The drawing, the pointer and the scrollbar all read this one answer.
    [[nodiscard]] float clamped_scroll() const;
    // The row under a point, or -1. A row the filter hides is not under any point.
    [[nodiscard]] int32_t row_at_point(float x, float y) const;
    // The rail button and the footer button under a point, or -1 / kNone.
    [[nodiscard]] int32_t rail_at_point(float x, float y) const;
    [[nodiscard]] Footer footer_at_point(float x, float y) const;
    // The page's categories (the Settings page) or sections: the rail's entries.
    void draw_headings(UiRenderer& ui, float scale) const;
    // The same for a table page's sections: the heading's label at its line, no icons.
    void draw_table_headings(UiRenderer& ui, float scale) const;
    // The plate behind each section, drawn before the headings and the rows (vk_menu_shadow.cpp).
    void draw_section_shadows(UiRenderer& ui, float scale) const;
    // The share code's message under the search field (vk_menu_draw.cpp).
    void draw_share_note(UiRenderer& ui, float scale) const;
    // Where one of a heading's three buttons sits: 0 reset, 1 export, 2 import.
    [[nodiscard]] farlands::ui::Rect share_icon_rect(int32_t category, int32_t which) const;
    // A press on one of a heading's three buttons: the section's reset, the code out, the
    // code in from the search field.
    void press_share(int32_t category, int32_t which);
    void draw_search(UiRenderer& ui, float scale) const;
    void draw_footer(UiRenderer& ui, float scale) const;
    [[nodiscard]] float panel_scale() const;
    // The row a key names on the page being drawn, or -1.
    [[nodiscard]] int32_t find_row(std::string_view key) const;
    // One row's action, by index: what the pointer presses and the keys already press.
    void toggle_row(int32_t index);
    void press_row(int32_t index);
    // A choice row stepped an option, wrapping at both ends the way the game's own
    // buttons cycle (`on_fog_pressed` is `(mode + 1) % count`).
    void cycle_choice(int32_t index, int32_t direction);
    // A slider row set from a pointer x across its track.
    void set_slider_from_pointer(int32_t index, float x);
    // The row the pointer has down on a slider drag, or -1.
    int32_t drag_row_ = -1;
    // A press on the scrollbar's grabber holds it until the button comes up.
    // `scroll_grab_offset_` is how far into the grabber the press landed, so the grabber does
    // not jump under the pointer.
    bool drag_scroll_ = false;
    float scroll_grab_offset_ = 0.0f;
    int32_t hover_row_ = -1;
    // The heading icon under the pointer, as category * 3 + which, or -1: the three the game
    // gives a tooltip to.
    int32_t hover_share_ = -1;
    // Brief 50: the rail entry under the pointer and the row a press is on, so the rail's lit
    // entry and a pressed widget can be drawn in the game's art. And the pinned hover above.
    int32_t hover_rail_ = -1;
    int32_t pressed_row_ = -1;
    int32_t hover_pin_ = -1;
    // What the press under `pressed_row_` landed on, because a row holds three buttons: 0 the
    // row itself, 1 its reset arrow, 2 a shader's settings square. The action runs when the
    // button comes up, on the same part, as a Godot button does.
    int32_t pressed_part_ = 0;
    // The heading icon held down, as category * 3 + which, or -1.
    int32_t pressed_share_ = -1;
    // The rail entry and footer button held down, so their press finishes on the release too.
    int32_t pressed_rail_ = -1;
    // Which footer button the pointer is over: -1 none, 0 Back, 1 Done.
    int32_t hover_footer_ = -1;
    int32_t pressed_footer_ = -1;
    bool search_focused_ = false;
    Footer pending_footer_ = Footer::kNone;
    // The footer button the keyboard holds, and the two key edges that move and press it.
    Footer footer_focus_ = Footer::kNone;
    farlands::ui::menu_screen::PressEdge tab_edge_;
    farlands::ui::menu_screen::PressEdge space_edge_;
    // The body's offset in UI pixels, moved by the wheel and clamped by the list.
    float scroll_ = 0.0f;
    // The same index into `values_`, which holds every page's rows in page order.
    [[nodiscard]] int32_t value_index(int32_t index) const;
    // What a pause-column entry does. One body for Enter and the pointer, so a click on Settings
    // and Enter on it open the same page.
    void run_pause_action(PauseAction action);
    // The line the row's control prints: "On"/"Off", "25", "3 / 6".
    [[nodiscard]] std::string display(int32_t index) const;

    // The screen's own state machine (`ui/menu_screen.hpp`): which screen is up, whether a
    // page remembers it came from the pause column, and the pause action awaiting the driver.
    farlands::ui::menu_screen::ScreenFlow flow_;
    int32_t selected_ = 0;
    // Which page is drawn, and the row inside it.
    int32_t page_ = 0;
    // One value a row, across every page in page order: a value does not move when the
    // page does, and `[kPages]`' order is fixed.
    std::vector<farlands::ui::Value> values_;
    // The rows that moved since the parent last asked.
    std::vector<Change> pending_;
    // The map a binding row prints from, or null before the HUD hands one over.
    ActionMap* actions_ = nullptr;
    std::string armed_binding_;
    std::string arm_request_;
    // The Shaders page: the rows the file built, and the page that groups them. The rows live
    // here because their keys and labels are the file's strings, not a table's literals.
    farlands::ui::shaders_page::Page shaders_rows_;
    farlands::ui::table::Page shaders_page_{};
    bool has_shaders_page_ = false;
    // The shaders' own pages: each one's uniform rows, the page that groups them, and where that
    // page's values start in `values_`. `shader_open_` is the shader whose page is up, or -1.
    std::vector<farlands::ui::shaders_page::Page> shader_detail_rows_;
    std::vector<farlands::ui::table::Page> shader_detail_pages_;
    std::vector<int32_t> shader_value_first_;
    // Each shader's id, in the same order: the settings file names a param `<id>_<key>`.
    std::vector<std::string> shader_detail_ids_;
    int32_t shader_open_ = -1;
    // The filter: the needle as typed, the answer for the page it was computed on, and how many
    // rows that answer shows.
    std::string search_;
    // The last code this page wrote, so the message can show it, and the last message itself.
    std::string share_code_;
    std::string share_note_;
    mutable std::vector<uint8_t> visible_;
    mutable int32_t visible_count_ = 0;
    mutable int32_t filter_page_ = -1;
    mutable std::string filter_needle_;
    // The three heading icons' rects, in press order (reset, export, import), measured by
    // `draw_headings` so the pointer's hit test and the painter share one place.
    mutable farlands::ui::Rect share_icons_[8][3] = {};
    // Where the last `begin` put the panel, in framebuffer pixels and atlas units.
    float panel_x_ = 0.0f;
    float panel_y_ = 0.0f;
    // The panel's width in atlas units. The settings page takes the game's 400; the pause column
    // keeps the inventory's 218, because its buttons are one column and a wide slab would be
    // mostly empty. A window too narrow for 400 falls back to 218.
    float panel_w_ = 218.0f;
    float scale_ = 1.0f;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_HPP
