// The Liquid Texture Lab's picture: the shell, the two settings columns and the
// preview column. See vk_liquid_screen.hpp; the footer and the popups are
// vk_liquid_screen_draw_popups.cpp, the shared painters vk_liquid_screen_draw_internal.hpp.

#include "src/client/makers/vk_liquid_screen.hpp"

#include "core/platform.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/makers/vk_liquid_screen_draw_internal.hpp"
#include "src/client/makers/vk_liquid_screen_internal.hpp"
#include "src/client/ui/vk_menu_widgets.hpp"
#include "src/client/ui/vk_ui_font.hpp"
#include "src/client/ui/vk_widgets.hpp"

#include "ui/ui_art.hpp"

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
namespace dr = lab_draw;
namespace art = farlands::ui::art;

// One preview's pixels: `from` says which pixel of the strip a uv names. Every sample
// is at most kSamplePixels wide, so the quad count follows the rectangle and not the
// strip -- the batch holds 8,192 quads a frame and the previews share it with the rows.
constexpr float kSamplePixels = 5.0f;
constexpr uint32_t kQuadBudget = 7400;

// One preview's pixels: `from` says which pixel of the strip a uv names. The quad count
// follows the rectangle AND the strip -- never finer than two samples a texel, and never
// more than `cap` quads, because the batch holds 8,192 a frame and the previews share it
// with every row's text. A strip bigger than the cap thins its sampling rather than
// vanishing, which is what a skipped draw used to do.
template <typename Sampler>
void draw_pixels(UiRenderer& ui, const farlands::ui::Rect& rect, uint32_t cap,
                 float src_w, float src_h, Sampler from) {
    if (rect.w < 1.0f || rect.h < 1.0f || cap == 0) return;
    int32_t cols = std::max(1, static_cast<int32_t>(rect.w / kSamplePixels));
    int32_t rows = std::max(1, static_cast<int32_t>(rect.h / kSamplePixels));
    cols = std::min(cols, std::max(1, static_cast<int32_t>(src_w * 2.0f)));
    rows = std::min(rows, std::max(1, static_cast<int32_t>(src_h * 2.0f)));
    cols = std::min(cols, 96);
    rows = std::min(rows, 96);
    while (static_cast<uint32_t>(cols) * static_cast<uint32_t>(rows) > cap &&
           (cols > 1 || rows > 1)) {
        if (cols >= rows && cols > 1) {
            cols = cols * 3 / 4;
        } else if (rows > 1) {
            rows = rows * 3 / 4;
        } else {
            break;
        }
    }
    if (ui.quad_count() + static_cast<uint32_t>(cols) * static_cast<uint32_t>(rows) >
        kQuadBudget) {
        return;
    }
    const float cw = rect.w / static_cast<float>(cols);
    const float ch = rect.h / static_cast<float>(rows);
    for (int32_t j = 0; j < rows; ++j) {
        const float v = (static_cast<float>(j) + 0.5f) / static_cast<float>(rows);
        for (int32_t i = 0; i < cols; ++i) {
            const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(cols);
            const std::uint8_t* texel = from(u, v);
            if (texel == nullptr) continue;
            // Exact cells, no overlap: the UI pipeline alpha-blends, so a quad that
            // hangs 0.5 px into its neighbour blends that sliver twice and paints a
            // seam line at every boundary -- the "random blue lines" the previews had.
            // Shared edges need no fudge: with no MSAA and the top-left rule each
            // boundary pixel belongs to exactly one quad.
            ui.add_rect(rect.x + static_cast<float>(i) * cw,
                        rect.y + static_cast<float>(j) * ch, cw, ch,
                        UiColour{texel[0], texel[1], texel[2], texel[3]});
        }
    }
}

