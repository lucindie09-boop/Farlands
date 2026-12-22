// The Liquid Texture Lab's picture. See vk_liquid_screen.hpp.
//
// Split from `vk_liquid_screen.cpp` at the line cap, along the responsibility: that file owns
// the settings, the presses and the generated strip, this one turns them into the panel's
// quads. The placements are still `ui/liquid_lab_panel.hpp`'s, so nothing here decides where a
// preview sits.

#include "tools/vk/vk_liquid_screen.hpp"

#include "core/platform.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu_widgets.hpp"
#include "tools/vk/vk_widgets.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace lab = VoxelEngine::liquid_lab;
namespace liquid = VoxelEngine::liquid;
namespace panel = farlands::ui::liquid_lab_panel;

// The page's own box, the plate's colours and the caption's grey: the gallery screen's set.
constexpr float kPageW = 640.0f;
constexpr UiColour kPanelFrame{255, 255, 255, 220};
constexpr UiColour kPanelFill{28, 28, 32, 232};
constexpr UiColour kHintText{190, 190, 190, 255};
constexpr UiColour kPreviewFrame{255, 255, 255, 120};
// A preview samples at most every this many screen pixels a side. The batch holds 8,192 quads
// a frame (`vk_ui_device.cpp`), and the three previews plus the eight thumbnails share it with
// the rows: a finer sample pushed the later previews past the cap and they vanished, which is a
// drop a picture shows and a log does not.
constexpr float kSamplePixels = 5.0f;
// The guard that keeps the shared batch whole: a preview that would not fit stops drawing.
constexpr uint32_t kQuadBudget = 7400;

// One preview's pixels: `from` says which pixel of the strip a uv names. Every sample is at
// most kSamplePixels wide, so the quad count follows the rectangle and not the strip.
template <typename Sampler>
void draw_pixels(UiRenderer& ui, const farlands::ui::Rect& rect, Sampler from) {
    if (rect.w < 1.0f || rect.h < 1.0f) return;
    const int32_t cols = std::max(1, static_cast<int32_t>(rect.w / kSamplePixels));
    const int32_t rows = std::max(1, static_cast<int32_t>(rect.h / kSamplePixels));
    const float cw = rect.w / static_cast<float>(cols);
    const float ch = rect.h / static_cast<float>(rows);
    if (ui.quad_count() + static_cast<uint32_t>(cols) * static_cast<uint32_t>(rows) >
        kQuadBudget) {
        return;
    }
    for (int32_t j = 0; j < rows; ++j) {
        const float v = (static_cast<float>(j) + 0.5f) / static_cast<float>(rows);
        for (int32_t i = 0; i < cols; ++i) {
            const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(cols);
            const std::uint8_t* texel = from(u, v);
            if (texel == nullptr) continue;
            ui.add_rect(rect.x + static_cast<float>(i) * cw,
                        rect.y + static_cast<float>(j) * ch, cw + 0.5f, ch + 0.5f,
                        UiColour{texel[0], texel[1], texel[2], texel[3]});
        }
    }
}

}  // namespace

