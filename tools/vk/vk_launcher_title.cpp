// The title's three pieces of art: the wordmark and its border, the steel rule under it, and a
// row. Moved verbatim out of `vk_launcher.cpp` for the 500-line cap; every number is the game's
// (`title_screen_internal.hpp`, `title_screen_layout.cpp`, `title_screen_draw.cpp`).

#include "tools/vk/vk_launcher_internal.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_widgets.hpp"

#include "ui/launcher_state.hpp"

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
    const float band = scale;
    const float half = 2.0f * band;
    const float tip = 8.0f * scale;
    const auto shape = [&](float top, float low, float dy, float grow, float (&out)[4][2]) {
        const float it = tip * std::abs(top - half) / half;
        const float ib = tip * std::abs(low - half) / half;
        out[0][0] = x + it - grow;
        out[0][1] = y + top + dy;
        out[1][0] = x + width - it + grow;
        out[1][1] = y + top + dy;
        out[2][0] = x + width - ib + grow;
        out[2][1] = y + low + dy;
        out[3][0] = x + ib - grow;
        out[3][1] = y + low + dy;
    };
    // The rim: the same beam one unit lower and a unit wider, so the steel sits on an edge.
    for (int32_t i = 0; i < 4; ++i) {
        float quad[4][2];
        shape(static_cast<float>(i) * band, static_cast<float>(i + 1) * band, band, band, quad);
        ui.add_solid_quad(quad, rim);
    }
    for (int32_t i = 0; i < 4; ++i) {
        float quad[4][2];
        shape(static_cast<float>(i) * band, static_cast<float>(i + 1) * band, 0.0f, 0.0f, quad);
        ui.add_solid_quad(quad, tones[i]);
    }
}

void draw_title_row(UiRenderer& ui, const Rect& rect, float scale, const char* label,
                    bool hovered) {
    if (ui.art_title_button().u1 > ui.art_title_button().u0) {
        draw_sprite(ui, rect, ui.art_title_button(), UiColour{});
    } else {
        ui.add_rect(rect.x, rect.y, rect.w, rect.h, UiColour{35, 39, 45, 255});
    }
    if (hovered) {
        // The game's hover is a modulate on the art, so the lift takes the art's own shape.
        const GuiSprite& art = ui.art_title_button();
        if (art.u1 > art.u0) {
            ui.add_gui_mask(rect.x, rect.y, rect.w, rect.h, art.u0, art.v0, art.u1, art.v1,
                            UiColour{255, 255, 255, 51});
        } else {
            ui.add_rect(rect.x, rect.y, rect.w, rect.h, UiColour{255, 255, 255, 51});
        }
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
