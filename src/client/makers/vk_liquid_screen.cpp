// The Liquid Texture Lab as a screen. See vk_liquid_screen.hpp.
//
// This file owns the state: opening, the settings table's reads and writes, the
// debounce and `liquid::generate`, playback, and the footer's layout. The pointer
// lives in vk_liquid_screen_input.cpp, the picture in vk_liquid_screen_draw.cpp, and
// the files in vk_liquid_screen_files.cpp; the shared helpers are
// vk_liquid_screen_internal.hpp.

#include "src/client/makers/vk_liquid_screen.hpp"

#include "core/platform.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/makers/vk_liquid_screen_internal.hpp"
#include "src/client/ui/vk_ui_font.hpp"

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

}  // namespace

LiquidLabScreen& liquid_lab_screen() {
    static LiquidLabScreen screen;
    return screen;
}

void LiquidLabScreen::open() {
    open_ = true;
    laid_out_ = false;
    hover_row_ = -1;
    drag_row_ = -1;
    drag_column_ = -1;
    left_prev_ = false;
    scroll_ = 0.0f;
    open_pick_ = kPickNone;
    picker_stop_ = -1;
    playing_ = true;
    frame_ = 0;
    accum_ = 0.0;
    draw_clock_ = -1.0;
    live_on_ = false;
    changed_ = true;
    changed_at_ = -1.0;
    seed_field_.clear();
    {
        char text[24] = {};
        std::snprintf(text, sizeof text, "%u", settings_.seed);
        seed_field_.insert(text);
    }
    seed_field_.focused = false;
    seed_dirty_ = false;
    name_field_.clear();
    name_field_.insert(lab::kDefaultName);
    name_field_.focused = false;
    refresh_load_list();
    live_line_ = "live: off";
    world_line_ = "world: animator not running";
    std::printf("[v1] liquid lab screen: open, %d+%d settings rows, %d saved strips\n",
                panel::kLeftRowCount, panel::kRightRowCount,
                static_cast<int>(load_names_.size()));
    std::fflush(stdout);
}

void LiquidLabScreen::close() {
    // The seed's LineEdit commits on focus_exited, and closing the lab is the
    // biggest focus exit there is.
    commit_seed();
    open_ = false;
    drag_row_ = -1;
    drag_column_ = -1;
    hover_row_ = -1;
    open_pick_ = kPickNone;
    picker_stop_ = -1;
    seed_field_.focused = false;
    name_field_.focused = false;
}

void LiquidLabScreen::mark_changed() {
    changed_ = true;
    changed_at_ = fd::now_seconds();
}

void LiquidLabScreen::regenerate() {
    const double started = fd::now_seconds();
    strip_ = liquid::generate(settings_);
    generate_ms_ = (fd::now_seconds() - started) * 1000.0;
    generated_ = true;
    changed_ = false;
    frame_ = 0;
    accum_ = 0.0;
    ++generated_once_;
    // The flatness readout, the game's own measure: sample at most 4096 pixels and count
    // the ones sitting exactly on the bottom/top ramp stop.
    flat_low_ = 0.0;
    flat_high_ = 0.0;
    const int32_t stops = std::clamp(settings_.ramp_stops, 2, liquid::kMaxRampStops);
    const auto ramp_byte = [&](int stop, int channel) {
        double v = std::clamp(static_cast<double>(settings_.ramp[stop][channel]), 0.0, 1.0);
        if (settings_.posterize > 1 && channel < 3) {
            v = std::round(v * (settings_.posterize - 1)) / (settings_.posterize - 1);
        }
        return static_cast<int>(std::lround(v * 255.0));
    };
    if (!strip_.pixels.empty()) {
        const std::size_t cells = strip_.pixels.size() / 4;
        const std::size_t stride = std::max<std::size_t>(1, cells / 4096);
        std::size_t total = 0, at_low = 0, at_high = 0;
        for (std::size_t i = 0; i < cells; i += stride) {
            const std::uint8_t* px = strip_.pixels.data() + i * 4;
            ++total;
            if (px[0] == ramp_byte(0, 0) && px[1] == ramp_byte(0, 1) &&
                px[2] == ramp_byte(0, 2)) {
                ++at_low;
            } else if (px[0] == ramp_byte(stops - 1, 0) &&
                       px[1] == ramp_byte(stops - 1, 1) &&
                       px[2] == ramp_byte(stops - 1, 2)) {
                ++at_high;
            }
        }
        if (total > 0) {
            flat_low_ = static_cast<double>(at_low) / total;
            flat_high_ = static_cast<double>(at_high) / total;
        }
    }
    std::printf("[v1] liquid lab screen: strip %dx%d, %d frames, digest %016llx, %.1f ms\n",
                strip_.width, strip_.frame_size, strip_.frames,
                static_cast<unsigned long long>(fd::digest_of(strip_.pixels)), generate_ms_);
    std::fflush(stdout);
}

