#ifndef FARLANDS_VK_MENU_HPP
#define FARLANDS_VK_MENU_HPP

// The pause menu: V1's settings screen.
//
// The rows are `farlands::ui::Row`s from `src/ui/settings_schema.hpp` -- the game's own
// type, with its kinds, ranges, steps, defaults and `clamp_to_row` -- so a value here is
// clamped and snapped by the same arithmetic the settings page uses. The *list* of rows
// is V1's, and that is a deliberate departure: the game builds its own list out of Godot
// buttons and sliders with callbacks (`src/godot_bindings/settings_menu_pages*.cpp`), so
// there is no engine-free table to read. What is listed here is the subset of the game's
// rows that V1's driver actually has a knob for; a row nothing honours would be a setting
// the player can change and nothing can see.
//
// The screen draws itself only: it owns no state the world reads. The parent asks
// `value(row)` after `adjust` and applies it to the thing the knob drives.

#include "tools/vk/vk_ui.hpp"

#include "ui/settings_schema.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

class Menu {
public:
    Menu();

    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }

    // Up/Down: one row, clamped at both ends. The selection never leaves the list.
    void move_selection(int32_t direction);
    // Left/Right: the selected row's own kind decides -- a toggle flips, a slider moves a
    // step, a choice moves an option -- and `clamp_to_row` keeps it inside.
    void adjust(int32_t direction);

    // Lay the panel out for this frame: where it sits and where each row's line goes.
    void begin(VkExtent2D extent);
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
    // same path the arrow keys use.
    void set_number(const char* key, double value);
    [[nodiscard]] int32_t row_count() const;
    [[nodiscard]] int32_t selected() const { return selected_; }

    // One row that moved, by the key the parent wires its knob to.
    struct Change {
        std::string key;
        double value = 0.0;
    };
    // Takes and clears the changes since the last call: every `adjust` and every
    // `set_number`, in the order they happened. The screen owns no knob, so this is how a
    // change reaches one -- and a value applied twice is idempotent, which is why the list
    // does not try to deduplicate.
    void take_changes(std::vector<Change>& out);
    // The row's key and label, for a probe or a message about what is selected.
    [[nodiscard]] const char* row_key(int32_t row) const;
    [[nodiscard]] const char* selected_label() const;

private:
    // The row at an index in the flattened order the list draws in (section by section).
    [[nodiscard]] const farlands::ui::Row* row_at(int32_t index) const;
    // The line the row's control prints: "On"/"Off", "25", "3 / 6".
    [[nodiscard]] std::string display(int32_t index) const;

    bool open_ = false;
    int32_t selected_ = 0;
    // One value a row, in the same flattened order as the sections' rows.
    std::vector<farlands::ui::Value> values_;
    // The rows that moved since the parent last asked.
    std::vector<Change> pending_;
    // Where the last `begin` put the panel, in framebuffer pixels and atlas units.
    float panel_x_ = 0.0f;
    float panel_y_ = 0.0f;
    float scale_ = 1.0f;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_HPP
