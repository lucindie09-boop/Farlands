// The Liquid Texture Lab as a screen. See vk_liquid_screen.hpp.
//
// The panel is `ui/liquid_lab_panel.hpp`'s arithmetic and the rows are
// `render/liquid_lab_state.hpp`'s table, so nothing here decides where a row sits or what it
// can hold: this file turns a press into a setting, a setting into a generated strip, and the
// strip into the three previews and the eight thumbnails. The strip's own Save (the `.rgba` the
// animator reads and the `.json` sidecar) is the headless demo's file shape, written here
// through the platform so a windowed run lands in its own `user://`.

#include "tools/vk/vk_liquid_screen.hpp"

#include "core/platform.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_platform.hpp"
#include "tools/vk/vk_widgets.hpp"
#include "tools/vk/vk_window.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace lab = VoxelEngine::liquid_lab;
namespace liquid = VoxelEngine::liquid;
namespace panel = farlands::ui::liquid_lab_panel;

// The page's own box, in atlas units: the game's panel is a 640 x 360 column pair.
constexpr float kPageW = 640.0f;
constexpr float kPageH = 360.0f;
// The live push's own layer: the world samples one 16 px row of the liquid atlas.
constexpr int32_t kWorldLayerWidth = 16;

std::uint64_t digest_of(const std::vector<std::uint8_t>& bytes) {
    std::uint64_t hash = 1469598103934665603ull;
    for (const std::uint8_t byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}

// `user://` becomes a real path: V1's own host when one is installed (a windowed run), and
// the plain `user/` a headless demo uses when it is not.
std::string real_path(const std::string& path) {
    const std::string prefix = "user://";
    if (path.rfind(prefix, 0) != 0) return path;
    std::string resolved;
    if (VkPlatform* host = VkPlatform::installed(); host != nullptr) {
        resolved = host->resolve("user://");
    }
    if (resolved.empty()) resolved = "user/";
    if (resolved.back() != '/' && resolved.back() != '\\') resolved += '/';
    return resolved + path.substr(prefix.size());
}

bool write_file(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    const std::string real = real_path(path);
    std::error_code code;
    const std::filesystem::path parent = std::filesystem::path(real).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, code);
    std::ofstream out(real, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

// The strip file the animator reads: the header `vk_liquid.cpp` writes, then the RGBA pixels.
std::vector<std::uint8_t> strip_file(const liquid::Strip& strip, int32_t frame_time) {
    std::vector<std::uint8_t> out;
    const auto put32 = [&out](std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) {
            out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFu));
        }
    };
    for (const char c : std::string("FARLLIQ1")) out.push_back(static_cast<std::uint8_t>(c));
    put32(1);
    put32(static_cast<std::uint32_t>(strip.width));
    put32(static_cast<std::uint32_t>(strip.frames));
    put32(strip.looped ? 1u : 0u);
    // The hold, then the frame time: the animator's hold is the strip's own frame time, which is
    // what `vk_liquid.cpp` writes after `set_hold_ticks(settings.frame_time)`.
    put32(static_cast<std::uint32_t>(frame_time));
    put32(static_cast<std::uint32_t>(frame_time));
    out.insert(out.end(), strip.pixels.begin(), strip.pixels.end());
    return out;
}