// A slider row the game's way (`slider_stack` in liquid_texture_lab_ui.cpp): the 140 px
// label, then the track art with the handle at the value's fraction and the number
// centred ON the track (12 px, pale yellow).
void draw_lab_slider(UiRenderer& ui, const farlands::ui::Rect& row,
                     const lab::SliderRow& spec, double value, bool hovered,
                     bool dragging) {
    draw_line(ui, row.x, dr::text_y(ui, row.y, row.h, 13.0f), spec.label, dr::kRowLabel,
              dr::px_scale(13.0f));
    const farlands::ui::Rect track{row.x + panel::kRowLabelW + 6.0f, row.y,
                                   row.w - panel::kRowLabelW - 6.0f, row.h};
    if (track.w <= 0.0f) return;
    // The track is slider_button.png nine-sliced at its own 20 px height, the handle
    // slider.png (8x20) at the fraction -- `UIArt::style_slider`, the same art
    // draw_slider_row uses, so the cap and the travel match it exactly.
    const float cap = track.h * (art::kSliderCap / 20.0f);
    draw_nine_slice(ui, track, ui.art_slider_track(), cap, UiColour{});
    if (ui.art_slider_track().sprite.u1 <= ui.art_slider_track().sprite.u0) {
        ui.add_rect(track.x, track.y, track.w, track.h, UiColour{255, 255, 255, 40});
    }
    const float fraction = static_cast<float>(panel::knob_fraction(spec, value));
    const float handle_w = std::max(1.0f, track.h * (8.0f / 20.0f));
    const farlands::ui::Rect handle{track.x + (track.w - handle_w) * fraction, track.y,
                                    handle_w, track.h};
    draw_sprite(ui, handle, ui.art_slider_handle(), UiColour{});
    if (ui.art_slider_handle().u1 <= ui.art_slider_handle().u0) {
        ui.add_rect(handle.x, handle.y, handle.w, handle.h, UiColour{255, 255, 255, 90});
    }
    if (hovered || dragging) {
        ui.add_rect(track.x, track.y, track.w, track.h, UiColour{255, 255, 255, 18});
    }
    // The value, centred on the track: an int row prints whole, a float row the game's
    // `String::num(value, 3)`.
    char buffer[32] = {};
    const int32_t decimals = panel::label_decimals(spec);
    if (decimals == 0) {
        std::snprintf(buffer, sizeof buffer, "%.0f", value);
    } else {
        std::snprintf(buffer, sizeof buffer, "%.*f", decimals, value);
    }
    const float ts = dr::px_scale(12.0f);
    const float tw = static_cast<float>(text_width(ui.font(), buffer)) * ts;
    draw_line(ui, track.x + (track.w - tw) * 0.5f,
              dr::text_y(ui, track.y, track.h, 12.0f), buffer, dr::kValueText, ts);
}

// The texel a frame-local uv names, for the three frame previews and the thumbs.
const std::uint8_t* frame_texel(const liquid::Strip& strip, int32_t frame, float u,
                                float v) {
    const int32_t px = std::min(strip.width - 1,
                                static_cast<int32_t>(u * strip.width));
    const int32_t py = std::min(strip.frame_size - 1,
                                static_cast<int32_t>(v * strip.frame_size));
    return strip.frame_data(frame) +
           (static_cast<std::size_t>(py) * strip.frame_size +
            static_cast<std::size_t>(px)) * 4u;
}

// The framed box a preview sits in: a thin edge keeps the three previews readable
// against the dark panel (the game's TextureRects carry no frame of their own).
void frame_edge(UiRenderer& ui, const farlands::ui::Rect& r) {
    ui.add_rect(r.x, r.y, r.w, 1.0f, dr::kPreviewEdge);
    ui.add_rect(r.x, r.y + r.h - 1.0f, r.w, 1.0f, dr::kPreviewEdge);
    ui.add_rect(r.x, r.y, 1.0f, r.h, dr::kPreviewEdge);
    ui.add_rect(r.x + r.w - 1.0f, r.y, 1.0f, r.h, dr::kPreviewEdge);
}

}  // namespace