void LiquidLabScreen::advance_frame() {
    if (!generated_ || strip_.frames <= 0) return;
    // The game's own wrap: a looping strip's last frame IS the first frame's image, so the
    // frame after it is index 1 (`liquid_texture_lab_generate.cpp` advance).
    int32_t next = frame_ + 1;
    if (next >= strip_.frames) next = (strip_.looped && strip_.frames > 1) ? 1 : 0;
    frame_ = next;
}

std::uint32_t LiquidLabScreen::roll_seed() {
    if (roll_state_ == 0) {
        roll_state_ = static_cast<std::uint32_t>(fd::now_seconds() * 1000000.0);
        if (roll_state_ == 0) roll_state_ = 0x2545F491u;
    }
    roll_state_ = roll_state_ * 1664525u + 1013904223u;
    return roll_state_ & 0x7FFFFFFFu;
}

double LiquidLabScreen::slider_value(int32_t index) const {
    switch (index) {
        case 0: return settings_.resolution;
        case 1: return settings_.frames;
        case 2: return settings_.frame_time;
        case 3: return settings_.interpolate;
        case 4: return settings_.warmup_steps;
        case 5: return settings_.steps_per_frame;
        case 6: return settings_.shift_rows;
        case 7: return settings_.shift_period;
        case 8: return settings_.loop_window;
        case 9: return settings_.surface_divisor;
        case 10: return settings_.flow_coupling;
        case 11: return settings_.flow_gain;
        case 12: return settings_.surge_decay;
        case 13: return settings_.excite_chance;
        case 14: return settings_.excite_strength;
        case 15: return settings_.warp_shift;
        case 16: return settings_.field_scale;
        case 17: return settings_.ramp_curve;
        case 18: return settings_.grain;
        case 19: return settings_.ramp_stops;
        case 20: return settings_.posterize;
        default: return 0.0;
    }
}

bool LiquidLabScreen::set_slider_value(int32_t index, double value) {
    switch (index) {
        case 0: settings_.resolution = static_cast<int>(value); break;
        case 1: settings_.frames = static_cast<int>(value); break;
        case 2: settings_.frame_time = static_cast<int>(value); break;
        case 3: settings_.interpolate = static_cast<int>(value); break;
        case 4: settings_.warmup_steps = static_cast<int>(value); break;
        case 5: settings_.steps_per_frame = static_cast<int>(value); break;
        case 6: settings_.shift_rows = static_cast<int>(value); break;
        case 7: settings_.shift_period = static_cast<int>(value); break;
        case 8: settings_.loop_window = static_cast<int>(value); break;
        case 9: settings_.surface_divisor = static_cast<float>(value); break;
        case 10: settings_.flow_coupling = static_cast<float>(value); break;
        case 11: settings_.flow_gain = static_cast<float>(value); break;
        case 12: settings_.surge_decay = static_cast<float>(value); break;
        case 13: settings_.excite_chance = static_cast<float>(value); break;
        case 14: settings_.excite_strength = static_cast<float>(value); break;
        case 15: settings_.warp_shift = static_cast<float>(value); break;
        case 16: settings_.field_scale = static_cast<float>(value); break;
        case 17: settings_.ramp_curve = static_cast<float>(value); break;
        case 18: settings_.grain = static_cast<float>(value); break;
        case 19: settings_.ramp_stops = static_cast<int>(value); break;
        case 20: settings_.posterize = static_cast<int>(value); break;
        default: return false;
    }
    return true;
}

const LiquidLabScreen::ColumnRow* LiquidLabScreen::column_rows(int32_t column) {
    return column == 0 ? panel::kLeftRows : panel::kRightRows;
}

int32_t LiquidLabScreen::column_count(int32_t column) {
    return column == 0 ? panel::kLeftRowCount : panel::kRightRowCount;
}

void LiquidLabScreen::layout(VkExtent2D extent) {
    lay_ = panel::layout_of(static_cast<float>(extent.width),
                            static_cast<float>(extent.height));
    laid_out_ = true;
    // The scroll range: the taller column's content less the viewport.
    const float most = std::max(0.0f, lay_.column_content_h - lay_.settings.h);
    scroll_ = std::clamp(scroll_, 0.0f, most);
    // The colour picker's popup: the shared 340x478 control centred in the window,
    // OK/Cancel centred under it. Fixed pixels, as the makers' picker is.
    constexpr float kPopupH = ColourPicker::kHeight + 8.0f + panel::kButtonH + 8.0f;
    const float pw = ColourPicker::kWidth;
    const float ph = kPopupH;
    const float pop_x = (static_cast<float>(extent.width) - pw) * 0.5f;
    const float pop_y = (static_cast<float>(extent.height) - ph) * 0.5f;
    picker_rect_ = farlands::ui::Rect{pop_x, pop_y, pw, ColourPicker::kHeight};
    const float btn_w = 64.0f;
    const float btn_y = pop_y + ColourPicker::kHeight + 8.0f;
    picker_ok_rect_ = farlands::ui::Rect{pop_x + (pw - 2.0f * btn_w - 6.0f) * 0.5f, btn_y,
                                         btn_w, panel::kButtonH};
    picker_cancel_rect_ =
        farlands::ui::Rect{picker_ok_rect_.x + btn_w + 6.0f, btn_y, btn_w, panel::kButtonH};
}

