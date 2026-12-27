// The F3 screen and the FPS counter. See vk_hud.hpp for the readings and
// `ui/debug_screen.hpp` for the panel's order and words.

#include "src/client/app/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/base/vk_window.hpp"

#include "core/chunk_coords.hpp"
#include "core/shard_lock.hpp"
#include "ui/debug_mobs_page.hpp"
#include "ui/debug_report_page.hpp"
#include "ui/debug_screen.hpp"

#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

namespace {

using namespace hud_detail;

// The game's own two colours for the screen: a warm heading over cooler rows. V1 keeps its
// warm heading where Godot uses its own grey; the rows stay white and shadowed.
constexpr UiColour kHeadingColour{255, 220, 90, 255};

// The panel's text at one scale: a shadow under every glyph, left-aligned at x or right-aligned
// to an edge, as the column asks.
struct DebugText {
    UiRenderer* ui = nullptr;
    float scale = 0.0f;

    void left(float x, float y, const std::string& text, UiColour colour) const {
        ui->add_text(x + scale, y + scale, text, kShadowColour, scale);
        ui->add_text(x, y, text, colour, scale);
    }
    void right(float right_x, float y, const std::string& text, UiColour colour) const {
        const float width = static_cast<float>(text_width(ui->font(), text.c_str())) * scale;
        left(right_x - width, y, text, colour);
    }
};

// One section: its heading, then one row a line, the way the game stacks them (a VBox with 0
// separation). `x` is the left edge, or the right edge when `right_aligned`. Returns the y just
// past the last line.
float draw_section(const DebugText& text, float x, float y, float pitch, bool right_aligned,
                   farlands::ui::debug_screen::Section section, const std::string* values) {
    namespace ds = farlands::ui::debug_screen;
    const auto put = [&](float at, const std::string& line, UiColour colour) {
        if (right_aligned) {
            text.right(x, at, line, colour);
        } else {
            text.left(x, at, line, colour);
        }
    };
    put(y, ds::section_name(section), kHeadingColour);
    y += pitch;
    for (int32_t row = 0; row < ds::row_count(section); ++row) {
        put(y, ds::format_row(ds::row_label(section, row), values[row]), kNameColour);
        y += pitch;
    }
    return y;
}

// `512 / 8192 MB (6%)`, or the used figure alone when the total is unknown (the game's
// `format_memory` / `vram_reading` rule).
void format_pair(double used_mb, double total_mb, int32_t used_whole, char* out, std::size_t size) {
    if (total_mb > 0.0) {
        const int32_t total_whole = static_cast<int32_t>(std::llround(total_mb));
        const int32_t percent =
            total_whole > 0 ? static_cast<int32_t>(std::llround(100.0 * used_mb / total_mb)) : 0;
        std::snprintf(out, size, "%d / %d MB (%d%%)", used_whole, total_whole, percent);
    } else {
        std::snprintf(out, size, "%d MB", used_whole);
    }
}

// The P page: the report replaces the whole readout (`debug_screen_report.cpp`). Its columns are
// the game's two fixed halves: the report left-aligned from the left margin, and the crowd's
// rows mirrored at the right wall.
void draw_report_page(const DebugText& text, const farlands::ui::debug_screen::ReportPlacement& place,
                      const farlands::ui::debug_report::Readings& report,
                      const farlands::ui::debug_mobs::Readings& mobs, bool mobs_on) {
    namespace ds = farlands::ui::debug_screen;
    const float pitch = place.line_pitch;
    float y = place.top_y;
    text.left(place.left_x, y, "REPORT", kHeadingColour);
    y += pitch;
    for (int32_t row = 0; row < farlands::ui::debug_report::kRowCount; ++row) {
        text.left(place.left_x, y,
                  ds::format_row(farlands::ui::debug_report::row_label(row),
                                 farlands::ui::debug_report::row_value(row, report)),
                  kNameColour);
        y += pitch;
    }
    // The GPU pass split, one row a pass the frame's timestamps named, under the
    // fixed rows: the same `Label: value` shape, ending where the passes do.
    for (int32_t row = 0; row < farlands::ui::debug_report::kMaxPassRows; ++row) {
        const char* label = farlands::ui::debug_report::pass_label(row, report);
        if (label[0] == '\0') {
            break;
        }
        text.left(place.left_x, y,
                  ds::format_row(label, farlands::ui::debug_report::pass_value(row, report)),
                  kNameColour);
        y += pitch;
    }
    if (!mobs_on) {
        return;
    }
    float right_y = place.top_y;
    text.right(place.right_x, right_y, "MOBS", kHeadingColour);
    right_y += pitch;
    for (int32_t row = 0; row < farlands::ui::debug_mobs::kRowCount; ++row) {
        text.right(place.right_x, right_y,
                   ds::format_row_mirrored(farlands::ui::debug_mobs::row_label(row),
                                           farlands::ui::debug_mobs::row_value(row, mobs)),
                   kNameColour);
        right_y += pitch;
    }
    // One row a body under the totals, in spawn order, up to the page's own eight: the crowd
    // past that prints its totals only, so the column never reaches the hotbar. A row the run
    // did not fill is skipped rather than drawn as a dash.
    for (int32_t i = 0; i < mobs.body_rows && i < farlands::ui::debug_mobs::kMaxBodyRows; ++i) {
        const std::string value = farlands::ui::debug_mobs::body_row_value(i, mobs);
        if (value.empty()) {
            continue;
        }
        text.right(place.right_x, right_y,
                   ds::format_row_mirrored(farlands::ui::debug_mobs::body_row_label(i), value),
                   kNameColour);
        right_y += pitch;
    }
}

} // namespace

