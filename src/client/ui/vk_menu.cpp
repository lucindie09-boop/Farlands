#include "src/client/ui/vk_menu.hpp"

#include "src/client/player/vk_actions.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_menu_internal.hpp"

#include "ui/settings_dim.hpp"
#include "ui/ui_scale.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace vk1 {
namespace detail {

using farlands::ui::Row;
using farlands::ui::RowKind;

Menu::Menu() {
    // Every row starts at the schema's own default, so a page opens on the values the game
    // ships rather than on zeros -- and a value is a page's row, so `[` and `]` never move
    // one.
    for (int32_t page = 0; page < page_count(); ++page) {
        const int32_t rows = page_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            values_.push_back(farlands::ui::default_value(*page_row_at(page, i)));
        }
    }
    // The Shaders page is the file's, not the table's: it is read here and appended after the
    // last static page, and a run without the file simply has no such page.
    load_shaders_page("data/shaders.json");
}

const Row* Menu::row_at(int32_t index) const {
    if (flow_.mode() == ScreenMode::kPause) {
        return index >= 0 && index < kPauseRowCount ? &kPauseRows[index] : nullptr;
    }
    return page_row_at(page_, index);
}

int32_t Menu::value_index(int32_t index) const {
    // A shader's own page is not one of the pages `page_first_value_of` walks: its values are
    // appended after the list's, and its own first index is what this reads.
    if (shader_open_ >= 0 && shader_open_ < static_cast<int32_t>(shader_value_first_.size())) {
        return shader_value_first_[static_cast<size_t>(shader_open_)] + index;
    }
    return page_first_value_of(page_) + index;
}

int32_t Menu::row_count() const {
    return flow_.mode() == ScreenMode::kPause ? kPauseRowCount : page_row_count(page_);
}

int32_t Menu::page_count() const {
    return kShadersPage + (has_shaders_page_ ? 1 : 0);
}

const char* Menu::page_title() const {
    if (shader_open_ >= 0 && shader_open_ < static_cast<int32_t>(shader_detail_pages_.size())) {
        return shader_detail_pages_[static_cast<size_t>(shader_open_)].title.data();
    }
    if (page_ == kSettingsPage) return "Settings";
    if (page_ == kShadersPage && has_shaders_page_) return shaders_page_.title.data();
    const int32_t which = page_ - 1;
    return which >= 0 && which < kMenuPageCount ? kMenuPages[which].title.data() : "";
}

void Menu::next_page(int32_t direction) {
    if (direction == 0 || flow_.mode() == ScreenMode::kPause) {
        return;
    }
    // A shader's own page is not a page of the walk: `[` and `]` leave it for the list first.
    if (shader_open_ >= 0) close_shader_page();
    const int32_t next =
        farlands::ui::menu_screen::clamp_page_turn(page_, direction, page_count());
    if (next == page_) {
        return;
    }
    page_ = next;
    // The first row of the page it lands on: a row index does not carry across pages,
    // and the pointer's old row says nothing about the new page.
    selected_ = 0;
    hover_row_ = -1;
    scroll_ = 0.0f;
    if (page_ != kSettingsPage) search_focused_ = false;
}

void Menu::move_selection(int32_t direction) {
    if (direction == 0 || values_.empty()) {
        return;
    }
    const int32_t last = row_count() - 1;
    selected_ = std::clamp(selected_ + (direction > 0 ? 1 : -1), 0, last);
}

void Menu::adjust(int32_t direction) {
    if (flow_.mode() == ScreenMode::kPause) {
        return;  // the pause column is buttons, and a button has no value to move
    }
    const Row* row = row_at(selected_);
    if (row == nullptr || direction == 0) {
        return;
    }
    farlands::ui::Value& current = values_[static_cast<size_t>(value_index(selected_))];
    switch (row->kind) {
        case RowKind::kToggle:
            current = farlands::ui::clamp_to_row(*row,
                                                 farlands::ui::Value::of_flag(direction > 0));
            break;
        case RowKind::kSlider: {
            // A row with no step still moves by one, which is what a slider looks like
            // when its quantum is unset.
            const double step = row->step > 0.0 ? row->step : 1.0;
            const double next = current.number + step * static_cast<double>(direction);
            current = farlands::ui::clamp_to_row(*row, farlands::ui::Value::of_number(next));
            break;
        }
        case RowKind::kChoice:
            cycle_choice(selected_, direction);
            break;
        case RowKind::kColour:
        case RowKind::kAction:
            // No colour picker and no button yet; a row of either kind that appears in the
            // list has to bring its own editor.
            return;
    }
    // Recorded even when the clamp left the value where it was (a slider already at its
    // end): re-applying is idempotent, and a knob applied twice costs less than one that
    // goes unapplied because the row happened to be there already.
    Change change{std::string(row->key), number_of(*row, current)};
    change.shader = shader_open_ >= 0;
    pending_.push_back(change);
}

