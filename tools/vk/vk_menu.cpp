#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_actions.hpp"

#include "tools/vk/vk_hud_internal.hpp"

#include "ui/settings_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <string>

namespace vk1 {
namespace detail {

namespace {

using farlands::ui::Row;
using farlands::ui::RowKind;
using farlands::ui::Section;

// The rows V1 has a knob for that the game does not: the driver's own. Everything else is
// the game's page, read from `src/ui/settings_table.hpp`, so a row is listed once and no
// setting becomes V1's second copy. A row here is honoured by `vk_menu_apply.cpp`:
//   frustum_culling -> the device's own switch (the A/B pair for the draw count)
//   far_field       -> the LOD ring beyond the loaded world, built on first use
//   noisy_blocks    -> the Shaders menu's grain, the block makers' 0..100 scale
//   look_sensitivity -> the mouse's rate of turn (core/look.hpp, the game's own range)
constexpr Row kVulkanRows[] = {
    {"frustum_culling", "Frustum Culling", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    {"far_field", "Far Field", RowKind::kToggle},
    {"noisy_blocks", "Noisy Blocks", RowKind::kSlider, 0.0, 100.0, 1.0, 0, 0, 25.0},
    // The game's own range, step and default (player_controller's ADD_PROPERTY range and
    // sensitivity_). It is V1's row rather than a row in the game's table, because the game's
    // Controls page mirrors its node and this is the driver's number, not the node's.
    {"look_sensitivity", "Look Sensitivity", RowKind::kSlider, 0.001, 0.01, 0.001, 0, 0, 0.003},
    // The way out. Escape used to quit the program from the frame loop; with a captured cursor
    // it closes the top screen instead, so the quit needs a home and this is it: a button,
    // pressed with Enter (`Menu::activate`). The game's own Controls page has no such row --
    // Godot's window does -- which is why it lives on V1's page and not in the table.
    {"quit", "Quit", RowKind::kAction},
};

// The bindable actions, one button a row: the page the player rebinds on. A binding row's key is
// `bind_<action>`, which is how the HUD tells "arm this" from "press this" -- both are buttons.
// Reset All is here rather than on the game's Controls page because it resets V1's bindings, not
// the game's node's.
constexpr Row kBindRows[] = {
    {"bind_move_forward", "Move Forward", RowKind::kAction},
    {"bind_move_back", "Move Back", RowKind::kAction},
    {"bind_move_left", "Move Left", RowKind::kAction},
    {"bind_move_right", "Move Right", RowKind::kAction},
    {"bind_jump", "Jump", RowKind::kAction},
    {"bind_sprint", "Sprint", RowKind::kAction},
    {"bind_sneak", "Sneak", RowKind::kAction},
    {"bind_mouse_click_left", "Break / Attack", RowKind::kAction},
    {"bind_mouse_click_right", "Place / Use", RowKind::kAction},
    {"bind_fly_toggle", "Toggle Flight", RowKind::kAction},
    {"bind_toggle_inventory", "Inventory", RowKind::kAction},
    {"bind_drop_item", "Drop Item", RowKind::kAction},
    {"bind_toggle_chat", "Chat", RowKind::kAction},
    {"bind_toggle_third_person", "Third Person", RowKind::kAction},
    // V1's own slots: the game reads its digits in code, so these nine are the only rows here
    // with no game action behind them.
    {"bind_hotbar_1", "Hotbar 1", RowKind::kAction},
    {"bind_hotbar_2", "Hotbar 2", RowKind::kAction},
    {"bind_hotbar_3", "Hotbar 3", RowKind::kAction},
    {"bind_hotbar_4", "Hotbar 4", RowKind::kAction},
    {"bind_hotbar_5", "Hotbar 5", RowKind::kAction},
    {"bind_hotbar_6", "Hotbar 6", RowKind::kAction},
    {"bind_hotbar_7", "Hotbar 7", RowKind::kAction},
    {"bind_hotbar_8", "Hotbar 8", RowKind::kAction},
    {"bind_hotbar_9", "Hotbar 9", RowKind::kAction},
    {"reset_bindings", "Reset All Bindings", RowKind::kAction},
};

constexpr Section kBindSections[] = {
    {"Controls", "controls", kBindRows, sizeof(kBindRows) / sizeof(kBindRows[0])},
};

constexpr Section kVulkanSections[] = {
    {"Vulkan", "vulkan", kVulkanRows, sizeof(kVulkanRows) / sizeof(kVulkanRows[0])},
};

// The pages, in the order `[` and `]` walk: the game's, then the driver's. `Page` and the
// helpers that walk a page are in `ui/settings_table.hpp`, shared with any other client.
using farlands::ui::table::kPages;
using farlands::ui::table::Page;

// `V1 Controls` and not `Controls`: the game's own table already has a page of that name, and two
// pages with one title are two pages a player cannot tell apart.
constexpr Page kMenuPages[] = {
    kPages[0], kPages[1], kPages[2], kPages[3], kPages[4], kPages[5],
    {"Vulkan", kVulkanSections, sizeof(kVulkanSections) / sizeof(kVulkanSections[0])},
    {"V1 Controls", kBindSections, sizeof(kBindSections) / sizeof(kBindSections[0])},
};

constexpr int32_t kMenuPageCount = static_cast<int32_t>(sizeof(kMenuPages) / sizeof(kMenuPages[0]));

// How many rows the panel can show at once: the panel is 207 atlas units tall, a row takes
// 17, and the heading and the hint take the rest. A page with more rows scrolls.
constexpr int32_t kVisibleRows = 8;

const farlands::ui::Row* menu_row_at(int32_t page, int32_t index) {
    if (page < 0 || page >= kMenuPageCount || index < 0) {
        return nullptr;
    }
    return farlands::ui::table::page_row(kMenuPages[page], static_cast<size_t>(index));
}

int32_t menu_row_count(int32_t page) {
    if (page < 0 || page >= kMenuPageCount) {
        return 0;
    }
    return static_cast<int32_t>(farlands::ui::table::page_row_count(kMenuPages[page]));
}

// Where a page's first row sits in `values_`: the pages hold one contiguous run each, so
// the offset is the sum of the pages before it.
int32_t page_first_value(int32_t page) {
    int32_t first = 0;
    for (int32_t i = 0; i < page && i < kMenuPageCount; ++i) {
        first += menu_row_count(i);
    }
    return first;
}

// The panel is the inventory's: the same 218 x 207 atlas, three quarters of the window's
// height, centred. Two screens that belong to the same game should not be two sizes.
constexpr float kPanelUnitsW = hud_detail::kPanelUnitsW;
constexpr float kPanelUnitsH = hud_detail::kPanelUnitsH;

// The list's own numbers, in atlas units: a heading, then per section a title and a line
// a row.
constexpr float kHeadingY = 8.0f;
constexpr float kFirstSectionY = 34.0f;
constexpr float kSectionTitleAdvance = 20.0f;
constexpr float kRowAdvance = 17.0f;
constexpr float kSectionGap = 12.0f;
constexpr float kRowInset = 6.0f;
constexpr float kTextInset = 12.0f;

// The footer's grey: readable on the panel without shouting.
constexpr UiColour kHintColour{190, 190, 190, 255};
// The slab the panel is drawn on: near-black with a little transparency, so the world
// behind it is still felt but a white line reads at every size.
const UiColour kPanelColour{28, 28, 32, 232};

// "12", "0.25", "#A0B0C0" -- the control's value as the page would print it.
std::string number_text(const Row& row, double value) {
    char buffer[32] = {};
    if (row.step >= 1.0 || row.step == 0.0) {
        std::snprintf(buffer, sizeof(buffer), "%.0f", value);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    }
    return std::string(buffer);
}

// The row's value as the one number the parent's knobs take: a toggle reads 0 or 1, a
// slider its number, a choice its index. One body for both readers -- the public `value`
// and the change list a menu hands its parent -- because a row that read one way to the
// screen and another to the knob would apply something nobody saw.
double number_of(const Row& row, const farlands::ui::Value& value) {
    switch (row.kind) {
        case RowKind::kToggle: return value.flag ? 1.0 : 0.0;
        case RowKind::kSlider: return value.number;
        case RowKind::kChoice: return static_cast<double>(value.choice);
        case RowKind::kColour:
            // The red channel stands for the colour here; a caller that wants all four
            // reads the schema row itself.
            return static_cast<double>(value.colour.r);
        case RowKind::kAction: break;
    }
    return std::numeric_limits<double>::quiet_NaN();
}

} // namespace

Menu::Menu() {
    // Every row starts at the schema's own default, so a page opens on the values the game
    // ships rather than on zeros -- and a value is a page's row, so `[` and `]` never move
    // one.
    for (int32_t page = 0; page < kMenuPageCount; ++page) {
        const int32_t rows = menu_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            values_.push_back(farlands::ui::default_value(*menu_row_at(page, i)));
        }
    }
}

void Menu::set_number(const char* key, double value) {
    // Every page, not only the one on screen: a key names a row wherever it is, which is
    // what `--set` and the run's own `--chunks` need.
    for (int32_t page = 0; page < kMenuPageCount; ++page) {
        const int32_t rows = menu_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            const Row* row = menu_row_at(page, i);
            if (row->key != key) {
                continue;
            }
            // The row's own arithmetic, so a value the caller passes is snapped and bounded
            // exactly as the page would have clamped it.
            farlands::ui::Value set;
            set.number = value;
            set.flag = value != 0.0;
            const auto index = static_cast<size_t>(page_first_value(page) + i);
            values_[index] = farlands::ui::clamp_to_row(*row, set);
            pending_.push_back(Change{std::string(row->key), number_of(*row, values_[index])});
            return;
        }
    }
    // A key the table does not hold is a caller's mistake, and saying so is cheaper than a
    // run that quietly ignored half its arguments.
    std::printf("[v1] settings: no row '%s'\n", key != nullptr ? key : "(null)");
}

void Menu::open() {
    open_ = true;
    if (selected_ < 0 || selected_ >= row_count()) {
        selected_ = 0;
    }
}

void Menu::close() { open_ = false; }

const Row* Menu::row_at(int32_t index) const { return menu_row_at(page_, index); }

int32_t Menu::value_index(int32_t index) const { return page_first_value(page_) + index; }

int32_t Menu::row_count() const { return menu_row_count(page_); }

int32_t Menu::page_count() const { return kMenuPageCount; }

const char* Menu::page_title() const {
    return page_ >= 0 && page_ < kMenuPageCount ? kMenuPages[page_].title.data() : "";
}

void Menu::next_page(int32_t direction) {
    if (direction == 0) {
        return;
    }
    const int32_t next =
        std::clamp(page_ + (direction > 0 ? 1 : -1), 0, kMenuPageCount - 1);
    if (next == page_) {
        return;
    }
    page_ = next;
    // The first row of the page it lands on: a row index does not carry across pages.
    selected_ = 0;
}

void Menu::move_selection(int32_t direction) {
    if (direction == 0 || values_.empty()) {
        return;
    }
    const int32_t last = row_count() - 1;
    selected_ = std::clamp(selected_ + (direction > 0 ? 1 : -1), 0, last);
}

void Menu::adjust(int32_t direction) {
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
            current = farlands::ui::clamp_to_row(
                *row, farlands::ui::Value::of_choice(current.choice + direction));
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
    pending_.push_back(Change{std::string(row->key), number_of(*row, current)});
}

void Menu::activate() {
    const Row* row = row_at(selected_);
    if (row == nullptr || row->kind != RowKind::kAction) {
        return;
    }
    // A button carries no value, so the press is the change: 1.0 says it happened, and the
    // parent runs whatever that key names. A row of another kind has already acted on its own
    // arrows and has nothing to press.
    pending_.push_back(Change{std::string(row->key), 1.0});
}

void Menu::take_changes(std::vector<Change>& out) {
    out.insert(out.end(), pending_.begin(), pending_.end());
    pending_.clear();
}

double Menu::value(int32_t row) const {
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
    for (int32_t page = 0; page < kMenuPageCount; ++page) {
        const int32_t rows = menu_row_count(page);
        for (int32_t i = 0; i < rows; ++i) {
            const Row* row = menu_row_at(page, i);
            if (row->key == key) {
                return number_of(*row, values_[static_cast<size_t>(page_first_value(page) + i)]);
            }
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

const char* Menu::row_key(int32_t row) const {
    const Row* schema_row = row_at(row);
    return schema_row != nullptr ? schema_row->key.data() : "";
}

const char* Menu::selected_label() const {
    const Row* row = row_at(selected_);
    return row != nullptr ? row->label.data() : "";
}

std::string Menu::display(int32_t index) const {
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
                          static_cast<int>(value.colour.r * 255.0f + 0.5f),
                          static_cast<int>(value.colour.g * 255.0f + 0.5f),
                          static_cast<int>(value.colour.b * 255.0f + 0.5f));
            return std::string(buffer);
        }
        case RowKind::kAction: {
            // A binding row shows the key it has now; the other buttons (Quit, Reset All) show
            // whatever pressing them would do, which is nothing to print.
            const Action action = action_from_row_key(row->key);
            if (action != Action::kCount && actions_ != nullptr) {
                return std::string(actions_->binding_name(action));
            }
            break;
        }
    }
    return std::string();
}

void Menu::begin(VkExtent2D extent) {
    // The inventory's own placement, so the two screens sit in the same box.
    scale_ = static_cast<float>(extent.height) * 0.75f / kPanelUnitsH;
    if (scale_ <= 0.0f) {
        scale_ = 1.0f;
    }
    panel_x_ = (static_cast<float>(extent.width) - kPanelUnitsW * scale_) * 0.5f;
    panel_y_ = (static_cast<float>(extent.height) - kPanelUnitsH * scale_) * 0.5f;
    if (!values_.empty() && selected_ > row_count() - 1) {
        selected_ = row_count() - 1;
    }
}

void Menu::draw(UiRenderer& ui, VkExtent2D extent, float hud_scale) const {
    if (!open_) {
        return;
    }
    // `begin` lays the panel out; a frame that skipped it falls back to the HUD's scale so
    // the menu is still on screen rather than at zero size.
    const float s = scale_ > 0.0f ? scale_ : hud_scale;
    const float panel_x = scale_ > 0.0f ? panel_x_
                                        : (static_cast<float>(extent.width) -
                                           kPanelUnitsW * s) * 0.5f;
    const float panel_y = scale_ > 0.0f ? panel_y_
                                        : (static_cast<float>(extent.height) -
                                           kPanelUnitsH * s) * 0.5f;

    // A dim behind the panel: the world is still there, but the menu is what is being read.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), hud_detail::kDimColour);
    // A dark slab, not the inventory's own atlas: this screen's text is white, and the
    // panel art is a light grey that a white line cannot be read on. The frame is one
    // pixel of the same white the hotbar's selection uses.
    ui.add_rect(panel_x, panel_y, kPanelUnitsW * s, kPanelUnitsH * s, kPanelColour);
    const float edge = s * 0.5f;
    ui.add_rect(panel_x, panel_y, kPanelUnitsW * s, edge, hud_detail::kFrameColour);
    ui.add_rect(panel_x, panel_y + kPanelUnitsH * s - edge, kPanelUnitsW * s, edge,
                hud_detail::kFrameColour);
    ui.add_rect(panel_x, panel_y, edge, kPanelUnitsH * s, hud_detail::kFrameColour);
    ui.add_rect(panel_x + kPanelUnitsW * s - edge, panel_y, edge, kPanelUnitsH * s,
                hud_detail::kFrameColour);

    // Every line is drawn twice, the shadow first, for the same reason the chat does it.
    const float text_scale = s * 0.55f;
    const float value_scale = s * 0.55f;

    auto line = [&ui, text_scale](float x, float y, const std::string& text, UiColour colour) {
        ui.add_text(x + text_scale, y + text_scale, text, hud_detail::kShadowColour, text_scale);
        ui.add_text(x, y, text, colour, text_scale);
    };

    // The heading names the page: `2/7  Sky`. A screen with 69 rows in it has to say which
    // of them the arrows are on.
    char heading[64] = {};
    std::snprintf(heading, sizeof(heading), "Settings  %d/%d  %s", page_ + 1, kMenuPageCount,
                  page_title());
    line(panel_x + kTextInset * s, panel_y + kHeadingY * s, heading, hud_detail::kNameColour);

    // The window: the selection is kept inside it, so a page taller than the panel scrolls
    // rather than drawing rows over its own frame.
    const int32_t rows = row_count();
    int32_t first = 0;
    if (rows > kVisibleRows) {
        first = std::clamp(selected_ - kVisibleRows / 2, 0, rows - kVisibleRows);
    }
    if (selected_ < first) first = selected_;
    if (selected_ >= first + kVisibleRows) first = selected_ - kVisibleRows + 1;

    float y = panel_y + kFirstSectionY * s;
    for (int32_t index = first; index < rows && index < first + kVisibleRows; ++index) {
        const Row& row = *menu_row_at(page_, index);
        const float row_top = y - (kRowAdvance - 14.0f) * 0.5f * s;

        if (index == selected_) {
            // A tint and a frame: the left/right controls have to show which row they
            // would move before the player presses them.
            const float inset = kRowInset * s;
            const float frame = std::max(1.0f, s);
            ui.add_rect(panel_x + inset, row_top, kPanelUnitsW * s - 2.0f * inset,
                        kRowAdvance * s, hud_detail::kHoverColour);
            ui.add_rect(panel_x + inset, row_top, kPanelUnitsW * s - 2.0f * inset, frame,
                        hud_detail::kFrameColour);
            ui.add_rect(panel_x + inset, row_top + kRowAdvance * s - frame,
                        kPanelUnitsW * s - 2.0f * inset, frame, hud_detail::kFrameColour);
        }

        line(panel_x + kTextInset * s, y, std::string(row.label), hud_detail::kNameColour);

        const std::string text = display(index);
        const float width = static_cast<float>(text_width(ui.font(), text.c_str())) * value_scale;
        const float value_x = panel_x + kPanelUnitsW * s - kTextInset * s - width;
        ui.add_text(value_x + value_scale, y + value_scale, text, hud_detail::kShadowColour,
                    value_scale);
        ui.add_text(value_x, y, text, hud_detail::kNameColour, value_scale);

        y += kRowAdvance * s;
    }

    // What the keys do, so the menu explains itself without a second screen.
    const std::string hint = "Up/Down select   Left/Right change   [ ] page   Escape closes";
    line(panel_x + kTextInset * s, panel_y + kPanelUnitsH * s - 18.0f * s, hint, kHintColour);
}

} // namespace detail
} // namespace vk1