// The sidecar, in the game's own shape: one key a row, the seed and the switches beside them.
std::vector<std::uint8_t> sidecar_json(const liquid::Settings& s) {
    const auto number = [](double value) {
        char text[32] = {};
        std::snprintf(text, sizeof text, "%.4g", value);
        return std::string(text);
    };
    std::string out = "{\n";
    out += "  \"resolution\": " + std::to_string(s.resolution) + ",\n";
    out += "  \"frames\": " + std::to_string(s.frames) + ",\n";
    out += "  \"frame_time\": " + std::to_string(s.frame_time) + ",\n";
    out += "  \"interpolate\": " + std::to_string(s.interpolate) + ",\n";
    out += "  \"warmup_steps\": " + std::to_string(s.warmup_steps) + ",\n";
    out += "  \"steps_per_frame\": " + std::to_string(s.steps_per_frame) + ",\n";
    out += "  \"shift_rows\": " + std::to_string(s.shift_rows) + ",\n";
    out += "  \"shift_period\": " + std::to_string(s.shift_period) + ",\n";
    out += "  \"loop_window\": " + std::to_string(s.loop_window) + ",\n";
    out += "  \"surface_divisor\": " + number(s.surface_divisor) + ",\n";
    out += "  \"flow_coupling\": " + number(s.flow_coupling) + ",\n";
    out += "  \"flow_gain\": " + number(s.flow_gain) + ",\n";
    out += "  \"surge_decay\": " + number(s.surge_decay) + ",\n";
    out += "  \"excite_chance\": " + number(s.excite_chance) + ",\n";
    out += "  \"excite_strength\": " + number(s.excite_strength) + ",\n";
    out += "  \"warp_shift\": " + number(s.warp_shift) + ",\n";
    out += "  \"field_scale\": " + number(s.field_scale) + ",\n";
    out += "  \"ramp_curve\": " + number(s.ramp_curve) + ",\n";
    out += "  \"grain\": " + number(s.grain) + ",\n";
    out += "  \"ramp_stops\": " + std::to_string(s.ramp_stops) + ",\n";
    out += "  \"posterize\": " + std::to_string(s.posterize) + ",\n";
    out += "  \"seed\": " + std::to_string(s.seed) + ",\n";
    out += std::string("  \"kernel\": \"") + liquid::kernel_name(s.kernel) + "\",\n";
    out += std::string("  \"flow_box\": ") + (s.flow_box ? "true" : "false") + ",\n";
    out += std::string("  \"wrap\": ") + (s.wrap ? "true" : "false") + ",\n";
    out += std::string("  \"loop\": ") + (s.loop ? "true" : "false") + "\n";
    out += "}\n";
    return std::vector<std::uint8_t>(out.begin(), out.end());
}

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
    left_prev_ = false;
    scroll_ = 0.0f;
    // A screen that opens is a screen that generates once, at once: the preview column is the
    // panel's whole point and an empty one is not a lab.
    changed_ = true;
    changed_at_ = -1.0;
    std::printf("[v1] liquid lab screen: %d rows (%d sliders, %d checks, %d options), name '%s' "
                "(V1 has no text field here)\n",
                static_cast<int>(kRowItems), static_cast<int>(kSliderRows),
                static_cast<int>(kCheckRows), static_cast<int>(kOptionRows), lab::kDefaultName);
    std::fflush(stdout);
}

void LiquidLabScreen::close() {
    open_ = false;
    drag_row_ = -1;
    hover_row_ = -1;
}

void LiquidLabScreen::mark_changed() {
    changed_ = true;
    changed_at_ = farlands::active_platform().monotonic_seconds();
}

std::uint32_t LiquidLabScreen::roll_seed() {
    // A counter that starts from the clock, so two runs do not roll the same strip, and moves
    // every press: the game asks `randi()`, and this needs no global random state.
    if (roll_state_ == 0) {
        roll_state_ = static_cast<std::uint32_t>(
            farlands::active_platform().monotonic_seconds() * 1000000.0);
        if (roll_state_ == 0) roll_state_ = 0x2545F491u;
    }
    roll_state_ = roll_state_ * 1664525u + 1013904223u;
    return roll_state_ & 0x7FFFFFFFu;
}

void LiquidLabScreen::regenerate() {
    strip_ = liquid::generate(settings_);
    generated_ = true;
    changed_ = false;
    ++generated_once_;
    std::printf("[v1] liquid lab screen: strip %dx%d, %d frames, digest %016llx\n", strip_.width,
                strip_.frame_size, strip_.frames,
                static_cast<unsigned long long>(digest_of(strip_.pixels)));
    std::fflush(stdout);
}

// The row's setting, by the table's own index: the slider table's order, so a row and its
// field cannot drift apart.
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

void LiquidLabScreen::layout(VkExtent2D extent, float scale) {
    // The page is 640 x 360 units; a window that cannot hold that at the HUD's scale gets a
    // smaller page, because a plate wider than the screen is a screen nobody can read.
    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    const float fit_w = extent.width > 0 ? width * 0.96f / kPageW : 0.0f;
    const float fit_h = extent.height > 0 ? height * 0.92f / kPageH : 0.0f;
    const float page = std::max(0.5f, std::min(scale, std::min(fit_w, fit_h)));
    const float w = kPageW * page;
    const float h = kPageH * page;
    boxes_.panel.x = (static_cast<float>(extent.width) - w) * 0.5f;
    boxes_.panel.y = (static_cast<float>(extent.height) - h) * 0.5f;
    boxes_.panel.w = w;
    boxes_.panel.h = h;
    const panel::Layout placed =
        panel::layout_of(boxes_.panel.x, boxes_.panel.y, w, h, page);
    boxes_.rows = farlands::ui::Rect{placed.rows.x, placed.rows.y, placed.rows.w, placed.rows.h};
    boxes_.pitch = placed.row_pitch;
    boxes_.label_w = placed.label_w;
    for (int32_t i = 0; i < panel::kPreviewCount; ++i) {
        boxes_.previews[i] = farlands::ui::Rect{placed.previews[i].x, placed.previews[i].y,
                                                placed.previews[i].w, placed.previews[i].h};
    }
    for (int32_t i = 0; i < lab::kThumbnails; ++i) {
        boxes_.thumbs[i] = farlands::ui::Rect{placed.thumbs[i].x, placed.thumbs[i].y,
                                              placed.thumbs[i].w, placed.thumbs[i].h};
    }
    laid_out_ = true;
}