void HudEffects::frame_tick(double dt) {
    // The window is the interval the settings row gives (0.25 s by default). A first frame, a
    // pinned clock or a zero step contributes nothing rather than dividing by it.
    if (!(dt > 0.0)) {
        return;
    }
    // The hurt edge's beat runs on the frame clock, not on the FPS window: a slow frame must
    // not freeze the pulse at whatever it was on.
    hurt_.seconds += dt;
    icon_throw_.advance(dt);
    // The brief-40 clocks: the compass's ten-a-second poll and the shards still in the air.
    update_compass(dt);
    // The title's two clocks: the plate's wind and the cover's lattice.
    hud_->launcher_.advance(dt);
    fps_.seconds += dt;
    ++fps_.frames;
    if (fps_.interval <= 0.0 || fps_.seconds < fps_.interval) {
        return;
    }
    fps_.value = static_cast<int32_t>(
        std::llround(static_cast<double>(fps_.frames) / fps_.seconds));
    fps_.frames = 0;
    fps_.seconds = 0.0;
}

void HudEffects::handle_debug_key(Window* window) {
    if (window == nullptr) {
        return;
    }
    // The window's F3, or the one `--press F3` holds: the panel is opened by a key the window
    // reads directly, so the virtual key has to reach the same test or the flag is a no-op.
    const bool down = window->key_down(Key::kF3) || hud_->input_.virtual_key_down(Key::kF3);
    // Gameplay only: the game's debug screen toggles with the mouse captured and leaves the key
    // to whatever is open otherwise (`debug_screen.cpp:74-97`). The edge is tracked either way so
    // a key held while a page is up cannot read as a new press when it closes.
    if (down && !debug_key_down_ && window->cursor_captured()) {
        debug_open_ = !debug_open_;
        // The report is a page of this screen, not a window of its own: it closes with F3
        // (`debug_screen.cpp:157-160`), so the next open starts on the columns again.
        if (!debug_open_) {
            debug_report_on_ = false;
        }
        std::printf("[v1] debug: panel %s\n", debug_open_ ? "open" : "closed");
        std::fflush(stdout);
    }
    debug_key_down_ = down;

    // The keys' edges are tracked every frame, like F3's own: a press that lands while a
    // screen owns the keyboard must not read as a new one when the screen closes.
    const auto edge_of = [window, this](Key key, bool& prev) {
        const bool is_down = window->key_down(key) || hud_->input_.virtual_key_down(key);
        const bool pressed = is_down && !prev;
        prev = is_down;
        return pressed;
    };
    const bool p_pressed = edge_of(Key::kP, debug_marks_.p_down);
    const bool b_pressed = edge_of(Key::kB, debug_marks_.b_down);
    const bool h_pressed = edge_of(Key::kH, debug_marks_.h_down);

    // P is the report's page key only while this screen is up, and toggles only with the
    // mouse captured; the press is the screen's either way (`debug_screen.cpp:78-90`).
    if (p_pressed && debug_open_ && window->cursor_captured()) {
        debug_report_on_ = !debug_report_on_;
        std::printf("[v1] debug: report page %s\n", debug_report_on_ ? "open" : "closed");
        std::fflush(stdout);
    }

    // F3+B and F3+H: the overlay tools' combos. The bare keys do nothing -- B is the pose
    // adjuster's mode key and H is unbound -- so the debug key must be held AND the mouse
    // captured at the press (`chunk_borders.cpp:54-60`, `hitbox_overlay.cpp:52-54`).
    if (down && window->cursor_captured()) {
        if (b_pressed) {
            debug_marks_.borders = !debug_marks_.borders;
            std::printf("[v1] debug: chunk borders %s\n", debug_marks_.borders ? "on" : "off");
            std::fflush(stdout);
        }
        if (h_pressed) {
            debug_marks_.hitboxes = !debug_marks_.hitboxes;
            std::printf("[v1] debug: hitboxes %s\n", debug_marks_.hitboxes ? "on" : "off");
            std::fflush(stdout);
        }
    }
}

