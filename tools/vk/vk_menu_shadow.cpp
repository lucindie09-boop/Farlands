// The plate behind each settings section, and the fade at the pane's edges: the game's
// `section_shadow.gdshader` and `settings_menu_frame.cpp`'s pane mask, drawn as grids of quads.
//
// The game builds one shader panel per section (`settings_menu_frame_jumps.cpp`,
// `build_section_shadows`) and keeps it behind the section while the page scrolls
// (`place_section_shadows`). V1 has no node tree, so the plate is a soft rounded box pushed into
// the UI batch: sampled on a grid so all four edges soften.
//
// The numbers are the game's own, from `SettingsMenu`'s metric block
// (`src/godot_bindings/settings_menu.hpp`): alpha 0.3375, a 10-unit blur, a 6-unit corner and a
// 2-unit drop. They are literals here rather than a shared header because the plate is the only
// reader of them until the page's geometry moves into one.
//
// It goes into the UI batch and not the overlay's mark batch for one reason: the overlay is
// recorded in the world pass, before the HUD lays the menu out, so a section's rect is not
// known when that batch is built. The two batches blend the same way and the panel is drawn
// before the rows, so what a frame shows is the game's order.
//
// Sized in interface units, times the panel's own scale, so the plate grows with the page
// rather than sitting at one window's size.

#include "tools/vk/vk_menu.hpp"

#include "tools/vk/vk_menu_internal.hpp"
#include "tools/vk/vk_ui.hpp"
#include "tools/vk/vk_menu_widgets.hpp"

#include "ui/inventory_effects.hpp"
#include "ui/sheen_math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

namespace categories = farlands::ui::categories;
namespace fx = farlands::ui::inventory_effects;
namespace sheen = farlands::ui::sheen;

// The game's section-shadow numbers, in interface units (`kSectionShadowAlpha`,
// `kUnitSectionShadowBlur`, `kUnitSectionShadowOffset`); the corner radius is the game's own 6.
constexpr float kPlateAlpha = 0.3375f;
constexpr float kPlateBlur = 10.0f;
constexpr float kPlateDrop = 2.0f;
// Eight strips a side of the box: each carries its two edges' alphas, so the ramp is the shader's
// smoothstep to within half a level of 255.
constexpr int32_t kShadowBands = 8;
// The pane's own fade, the game's `kUnitPaneFade`: the rows meet the frame's top and bottom
// over this many units rather than on a hard line.
constexpr float kPaneFadeUnits = 12.0f;
// One band a unit of the fade: a ramp that reads as a gradient at 1x and still steps gently at 2x.
constexpr int32_t kFadeSteps = 12;

UiColour black_at(float alpha) {
    const float a = alpha * 255.0f;
    return UiColour{0, 0, 0, static_cast<uint8_t>(a > 255.0f ? 255.0f : (a < 0.0f ? 0.0f : a))};
}

// The plate behind one section, in screen pixels: the section's own face with the shadow's
// falloff above and below it. A section spans the pane's full width, so what the shader shows
// inside the pane is its vertical profile: strips across the pane, each with its two edges'
// alphas, rather than a grid of cells. The corner radius shows only in the 6 units at the
// section's own ends, where the pane's edge crops it. `clip` is the pane: the halo reaches past
// the section, and the game's scroll is what stops it.
void push_plate(UiRenderer& ui, const sheen::Rect& section, const sheen::Rect& clip, float unit) {
    if (section.w <= 0.0f || section.h <= 0.0f) return;
    const float blur = kPlateBlur * unit;
    const float drop = kPlateDrop * unit;
    if (!(blur > 0.0f)) return;
    const float left = std::max(section.x, clip.x);
    const float right = std::min(section.x + section.w, clip.x + clip.w);
    if (right - left <= 0.5f) return;
    // The box the shader measures from is the section dropped by its own 2 units.
    const float top = section.y + drop;
    const float bottom = section.y + section.h + drop;
    const auto black_at_y = [&](float y) {
        const float edge = y < top ? (top - y) : (y > bottom ? (y - bottom) : 0.0f);
        return fx::alpha_byte(fx::shadow_at_distance(edge, blur, kPlateAlpha));
    };
    const auto strip = [&](float y0, float y1) {
        const float a = std::max(std::min(y0, y1), clip.y);
        const float b = std::min(std::max(y0, y1), clip.y + clip.h);
        if (b - a <= 0.5f) return;
        const float corners[4][2] = {{left, a}, {right, a}, {right, b}, {left, b}};
        const uint8_t at_top = black_at_y(a);
        const uint8_t at_bottom = black_at_y(b);
        const UiColour colours[4] = {{0, 0, 0, at_top}, {0, 0, 0, at_top},
                                     {0, 0, 0, at_bottom}, {0, 0, 0, at_bottom}};
        ui.add_solid_quad_colours(corners, colours);
    };
    for (int32_t band = 0; band < kShadowBands; ++band) {
        const float inner = blur * static_cast<float>(band) / static_cast<float>(kShadowBands);
        const float outer = blur * static_cast<float>(band + 1) / static_cast<float>(kShadowBands);
        strip(top - outer, top - inner);
        strip(bottom + inner, bottom + outer);
    }
    // The section's own face, where the shader's distance is inside the box and its black is the
    // plate's: one strip, flat alpha.
    strip(top, bottom);
}