bool LiquidLabScreen::row_rect(int32_t item, float& x, float& y, float& w, float& h) const {
    if (!laid_out_ || item < 0 || item >= kRowItems) return false;
    x = boxes_.rows.x;
    y = boxes_.rows.y + (static_cast<float>(item) - scroll_) * boxes_.pitch;
    w = boxes_.rows.w;
    h = boxes_.pitch * 0.92f;
    // A row wholly outside the column is not drawn and not answered: the batch has no
    // scissor, so a half row would stand on the plate's own edge.
    if (y < boxes_.rows.y - 1.0f || y + h > boxes_.rows.y + boxes_.rows.h + 1.0f) return false;
    return true;
}

int32_t LiquidLabScreen::row_at(float px, float py) const {
    if (!laid_out_ || boxes_.rows.w <= 0.0f || boxes_.pitch <= 0.0f) return -1;
    if (!boxes_.rows.contains(px, py)) return -1;
    const int32_t offset = static_cast<int32_t>((py - boxes_.rows.y) / boxes_.pitch);
    const int32_t item = offset + static_cast<int32_t>(scroll_ + 0.5f);
    if (item < 0 || item >= kRowItems) return -1;
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    if (!row_rect(item, x, y, w, h)) return -1;
    return item;
}

void LiquidLabScreen::press_row(int32_t item, float px) {
    if (item < 0 || item >= kRowItems) return;
    if (item < kSliderRows) {
        const lab::SliderRow* row = lab::slider_at(item);
        if (row == nullptr) return;
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        if (!row_rect(item, x, y, w, h) || w <= 0.0f) return;
        const float fraction = std::clamp((px - x) / w, 0.0f, 1.0f);
        if (set_slider_value(item, panel::value_at(*row, fraction))) mark_changed();
        drag_row_ = item;
        return;
    }
    int32_t index = item - kSliderRows;
    if (index < lab::kCheckCount) {
        if (index == 0) {
            settings_.flow_box = !settings_.flow_box;
        } else {
            settings_.wrap = !settings_.wrap;
        }
        std::printf("[v1] liquid lab screen: %s %s\n", lab::kChecks[index].key,
                    (index == 0 ? settings_.flow_box : settings_.wrap) ? "on" : "off");
        mark_changed();
        return;
    }
    index -= lab::kCheckCount;
    if (index < lab::kLoopCheckCount) {
        settings_.loop = !settings_.loop;
        std::printf("[v1] liquid lab screen: loop %s\n", settings_.loop ? "on" : "off");
        mark_changed();
        return;
    }
    index -= lab::kLoopCheckCount;
    if (index < kOptionRows) {
        if (index == 0) {
            settings_.kernel = static_cast<liquid::Kernel>(
                (static_cast<int32_t>(settings_.kernel) + 1) % liquid::kKernelCount);
            std::printf("[v1] liquid lab screen: kernel %s\n",
                        liquid::kernel_name(settings_.kernel));
        } else if (index == 1) {
            style_index_ = (style_index_ + 1) % liquid::kStyleCount;
            settings_ = liquid::style_settings(static_cast<liquid::Style>(style_index_),
                                               settings_.resolution);
            std::printf("[v1] liquid lab screen: style %s\n",
                        liquid::style_name(static_cast<liquid::Style>(style_index_)));
        } else {
            target_index_ = (target_index_ + 1) % lab::kTargetCount;
            std::printf("[v1] liquid lab screen: target %s (V1 has no Bind)\n",
                        lab::kTargets[target_index_]);
        }
        mark_changed();
        return;
    }
    index -= kOptionRows;
    // The five actions: the name, Roll, Save, Live, Close. Roll stands beside the name because
    // the game puts it beside the seed field the name stands in for.
    if (index == 0) {
        std::printf("[v1] liquid lab screen: the strip saves as '%s'\n", lab::kDefaultName);
        return;
    }
    if (index == 1) {
        settings_.seed = roll_seed();
        std::printf("[v1] liquid lab screen: roll seed %u\n", settings_.seed);
        std::fflush(stdout);
        mark_changed();
        return;
    }
    if (index == 2) {
        save();
        return;
    }
    if (index == 3) {
        const std::string answer = lab::live_answer(kWorldLayerWidth, strip_.width);
        std::snprintf(live_line_, sizeof live_line_, "%s", answer.c_str());
        std::printf("[v1] liquid lab screen: %s\n", answer.c_str());
        std::fflush(stdout);
        return;
    }
    close();
}