int32_t Menu::shader_row_page(int32_t index) const {
    if (page_ != kShadersPage || !has_shaders_page_ || shader_open_ >= 0) return -1;
    if (index < 0 || index >= static_cast<int32_t>(shaders_rows_.shader_of_row.size())) {
        return -1;
    }
    return shaders_rows_.shader_of_row[static_cast<size_t>(index)];
}

void Menu::open_shader_page(int32_t which) {
    if (which < 0 || which >= static_cast<int32_t>(shader_detail_pages_.size())) return;
    shader_open_ = which;
    selected_ = 0;
    hover_row_ = -1;
    scroll_ = 0.0f;
    search_focused_ = false;
}

void Menu::close_shader_page() {
    if (shader_open_ < 0) return;
    shader_open_ = -1;
    selected_ = 0;
    hover_row_ = -1;
    scroll_ = 0.0f;
}

void Menu::run_pause_action(PauseAction action) {
    flow_.report_pause_action(action);
    switch (action) {
        case PauseAction::kResume: close(); break;
        case PauseAction::kSettings: open_settings(); break;
        case PauseAction::kControls: open_controls(); break;
        case PauseAction::kShaders:
            open_settings();
            page_ = has_shaders_page_ ? kShadersPage : kSettingsPage;
            break;
        case PauseAction::kTools:
        case PauseAction::kQuit:
        case PauseAction::kNone:
            // The driver owns Quit and Tools; the list stays up until it answers.
            break;
    }
}

void Menu::activate() {
    const Row* row = row_at(selected_);
    if (row == nullptr || row->kind != RowKind::kAction) {
        return;
    }
    if (flow_.mode() == ScreenMode::kPause) {
        run_pause_action(pause_action_of(row->key));
        return;
    }
    // A button carries no value, so the press is the change: 1.0 says it happened, and the
    // parent runs whatever that key names. A row of another kind has already acted on its own
    // arrows and has nothing to press.
    pending_.push_back(Change{std::string(row->key), 1.0});
}

bool Menu::take_arm_request(std::string& out) {
    if (arm_request_.empty()) return false;
    out = arm_request_;
    arm_request_.clear();
    return true;
}

void Menu::take_changes(std::vector<Change>& out) {
    out.insert(out.end(), pending_.begin(), pending_.end());
    pending_.clear();
}

double Menu::value(int32_t row) const {
    if (flow_.mode() == ScreenMode::kPause) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const Row* schema_row = row_at(row);
    if (schema_row == nullptr) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    return number_of(*schema_row, values_[static_cast<size_t>(value_index(row))]);
}

