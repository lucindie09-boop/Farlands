// The reticle: the crosshair's and the dot's pixels, built for the frame and handed to the
// HUD's batch as 1x1 rectangles. Split from the overlay's geometry when the overlay itself
// moved to the render layer: these functions are the UI side of the mark -- they read the
// settings and the frame's own pixels and write `UiRenderer` quads, and never touch a
// Vulkan object.
//
// The shapes are not invented here: the reticle is `render/crosshair_shape.hpp`'s span
// maths and each pixel's colour is `render/crosshair_contrast.hpp`'s rule against the
// frame under it. This file turns each into the rectangles the HUD draws.

#include "src/client/ui/vk_overlay_marks.hpp"

#include "render/crosshair_contrast.hpp"
#include "render/crosshair_shape.hpp"
#include "src/client/ui/vk_overlay_settings.hpp"
#include "src/client/ui/vk_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace vk1 {

namespace {

// The colour the reticle sits on. Mid-grey is the value that reads on both ends, so a run
// that never sets it gets a white reticle, which is the default everyone already saw. It is
// also the fallback for a mark pixel the frame's block does not cover.
farlands::Color g_crosshair_background{0.25f, 0.25f, 0.25f, 1.0f};

// The block of the frame behind the reticle, as the last frame copied it: null until one frame
// has been copied, which is the first frame of a run.
const uint8_t* g_frame_bytes = nullptr;
int32_t g_frame_width = 0;
int32_t g_frame_height = 0;
int32_t g_frame_origin_x = 0;
int32_t g_frame_origin_y = 0;
bool g_frame_rgba = false;

// One pixel of the reticle, waiting for the HUD's frame to draw it.
struct MarkPixel {
    float x = 0.0f;
    float y = 0.0f;
    uint8_t r = 255;
    uint8_t g = 255;
    uint8_t b = 255;
    uint8_t a = 255;
};
std::vector<MarkPixel> g_mark_pixels;

// The frame's own pixel at a screen position, 0..1 per channel. False for a pixel the block
// does not cover -- a mark near the frame's edge, or the frame before the first copy.
bool frame_pixel(int32_t x, int32_t y, float rgb[3]) {
    const int32_t tx = x - g_frame_origin_x;
    const int32_t ty = y - g_frame_origin_y;
    if (g_frame_bytes == nullptr || tx < 0 || ty < 0 || tx >= g_frame_width ||
        ty >= g_frame_height) {
        return false;
    }
    const size_t at = (static_cast<size_t>(ty) * static_cast<size_t>(g_frame_width) +
                       static_cast<size_t>(tx)) * 4;
    const uint8_t* px = g_frame_bytes + at;
    rgb[0] = static_cast<float>(px[g_frame_rgba ? 0 : 2]) / 255.0f;
    rgb[1] = static_cast<float>(px[1]) / 255.0f;
    rgb[2] = static_cast<float>(px[g_frame_rgba ? 2 : 0]) / 255.0f;
    return true;
}

uint8_t to_byte(float value) {
    return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

// One `draw_rect` as the HUD's 1x1 rectangles: the pixel centre inside the rectangle, turned
// about the screen's centre when the row has a rotation. That is the coverage the game's own
// quads get from its rasteriser, and per pixel is the only form that lets each pixel of the
// mark read the frame under itself, which is what the shader's SCREEN_UV does.
void emit_mark(const float rect[4], bool turned, double degrees, float centre_x, float centre_y,
               VkExtent2D extent, const farlands::Color& base, bool contrast, float opacity) {
    const float left = rect[0];
    const float top = rect[1];
    const float right = left + rect[2];
    const float bottom = top + rect[3];
    const double radians = degrees * 3.14159265358979323846 / 180.0;
    const float c = static_cast<float>(std::cos(radians));
    const float s = static_cast<float>(std::sin(radians));

    // The pixel box the turned rectangle can reach, one pixel wide of slack for the rounding.
    const float corners_x[4] = {left, right, right, left};
    const float corners_y[4] = {top, top, bottom, bottom};
    float min_x = corners_x[0];
    float max_x = corners_x[0];
    float min_y = corners_y[0];
    float max_y = corners_y[0];
    for (int i = 0; i < 4; ++i) {
        float px = corners_x[i];
        float py = corners_y[i];
        if (turned) {
            const float dx = px - centre_x;
            const float dy = py - centre_y;
            px = centre_x + dx * c - dy * s;
            py = centre_y + dx * s + dy * c;
        }
        min_x = std::min(min_x, px);
        max_x = std::max(max_x, px);
        min_y = std::min(min_y, py);
        max_y = std::max(max_y, py);
    }
    const int32_t x0 = std::max(0, static_cast<int32_t>(std::floor(min_x)) - 1);
    const int32_t y0 = std::max(0, static_cast<int32_t>(std::floor(min_y)) - 1);
    const int32_t x1 = std::min(static_cast<int32_t>(extent.width) - 1,
                                static_cast<int32_t>(std::ceil(max_x)) + 1);
    const int32_t y1 = std::min(static_cast<int32_t>(extent.height) - 1,
                                static_cast<int32_t>(std::ceil(max_y)) + 1);

    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            float px = static_cast<float>(x) + 0.5f;
            float py = static_cast<float>(y) + 0.5f;
            if (turned) {
                const float dx = px - centre_x;
                const float dy = py - centre_y;
                px = centre_x + dx * c + dy * s;
                py = centre_y - dx * s + dy * c;
            }
            if (px < left || px >= right || py < top || py >= bottom) continue;

            float bg[3] = {g_crosshair_background.r, g_crosshair_background.g,
                           g_crosshair_background.b};
            frame_pixel(x, y, bg);
            float rgb[3] = {base.r, base.g, base.b};
            if (contrast) {
                const farlands::render::crosshair::Rgb mark = farlands::render::crosshair::against(
                    {bg[0], bg[1], bg[2]}, {base.r, base.g, base.b});
                rgb[0] = mark.r;
                rgb[1] = mark.g;
                rgb[2] = mark.b;
            }
            // The game's `fill.a = opacity`: the opacity row is the alpha, so a colour picked
            // with its own alpha does not change the mark.
            g_mark_pixels.push_back(MarkPixel{static_cast<float>(x), static_cast<float>(y),
                                             to_byte(rgb[0]), to_byte(rgb[1]), to_byte(rgb[2]),
                                             to_byte(opacity)});
        }
    }
}

} // namespace

