// The Liquid Texture Lab's pointer. See vk_liquid_screen.hpp.
//
// Split from vk_liquid_screen.cpp at the line cap, along the responsibility: that file
// owns the state and the files, this one turns a framebuffer point into the control
// under it -- settings rows first (the game's ScrollContainer clips them to its
// viewport), then the footer, then whatever popup is open on top.

#include "src/client/makers/vk_liquid_screen.hpp"

#include "core/platform.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/makers/vk_liquid_screen_internal.hpp"
#include "src/client/platform/vk_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

namespace {

namespace lab = VoxelEngine::liquid_lab;
namespace liquid = VoxelEngine::liquid;
namespace panel = farlands::ui::liquid_lab_panel;
namespace fd = liquid_screen_detail;

// An OptionButton's popup rows are `panel::kDropItemH` tall; the constant lives in
// liquid_lab_panel.hpp so the draw and this hit test cannot drift.

}  // namespace

void LiquidLabScreen::close_popup() {
    open_pick_ = kPickNone;
    picker_stop_ = -1;
    drop_item_rects_.clear();
}

int32_t LiquidLabScreen::pick_item_count(int32_t pick) const {
    if (pick == 0) return 4;  // the kernels
    if (pick == 1) return static_cast<int32_t>(load_names_.size());
    if (pick == 2) return 3;  // the targets
    return 0;
}

const char* LiquidLabScreen::pick_item_label(int32_t pick, int32_t index) const {
    if (pick == 0) return lab::kKernels[index];
    if (pick == 1) {
        return index >= 0 && index < static_cast<int32_t>(load_names_.size())
                   ? load_names_[static_cast<std::size_t>(index)].c_str()
                   : "";
    }
    if (pick == 2) return lab::kTargets[index];
    return "";
}

farlands::ui::Rect LiquidLabScreen::pick_anchor(int32_t pick) const {
    if (pick == 0) return kernel_rect_;
    if (pick == 1) return load_pick_rect_;
    return target_pick_rect_;
}

void LiquidLabScreen::pick_item_rects(std::vector<farlands::ui::Rect>& out) const {
    out.clear();
    const int32_t count = pick_item_count(open_pick_);
    if (count <= 0) return;
    const farlands::ui::Rect anchor = pick_anchor(open_pick_);
    out.reserve(static_cast<std::size_t>(count));
    for (int32_t i = 0; i < count; ++i) {
        out.push_back(farlands::ui::Rect{anchor.x,
                                       anchor.y + anchor.h + 2.0f +
                                           static_cast<float>(i) * panel::kDropItemH,
                                       anchor.w, panel::kDropItemH});
    }
}

bool LiquidLabScreen::hit_row(float px, float py, int32_t& column, int32_t& row,
                              float& x, float& y, float& w, float& h) const {
    if (!laid_out_) return false;
    for (int32_t c = 0; c < 2; ++c) {
        const int32_t count = column_count(c);
        for (int32_t r = 0; r < count; ++r) {
            float rx = 0.0f, ry = 0.0f, rw = 0.0f, rh = 0.0f;
            if (!row_rect(c, r, rx, ry, rw, rh)) continue;
            if (px >= rx && px < rx + rw && py >= ry && py < ry + rh) {
                column = c;
                row = r;
                x = rx;
                y = ry;
                w = rw;
                h = rh;
                return true;
            }
        }
    }
    return false;
}

void LiquidLabScreen::press_pick_item(int32_t pick, float px, float py) {
    std::vector<farlands::ui::Rect> items;
    pick_item_rects(items);
    for (int32_t i = 0; i < static_cast<int32_t>(items.size()); ++i) {
        if (!items[static_cast<std::size_t>(i)].contains(px, py)) continue;
        if (pick == 0) {
            settings_.kernel = static_cast<liquid::Kernel>(i);
            mark_changed();
        } else if (pick == 1) {
            load_index_ = i;
        } else if (pick == 2) {
            target_index_ = i;
            live_line_ = lab::live_answer(fd::kWorldLayerWidth, strip_.width);
        }
        close_popup();
        return;
    }
    // A press that missed every item closes the popup, as a PopupMenu's outside click.
    const farlands::ui::Rect anchor = pick_anchor(pick);
    bool inside = anchor.contains(px, py);
    for (const auto& item : items) inside = inside || item.contains(px, py);
    if (!inside) close_popup();
}