void LiquidLabScreen::draw(UiRenderer& ui, VkExtent2D extent, float scale) {
    if (!open_) return;
    (void)scale;
    layout(extent);
    layout_footer(&ui);
    // The debounce: a change that has settled for the game's 0.12 s generates once.
    if (changed_ && fd::now_seconds() - changed_at_ >= lab::kDebounceSeconds) {
        regenerate();
    }
    // Playback on the game's clock: frame_time ticks at 20/s, Pause freezes it. The
    // delta is the wall clock between draws, clamped so a stall cannot fast-forward.
    {
        const double now = fd::now_seconds();
        const double dt = draw_clock_ >= 0.0 ? std::clamp(now - draw_clock_, 0.0, 0.25)
                                             : 0.0;
        draw_clock_ = now;
        if (playing_ && generated_) {
            accum_ += dt;
            const double hold = std::max(1.0, static_cast<double>(settings_.frame_time)) /
                                fd::kTickRate;
            int32_t guard = 0;
            while (accum_ >= hold && guard < 64) {
                accum_ -= hold;
                advance_frame();
                ++guard;
            }
        }
    }

    // The backdrop and the shell: black at 0.55, then the panel filling the window
    // less 16 px, wearing the same framed art the menus use.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), dr::kBackdrop);
    draw_slice_panel(ui, dr::to_rect(lay_.panel), 1.0f, UiColour{255, 255, 255, 220},
                     dr::kPanelFill);

    draw_line(ui, lay_.title.x, dr::text_y(ui, lay_.title.y, lay_.title.h, 18.0f),
              "LIQUID TEXTURE LAB   -   ESC to close", dr::kTitleText, dr::px_scale(18.0f));

    draw_settings(ui);
    draw_preview(ui);
    draw_footer(ui);
    if (open_pick_ != kPickNone) draw_dropdown(ui);
    if (picker_open()) draw_picker_popup(ui);
}