void HudEffects::draw_fps_counter(VkExtent2D extent) {
    if (!hud_->ui_.font_ready() || extent.width == 0) {
        return;
    }
    const float text_scale = hud_->scale_ * hud_detail::font_scale(hud_detail::kFpsFontUnits);
    // The game's own words (`FpsCounter::_process`: "FPS: " then the count) in the game's own
    // place: `Main.tscn` puts the label's box on the frame's top-left corner, left aligned, so
    // the readout's first line starts on the corner at every scale.
    const std::string text = "FPS: " + std::to_string(fps_.value);
    const float x = 0.0f;
    const float y = 0.0f;
    // A shadow first, so the counter reads on a bright sky the same way the item name does.
    hud_->ui_.add_text(x + text_scale, y + text_scale, text, kShadowColour, text_scale);
    hud_->ui_.add_text(x, y, text, kNameColour, text_scale);
}

void HudEffects::draw_debug_panel(VkExtent2D extent) {
    if (!hud_->ui_.font_ready() || extent.width == 0 || extent.height == 0) {
        return;
    }
    namespace ds = farlands::ui::debug_screen;
    // The game's own size for the report (`debug_screen_internal.hpp` kFontUnits); 0.5 was
    // 7.16 units, a tenth smaller than the game's 8.
    const float text_scale = hud_->scale_ * hud_detail::font_scale(hud_detail::kDebugFontUnits);
    const float line_height = static_cast<float>(hud_->ui_.font().line_height) * text_scale;
    const float width = static_cast<float>(extent.width);
    const DebugText text{&hud_->ui_, text_scale};

    // The P page replaces the whole readout: GENERAL, PERFORMANCE and SPECS step aside
    // (`debug_screen.cpp:157-165`).
    if (debug_report_on_) {
        // The lock row is read here as well as when the page is fed: a panel opened between two
        // feeds still moves, and the tally is two relaxed atomics, not a copy of the streamer's
        // state.
        farlands::ui::debug_report::Readings report = debug_report_;
        {
            uint64_t waits = 0;
            uint64_t worst_ns = 0;
            VoxelEngine::shard_lock_totals::read(waits, worst_ns);
            report.lock_waits = waits;
            report.lock_worst_us = static_cast<double>(worst_ns) / 1000.0;
            report.locks_measured = true;
        }
        draw_report_page(text, ds::place_report(width, hud_->scale_, line_height), report,
                         debug_mobs_, debug_mobs_on_);
        return;
    }

    const ds::Placement place = ds::place(width, hud_->scale_, line_height);

    // One row per label, in the order `ui/debug_screen.hpp` pins. A reading the run does not
    // have is an empty string, which the formatter prints as a dash.
    std::string values[ds::kSectionCount][ds::kMaxRows];
    char buffer[96];
    std::string* general = values[static_cast<int32_t>(ds::Section::kGeneral)];
    std::string* performance = values[static_cast<int32_t>(ds::Section::kPerformance)];
    std::string* specs = values[static_cast<int32_t>(ds::Section::kSpecs)];

    general[0] = std::to_string(debug_.fps);
    std::snprintf(buffer, sizeof buffer, "%.3f / %.3f / %.3f", static_cast<double>(debug_.x),
                  static_cast<double>(debug_.y), static_cast<double>(debug_.z));
    general[1] = buffer;
    if (debug_.speed_bps >= 0.0) {
        std::snprintf(buffer, sizeof buffer, "%.2f blocks/s", debug_.speed_bps);
        general[2] = buffer;
    }
    general[3] = debug_.time;
    general[4] = debug_.biome;
    if (debug_.entities >= 0) {
        general[5] = std::to_string(debug_.entities);
    }
    if (debug_.render_distance > 0) {
        std::snprintf(buffer, sizeof buffer, "%d chunks (%d blocks)", debug_.render_distance,
                      debug_.render_distance * VoxelEngine::CHUNK_WIDTH);
        general[6] = buffer;
    }

    std::snprintf(buffer, sizeof buffer, "%.2f ms", debug_.frame_ms);
    performance[0] = buffer;
    // The frame wall splits into CPU work, the host's GPU/present wait and the
    // pace sleep, so the row shows each engine-side share as a percentage of the
    // frame and the three sum to it: CPU work%, GPU-wait%, and the idle
    // remainder. The GPU's own busy time (a parallel engine, not a slice of the
    // wall) is the P page's `GPU` row in ms.
    if (debug_.frame_ms > 0.0) {
        char cpu_part[24];
        char gpu_part[24];
        if (debug_.cpu_time_ms >= 0.0) {
            std::snprintf(cpu_part, sizeof cpu_part, "%.0f%%",
                          100.0 * debug_.cpu_time_ms / debug_.frame_ms);
        } else {
            std::snprintf(cpu_part, sizeof cpu_part, "-");
        }
        if (debug_.gpu_wait_ms >= 0.0) {
            std::snprintf(gpu_part, sizeof gpu_part, "%.0f%%",
                          100.0 * debug_.gpu_wait_ms / debug_.frame_ms);
        } else {
            std::snprintf(gpu_part, sizeof gpu_part, "-");
        }
        std::snprintf(buffer, sizeof buffer, "%s / %s", cpu_part, gpu_part);
        performance[1] = buffer;
    }
    if (debug_.cpu_percent >= 0.0) {
        std::snprintf(buffer, sizeof buffer, "%d%%",
                      static_cast<int32_t>(std::llround(debug_.cpu_percent)));
        performance[2] = buffer;
    }
    if (debug_.gpu_percent >= 0.0) {
        std::snprintf(buffer, sizeof buffer, "%d%%",
                      static_cast<int32_t>(std::llround(debug_.gpu_percent)));
        performance[3] = buffer;
    }
    if (debug_.vram_used_mb > 0.0) {
        format_pair(debug_.vram_used_mb, debug_.vram_total_mb,
                    static_cast<int32_t>(std::llround(debug_.vram_used_mb)), buffer,
                    sizeof buffer);
        performance[4] = buffer;
    }
    if (debug_.mem_mb >= 0.0) {
        format_pair(debug_.mem_mb, debug_.mem_total_mb,
                    static_cast<int32_t>(std::llround(debug_.mem_mb)), buffer, sizeof buffer);
        performance[5] = buffer;
    }

    if (debug_.cpu_cores > 0) {
        std::snprintf(buffer, sizeof buffer, "%dx %s", debug_.cpu_cores,
                      debug_.cpu_name.empty() ? "unknown" : debug_.cpu_name.c_str());
        specs[0] = buffer;
    }
    if (!debug_.gpu_name.empty()) {
        if (debug_.gpu_vendor.empty() ||
            debug_.gpu_name.find(debug_.gpu_vendor) != std::string::npos) {
            // Some drivers already put the vendor in the adapter name; showing it twice reads as
            // two cards (`debug_screen_sections.cpp`).
            specs[1] = debug_.gpu_name;
        } else {
            std::snprintf(buffer, sizeof buffer, "%s (%s)", debug_.gpu_name.c_str(),
                          debug_.gpu_vendor.c_str());
            specs[1] = buffer;
        }
    }
    if (debug_.ram_total_mb > 0.0) {
        std::snprintf(buffer, sizeof buffer, "%d GB",
                      static_cast<int32_t>(std::llround(debug_.ram_total_mb / 1024.0)));
        specs[2] = buffer;
        if (!debug_.ram_spec.empty()) {
            specs[2] += " " + debug_.ram_spec;
        }
    }
    specs[3] =
        "Farlands " + (debug_.version.empty() ? std::string("dev") : debug_.version) + " (Vulkan)";

    // The left column: GENERAL, then one gap, then PERFORMANCE.
    float y = draw_section(text, place.left_x, place.top_y, place.line_pitch, false,
                           ds::Section::kGeneral, general);
    y += ds::kSectionGapUnits * hud_->scale_;
    draw_section(text, place.left_x, y, place.line_pitch, false, ds::Section::kPerformance,
                 performance);

    // The right column: SPECS, right-aligned to the window's margin.
    draw_section(text, place.right_x, place.top_y, place.line_pitch, true, ds::Section::kSpecs,
                 specs);
}

} // namespace detail
} // namespace vk1
