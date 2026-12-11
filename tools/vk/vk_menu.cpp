#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_actions.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu_internal.hpp"

#include <algorithm>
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
    for (int32_t page = 0; page < kMenuPageCount; ++page) {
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
    if (mode_ == ScreenMode::kPause) {
        return index >= 0 && index < kPauseRowCount ? &kPauseRows[index] : nullptr;
    }
    return page_row_at(page_, index);
}

int32_t Menu::value_index(int32_t index) const { return page_first_value_of(page_) + index; }

int32_t Menu::row_count() const {
    return mode_ == ScreenMode::kPause ? kPauseRowCount : page_row_count(page_);
}

int32_t Menu::page_count() const { return kMenuPageCount + (has_shaders_page_ ? 1 : 0); }

const char* Menu::page_title() const {
    const farlands::ui::table::Page* page = current_page();
    return page != nullptr ? page->title.data() : "";
}

void Menu::next_page(int32_t direction) {
    if (direction == 0 || mode_ == ScreenMode::kPause) {
        return;
    }
    const int32_t next = std::clamp(page_ + (direction > 0 ? 1 : -1), 0, page_count() - 1);
    if (next == page_) {
        return;
    }
    page_ = next;
    // The first row of the page it lands on: a row index does not carry across pages,
    // and the pointer's old row says nothing about the new page.
    selected_ = 0;
    hover_row_ = -1;
}

void Menu::move_selection(int32_t direction) {
    if (direction == 0 || values_.empty()) {
        return;
    }
    const int32_t last = row_count() - 1;
    selected_ = std::clamp(selected_ + (direction > 0 ? 1 : -1), 0, last);
}

void Menu::adjust(int32_t direction) {
    if (mode_ == ScreenMode::kPause) {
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
    if (mode_ == ScreenMode::kPause) {
        const PauseAction action = pause_action_of(row->key);
        pending_pause_action_ = action;
        switch (action) {
            case PauseAction::kResume: close(); break;
            case PauseAction::kSettings: open_settings(); break;
            case PauseAction::kControls: open_controls(); break;
            case PauseAction::kShaders:
                open_settings();
                page_ = kShadersPage;
                break;
            case PauseAction::kTools:
            case PauseAction::kQuit:
            case PauseAction::kNone:
                // The driver owns Quit and Tools; the list stays up until it answers.
                break;
        }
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
    if (mode_ == ScreenMode::kPause) {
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
                return number_of(*row,
                                 values_[static_cast<size_t>(page_first_value_of(page) + i)]);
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

std::string Menu::hovered_tooltip() const {
    if (mode_ == ScreenMode::kPause || hover_row_ < 0) return std::string();
    const Row* row = row_at(hover_row_);
    if (row == nullptr) return std::string();
    // The game's tooltip is the control's own `tooltip_text`; a row's is `Label: value`, the
    // shape its line already prints in, so a row that needs its number spelled out has one.
    const std::string value = display(hover_row_);
    std::string text(row->label);
    if (!value.empty()) {
        text += ": ";
        text += value;
    }
    return text;
}

std::string Menu::display(int32_t index) const {
    if (mode_ == ScreenMode::kPause) {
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

} // namespace detail
} // namespace vk1
