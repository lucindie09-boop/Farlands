// The title's three pieces of art: the wordmark and its border, the steel rule under it, and a
// row. Moved verbatim out of `vk_launcher.cpp` for the 500-line cap; every number is the game's
// (`title_screen_internal.hpp`, `title_screen_layout.cpp`, `title_screen_draw.cpp`).

#include "src/client/ui/vk_launcher_internal.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include "ui/launcher_state.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace vk1 {
namespace detail {
namespace {

using farlands::ui::Rect;

// The wordmark, one word fitted to the column the rows share (`kWordmarkUnits`).
constexpr const char* kWordmark = "FARLANDS";

} // namespace

void draw_wordmark(UiRenderer& ui, float x, float y, float scale) {
    const float text_scale =
        scale * hud_detail::font_scale(farlands::ui::launcher::kWordmarkUnits);
    const float border = 1.5f * scale;
    static const float dirs[8][2] = {{-1.0f, 0.0f},
                                     {1.0f, 0.0f},
                                     {0.0f, -1.0f},
                                     {0.0f, 1.0f},
                                     {-0.70710678f, -0.70710678f},
                                     {0.70710678f, -0.70710678f},
                                     {-0.70710678f, 0.70710678f},
                                     {0.70710678f, 0.70710678f}};
    for (const auto& direction : dirs) {
        ui.add_text(x + std::round(direction[0] * border), y + std::round(direction[1] * border),
                    kWordmark, UiColour{0, 0, 0, 255}, text_scale);
    }
    ui.add_text(x, y, kWordmark, UiColour{245, 247, 252, 255}, text_scale);
}

void draw_title_rule(UiRenderer& ui, float x, float y, float width, float scale) {
    const UiColour tones[4] = {{166, 173, 180, 255},
                               {123, 130, 138, 255},
                               {87, 93, 100, 255},
                               {43, 47, 53, 255}};
    const UiColour rim{11, 12, 14, 255};
    // On the device grid, as the game snaps it: a fractional origin rasterises the beam's
    // two diagonals differently and one end of the point reads longer (`title_screen_draw.cpp`).
    const float rx = std::round(x);
    const float ry = std::round(y);
    const float band = scale;
    const float half = 2.0f * band;
    const float tip = 8.0f * scale;
    const float tall = half * 2.0f;
    const auto shape = [&](float top, float low, float (&out)[4][2]) {
        const float it = tip * std::abs(top - half) / half;
        const float ib = tip * std::abs(low - half) / half;
        out[0][0] = rx + it;
        out[0][1] = ry + top;
        out[1][0] = rx + width - it;
        out[1][1] = ry + top;
        out[2][0] = rx + width - ib;
        out[2][1] = ry + low;
        out[3][0] = rx + ib;
        out[3][1] = ry + low;
    };
    // The rim: the same beam OFFSET perpendicular by half a unit, one hexagon -- offsetting
    // rather than insetting is what makes it a line instead of a dot per band.
    const float edge = std::round(scale);
    if (edge > 0.0f) {
        const float diagonal = std::sqrt(tip * tip + half * half);
        const float out_x = edge * half / diagonal;
        const float out_y = edge * tip / diagonal;
        const float hex[12] = {rx - edge,       ry + half,
                               rx + tip - out_x, ry - out_y,
                               rx + width - tip + out_x, ry - out_y,
                               rx + width + edge, ry + half,
                               rx + width - tip + out_x, ry + tall + out_y,
                               rx + tip - out_x, ry + tall + out_y};
        ui.add_solid_polygon(hex, 6, rim);
    }
    for (int32_t i = 0; i < 4; ++i) {
        float quad[4][2];
        shape(static_cast<float>(i) * band, static_cast<float>(i + 1) * band, quad);
        ui.add_solid_quad(quad, tones[i]);
    }
}

// The game's per-row modulate as the batch's `kGuiTint` bytes: the target over the art's own
// fill (35, 39, 45), which is the one number `tint_of` divides by.
UiColour row_tint_bytes(const farlands::ui::launcher::RowTint& tint) {
    const auto enc = [](float target, float fill) {
        return static_cast<uint8_t>(
            std::clamp(std::lround(target / fill * 56.0f), 0l, 255l));
    };
    return {enc(tint.r, 35.0f / 255.0f), enc(tint.g, 39.0f / 255.0f),
            enc(tint.b, 45.0f / 255.0f), 255};
}

void draw_focus_bar(UiRenderer& ui, const Rect& row, float margin, float scale,
                    const UiColour& accent) {
    // The accent: one bar on the focused row, just left of the column
    // (`title_screen_draw.cpp`: `kFocusBarInset` out, `kFocusBarW` wide, the row's own
    // middle eighty per cent tall).
    const float x = (margin - 8.0f) * scale;
    const float y = row.y + row.h * 0.10f;
    const float h = row.h * 0.80f;
    ui.add_rect(x, y, 3.0f * scale, h, accent);
}

void draw_title_row(UiRenderer& ui, const Rect& rect, float scale, const char* label,
                    bool hovered, const farlands::ui::launcher::RowTint& tint) {
    const GuiSprite& art = ui.art_title_button();
    const bool have_art = art.u1 > art.u0;
    if (hovered) {
        // The game's hover IS the tinted texture (`add_row`'s stylebox): the row's own
        // colour multiplies the art, it does not wash over the plain one.
        if (have_art) {
            ui.add_gui_tint(rect.x, rect.y, rect.w, rect.h, art.u0, art.v0, art.u1, art.v1,
                            row_tint_bytes(tint));
        } else {
            ui.add_rect(rect.x, rect.y, rect.w, rect.h,
                        UiColour{static_cast<uint8_t>(std::clamp(std::lround(tint.r * 255.0f),
                                                                  0l, 255l)),
                                 static_cast<uint8_t>(std::clamp(std::lround(tint.g * 255.0f),
                                                                  0l, 255l)),
                                 static_cast<uint8_t>(std::clamp(std::lround(tint.b * 255.0f),
                                                                  0l, 255l)),
                                 255});
        }
    } else if (have_art) {
        draw_sprite(ui, rect, art, UiColour{});
    } else {
        ui.add_rect(rect.x, rect.y, rect.w, rect.h, UiColour{35, 39, 45, 255});
    }
    // The game's label is plain white with no outline (`title_screen_rows.cpp`): a shadow here
    // would put a grey second edge on the art's own frame.
    const float text_scale = scale * hud_detail::font_scale(farlands::ui::launcher::kLabelUnits);
    const float line = static_cast<float>(ui.font().line_height) * text_scale;
    ui.add_text(rect.x + farlands::ui::launcher::kRowLabelInset * scale,
                rect.y + (rect.h - line) * 0.5f, label, UiColour{255, 255, 255, 255}, text_scale);
}

} // namespace detail
} // namespace vk1