bool LiquidLabScreen::row_rect(int32_t column, int32_t index, float& x, float& y, float& w,
                               float& h) const {
    if (!laid_out_ || column < 0 || column > 1) return false;
    const ColumnRow* rows = column_rows(column);
    const int32_t count = column_count(column);
    if (index < 0 || index >= count) return false;
    const panel::Placement cell =
        panel::column_row_rect(lay_.column_x[column], lay_.column_w, rows, count, index);
    const float top = lay_.settings.y;
    const float bottom = lay_.settings.y + lay_.settings.h;
    y = top + cell.y - scroll_;
    // A row wholly outside the viewport is clipped by the ScrollContainer; one that
    // straddles the edge is clipped too, so only rows fully inside answer a press.
    // (The batch has no scissor, so a half row would stand on the viewport's edge.)
    if (y < top || y + cell.h > bottom) return false;
    x = cell.x;
    w = cell.w;
    h = cell.h;
    return true;
}

void LiquidLabScreen::layout_footer(UiRenderer* ui) {
    foot_.clear();
    foot_.reserve(static_cast<std::size_t>(kFootCount));
    // Text metrics for the auto-sized buttons: the same scale the draw uses for the
    // footer's 13 px labels. `ui` may be null in the headless demo; then a flat
    // per-character estimate stands in.
    const float text_scale = hud_detail::font_scale(13.0f);
    const auto text_w = [ui, text_scale](const char* s) {
        float w = 0.0f;
        if (ui != nullptr) {
            w = static_cast<float>(text_width(ui->font(), s)) * text_scale;
        } else {
            for (const char* p = s; p != nullptr && *p != '\0'; ++p) w += 7.0f;
        }
        return w;
    };
    // Godot's Button is its label plus the stylebox's content margins and the art's
    // border; ~14 px of chrome either side reads right beside the pickers.
    const auto button_w = [&](const char* label) {
        return std::max(34.0f, text_w(label) + 14.0f);
    };
    float x = lay_.footer.x;
    const float y = lay_.footer.y;
    const float h = lay_.footer.h;
    const auto add = [&](FootKind kind, const char* label) {
        FootWidget w;
        w.kind = kind;
        w.rect = farlands::ui::Rect{x, y, button_w(label), h};
        foot_.push_back(w);
        x += w.rect.w + 6.0f;
    };
    add(kPlay, playing_ ? "Pause" : "Play");
    add(kStep, "Step");
    add(kRegenerate, "Regenerate");
    add(kResetStyle, "Reset style");
    // The "Name" label and its field.
    {
        FootWidget w;
        w.kind = kNameLabel;
        w.rect = farlands::ui::Rect{x, y + (h - 14.0f) * 0.5f, text_w("Name"), 14.0f};
        foot_.push_back(w);
        x += w.rect.w + 6.0f;
    }
    {
        const float w = std::max(110.0f, text_w(name_field_.text.c_str()) + 16.0f);
        FootWidget widget;
        widget.kind = kNameEdit;
        widget.rect = farlands::ui::Rect{x, y + (h - panel::kEditH) * 0.5f, w, panel::kEditH};
        foot_.push_back(widget);
        name_edit_rect_ = widget.rect;
        x += w + 6.0f;
    }
    add(kSave, "Save");
    add(kDelete, "Delete");
    // The load picker: at least 130 px, as wide as its longest item plus the arrow.
    {
        float widest = text_w("Load");
        for (const std::string& name : load_names_) {
            widest = std::max(widest, text_w(name.c_str()));
        }
        const float w = std::max(130.0f, widest + 22.0f);
        FootWidget widget;
        widget.kind = kLoadPick;
        widget.rect = farlands::ui::Rect{x, y + (h - panel::kEditH) * 0.5f, w, panel::kEditH};
        foot_.push_back(widget);
        load_pick_rect_ = widget.rect;
        x += w + 6.0f;
    }
    add(kLoad, "Load");
    {
        FootWidget w;
        w.kind = kLiveLabel;
        w.rect = farlands::ui::Rect{x, y + (h - 14.0f) * 0.5f, text_w("Live onto"), 14.0f};
        foot_.push_back(w);
        x += w.rect.w + 6.0f;
    }
    {
        float widest = 0.0f;
        for (const char* target : lab::kTargets) widest = std::max(widest, text_w(target));
        const float w = std::max(56.0f, widest + 22.0f);
        FootWidget widget;
        widget.kind = kTargetPick;
        widget.index = target_index_;
        widget.rect = farlands::ui::Rect{x, y + (h - panel::kEditH) * 0.5f, w, panel::kEditH};
        foot_.push_back(widget);
        target_pick_rect_ = widget.rect;
        x += w + 6.0f;
    }
    add(kLiveToggle, "Live");
    add(kBind, "Bind to world");
    add(kWorldToggle, "World anim");
    add(kClose, "Close");
}

}  // namespace detail
}  // namespace vk1