// A press inside a settings row: which control of the row took it.
void LiquidLabScreen::press_settings_row(int32_t column, int32_t row, float px, float py) {
    const ColumnRow* rows = column_rows(column);
    const ColumnRow& spec = rows[row];
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    if (!row_rect(column, row, x, y, w, h)) return;
    const float control_x = x + panel::kRowLabelW + 6.0f;
    const float control_w = w - panel::kRowLabelW - 6.0f;

    switch (spec.kind) {
        case panel::RowKind::kSection:
            return;
        case panel::RowKind::kSlider: {
            const lab::SliderRow* slider = lab::slider_at(spec.slider);
            if (slider == nullptr) return;
            // Only the track takes the press: the 140 px label is a Label, and a
            // click on it must not slam the knob to an end.
            if (px < control_x || px > control_x + control_w) return;
            const float fraction =
                control_w > 0.0f ? std::clamp((px - control_x) / control_w, 0.0f, 1.0f)
                                 : 0.0f;
            if (set_slider_value(spec.slider, panel::value_at(*slider, fraction))) {
                mark_changed();
            }
            drag_column_ = column;
            drag_row_ = row;
            return;
        }
        case panel::RowKind::kCheck: {
            if (spec.check == 2) {
                settings_.loop = !settings_.loop;
            } else if (spec.check == 0) {
                settings_.flow_box = !settings_.flow_box;
            } else {
                settings_.wrap = !settings_.wrap;
            }
            mark_changed();
            return;
        }
        case panel::RowKind::kPreset: {
            style_index_ = (style_index_ + 1) % liquid::kStyleCount;
            settings_ = liquid::style_settings(
                static_cast<liquid::Style>(style_index_), settings_.resolution);
            {
                char text[24] = {};
                std::snprintf(text, sizeof text, "%u", settings_.seed);
                seed_field_.clear();
                seed_field_.insert(text);
                seed_dirty_ = false;
            }
            mark_changed();
            return;
        }
        case panel::RowKind::kSeed: {
            // Label | LineEdit (expand) | Roll (52 px), 6 px apart.
            const float edit_w = control_w - 52.0f - 6.0f;
            const float roll_x = control_x + edit_w + 6.0f;
            if (px >= roll_x && px < roll_x + 52.0f) {
                settings_.seed = roll_seed();
                char text[24] = {};
                std::snprintf(text, sizeof text, "%u", settings_.seed);
                seed_field_.clear();
                seed_field_.insert(text);
                seed_dirty_ = false;
                mark_changed();
                return;
            }
            commit_seed();
            seed_field_.focused = true;
            name_field_.focused = false;
            seed_field_.rect = farlands::ui::Rect{control_x, y, edit_w, h};
            seed_edit_rect_ = seed_field_.rect;
            return;
        }
        case panel::RowKind::kKernel: {
            open_pick_ = (open_pick_ == 0) ? kPickNone : 0;
            return;
        }
        case panel::RowKind::kStops: {
            // All four ColorPickerButtons are always there; `ramp_stops` only decides
            // how many the ramp samples, not how many the row shows.
            const float picker_y = y + (h - 22.0f) * 0.5f;
            for (int32_t i = 0; i < 4; ++i) {
                const float bx = control_x + static_cast<float>(i) * 40.0f;
                if (px >= bx && px < bx + 34.0f && py >= picker_y &&
                    py < picker_y + 22.0f) {
                    picker_stop_ = i;
                    picker_.set_colour(
                        static_cast<uint8_t>(std::lround(settings_.ramp[i][0] * 255.0f)),
                        static_cast<uint8_t>(std::lround(settings_.ramp[i][1] * 255.0f)),
                        static_cast<uint8_t>(std::lround(settings_.ramp[i][2] * 255.0f)));
                    picker_saved_ = picker_.colour();
                    return;
                }
            }
            return;
        }
    }
}

void LiquidLabScreen::press_settings(float px, float py) {
    int32_t column = -1;
    int32_t row = -1;
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    if (!hit_row(px, py, column, row, x, y, w, h)) return;
    press_settings_row(column, row, px, py);
}

void LiquidLabScreen::press_footer(const FootWidget& widget) {
    switch (widget.kind) {
        case kPlay:
            playing_ = !playing_;
            return;
        case kStep:
            playing_ = false;
            advance_frame();
            return;
        case kRegenerate:
            changed_ = false;
            regenerate();
            return;
        case kResetStyle: {
            settings_ = liquid::style_settings(
                static_cast<liquid::Style>(style_index_), settings_.resolution);
            {
                char text[24] = {};
                std::snprintf(text, sizeof text, "%u", settings_.seed);
                seed_field_.clear();
                seed_field_.insert(text);
                seed_dirty_ = false;
            }
            mark_changed();
            return;
        }
        case kNameEdit:
            name_field_.focused = true;
            seed_field_.focused = false;
            commit_seed();
            return;
        case kSave:
            save();
            return;
        case kDelete:
            delete_selected();
            return;
        case kLoadPick:
            open_pick_ = (open_pick_ == 1) ? kPickNone : 1;
            return;
        case kLoad:
            load_selected();
            return;
        case kTargetPick:
            open_pick_ = (open_pick_ == 2) ? kPickNone : 2;
            return;
        case kLiveToggle:
            live_on_ = !live_on_;
            live_line_ = live_on_
                             ? lab::live_answer(fd::kWorldLayerWidth, strip_.width)
                             : "live: off";
            return;
        case kBind: {
            // The game's bind saves the strip under the TARGET's own name, which is the
            // file the world animator reads. V1 writes its own pair the same way.
            const std::string target = lab::kTargets[target_index_];
            const std::string pixels_path = lab::strip_path(target, "rgba");
            const std::string sidecar_path = lab::strip_path(target, "json");
            const std::vector<std::uint8_t> pixels =
                fd::strip_file(strip_, settings_.frame_time);
            const std::vector<std::uint8_t> sidecar =
                fd::sidecar_json(settings_, style_index_);
            if (fd::write_file(pixels_path, pixels) &&
                fd::write_file(sidecar_path, sidecar)) {
                live_line_ = "bound " + target + " -> user://liquids/" + target + ".json";
                name_field_.clear();
                name_field_.insert(target);
                refresh_load_list();
            } else {
                live_line_ = "bind failed: " + pixels_path;
            }
            return;
        }
        case kWorldToggle:
            world_anim_ = !world_anim_;
            world_line_ = world_anim_ ? "world: V1 samples the static layer"
                                      : "world: animator off";
            return;
        case kClose:
            close();
            return;
        case kNameLabel:
        case kLiveLabel:
        case kFootCount:
            return;
    }
}

