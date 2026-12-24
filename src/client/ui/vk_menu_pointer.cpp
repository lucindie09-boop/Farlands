// The pause menu's pointer: which row, rail button or footer button a point names, and what a
// press does to it. The geometry is `vk_menu_page.cpp`; the keys are `vk_menu.cpp`.
//
// A pointer press starts the same work the keys start (`toggle_row`, `press_row`), so nothing
// about the keyboard's rule changes: the pointer is a second way to the one path. The press is
// only held and the work runs on the release, on the same button, as a Godot Button's `pressed`
// does -- a click dragged off the button acts on nothing. The rail and the footer stand outside
// the body, so they take a press before any row can.

#include "src/client/ui/vk_menu.hpp"

#include "src/client/player/vk_actions.hpp"
#include "src/client/ui/vk_menu_codes.hpp"
#include "src/client/ui/vk_menu_internal.hpp"

#include "ui/settings_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

using farlands::ui::Row;
using farlands::ui::RowKind;

int32_t Menu::row_at_point(float x, float y) const {
    const int32_t rows = row_count();
    // A row that crosses the pane's edge is drawn only up to it, so a point past the edge belongs
    // to nothing, not to the part of the row the pane has already cut away. The pause column has
    // no pane fade, so nothing of it is cut.
    if (flow_.mode() != ScreenMode::kPause) {
        const farlands::ui::Rect body = body_rect();
        if (y < body.y || y >= body.y + body.h) return -1;
    }
    for (int32_t index = 0; index < rows; ++index) {
        // A row the filter hides is not under any point: a click cannot reach what is not drawn.
        if (!row_visible(index)) continue;
        if (row_rect(index).contains(x, y)) return index;
    }
    return -1;
}

void Menu::press_share(int32_t category, int32_t which) {
    if (category < 0 || category >= kSettingsCategoryCount) return;
    if (which == 0) {
        // The section's reset: every row it owns goes back to its schema default, one reset a
        // row, which is the same path the row's own arrow takes.
        const int32_t first = farlands::ui::categories::first_row(
            kSettingsCategories, kSettingsCategoryCount, static_cast<size_t>(category));
        const int32_t rows = farlands::ui::categories::rows_of(kSettingsCategories[category]);
        for (int32_t i = 0; i < rows; ++i) reset_row(first + i);
        share_note_ = "Section reset";
        std::printf("[v1] code: section '%s' reset, %d rows\n",
                    std::string(kSettingsCategories[category].title).c_str(), rows);
        return;
    }
    const int32_t area = share_area_of_category(category);
    // A section with no codec draws its two buttons dim, and pressing one does nothing.
    if (area < 0) return;
    const bool outline = area == 1;
    if (which == 1) {
        share_code_ = export_share_code(outline);
        share_note_ = "Code in the log";
        std::printf("[v1] code: %s %s\n", outline ? "outline" : "crosshair", share_code_.c_str());
        return;
    }
    // The import reads the search field: V1 has no clipboard, and that field is the one place on
    // this page a person can put text.
    if (search_.empty()) {
        share_note_ = "Type a code in the search field";
        std::printf("[v1] code: no text to import -- the page's search field is empty\n");
        return;
    }
    import_share_code(search_);
}

void Menu::toggle_row(int32_t index) {
    const Row* row = row_at(index);
    if (row == nullptr || row->kind != RowKind::kToggle) return;
    farlands::ui::Value& current = values_[static_cast<size_t>(value_index(index))];
    current = farlands::ui::clamp_to_row(*row, farlands::ui::Value::of_flag(!current.flag));
    Change change{std::string(row->key), number_of(*row, current)};
    change.shader = shader_open_ >= 0;
    pending_.push_back(change);
}

