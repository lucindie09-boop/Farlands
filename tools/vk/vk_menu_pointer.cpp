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

farlands::ui::Rect Menu::body_rect() const {
    const float s = scale_ > 0.0f ? scale_ : 1.0f;
    const float top = panel_y_ + kBodyTopUnits * s;
    const float bottom = panel_y_ + kBodyBottomUnits * s;
    return farlands::ui::Rect{panel_x_, top, kPanelUnitsW * s,
                              std::max(0.0f, bottom - top)};
}

float Menu::max_scroll() const {
    const float s = scale_ > 0.0f ? scale_ : 1.0f;
    const float content = static_cast<float>(row_count()) * kRowAdvance * s;
    return std::max(0.0f, content - body_rect().h);
}

float Menu::clamped_scroll() const {
    const float s = scale_ > 0.0f ? scale_ : 1.0f;
    const farlands::ui::Rect body = body_rect();
    const float limit = max_scroll();
    float scroll = std::clamp(scroll_, 0.0f, limit);
    // The window always shows the selection: Up/Down must never land on a row that is not on
    // screen. The shift is not stored, so the wheel keeps its own place when the selection
    // moves back into it.
    if (row_count() > 0) {
        const float top = panel_y_ + kFirstSectionY * s - scroll +
                          static_cast<float>(selected_) * kRowAdvance * s;
        const float bottom = top + kRowAdvance * s;
        if (top < body.y) {
            scroll = std::max(0.0f, scroll - (body.y - top));
        } else if (bottom > body.y + body.h) {
            scroll = std::min(limit, scroll + (bottom - (body.y + body.h)));
        }
    }
    return scroll;
}

farlands::ui::Rect Menu::row_rect(int32_t index) const {
    if (index < 0 || index >= row_count()) return farlands::ui::Rect{};
    const float s = scale_ > 0.0f ? scale_ : 1.0f;
    const farlands::ui::Rect body = body_rect();
    const float scroll = clamped_scroll();
    const float line = panel_y_ + (kFirstSectionY + static_cast<float>(index) * kRowAdvance) * s -
                       scroll;
    const float inset = kRowInset * s;
    const farlands::ui::Rect rect{panel_x_ + inset,
                                  line - (kRowAdvance - 14.0f) * 0.5f * s,
                                  kPanelUnitsW * s - 2.0f * inset, kRowAdvance * s};
    // Clipped by the body, not drawn over it: a row outside the frame is no row at all, for the
    // painter and for the click alike.
    if (rect.y < body.y - 0.5f || rect.y + rect.h > body.y + body.h + 0.5f) {
        return farlands::ui::Rect{};
    }
    return rect;
}

int32_t Menu::row_at_point(float x, float y) const {
    const int32_t rows = row_count();
    for (int32_t index = 0; index < rows; ++index) {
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
    const float s = scale_ > 0.0f ? scale_ : 1.0f;
    const float step = kRowAdvance * s * std::max(1.0f, std::fabs(notches));
    // Start from what is on screen, not from a stale stored offset the keys may have shifted:
    // one notch after an Up/Down must move the view by one row, not jump back.
    scroll_ = clamped_scroll();
    // Up moves the list down: the offset falls towards the head of the page.
    scroll_ = std::clamp(scroll_ + (notches > 0.0f ? -step : step), 0.0f, max_scroll());
    // The body moved away from the selection: it follows the row nearest the middle of the
    // body, so Enter still names something on screen and the next notch has room to move. The
    // offset is read without `clamped_scroll`, which would pull the view straight back to the
    // row the wheel is leaving.
    const farlands::ui::Rect body = body_rect();
    const float centre = body.y + body.h * 0.5f;
    int32_t nearest = -1;
    float nearest_gap = 0.0f;
    for (int32_t index = 0; index < row_count(); ++index) {
        const float line = panel_y_ + (kFirstSectionY + static_cast<float>(index) * kRowAdvance) * s -
                           scroll_;
        const float top = line - (kRowAdvance - 14.0f) * 0.5f * s;
        const float bottom = top + kRowAdvance * s;
        if (top < body.y - 0.5f || bottom > body.y + body.h + 0.5f) continue;
        const float gap = std::fabs((top + bottom) * 0.5f - centre);
        if (nearest < 0 || gap < nearest_gap) {
            nearest = index;
            nearest_gap = gap;
        }
    }
    if (nearest >= 0) selected_ = nearest;
}

} // namespace detail
} // namespace vk1
