// The pause menu's pointer and its scroll window. Split from vk_menu.cpp at the 500-line
// cap along its own responsibility: this file maps a point to a row and acts on it, the
// keys stay in vk_menu.cpp, and the painting is vk_menu_draw.cpp.
//
// A pointer press starts the same work the keys start (`toggle_row`, `press_row`), so
// nothing about the keyboard's rule changes: the pointer is a second way to the one path.

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"

#include "ui/settings_table.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace vk1 {
namespace detail {

using farlands::ui::Row;
using farlands::ui::RowKind;

namespace {
constexpr int32_t kVisibleRows = Menu::kVisibleRows;
} // namespace

int32_t Menu::first_row_for(int32_t selected) const {
    const int32_t rows = row_count();
    if (rows <= kVisibleRows) return 0;
    int32_t first = std::clamp(selected - kVisibleRows / 2, 0, rows - kVisibleRows);
    if (selected < first) first = selected;
    if (selected >= first + kVisibleRows) first = selected - kVisibleRows + 1;
    return first;
}

farlands::ui::Rect Menu::row_rect(int32_t index) const {
    if (index < 0 || index >= row_count()) return farlands::ui::Rect{};
    const int32_t first = first_row_for(selected_);
    if (index < first || index >= first + kVisibleRows) return farlands::ui::Rect{};
    const float s = scale_ > 0.0f ? scale_ : 1.0f;
    const float y = panel_y_ + (kFirstSectionY + static_cast<float>(index - first) * kRowAdvance) * s;
    const float inset = kRowInset * s;
    return farlands::ui::Rect{panel_x_ + inset,
                              y - (kRowAdvance - 14.0f) * 0.5f * s,
                              kPanelUnitsW * s - 2.0f * inset,
                              kRowAdvance * s};
}

int32_t Menu::row_at_point(float x, float y) const {
    const int32_t first = first_row_for(selected_);
    for (int32_t index = first; index < row_count() && index < first + kVisibleRows; ++index) {
        if (row_rect(index).contains(x, y)) return index;
    }
    return -1;
}

void Menu::toggle_row(int32_t index) {
    const Row* row = row_at(index);
    if (row == nullptr || row->kind != RowKind::kToggle) return;
    farlands::ui::Value& current = values_[static_cast<size_t>(value_index(index))];
    current = farlands::ui::clamp_to_row(*row, farlands::ui::Value::of_flag(!current.flag));
    pending_.push_back(Change{std::string(row->key), number_of(*row, current)});
}

void Menu::press_row(int32_t index) {
    const Row* row = row_at(index);
    if (row == nullptr || row->kind != RowKind::kAction) return;
    pending_.push_back(Change{std::string(row->key), 1.0});
}

void Menu::set_slider_from_pointer(int32_t index, float x) {
    const Row* row = row_at(index);
    if (row == nullptr || row->kind != RowKind::kSlider) return;
    const farlands::ui::Rect rect = row_rect(index);
    // The track is the right half of the row, where the value is printed: the same half
    // the painter draws it in.
    const float left = rect.x + rect.w * 0.5f;
    const float right = rect.right() - 4.0f;
    const double t = right > left
                         ? std::clamp((x - left) / (right - left), 0.0f, 1.0f)
                         : 0.0;
    const double number = row->min_value + t * (row->max_value - row->min_value);
    farlands::ui::Value& current = values_[static_cast<size_t>(value_index(index))];
    current = farlands::ui::clamp_to_row(*row, farlands::ui::Value::of_number(number));
    pending_.push_back(Change{std::string(row->key), number_of(*row, current)});
}

void Menu::pointer(float x, float y, bool down, bool pressed, bool released) {
    if (!open_) return;
    hover_row_ = row_at_point(x, y);
    if (pressed && hover_row_ >= 0) {
        selected_ = hover_row_;
        const Row* row = row_at(hover_row_);
        if (row != nullptr) {
            switch (row->kind) {
                case RowKind::kToggle: toggle_row(hover_row_); break;
                case RowKind::kAction: press_row(hover_row_); break;
                case RowKind::kSlider:
                    drag_row_ = hover_row_;
                    set_slider_from_pointer(hover_row_, x);
                    break;
                case RowKind::kChoice:
                case RowKind::kColour:
                    // No widget for these yet (a choice needs a list, a colour its
                    // picker): the pointer leaves them to the arrow keys.
                    break;
            }
        }
    }
    // A press on the track has already placed the handle above; only the frames after it
    // are a drag, so one press records one change rather than two.
    if (down && !pressed && drag_row_ >= 0) set_slider_from_pointer(drag_row_, x);
    if (released) drag_row_ = -1;
}

void Menu::wheel(float notches) {
    if (!open_ || notches == 0.0f) return;
    const int32_t steps = std::max(1, static_cast<int32_t>(std::fabs(notches)));
    const int32_t direction = notches > 0.0f ? -1 : 1;  // up is towards the top of the list
    for (int32_t i = 0; i < steps; ++i) move_selection(direction);
}

} // namespace detail
} // namespace vk1
