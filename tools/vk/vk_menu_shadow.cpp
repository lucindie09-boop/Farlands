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

#include "ui/sheen_math.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

namespace categories = farlands::ui::categories;
namespace sheen = farlands::ui::sheen;

// The game's section-shadow numbers, in interface units (`kSectionShadowAlpha`,
// `kUnitSectionShadowBlur`, `kUnitSectionShadowCorner`, `kUnitSectionShadowOffset`).
constexpr float kPlateAlpha = 0.3375f;
constexpr float kPlateBlur = 10.0f;
constexpr float kPlateCorner = 6.0f;
constexpr float kPlateDrop = 2.0f;
// A section's plate is 8 by 8 cells: the game measures its shadow per fragment, and a grid
// this size is the same soft box at a section's height.
constexpr int32_t kShadowCells = 8;
// The pane's own fade, the game's `kUnitPaneFade`: the rows meet the frame's top and bottom
// over this many units rather than on a hard line.
constexpr float kPaneFadeUnits = 12.0f;
// One band a unit of the fade: a ramp that reads as a gradient at 1x and still steps gently at 2x.
constexpr int32_t kFadeSteps = 12;

// The rounded box's distance at a pixel, in the plate's units: negative inside, positive
// outside, and following the corner radius rather than only at the tip. `sheen::box_distance`
// is the same rule with the game's global offset and no corner, so a plate whose numbers are
// the game's own needs its own copy of the four lines rather than a change to the shared one.
float plate_distance(float px, float py, const sheen::Rect& panel, float corner) {
    const float cx = panel.x + panel.w * 0.5f;
    const float cy = panel.y + panel.h * 0.5f + kPlateDrop;
    const float hx = std::max(0.0f, panel.w * 0.5f - corner);
    const float hy = std::max(0.0f, panel.h * 0.5f - corner);
    const float qx = std::fabs(px - cx) - hx;
    const float qy = std::fabs(py - cy) - hy;
    const float outside = std::sqrt((qx > 0.0f ? qx * qx : 0.0f) + (qy > 0.0f ? qy * qy : 0.0f));
    const float inside = (qx > qy ? qx : qy) < 0.0f ? (qx > qy ? qx : qy) : 0.0f;
    return outside + inside - corner;
}

// The plate's alpha at a pixel: the fill inside the box, a smooth falloff to nothing at `blur`
// outside it.
float plate_alpha(float px, float py, const sheen::Rect& panel, float blur, float corner,
                  float alpha) {
    const float distance = plate_distance(px, py, panel, corner);
    if (!(blur > 0.0f)) return distance <= 0.0f ? alpha : 0.0f;
    if (distance <= 0.0f) return alpha;
    if (distance >= blur) return 0.0f;
    const float t = 1.0f - distance / blur;
    return alpha * t * t * (3.0f - 2.0f * t);
}

UiColour black_at(float alpha) {
    const float a = alpha * 255.0f;
    return UiColour{0, 0, 0, static_cast<uint8_t>(a > 255.0f ? 255.0f : (a < 0.0f ? 0.0f : a))};
}

// The plate behind one section, in screen pixels. `clip` is the pane: the blur reaches past
// the section's own rect, and the game's window is the thing that stops it, so the cells are
// cut at the frame the way the rows are rather than painted over the world.
void push_plate(UiRenderer& ui, const sheen::Rect& section, const sheen::Rect& clip, float unit) {
    if (section.w <= 0.0f || section.h <= 0.0f) return;
    const float blur = kPlateBlur * unit;
    const float corner = kPlateCorner * unit;
    const sheen::Rect box = sheen::shadow_panel(section, blur, kPlateDrop * unit);
    const float cell_w = box.w / static_cast<float>(kShadowCells);
    const float cell_h = box.h / static_cast<float>(kShadowCells);
    for (int32_t row = 0; row < kShadowCells; ++row) {
        for (int32_t col = 0; col < kShadowCells; ++col) {
            const float cx = box.x + (static_cast<float>(col) + 0.5f) * cell_w;
            const float cy = box.y + (static_cast<float>(row) + 0.5f) * cell_h;
            const float alpha = plate_alpha(cx, cy, box, blur, corner, kPlateAlpha);
            if (alpha <= 0.002f) continue;
            const float left = std::max(box.x + static_cast<float>(col) * cell_w, clip.x);
            const float right = std::min(box.x + static_cast<float>(col + 1) * cell_w,
                                         clip.x + clip.w);
            const float top = std::max(box.y + static_cast<float>(row) * cell_h, clip.y);
            const float bottom = std::min(box.y + static_cast<float>(row + 1) * cell_h,
                                          clip.y + clip.h);
            if (right - left <= 0.5f || bottom - top <= 0.5f) continue;
            ui.add_rect(left, top, right - left, bottom - top, black_at(alpha));
        }
    }
}

// Prints the plate's numbers once, on the first page that draws them.
void note_plate_once() {
    static bool printed = false;
    if (printed) return;
    printed = true;
    std::printf("[v1] chrome: plates 0.34 blur 10 corner 6, edge fade 12, offsets 2\n");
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
        const sheen::Rect pane{panel_x_ + kRowInset * scale, body.y,
                               panel_w_ * scale - 2.0f * kRowInset * scale, body.h};
        push_plate(ui, sheen::Rect{pane.x, first, pane.w, last - first}, pane, scale);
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