void LiquidLabScreen::pointer(Window& window, float px, float py) {
    if (!open_) return;
    const bool down = window.mouse_down(MouseButton::kLeft);
    const bool edge = down && !left_prev_;
    // The pointer's position is the draw's hover state even while a popup owns the
    // press, so the open dropdown's rows light under it.
    hover_px_ = px;
    hover_py_ = py;

    if (picker_open()) {
        // The colour picker's popup owns the pointer while it is up: the picker
        // itself applies live (the game's color_changed marks dirty on every move),
        // then OK keeps it, Cancel restores the stop it opened with, and an outside
        // click closes keeping the live colour, as the game's popup does.
        if (picker_.pointer(px, py, down, edge)) {
            settings_.ramp[picker_stop_][0] = picker_.colour().r;
            settings_.ramp[picker_stop_][1] = picker_.colour().g;
            settings_.ramp[picker_stop_][2] = picker_.colour().b;
            // Alpha is the picker's missing fourth channel: it keeps its value.
            mark_changed();
        }
        if (edge && down) {
            if (picker_cancel_rect_.contains(px, py)) {
                settings_.ramp[picker_stop_][0] = picker_saved_.r;
                settings_.ramp[picker_stop_][1] = picker_saved_.g;
                settings_.ramp[picker_stop_][2] = picker_saved_.b;
                mark_changed();
                picker_stop_ = -1;
            } else if (picker_ok_rect_.contains(px, py) ||
                       !picker_rect_.contains(px, py)) {
                picker_stop_ = -1;
            }
        }
        left_prev_ = down;
        return;
    }
    if (open_pick_ != kPickNone) {
        if (edge && down) press_pick_item(open_pick_, px, py);
        if (!down) left_prev_ = down;
        return;
    }

    // The wheel is the caller's: vk_hud_input drains it once a frame and hands the
    // notches to scroll(), so this path must not take it a second time.

    // The row under the pointer, for the draw's hover state.
    {
        int32_t hc = -1, hr = -1;
        float hx = 0.0f, hy = 0.0f, hw = 0.0f, hh = 0.0f;
        hover_row_ = hit_row(px, py, hc, hr, hx, hy, hw, hh) ? hc * 64 + hr : -1;
    }
    // A held slider drag follows the pointer wherever it goes.
    if (down && drag_row_ >= 0 && drag_column_ >= 0) {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        if (row_rect(drag_column_, drag_row_, x, y, w, h)) {
            const ColumnRow* rows = column_rows(drag_column_);
            const ColumnRow& spec = rows[drag_row_];
            if (spec.kind == panel::RowKind::kSlider) {
                const lab::SliderRow* slider = lab::slider_at(spec.slider);
                const float control_x = x + panel::kRowLabelW + 6.0f;
                const float control_w = w - panel::kRowLabelW - 6.0f;
                if (slider != nullptr && control_w > 0.0f) {
                    const float fraction =
                        std::clamp((px - control_x) / control_w, 0.0f, 1.0f);
                    if (set_slider_value(spec.slider, panel::value_at(*slider, fraction))) {
                        mark_changed();
                    }
                }
            }
        }
    }

    if (edge && down) {
        // Topmost first: the footer, then the settings rows. The preview column and
        // the panel's own chrome take no press.
        bool handled = false;
        for (const FootWidget& widget : foot_) {
            if (widget.rect.contains(px, py)) {
                press_footer(widget);
                handled = true;
                break;
            }
        }
        if (!handled && lay_.settings.contains(px, py)) {
            press_settings(px, py);
        } else if (!handled) {
            // A press on bare panel unfocuses the fields, as a LineEdit's focus_exited.
            if (seed_field_.focused || name_field_.focused) {
                commit_seed();
                seed_field_.focused = false;
                name_field_.focused = false;
            }
            open_pick_ = kPickNone;
        }
    }
    if (!down) {
        drag_row_ = -1;
        drag_column_ = -1;
    }
    left_prev_ = down;
}

}  // namespace detail
}  // namespace vk1