double Menu::value_of(const char* key) const {
    if (key == nullptr) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    for (int32_t page = 0; page < page_count(); ++page) {
        const int32_t rows = page_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            const Row* row = page_row_at(page, i);
            if (row != nullptr && row->key == key) {
                return number_of(
                    *row, values_[static_cast<size_t>(page_first_value_of(page)) +
                                 static_cast<size_t>(i)]);
            }
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

farlands::Color Menu::colour_of(const char* key) const {
    if (key == nullptr) return farlands::Color{1.0f, 1.0f, 1.0f, 1.0f};
    for (int32_t page = 0; page < page_count(); ++page) {
        const int32_t rows = page_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            const Row* row = page_row_at(page, i);
            if (row != nullptr && row->key == key) {
                return values_[static_cast<size_t>(page_first_value_of(page)) +
                               static_cast<size_t>(i)].colour;
            }
        }
    }
    // A key the table does not hold reads as white, which is what the codes' defaults are.
    return farlands::Color{1.0f, 1.0f, 1.0f, 1.0f};
}

const char* Menu::row_key(int32_t row) const {
    const Row* schema_row = row_at(row);
    return schema_row != nullptr ? schema_row->key.data() : "";
}

const char* Menu::selected_label() const {
    const Row* row = row_at(selected_);
    return row != nullptr ? row->label.data() : "";
}

int32_t Menu::find_row(std::string_view key) const {
    if (flow_.mode() == ScreenMode::kPause) return -1;
    const int32_t rows = row_count();
    for (int32_t i = 0; i < rows; ++i) {
        const Row* row = row_at(i);
        if (row != nullptr && row->key == key) return i;
    }
    return -1;
}

int32_t Menu::index_of(const char* key) const {
    return key != nullptr ? find_row(key) : -1;
}

void Menu::type_char(uint32_t codepoint) {
    if (!flow_.is_open() || flow_.mode() == ScreenMode::kPause || !search_focused_) return;
    // The font atlas is ASCII 32..126, so a character outside it has nothing to draw with.
    if (codepoint < 32 || codepoint > 126) return;
    if (search_.size() >= 48) return;  // the field's own bound, the game's `max_length`
    search_.push_back(static_cast<char>(codepoint));
    refresh_filter();
}

void Menu::search_backspace() {
    if (search_.empty()) return;
    search_.pop_back();
    refresh_filter();
}

void Menu::reset_row(int32_t index) {
    if (flow_.mode() == ScreenMode::kPause) return;
    const Row* row = row_at(index);
    if (row == nullptr) return;
    if (row->kind == RowKind::kAction) {
        if (actions_ == nullptr) return;
        // Reset All's own arrow does what its label says: every action back at once, in one save.
        if (row->key == "reset_all") {
            for (int32_t i = 0; i < kActionCount; ++i) {
                actions_->reset_action(static_cast<Action>(i));
            }
            actions_->save_file();
            share_note_ = "Bindings reset";
            return;
        }
        // The game's undo beside a binding row: that action back to its own default, and nothing
        // for the two buttons that carry no value of their own.
        const Action action = action_from_row_key(row->key);
        if (action == Action::kCount) return;
        actions_->reset_action(action);
        actions_->save_file();
        share_note_ = std::string(action_name(action)) + " reset";
        return;
    }
    farlands::ui::Value& current = values_[static_cast<size_t>(value_index(index))];
    current = farlands::ui::default_value(*row);
    // A reset is a change like a key press: the parent applies it through the same table.
    Change change{std::string(row->key), number_of(*row, current)};
    change.shader = shader_open_ >= 0;
    if (row->kind == RowKind::kColour) {
        change.colour = current.colour;
        change.has_colour = true;
    }
    pending_.push_back(change);
}

bool Menu::row_dimmed(int32_t index) const {
    const Row* row = row_at(index);
    if (row == nullptr || flow_.mode() == ScreenMode::kPause) return false;
    return farlands::ui::dim::dimmed(row->key, [this](std::string_view parent_key) {
        const int32_t at = find_row(parent_key);
        // A parent the page does not hold is on: a missing row must not dim one.
        if (at < 0) return true;
        const Row* parent = row_at(at);
        if (parent == nullptr) return true;
        const farlands::ui::Value& value = values_[static_cast<size_t>(value_index(at))];
        // A bool parent is on when true; a number parent when it is not zero -- the game's own
        // two readings in `repaint_needs`.
        if (parent->kind == RowKind::kToggle) return value.flag;
        return number_of(*parent, value) != 0.0;
    });
}

std::string Menu::hovered_tooltip() const {
    if (flow_.mode() == ScreenMode::kPause) return std::string();
    // The game hangs a tooltip on a control, not on every row. A section's three heading
    // buttons are `settings_menu_rows.cpp`'s, word for word.
    if (hover_share_ >= 0) {
        switch (hover_share_ % 3) {
            case 0: return "Reset this section";
            case 1: return "Export this section";
            default: return "Import this section";
        }
    }
    if (hover_row_ < 0) return std::string();
    const Row* row = row_at(hover_row_);
    if (row == nullptr) return std::string();
    // The one row the game gives a tooltip: the Day Horizon picker lists its saved variants
    // (`settings_menu_graphics_page.cpp`, and the list itself is `settings_menu_util.cpp`'s
    // `day_horizon_variants`). The hex values stay with the control that uses them.
    if (row->key == "day_horizon_color") {
        static const char* const kVariants[] = {"ff1212", "1b9131", "1b7b91", "28de0e",
                                                "5beac5"};
        std::string text("Saved day-horizon variants: ");
        bool first = true;
        for (const char* variant : kVariants) {
            text += first ? "#" : "  #";
            text += variant;
            first = false;
        }
        return text;
    }
    // Every other row has none: its `Label: value` is already the line it prints, and a box
    // repeating it is a tooltip the game never shows.
    return std::string();
}

std::string Menu::display(int32_t index) const {
    if (flow_.mode() == ScreenMode::kPause) {
        return std::string();
    }
    const Row* row = row_at(index);
    if (row == nullptr) {
        return std::string();
    }
    const farlands::ui::Value& value = values_[static_cast<size_t>(value_index(index))];
    switch (row->kind) {
        case RowKind::kToggle: return value.flag ? "On" : "Off";
        case RowKind::kSlider: return number_text(*row, value.number);
        case RowKind::kChoice: {
            std::string text = std::to_string(value.choice + 1);
            text += " / ";
            text += std::to_string(row->options);
            return text;
        }
        case RowKind::kColour: {
            char buffer[16] = {};
            std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X",
                          static_cast<int>(std::lround(value.colour.r * 255.0f)),
                          static_cast<int>(std::lround(value.colour.g * 255.0f)),
                          static_cast<int>(std::lround(value.colour.b * 255.0f)));
            return std::string(buffer);
        }
        case RowKind::kAction: {
            // A binding row shows the key it has now, or the game's own `<Press>` while it waits
            // for one; the other buttons (Quit, Reset All) print nothing.
            const Action action = action_from_row_key(row->key);
            if (action != Action::kCount && actions_ != nullptr) {
                if (armed_binding_ == bind_row_key(action)) return "<Press>";
                return std::string(actions_->binding_name(action));
            }
            break;
        }
    }
    return std::string();
}