void LiquidLabScreen::draw_settings(UiRenderer& ui) {
    // The ScrollContainer's viewport edge, so a reader sees there is more below.
    const farlands::ui::Rect view{lay_.settings.x, lay_.settings.y, lay_.settings.w,
                                  lay_.settings.h};
    for (int32_t column = 0; column < 2; ++column) {
        const ColumnRow* rows = column_rows(column);
        const int32_t count = column_count(column);
        for (int32_t row = 0; row < count; ++row) {
            float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
            if (!row_rect(column, row, x, y, w, h)) continue;
            const farlands::ui::Rect rect{x, y, w, h};
            const bool hovered = hover_row_ == (column * 64 + row);
            const ColumnRow& spec = rows[row];
            switch (spec.kind) {
                case panel::RowKind::kSection:
                    draw_line(ui, x, dr::text_y(ui, y, h, 13.0f), spec.header,
                              dr::kSectionText, dr::px_scale(13.0f));
                    break;
                case panel::RowKind::kSlider: {
                    const lab::SliderRow* slider = lab::slider_at(spec.slider);
                    if (slider == nullptr) break;
                    draw_lab_slider(ui, rect, *slider, slider_value(spec.slider), hovered,
                                    drag_row_ == row && drag_column_ == column);
                    break;
                }
                case panel::RowKind::kCheck: {
                    // A toggle button, not a CheckButton: the bevel held down IS on.
                    const char* label = spec.check == 2 ? lab::kLoopChecks[0].label
                                      : spec.check == 0 ? lab::kChecks[0].label
                                                        : lab::kChecks[1].label;
                    const bool on = spec.check == 2 ? settings_.loop
                                      : spec.check == 0 ? settings_.flow_box
                                                        : settings_.wrap;
                    const float ts = dr::px_scale(13.0f);
                    const float tw =
                        static_cast<float>(text_width(ui.font(), label)) * ts;
                    const farlands::ui::Rect button{
                        x, y + (h - panel::kButtonH) * 0.5f,
                        std::max(40.0f, tw + 14.0f), panel::kButtonH};
                    dr::draw_lab_button(ui, button, label, 13.0f, hovered, on,
                                        dr::kRowLabel);
                    // Left-aligned text, the game's text_alignment on the toggle.
                    // (draw_lab_button centres; the inset path is below.)
                    break;
                }
                case panel::RowKind::kPreset: {
                    static const char* const kNames[] = {"Water", "Lava", "Acid"};
                    // SHRINK_BEGIN at a 90 px minimum: as wide as the name needs.
                    const float ts = dr::px_scale(13.0f);
                    const float tw = static_cast<float>(
                                         text_width(ui.font(), kNames[style_index_])) *
                                     ts;
                    const farlands::ui::Rect button{x, y + (h - panel::kButtonH) * 0.5f,
                                                    std::max(90.0f, tw + 14.0f),
                                                    panel::kButtonH};
                    dr::draw_lab_button(ui, button, kNames[style_index_], 13.0f, hovered,
                                        false, dr::kRowLabel);
                    break;
                }
                case panel::RowKind::kSeed: {
                    draw_line(ui, x, dr::text_y(ui, y, h, 12.0f), "Seed", dr::kRowLabel,
                              dr::px_scale(12.0f));
                    const float control_x = x + panel::kRowLabelW + 6.0f;
                    const float control_w = w - panel::kRowLabelW - 6.0f;
                    const float edit_w = control_w - 52.0f - 6.0f;
                    const float edit_y = y + (h - panel::kEditH) * 0.5f;
                    seed_edit_rect_ = farlands::ui::Rect{control_x, edit_y, edit_w,
                                                         panel::kEditH};
                    draw_text_field(ui, seed_edit_rect_, 13.0f / 8.0f, seed_field_,
                                    WidgetColours{});
                    const farlands::ui::Rect roll{control_x + edit_w + 6.0f, edit_y, 52.0f,
                                                  panel::kEditH};
                    roll_rect_ = roll;
                    dr::draw_lab_button(ui, roll, "Roll", 13.0f,
                                        roll.contains(hover_px_, hover_py_), false,
                                        dr::kRowLabel);
                    break;
                }
                case panel::RowKind::kKernel: {
                    draw_line(ui, x, dr::text_y(ui, y, h, 12.0f), "Kernel", dr::kRowLabel,
                              dr::px_scale(12.0f));
                    const float control_x = x + panel::kRowLabelW + 6.0f;
                    const float control_w = w - panel::kRowLabelW - 6.0f;
                    const float edit_y = y + (h - panel::kEditH) * 0.5f;
                    kernel_rect_ = farlands::ui::Rect{control_x, edit_y, control_w,
                                                      panel::kEditH};
                    dr::draw_option_button(ui, kernel_rect_,
                                           lab::kKernels[static_cast<int>(
                                               settings_.kernel)],
                                           hovered, open_pick_ == 0);
                    break;
                }
                case panel::RowKind::kStops: {
                    draw_line(ui, x, dr::text_y(ui, y, h, 12.0f), "Stops", dr::kRowLabel,
                              dr::px_scale(12.0f));
                    const float control_x = x + panel::kRowLabelW + 6.0f;
                    const float picker_y = y + (h - 22.0f) * 0.5f;
                    // All four ColorPickerButtons always; `ramp_stops` only picks how
                    // many the ramp samples. The row is wider than the column, so the
                    // ScrollContainer clips its right end -- the same clamp here, since
                    // the batch has no scissor.
                    const float clip_r = lay_.settings.x + lay_.settings.w;
                    for (int32_t i = 0; i < 4; ++i) {
                        const float bx = control_x + static_cast<float>(i) * 40.0f;
                        stops_rects_[i] = farlands::ui::Rect{bx, picker_y, 34.0f, 22.0f};
                        farlands::ui::Rect swatch = stops_rects_[i];
                        if (swatch.x + swatch.w > clip_r) {
                            swatch.w = std::max(0.0f, clip_r - swatch.x);
                        }
                        if (swatch.w <= 0.0f) continue;
                        const float r = std::clamp(settings_.ramp[i][0], 0.0f, 1.0f);
                        const float g = std::clamp(settings_.ramp[i][1], 0.0f, 1.0f);
                        const float b = std::clamp(settings_.ramp[i][2], 0.0f, 1.0f);
                        const float a = std::clamp(settings_.ramp[i][3], 0.0f, 1.0f);
                        ui.add_rect(swatch.x, swatch.y, swatch.w, swatch.h,
                                    UiColour{static_cast<uint8_t>(std::lround(r * 255.0f)),
                                             static_cast<uint8_t>(std::lround(g * 255.0f)),
                                             static_cast<uint8_t>(std::lround(b * 255.0f)),
                                             static_cast<uint8_t>(std::lround(a * 255.0f))});
                        if (swatch.contains(hover_px_, hover_py_) || picker_stop_ == i) {
                            ui.add_rect(swatch.x, swatch.y, swatch.w, 1.0f,
                                        dr::kPreviewEdge);
                            ui.add_rect(swatch.x, swatch.y + swatch.h - 1.0f, swatch.w, 1.0f,
                                        dr::kPreviewEdge);
                            ui.add_rect(swatch.x, swatch.y, 1.0f, swatch.h, dr::kPreviewEdge);
                            ui.add_rect(swatch.x + swatch.w - 1.0f, swatch.y, 1.0f,
                                        swatch.h, dr::kPreviewEdge);
                        }
                    }
                    break;
                }
            }
        }
    }
    // The scrollbar: a thin pill on the viewport's right edge when the columns overflow.
    if (lay_.column_content_h > lay_.settings.h) {
        const float travel = lay_.settings.h;
        const float bar_h = std::max(20.0f, travel * travel / lay_.column_content_h);
        const float most = lay_.column_content_h - lay_.settings.h;
        const float at = most > 0.0f ? scroll_ / most : 0.0f;
        draw_pill(ui,
                  farlands::ui::Rect{view.right() - 4.0f, view.y + 2.0f, 3.0f,
                                     travel - 4.0f},
                  UiColour{255, 255, 255, 60}, 1.5f);
        draw_pill(ui,
                  farlands::ui::Rect{view.right() - 4.0f,
                                     view.y + 2.0f + (travel - 4.0f - bar_h) * at, 3.0f,
                                     bar_h},
                  UiColour{255, 255, 255, 140}, 1.5f);
    }
}