void Menu::cycle_choice(int32_t index, int32_t direction) {
    const Row* row = row_at(index);
    if (row == nullptr || row->kind != RowKind::kChoice || direction == 0) return;
    // The game's choice rows are buttons that cycle (`on_fog_pressed` is
    // `(mode + 1) % count`): an arrow or a click at either end keeps moving rather
    // than dead-ending on the clamp.
    const int32_t options = row->options > 0 ? row->options : 1;
    farlands::ui::Value& current = values_[static_cast<size_t>(value_index(index))];
    const int32_t next =
        ((current.choice + direction) % options + options) % options;
    current = farlands::ui::clamp_to_row(*row, farlands::ui::Value::of_choice(next));
    Change change{std::string(row->key), number_of(*row, current)};
    change.shader = shader_open_ >= 0;
    pending_.push_back(change);
}

void Menu::press_row(int32_t index) {
    const Row* row = row_at(index);
    if (row == nullptr || row->kind != RowKind::kAction) return;
    if (flow_.mode() == ScreenMode::kPause) {
        // A click runs the entry the same way Enter does: one body for both.
        run_pause_action(pause_action_of(row->key));
        return;
    }
    // A binding row's press arms the capture; the HUD owns the next key, so the row leaves its
    // key for it rather than pushing a change nothing applies.
    if (action_from_row_key(row->key) != Action::kCount) {
        arm_request_ = row->key;
        return;
    }
    pending_.push_back(Change{std::string(row->key), 1.0});
}

void Menu::set_slider_from_pointer(int32_t index, float x) {
    const Row* row = row_at(index);
    if (row == nullptr || row->kind != RowKind::kSlider) return;
    const farlands::ui::Rect rect = row_rect(index);
    const float s = panel_scale();
    // The track is the option's own 150 units -- the rect `draw_slider_row` paints, the reset
    // standing beside it -- and the handle's centre travels the track less the handle's own
    // width, as the game's does (`center_grabber` off): a press on the track's left end is the
    // minimum and one on its right end the maximum.
    const float width =
        std::max(0.0f, rect.w - (kResetWUnits + farlands::ui::geometry::kOptionGap) * s);
    const float handle = rect.h * (8.0f / 20.0f);
    const float span = width - handle;
    const double t = span > 0.0f
                         ? std::clamp((x - rect.x - handle * 0.5f) / span, 0.0f, 1.0f)
                         : 0.0;
    const double number = row->min_value + t * (row->max_value - row->min_value);
    farlands::ui::Value& current = values_[static_cast<size_t>(value_index(index))];
    current = farlands::ui::clamp_to_row(*row, farlands::ui::Value::of_number(number));
    Change change{std::string(row->key), number_of(*row, current)};
    change.shader = shader_open_ >= 0;
    pending_.push_back(change);
}