// Prints the plate's numbers once, on the first page that draws them.
void note_plate_once() {
    static bool printed = false;
    if (printed) return;
    printed = true;
    std::printf("[v1] chrome: plates 0.34 blur 10 drop 2, edge fade 12\n");
}

} // namespace

void Menu::draw_section_shadows(UiRenderer& ui, float scale) const {
    if (page_ != kSettingsPage || mode_ == ScreenMode::kPause) return;
    const farlands::ui::Rect body = body_rect();
    if (body.h <= 0.0f) return;
    note_plate_once();
    const float scroll = clamped_scroll();
    for (int32_t i = 0; i < kSettingsCategoryCount; ++i) {
        const categories::Category& category = kSettingsCategories[i];
        // A section is its heading and the lines under it, which is how the rail walks the
        // page: one line for the heading, then half a line a row pair. The height uses the
        // grid's own rule, so it ends where the next heading starts.
        const int32_t heading = categories::heading_line(kSettingsCategories,
                                                        kSettingsCategoryCount,
                                                        static_cast<size_t>(i));
        const int32_t lines = 1 + (categories::rows_of(category) + 1) / 2;
        // The plate starts on the same line grid the rows and the heading use, the section gap
        // included: without it a plate starts one gap above its own heading.
        const float top = panel_y_ + line_units(heading, i) * scale - scroll;
        // The rows stand 6 units off the heading, so the plate runs 6 units past its last line.
        const float height =
            (static_cast<float>(lines) * kRowAdvance + kHeadingGapUnits) * scale;
        // Clipped by the body like the rows are: a section half outside the frame is drawn
        // as the half that is inside it, and none of it is drawn over the footer.
        const float first = std::max(top, body.y);
        const float last = std::min(top + height, body.y + body.h);
        if (last - first <= 0.5f) continue;
        // The section is the rows' own grid -- the game's 352 units, 24 in from the box's edges
        // -- and the pane is the clip: the halo reaches past the section and the scroll stops it.
        // A page of one cell has a narrower grid, and its plate follows it.
        const sheen::Rect pane{panel_x_ + kRowInset * scale, body.y,
                               panel_w_ * scale - 2.0f * kRowInset * scale, body.h};
        const bool two_columns = page_ == kSettingsPage;
        const float grid_w = two_columns ? kGridWidthUnits : kCellWidthUnits;
        const float grid_x = panel_x_ + (two_columns ? kGridInsetUnits
                                                     : (panel_w_ - kCellWidthUnits) * 0.5f) *
                                            scale;
        const sheen::Rect section{grid_x, first, grid_w * scale, last - first};
        push_plate(ui, section, pane, scale);
    }
}

void draw_pane_fade(UiRenderer& ui, const farlands::ui::Rect& body, float scale) {
    // The game fades its pane's top and bottom edges by 12 units: a row that scrolls out
    // thins into the frame instead of being cut. Drawn after the rows, over them, in the dim
    // the page already puts behind the panel, so the fade is the pane's own edge and not a
    // second colour.
    if (body.h <= 0.0f || scale <= 0.0f) return;
    const float depth = std::min(kPaneFadeUnits * scale, body.h * 0.5f);
    if (depth <= 0.0f) return;
    const float step = depth / static_cast<float>(kFadeSteps);
    const float full = static_cast<float>(hud_detail::kDimColour.a) / 255.0f;
    for (int32_t i = 0; i < kFadeSteps; ++i) {
        // The step's place in the ramp: the frame's edge band is the strongest, the last one
        // inside the pane is gone.
        const float inward = 1.0f - (static_cast<float>(i) + 0.5f) / static_cast<float>(kFadeSteps);
        const UiColour top = black_at(full * inward);
        const UiColour bottom = black_at(full * (1.0f - inward));
        ui.add_rect(body.x, body.y + static_cast<float>(i) * step, body.w, step + 0.5f, top);
        ui.add_rect(body.x, body.y + body.h - static_cast<float>(i + 1) * step, body.w,
                    step + 0.5f, bottom);
    }
}

} // namespace detail
} // namespace vk1