int32_t Menu::frame_cap(int32_t fps_cap) const {
    return farlands::ui::menu_screen::menu_frame_cap(flow_.is_open(), fps_cap);
}

void Menu::begin(VkExtent2D extent, float scale) {
    // The screen's scale, the same one the hotbar and the inventory use: two screens that
    // belong to the same game should not be two sizes.
    scale_ = scale > 0.0f ? scale : 1.0f;
    // The settings page is the game's box, 400 units wide with the two columns; the pause column
    // keeps the inventory's width. A narrow window falls back to 218 rather than a panel wider
    // than the screen. The rail's 52 units stand beside the page, so the pair is centred.
    const float rail_units = kRailWidthUnits + kRailGapUnits + 4.0f;
    const float width_units = std::floor(static_cast<float>(extent.width) / scale_);
    const bool wide = flow_.mode() != ScreenMode::kPause;
    // The box is as wide as the page's grid plus its 48 units: 400 for the usual grid, 440 for
    // the Controls page's wider binding cells, 460 for a shader page's 180-unit bool buttons
    // (`settings_menu_frame.cpp:137-161`).
    const float box_w = page_ == kControlsPage ? kBindPanelWUnits
                                               : (shader_open_ >= 0 ? kShaderPanelWUnits
                                                                    : kSettingsPanelWUnits);
    panel_w_ = wide ? std::clamp(width_units - rail_units, kPanelUnitsW, box_w) : kPanelUnitsW;
    // The page is centred on the window, as the game centres its page box; the rail stands
    // beside it and overhangs to the right, so the footer centres with the page too.
    (void)rail_units;
    panel_x_ = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent.width),
                                                       panel_w_, scale_);
    // The height is the window's, which is the game's page: it stretches to the viewport
    // (`settings_menu_frame.cpp`) rather than keeping the inventory's 207 units, so a tall window
    // shows the page's 20 rows instead of its 11. Two margins come off, and the result is held to
    // a sane floor and ceiling: a window too short for the metrics still draws a usable page.
    const float window_h = std::floor(static_cast<float>(extent.height) / scale_);
    const float pane_h = std::clamp(window_h - 2.0f * farlands::ui::geometry::kMargin, 160.0f,
                                    1200.0f);
    panel_y_ = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent.height), pane_h,
                                                       scale_);
    // The live box the page's geometry and its hit tests read (`vk_menu_geometry.hpp`): the
    // members above keep the width and the corner, this holds the height they cannot.
    panel_box() = PanelBox{panel_x_, panel_y_, panel_w_, pane_h,
                           static_cast<float>(extent.height)};
    static bool layout_printed = false;
    if (!layout_printed) {
        layout_printed = true;
        const int32_t rows = static_cast<int32_t>(
            (body_bottom_units() - kBodyTopUnits) / kRowAdvance);
        std::printf("[v1] layout: row %.0f + %.0f, section gap %.0f, panel %.0f x %.0f units, "
                    "%d rows a screen\n",
                    static_cast<double>(kRowHeightUnits),
                    static_cast<double>(kRowAdvance - kRowHeightUnits),
                    static_cast<double>(kSectionGapUnits), static_cast<double>(panel_w_),
                    static_cast<double>(pane_h), rows);
    }
    if (!values_.empty() && selected_ > row_count() - 1) {
        selected_ = row_count() - 1;
    }
}

} // namespace detail
} // namespace vk1