void LiquidLabScreen::draw(UiRenderer& ui, VkExtent2D extent, float scale) {
    if (!open_) return;
    layout(extent, scale);
    // The debounce: a change that has settled for the game's 0.12 s generates once.
    if (changed_ &&
        farlands::active_platform().monotonic_seconds() - changed_at_ >= lab::kDebounceSeconds) {
        regenerate();
    }
    const float page = boxes_.panel.w / kPageW;

    // The lab is its own overlay, not a menu page: the game's backdrop is black at 0.55
    // (`liquid_texture_lab_ui.cpp`), heavier than the menu's 0.35 scrim.
    ui.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                static_cast<float>(extent.height), UiColour{0, 0, 0, 140});
    draw_slice_panel(ui, boxes_.panel, page, kPanelFrame, kPanelFill);

    const WidgetColours colours{};
    const float text_scale = page * hud_detail::font_scale(hud_detail::kMenuFontUnits);
    // The rows: the table's sliders, then the checks, the three option buttons and the four
    // actions, one scrolling column.
    for (int32_t item = 0; item < kRowItems; ++item) {
        float x = 0.0f;
        float y = 0.0f;
        float w = 0.0f;
        float h = 0.0f;
        if (!row_rect(item, x, y, w, h)) continue;
        const farlands::ui::Rect rect{x, y, w, h};
        const bool hovered = hover_row_ == item;
        if (item < kSliderRows) {
            const lab::SliderRow* row = lab::slider_at(item);
            if (row == nullptr) continue;
            farlands::ui::Slider slider;
            slider.rect = rect;
            slider.min = row->low;
            slider.max = row->high;
            slider.step = row->step;
            slider.value = slider_value(item);
            slider.hovered = hovered;
            slider.dragging = drag_row_ == item;
            // The row's own label and value: the table has no unit suffix on any row.
            draw_slider_row(ui, rect, page, row->label, slider, "", false, hovered, colours,
                            drag_row_ == item);
            continue;
        }
        int32_t index = item - kSliderRows;
        if (index < lab::kCheckCount) {
            const bool on = index == 0 ? settings_.flow_box : settings_.wrap;
            draw_toggle_row(ui, rect, page, lab::kChecks[index].label, on, false, hovered,
                            colours);
            continue;
        }
        index -= lab::kCheckCount;
        if (index < lab::kLoopCheckCount) {
            draw_toggle_row(ui, rect, page, lab::kLoopChecks[index].label, settings_.loop, false,
                            hovered, colours);
            continue;
        }
        index -= lab::kLoopCheckCount;
        if (index < kOptionRows) {
            const char* label = index == 0 ? "Kernel" : (index == 1 ? "Style" : "Target");
            const char* value = index == 0 ? liquid::kernel_name(settings_.kernel)
                               : index == 1 ? liquid::style_name(static_cast<liquid::Style>(
                                                  style_index_))
                                            : lab::kTargets[target_index_];
            draw_value_row(ui, rect, page, label, value, false, hovered, colours);
            continue;
        }
        index -= kOptionRows;
        if (index == 0) {
            draw_value_row(ui, rect, page, "Name", lab::kDefaultName, false, hovered, colours);
        } else if (index == 1) {
            // The game's Roll, beside the seed field the Name row stands in for
            // (`liquid_texture_lab_ui.cpp:284-292`).
            draw_button(ui, rect, page, "Roll", hovered, colours);
        } else if (index == 2) {
            draw_button(ui, rect, page, "Save", hovered, colours);
        } else if (index == 3) {
            draw_value_row(ui, rect, page, "Live", live_line_, false, hovered, colours);
        } else {
            draw_button(ui, rect, page, "Close", hovered, colours);
        }
    }

    // The previews, each in `layout_of`'s own box: the caption above it and a frame round it.
    const float caption_gap = 10.0f * page;
    for (int32_t i = 0; i < panel::kPreviewCount; ++i) {
        const farlands::ui::Rect& rect = boxes_.previews[i];
        draw_line(ui, rect.x, rect.y - caption_gap, panel::kCaptions[i], kHintText, text_scale);
        if (!generated_ || strip_.pixels.empty()) continue;
        const liquid::Strip& strip = strip_;
        if (i == 0) {
            draw_pixels(ui, rect, [&strip](float u, float v) {
                const int32_t px = std::min(strip.width - 1, static_cast<int32_t>(u * strip.width));
                const int32_t py = std::min(strip.frame_size - 1,
                                            static_cast<int32_t>(v * strip.frame_size));
                return strip.frame_data(0) + (static_cast<std::size_t>(py) * strip.frame_size +
                                              static_cast<std::size_t>(px)) * 4u;
            });
        } else if (i == 1) {
            draw_pixels(ui, rect, [&strip](float u, float v) {
                const float tu = u * 3.0f - std::floor(u * 3.0f);
                const float tv = v * 3.0f - std::floor(v * 3.0f);
                const int32_t px =
                    std::min(strip.width - 1, static_cast<int32_t>(tu * strip.width));
                const int32_t py = std::min(strip.frame_size - 1,
                                            static_cast<int32_t>(tv * strip.frame_size));
                return strip.frame_data(0) + (static_cast<std::size_t>(py) * strip.frame_size +
                                              static_cast<std::size_t>(px)) * 4u;
            });
        } else {
            draw_pixels(ui, rect, [&strip](float u, float v) {
                const int32_t frame =
                    std::min(strip.frames - 1, static_cast<int32_t>(u * strip.frames));
                const float within = u * static_cast<float>(strip.frames) -
                                     static_cast<float>(frame);
                const int32_t px = std::min(strip.width - 1,
                                            static_cast<int32_t>(within * strip.width));
                const int32_t py = std::min(strip.frame_size - 1,
                                            static_cast<int32_t>(v * strip.frame_size));
                return strip.frame_data(frame) +
                       (static_cast<std::size_t>(py) * strip.frame_size +
                        static_cast<std::size_t>(px)) * 4u;
            });
        }
        ui.add_rect(rect.x - 1.0f, rect.y - 1.0f, rect.w + 2.0f, 1.0f, kPreviewFrame);
        ui.add_rect(rect.x - 1.0f, rect.y + rect.h, rect.w + 2.0f, 1.0f, kPreviewFrame);
    }
    // The eight thumbnails: frames 0..7, or the strip's own count when it has fewer.
    for (int32_t i = 0; i < lab::kThumbnails; ++i) {
        const farlands::ui::Rect& rect = boxes_.thumbs[i];
        if (!generated_ || strip_.pixels.empty()) continue;
        const liquid::Strip& strip = strip_;
        const int32_t frame = strip.frames > 0 ? i % strip.frames : 0;
        draw_pixels(ui, rect, [&strip, frame](float u, float v) {
            const int32_t px = std::min(strip.width - 1, static_cast<int32_t>(u * strip.width));
            const int32_t py = std::min(strip.frame_size - 1,
                                        static_cast<int32_t>(v * strip.frame_size));
            return strip.frame_data(frame) +
                   (static_cast<std::size_t>(py) * strip.frame_size +
                    static_cast<std::size_t>(px)) * 4u;
        });
    }

    draw_line(ui, boxes_.panel.x + 8.0f * page,
              boxes_.panel.y + boxes_.panel.h - 12.0f * page,
              // The game's title line, in its words and its capitals
              // (`liquid_texture_lab_ui.cpp:107`). Its em dash is a glyph the HUD's bitmap font
              // does not carry, so the same line uses a hyphen here.
              "LIQUID TEXTURE LAB   -   ESC to close", kHintText, text_scale);
}

void draw_liquid_lab(UiRenderer& ui, VkExtent2D extent, float scale) {
    liquid_lab_screen().draw(ui, extent, scale);
}

}  // namespace detail
}  // namespace vk1