void Menu::pointer(float x, float y, bool down, bool pressed, bool released) {
    if (!flow_.is_open()) return;
    // A heading icon's hover is this call's, not the last one's: a pointer that moves onto the
    // rail, the footer or the search field is over no icon.
    hover_share_ = -1;

    // The rail and the footer stand outside the body, so they are answered first and no row can
    // take a press that was aimed at one of them.
    const int32_t rail = rail_at_point(x, y);
    const Footer footer = footer_at_point(x, y);
    hover_footer_ = footer == Footer::kNone ? -1 : (footer == Footer::kBack ? 0 : 1);
    hover_rail_ = rail;
    // Both are buttons: a press only lights them, and the entry under the press runs when the
    // button comes up on the same entry, as a Godot Button's `pressed` does.
    if (pressed && rail >= 0) {
        pressed_rail_ = rail;
        hover_row_ = -1;
        drag_row_ = -1;
        return;
    }
    if (released && pressed_rail_ >= 0) {
        const int32_t held = pressed_rail_;
        pressed_rail_ = -1;
        if (rail == held) jump_to_section(held);
        hover_row_ = -1;
        drag_row_ = -1;
        return;
    }
    if (pressed && footer != Footer::kNone) {
        pressed_footer_ = footer == Footer::kBack ? 0 : 1;
        hover_row_ = -1;
        drag_row_ = -1;
        return;
    }
    if (released && pressed_footer_ >= 0) {
        const int32_t held = pressed_footer_;
        pressed_footer_ = -1;
        const int32_t here = footer == Footer::kNone ? -1 : (footer == Footer::kBack ? 0 : 1);
        if (here == held) press_footer(here == 0 ? Footer::kBack : Footer::kDone);
        hover_row_ = -1;
        drag_row_ = -1;
        return;
    }
    // The search field above the page: a click on it takes the keyboard's characters.
    if (page_ == kSettingsPage && flow_.mode() != ScreenMode::kPause &&
        search_rect().contains(x, y)) {
        if (pressed) search_focused_ = true;
        hover_row_ = -1;
        return;
    }
    // The scrollbar: a press on the grabber drags it, a press on the track pages toward the
    // click, which is what a Godot VScrollBar does. It stands over the body's margin, so no
    // row takes a press aimed at the bar.
    if (!drag_scroll_ && max_scroll() > 0.0f && scrollbar_rect().contains(x, y)) {
        if (!pressed) {
            hover_row_ = -1;
            return;
        }
        const farlands::ui::Rect knob = scroll_grabber_rect();
        if (knob.contains(x, y)) {
            drag_scroll_ = true;
            scroll_grab_offset_ = y - knob.y;
        } else {
            // A page a press: toward the click from where the grabber stands.
            const float page = body_rect().h;
            scroll_ = std::clamp(scroll_ + (y < knob.y ? -page : page), 0.0f, max_scroll());
            follow_view();
        }
        hover_row_ = -1;
        drag_row_ = -1;
        return;
    }
    if (drag_scroll_) {
        if (!down) {
            drag_scroll_ = false;
        } else {
            const farlands::ui::Rect track = scrollbar_rect();
            const farlands::ui::Rect knob = scroll_grabber_rect();
            const float travel = track.h - knob.h;
            if (travel > 0.0f) {
                const float t = std::clamp((y - scroll_grab_offset_ - track.y) / travel, 0.0f,
                                           1.0f);
                scroll_ = t * max_scroll();
                // The selection comes along, so the view keeps the offset the pointer set
                // instead of being pulled back to a row the drag has left behind.
                follow_view();
            }
        }
        hover_row_ = -1;
        return;
    }
    // A heading's three buttons stand on the band above its rows, so they take a press before
    // any row can: the section's reset, its code out, its code in. Each is its own button, so
    // the press marks which one is held and the release on that same one presses it.
    int32_t share = -1;
    if (page_ == kSettingsPage && flow_.mode() != ScreenMode::kPause) {
        for (int32_t category = 0; category < kSettingsCategoryCount && share < 0; ++category) {
            for (int32_t which = 0; which < 3; ++which) {
                const farlands::ui::Rect icon = share_icon_rect(category, which);
                if (icon.w > 0.0f && icon.contains(x, y)) {
                    share = category * 3 + which;
                    break;
                }
            }
        }
    }
    // The icon the pointer is over, for `hovered_tooltip`: the game gives these three a
    // tooltip, and nothing else on the band.
    hover_share_ = share;
    if (pressed && share >= 0) {
        pressed_share_ = share;
        hover_row_ = -1;
        drag_row_ = -1;
        return;
    }
    if (released && pressed_share_ >= 0) {
        const int32_t held = pressed_share_;
        pressed_share_ = -1;
        if (held == share) press_share(held / 3, held % 3);
        hover_row_ = -1;
        drag_row_ = -1;
        return;
    }

    hover_row_ = row_at_point(x, y);
    if (pressed && hover_row_ >= 0) {
        selected_ = hover_row_;
        // The game's pressed state: this row's art darkens while the button is held.
        pressed_row_ = hover_row_;
        pressed_part_ = 0;
        // A shader's settings square is its own button at the row's right end, and so is the
        // reset arrow: each says which one was pressed, so the release can tell them apart.
        const int32_t shader = shader_row_page(hover_row_);
        if (shader >= 0 && shader_icon_rect(hover_row_).contains(x, y)) {
            pressed_part_ = 2;
        } else if (row_has_reset(hover_row_) && reset_rect(hover_row_).contains(x, y)) {
            pressed_part_ = 1;
        } else {
            const Row* row = row_at(hover_row_);
            if (row != nullptr && row->kind == RowKind::kSlider) {
                // A slider follows the press itself, as the game's handle does: the click puts the
                // handle on the pointer and the frames after it are the drag, so the release has
                // nothing left to do.
                drag_row_ = hover_row_;
                set_slider_from_pointer(hover_row_, x);
                pressed_row_ = -1;
            }
        }
    }
    if (released && pressed_row_ >= 0 && row_at_point(x, y) == pressed_row_) {
        // The press came back up on the row it started on: run it, but only when the same part of
        // the row is under the pointer, because the arrow and the square are two other buttons.
        const int32_t index = pressed_row_;
        const bool on_reset = row_has_reset(index) && reset_rect(index).contains(x, y);
        const int32_t shader = shader_row_page(index);
        const bool on_square = shader >= 0 && shader_icon_rect(index).contains(x, y);
        if (pressed_part_ == 2 && on_square) {
            open_shader_page(shader);
        } else if (pressed_part_ == 1 && on_reset) {
            reset_row(index);
        } else if (pressed_part_ == 0 && !on_reset && !on_square) {
            const Row* row = row_at(index);
            if (row != nullptr) {
                switch (row->kind) {
                    case RowKind::kToggle: toggle_row(index); break;
                    case RowKind::kAction: press_row(index); break;
                    case RowKind::kChoice:
                        // The game's row is a button: a press cycles one option forward.
                        cycle_choice(index, 1);
                        break;
                    case RowKind::kSlider:
                    case RowKind::kColour:
                        // No widget for these yet (a slider drags on its track, a colour
                        // needs its picker): the pointer leaves them be.
                        break;
                }
            }
        }
    }
    // A press on the track has already placed the handle above; only the frames after it
    // are a drag, so one press records one change rather than two.
    if (down && !pressed && drag_row_ >= 0) set_slider_from_pointer(drag_row_, x);
    if (!down || released) {
        drag_row_ = -1;
        pressed_row_ = -1;
        pressed_part_ = 0;
    }
}