void set_crosshair_background(float r, float g, float b) {
    g_crosshair_background = farlands::Color{r, g, b, 1.0f};
}

void set_crosshair_frame(const uint8_t* bytes, int32_t width, int32_t height, int32_t origin_x,
                         int32_t origin_y, bool rgba_order) {
    g_frame_bytes = bytes;
    g_frame_width = width;
    g_frame_height = height;
    g_frame_origin_x = origin_x;
    g_frame_origin_y = origin_y;
    g_frame_rgba = rgba_order;
}

float crosshair_background_luminance() {
    return farlands::render::crosshair::luminance(
        {g_crosshair_background.r, g_crosshair_background.g, g_crosshair_background.b});
}

void build_crosshair_marks(const OverlaySettings& settings, VkExtent2D extent) {
    if (extent.width == 0 || extent.height == 0 || !settings.cross_enabled) {
        return;
    }
    const int32_t centre_x = static_cast<int32_t>(extent.width / 2u);
    const int32_t centre_y = static_cast<int32_t>(extent.height / 2u);
    const VoxelEngine::CrosshairShape shape = VoxelEngine::shape_of(
        centre_x, centre_y, settings.cross_enabled,
        settings.cross_thickness, settings.cross_length, settings.cross_spacing,
        settings.top_line_enabled, settings.dot_enabled, settings.dot_size,
        settings.cross_rotation, settings.dot_rotation, settings.cross_dot_collision);
    // The settings' own numbers, printed when one of them moves: a run that sets a crosshair row
    // says what the mark it draws is, which is the binding's only visible proof.
    {
        static int32_t reported_length = -1;
        static int32_t reported_thickness = -1;
        static int32_t reported_spacing = -1;
        static bool reported_dot = false;
        if (settings.cross_length != reported_length ||
            settings.cross_thickness != reported_thickness ||
            settings.cross_spacing != reported_spacing || settings.dot_enabled != reported_dot) {
            reported_length = settings.cross_length;
            reported_thickness = settings.cross_thickness;
            reported_spacing = settings.cross_spacing;
            reported_dot = settings.dot_enabled;
            std::printf("[v1] crosshair: cross %d px long, %d thick, %d gap, %.1f deg; dot %s "
                        "%d px; contrast %s\n",
                        settings.cross_length, settings.cross_thickness, settings.cross_spacing,
                        settings.cross_rotation, settings.dot_enabled ? "on" : "off",
                        settings.dot_size, settings.cross_contrast ? "on" : "off");
            std::fflush(stdout);
        }
    }
    // `draw_span`: a horizontal span is `thickness` tall starting at its own row, a vertical one
    // `thickness` wide starting at its own column, and both start one half-thickness back --
    // `floor((thickness - 1) / 2)`, the game's own offset.
    const int32_t back = settings.cross_thickness > 0 ? (settings.cross_thickness - 1) / 2 : 0;
    if (shape.has_cross) {
        for (int32_t i = 0; i < shape.span_count; ++i) {
            const VoxelEngine::CrosshairSpan& span = shape.spans[i];
            const float rect[4] = {
                span.y0 == span.y1 ? static_cast<float>(span.x0)
                                   : static_cast<float>(span.x0 - back),
                span.y0 == span.y1 ? static_cast<float>(span.y0 - back)
                                   : static_cast<float>(span.y0),
                span.y0 == span.y1 ? static_cast<float>(span.x1 - span.x0 + 1)
                                   : static_cast<float>(settings.cross_thickness),
                span.y0 == span.y1 ? static_cast<float>(settings.cross_thickness)
                                   : static_cast<float>(span.y1 - span.y0 + 1),
            };
            emit_mark(rect, shape.cross_turned, shape.cross_degrees, static_cast<float>(centre_x),
                      static_cast<float>(centre_y), extent,
                      settings.cross_color, settings.cross_contrast, settings.cross_opacity);
        }
    }
    if (shape.has_dot) {
        const float rect[4] = {static_cast<float>(shape.dot_x), static_cast<float>(shape.dot_y),
                               static_cast<float>(shape.dot_size),
                               static_cast<float>(shape.dot_size)};
        emit_mark(rect, shape.dot_turned, shape.dot_degrees, static_cast<float>(centre_x),
                  static_cast<float>(centre_y), extent,
                  settings.dot_color, settings.dot_contrast, settings.dot_opacity);
    }
}

void flush_crosshair_marks(detail::UiRenderer& ui) {
    for (const MarkPixel& pixel : g_mark_pixels) {
        ui.add_rect(pixel.x, pixel.y, 1.0f, 1.0f,
                    detail::UiColour{pixel.r, pixel.g, pixel.b, pixel.a});
    }
    g_mark_pixels.clear();
}

} // namespace vk1