void LiquidLabScreen::draw_preview(UiRenderer& ui) {
    // The framed live panel: UIArt::panel's dark tint over the same art.
    draw_slice_panel(ui, dr::to_rect(lay_.live_panel), 1.0f, UiColour{255, 255, 255, 220},
                     dr::kLivePanelFill);

    // The captions and the three previews. LIVE is the current frame, TILED is it
    // 3x3 (the seam check), SHEET is the strip itself -- what the saved file holds.
    const auto caption = [&](const panel::Placement& box, int32_t which) {
        draw_line(ui, box.x,
                  dr::text_y(ui, box.y - panel::kCaptionBand - 1.0f, panel::kCaptionBand,
                             11.0f),
                  panel::kCaptions[which], dr::kCaptionText, dr::px_scale(11.0f));
    };
    const liquid::Strip& strip = strip_;
    const bool have = generated_ && !strip.pixels.empty() && strip.frames > 0;
    const int32_t cur = have ? std::clamp(frame_, 0, strip.frames - 1) : 0;

    caption(lay_.live_box, 0);
    caption(lay_.tiled_box, 1);
    caption(lay_.sheet_box, 2);

    if (have) {
        // LIVE and TILED are square frames in KEEP_ASPECT boxes; SHEET is the whole
        // strip -- `width` cells across, `frame_size * frames` rows down.
        const farlands::ui::Rect live = dr::fit_inside(
            dr::to_rect(lay_.live_box), static_cast<float>(strip.width),
            static_cast<float>(strip.frame_size));
        const farlands::ui::Rect tiled = dr::fit_inside(
            dr::to_rect(lay_.tiled_box), static_cast<float>(strip.width),
            static_cast<float>(strip.frame_size));
        const farlands::ui::Rect sheet = dr::fit_inside(
            dr::to_rect(lay_.sheet_box), static_cast<float>(strip.width),
            static_cast<float>(strip.frame_size) * strip.frames);
        // The caps keep the previews inside the batch beside the rows' text: at the
        // strip's own resolution a 16x16 frame asks for ~1,000 quads a box, and a
        // bigger strip thins instead of overflowing the 8,192-quad frame.
        draw_pixels(ui, live, 1400, static_cast<float>(strip.width),
                    static_cast<float>(strip.frame_size),
                    [&strip, cur](float u, float v) {
            return frame_texel(strip, cur, u, v);
        });
        // TILED: the same frame three across and down, seams left visible.
        draw_pixels(ui, tiled, 1400, static_cast<float>(strip.width),
                    static_cast<float>(strip.frame_size),
                    [&strip, cur](float u, float v) {
            const float tu = u * 3.0f - std::floor(u * 3.0f);
            const float tv = v * 3.0f - std::floor(v * 3.0f);
            return frame_texel(strip, cur, tu, tv);
        });
        // SHEET: the strip's own pixels, frames stacked downward.
        draw_pixels(ui, sheet, 1400, static_cast<float>(strip.width),
                    static_cast<float>(strip.height),
                    [&strip](float u, float v) {
            const float gx = u * strip.width;
            const float gy = v * strip.height;
            const int32_t px = std::min(strip.width - 1,
                                        static_cast<int32_t>(gx));
            const int32_t py = std::min(strip.height - 1,
                                        static_cast<int32_t>(gy));
            return strip.pixels.data() +
                   (static_cast<std::size_t>(py) * strip.width +
                    static_cast<std::size_t>(px)) * 4u;
        });
        // The eight thumbnails: frames 0..7, wrapping when the strip is shorter.
        for (int32_t i = 0; i < lab::kThumbnails; ++i) {
            const int32_t frame = i % strip.frames;
            draw_pixels(ui, dr::to_rect(lay_.thumbs[i]), 250,
                        static_cast<float>(strip.width),
                        static_cast<float>(strip.frame_size),
                        [&strip, frame](float u, float v) {
                            return frame_texel(strip, frame, u, v);
                        });
            frame_edge(ui, dr::to_rect(lay_.thumbs[i]));
        }
    }
    for (const panel::Placement* box : {&lay_.live_box, &lay_.tiled_box, &lay_.sheet_box}) {
        frame_edge(ui, dr::to_rect(*box));
    }

    // "FRAMES 0-7" over the thumbnail grid.
    draw_line(ui, lay_.thumbs_label.x,
              dr::text_y(ui, lay_.thumbs_label.y, lay_.thumbs_label.h, 12.0f), "FRAMES 0-7",
              dr::kRowLabel, dr::px_scale(12.0f));

    // The status readout, the game's own two lines.
    if (generated_) {
        char line1[160] = {};
        std::snprintf(line1, sizeof line1,
                      "%s  %dx%d  %d frames (strip %dx%d)  %s  %.1f ms",
                      lab::kStyles[style_index_], settings_.resolution,
                      settings_.resolution, strip_.frames, strip_.width,
                      strip_.height, strip_.looped ? "loop" : "no loop", generate_ms_);
        char line2[160] = {};
        std::snprintf(line2, sizeof line2, "flat top %.1f%%   flat bottom %.1f%%",
                      flat_high_ * 100.0, flat_low_ * 100.0);
        draw_line(ui, lay_.status.x, dr::text_y(ui, lay_.status.y, 15.0f, 12.0f), line1,
                  dr::kStatusText, dr::px_scale(12.0f));
        draw_line(ui, lay_.status.x, dr::text_y(ui, lay_.status.y + 15.0f, 15.0f, 12.0f),
                  line2, dr::kStatusText, dr::px_scale(12.0f));
    }
    draw_line(ui, lay_.live_label.x,
              dr::text_y(ui, lay_.live_label.y, lay_.live_label.h, 12.0f),
              live_line_.empty() ? "live: off" : live_line_.c_str(), dr::kLiveText,
              dr::px_scale(12.0f));
    draw_line(ui, lay_.world_label.x,
              dr::text_y(ui, lay_.world_label.y, lay_.world_label.h, 12.0f),
              world_line_.empty() ? "world: animator not running" : world_line_.c_str(),
              dr::kWorldText, dr::px_scale(12.0f));
}

void draw_liquid_lab(UiRenderer& ui, VkExtent2D extent, float scale) {
    liquid_lab_screen().draw(ui, extent, scale);
}

}  // namespace detail
}  // namespace vk1