void Menu::follow_view() {
    // The view moved: the selection follows the row nearest the middle of the body, so Enter
    // still names something on screen and the next step has room to move. A row's own line is
    // read from the stored offset and not through `clamped_scroll`, which would pull the view
    // straight back to the row being left.
    if (row_count() <= 0) return;
    const float s = panel_scale();
    const farlands::ui::Rect body = body_rect();
    const float centre = body.y + body.h * 0.5f;
    int32_t nearest = -1;
    float nearest_gap = 0.0f;
    for (int32_t index = 0; index < row_count(); ++index) {
        if (!row_visible(index)) continue;
        const float top =
            panel_y_ + line_units(line_of(index), section_of_row(index)) * s - scroll_;
        const float gap = std::fabs(top + kRowAdvance * s * 0.5f - centre);
        if (nearest < 0 || gap < nearest_gap) {
            nearest = index;
            nearest_gap = gap;
        }
    }
    if (nearest >= 0) selected_ = nearest;
}

void Menu::wheel(float notches) {
    if (!flow_.is_open() || notches == 0.0f) return;
    const float s = panel_scale();
    const float step = kRowAdvance * s * std::max(1.0f, std::fabs(notches));
    // Start from what is on screen, not from a stale stored offset the keys may have shifted:
    // one notch after an Up/Down must move the view by one row, not jump back.
    scroll_ = clamped_scroll();
    // Up moves the list down: the offset falls towards the head of the page.
    scroll_ = std::clamp(scroll_ + (notches > 0.0f ? -step : step), 0.0f, max_scroll());
    follow_view();
}

} // namespace detail
} // namespace vk1