void LiquidLabScreen::scroll(double notches) {
    if (!open_ || notches == 0.0 || !laid_out_ || boxes_.pitch <= 0.0f) return;
    const float visible = boxes_.rows.h / boxes_.pitch;
    const float most = std::max(0.0f, static_cast<float>(kRowItems) - visible);
    // Three rows a notch, the game's own step.
    scroll_ = std::clamp(scroll_ - static_cast<float>(notches) * 3.0f, 0.0f, most);
}

void LiquidLabScreen::pointer(Window& window, float px, float py) {
    if (!open_) return;
    scroll(window.take_wheel());
    hover_row_ = row_at(px, py);
    const bool down = window.mouse_down(MouseButton::kLeft);
    if (down && !left_prev_) {
        press_row(hover_row_, px);
    } else if (down && drag_row_ >= 0 && drag_row_ < kSliderRows) {
        const lab::SliderRow* row = lab::slider_at(drag_row_);
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        if (row != nullptr && row_rect(drag_row_, x, y, w, h) && w > 0.0f) {
            const float fraction = std::clamp((px - x) / w, 0.0f, 1.0f);
            if (set_slider_value(drag_row_, panel::value_at(*row, fraction))) mark_changed();
        }
    }
    if (!down) drag_row_ = -1;
    left_prev_ = down;
}

// The value a row prints beside its label, in the row's own decimals.
void LiquidLabScreen::save() {
    if (!generated_) regenerate();
    const std::string base = lab::save_base("");
    const std::string pixels_path = lab::strip_path(base, "rgba");
    const std::string sidecar_path = lab::strip_path(base, "json");
    const std::vector<std::uint8_t> pixels = strip_file(strip_, settings_.frame_time);
    const std::vector<std::uint8_t> sidecar = sidecar_json(settings_);
    if (!write_file(pixels_path, pixels) || !write_file(sidecar_path, sidecar)) {
        std::printf("[v1] liquid lab screen: cannot save %s\n", pixels_path.c_str());
        std::fflush(stdout);
        return;
    }
    std::printf("[v1] liquid lab screen: saved %s (%zu bytes) and %s (%zu bytes)\n",
                pixels_path.c_str(), pixels.size(), sidecar_path.c_str(), sidecar.size());
    std::fflush(stdout);
}

int LiquidLabScreen::demo() {
    layout(VkExtent2D{1152, 648}, 2.0f);
    std::printf("[v1] liquid lab screen: %d rows, panel %.0fx%.0f at %.0f,%.0f, rows column "
                "%.0fx%.0f, pitch %.0f, label %.0f\n",
                static_cast<int>(kRowItems), static_cast<double>(boxes_.panel.w),
                static_cast<double>(boxes_.panel.h), static_cast<double>(boxes_.panel.x),
                static_cast<double>(boxes_.panel.y), static_cast<double>(boxes_.rows.w),
                static_cast<double>(boxes_.rows.h), static_cast<double>(boxes_.pitch),
                static_cast<double>(boxes_.label_w));
    for (int32_t i = 0; i < panel::kPreviewCount; ++i) {
        std::printf("[v1] liquid lab screen: preview '%s' %.0fx%.0f at %.0f,%.0f\n",
                    panel::kCaptions[i], static_cast<double>(boxes_.previews[i].w),
                    static_cast<double>(boxes_.previews[i].h),
                    static_cast<double>(boxes_.previews[i].x),
                    static_cast<double>(boxes_.previews[i].y));
    }
    settings_ = liquid::style_settings(liquid::Style::Water, 16);
    regenerate();
    const int32_t after_last = lab::next_frame(strip_.frames - 1, strip_.frames, strip_.looped);
    std::printf("[v1] liquid lab screen: after frame %d comes %d, thumbnails %d\n",
                strip_.frames - 1, after_last, static_cast<int>(lab::kThumbnails));
    save();
    std::printf("[v1] liquid lab screen: %s\n",
                lab::live_answer(kWorldLayerWidth, strip_.width).c_str());
    std::fflush(stdout);
    return 0;
}

int run_liquid_lab_screen_demo() {
    return liquid_lab_screen().demo();
}

}  // namespace detail
}  // namespace vk1
