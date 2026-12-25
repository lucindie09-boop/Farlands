// The overlay's geometry: every mark it pushes into the frame's one vertex buffer.
// Split from vk_overlay.cpp at the line cap along its own responsibility -- that file owns
// the pipeline and the buffer, this one owns what goes into the buffer.
//
// The shapes are not invented here: the outline is the game's own edge mesh, the crack its
// own ten pictures, and the reticle `render/crosshair_shape.hpp`'s span maths. This file
// turns each into triangles and reads the Gui page's rows for the colour, width and pulse.

#include "src/client/ui/vk_overlay.hpp"

#include "render/block_outline_mesh.hpp"
#include "render/crosshair_contrast.hpp"
#include "src/client/ui/vk_overlay_marks.hpp"
#include "src/client/ui/vk_ui.hpp"
#include "render/crosshair_shape.hpp"
#include "src/client/ui/vk_overlay_internal.hpp"
#include "ui/sheen_math.hpp"

#include <algorithm>
#include <cmath>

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

// The crack is the same near-black as the outline, one shade lighter so a crack on a
// black block still reads as a mark rather than as a hole.
constexpr float kCrackColour[3] = {0.10f, 0.10f, 0.10f};

void push_colour(std::vector<float>& out, float x, float y, float z, float r, float g, float b,
                 float a) {
    out.push_back(x);
    out.push_back(y);
    out.push_back(z);
    out.push_back(r);
    out.push_back(g);
    out.push_back(b);
    out.push_back(a);
}

// One screen-space rectangle, in pixels, at the near plane: the sheen's slices and the
// section shadow's cells are all this shape, and none of them has a depth of its own.
void push_screen_quad(std::vector<float>& out, float x, float y, float w, float h, float r,
                      float g, float b, float a, VkExtent2D extent) {
    if (extent.width == 0 || extent.height == 0) return;
    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    const float x0 = 2.0f * x / width - 1.0f;
    const float x1 = 2.0f * (x + w) / width - 1.0f;
    const float y0 = 1.0f - 2.0f * y / height;
    const float y1 = 1.0f - 2.0f * (y + h) / height;
    push_colour(out, x0, y0, 0.0f, r, g, b, a);
    push_colour(out, x1, y0, 0.0f, r, g, b, a);
    push_colour(out, x1, y1, 0.0f, r, g, b, a);
    push_colour(out, x0, y0, 0.0f, r, g, b, a);
    push_colour(out, x1, y1, 0.0f, r, g, b, a);
    push_colour(out, x0, y1, 0.0f, r, g, b, a);
}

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

float pulsed_opacity(float base, bool pulse, float speed, float minimum, float maximum,
                     float seconds) {
    if (!pulse) return base;
    const float wave = 0.5f + 0.5f * std::sin(seconds * speed * 6.28318530718f);
    return minimum + (maximum - minimum) * wave;
}

} // namespace

void Overlay::set_outline_thickness(float thickness) {
    settings_.outline_thickness = std::clamp(thickness, 0.0f, 0.99f);
    if (context_ == nullptr || settings_.outline_thickness == built_outline_thickness_) {
        return;
    }
    rebuild_outline_shape_();
}

void Overlay::set_outline_shape(const float* boxes, int32_t box_count) {
    if (context_ == nullptr) {
        return;
    }
    std::vector<float> wanted;
    if (boxes != nullptr && box_count > 0) {
        wanted.assign(boxes, boxes + static_cast<size_t>(box_count) * 6);
    }
    if (wanted == built_boxes_ && settings_.outline_thickness == built_outline_thickness_ &&
        !cube_positions_.empty()) {
        return;
    }
    built_boxes_ = std::move(wanted);
    rebuild_outline_shape_();
}

void Overlay::add_block_outline(float x, float y, float z, float opacity) {
    if (!settings_.outline_enabled) return;
    const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    const float alpha = settings_.outline_color.a * opacity;
    for (size_t i = 0; i + 2 < cube_positions_.size(); i += 3) {
        push_colour(verts_, cube_positions_[i] + x, cube_positions_[i + 1] + y,
                    cube_positions_[i + 2] + z, settings_.outline_color.r,
                    settings_.outline_color.g, settings_.outline_color.b, alpha);
    }
    for (const uint32_t index : cube_indices_) {
        indices_.push_back(base + index);
    }
}

void Overlay::add_block_fill(float x, float y, float z, float opacity) {
    if (!settings_.fill_enabled) return;
    const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    const float alpha = settings_.fill_color.a * opacity;
    // The fill is the union of the shape's boxes (`outline_fill_bounds`), not the cell:
    // a slab is filled as its half, a fence as its posts.
    const float sx = fill_hi_[0] - fill_lo_[0];
    const float sy = fill_hi_[1] - fill_lo_[1];
    const float sz = fill_hi_[2] - fill_lo_[2];
    for (size_t i = 0; i + 2 < fill_positions_.size(); i += 3) {
        push_colour(verts_, fill_positions_[i] * sx + fill_lo_[0] + x,
                    fill_positions_[i + 1] * sy + fill_lo_[1] + y,
                    fill_positions_[i + 2] * sz + fill_lo_[2] + z, settings_.fill_color.r,
                    settings_.fill_color.g, settings_.fill_color.b, alpha);
    }
    for (const uint32_t index : fill_indices_) {
        indices_.push_back(base + index);
    }
}

void Overlay::add_break_crack(float x, float y, float z, int32_t stage) {
    if (stage < 0 || stage >= static_cast<int32_t>(crack_positions_.size())) {
        return;
    }
    const std::vector<float>& positions = crack_positions_[static_cast<size_t>(stage)];
    const std::vector<uint32_t>& indices = crack_indices_[static_cast<size_t>(stage)];
    if (positions.empty()) {
        return;
    }
    const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    for (size_t i = 0; i + 2 < positions.size(); i += 3) {
        push_colour(verts_, positions[i] + x, positions[i + 1] + y, positions[i + 2] + z,
                    kCrackColour[0], kCrackColour[1], kCrackColour[2], 1.0f);
    }
    for (const uint32_t index : indices) {
        indices_.push_back(base + index);
    }
}

void Overlay::add_triangle(const farlands::Vec3& a, const farlands::Vec3& b,
                           const farlands::Vec3& c, const float colour[3]) {
    const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    push_colour(verts_, a.x, a.y, a.z, colour[0], colour[1], colour[2], 1.0f);
    push_colour(verts_, b.x, b.y, b.z, colour[0], colour[1], colour[2], 1.0f);
    push_colour(verts_, c.x, c.y, c.z, colour[0], colour[1], colour[2], 1.0f);
    // Three corners each way: the pipeline culls nothing, so the winding is the file's own.
    indices_.push_back(base);
    indices_.push_back(base + 1);
    indices_.push_back(base + 2);
}

void Overlay::add_quad(const farlands::Vec3& a, const farlands::Vec3& b,
                       const farlands::Vec3& c, const farlands::Vec3& d,
                       const float colour[3]) {
    const uint32_t base = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    push_colour(verts_, a.x, a.y, a.z, colour[0], colour[1], colour[2], 1.0f);
    push_colour(verts_, b.x, b.y, b.z, colour[0], colour[1], colour[2], 1.0f);
    push_colour(verts_, c.x, c.y, c.z, colour[0], colour[1], colour[2], 1.0f);
    push_colour(verts_, d.x, d.y, d.z, colour[0], colour[1], colour[2], 1.0f);
    indices_.push_back(base);
    indices_.push_back(base + 1);
    indices_.push_back(base + 2);
    indices_.push_back(base);
    indices_.push_back(base + 2);
    indices_.push_back(base + 3);
}

void Overlay::add_solid_quad(const farlands::Vec3& a, const farlands::Vec3& b,
                             const farlands::Vec3& c, const farlands::Vec3& d,
                             const float colour[3]) {
    if (solid_count_ == 0) {
        solid_first_ = static_cast<uint32_t>(indices_.size());
    }
    add_quad(a, b, c, d, colour);
    solid_count_ += 6;
}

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

void Overlay::draw_frame(VkCommandBuffer cmd, const float view_projection[16], bool has_block,
                         float block_x, float block_y, float block_z, bool breaking,
                         int32_t break_stage, float seconds, const float* boxes,
                         int32_t box_count) {
    if (has_block) {
        set_outline_shape(boxes, box_count);
        if (settings_.fill_enabled) {
            add_block_fill(block_x, block_y, block_z,
                           pulsed_opacity(settings_.fill_opacity, settings_.fill_pulse_enabled,
                                          settings_.fill_pulse_speed,
                                          settings_.fill_pulse_min_opacity,
                                          settings_.fill_pulse_max_opacity, seconds));
        }
        if (settings_.outline_enabled) {
            add_block_outline(block_x, block_y, block_z,
                              pulsed_opacity(settings_.outline_opacity,
                                             settings_.outline_pulse_enabled,
                                             settings_.outline_pulse_speed,
                                             settings_.outline_pulse_min_opacity,
                                             settings_.outline_pulse_max_opacity, seconds));
        }
        // The crack goes inside the outline's box, on the same cell: one stage at a time,
        // which is one call here and one picture on screen.
        if (breaking) {
            add_break_crack(block_x, block_y, block_z, break_stage);
        }
    }
    record(cmd, view_projection);
}

void Overlay::add_sheen(float x, float y, float w, float h, float seconds, float unit,
                        VkExtent2D extent) {
    if (w <= 0.0f || h <= 0.0f) return;
    // The band is sliced along the card's width: one quad a slice, each with the weight the
    // band has at that slice's middle. The game's shader measures per fragment and warps the
    // edge with noise; this is the same band with a straight edge, which at a card's size is
    // the shape and not the shimmer (see ui/sheen_math.hpp).
    constexpr int32_t kSlices = 16;
    const float slice = w / static_cast<float>(kSlices);
    for (int32_t i = 0; i < kSlices; ++i) {
        const float left = static_cast<float>(i) * slice;
        const float weight = farlands::ui::sheen::band_at(left + slice * 0.5f, h * 0.5f, w,
                                                          seconds, unit,
                                                          farlands::ui::sheen::kWarp * unit);
        if (weight <= 0.001f) continue;
        float rgb[3] = {};
        farlands::ui::sheen::band_tone(weight, rgb);
        // The overlay blends src-alpha, so the weight is the alpha and the colour is the
        // band's own tone: the game's additive blend is the same light at the same strength.
        const float alpha = weight * farlands::ui::sheen::kStrength;
        const float r = rgb[0];
        const float g = rgb[1];
        const float b = rgb[2];
        push_screen_quad(verts_, x + left, y, slice, h, r, g, b, alpha, extent);
    }
}

void Overlay::add_section_shadow(float x, float y, float w, float h, VkExtent2D extent) {
    if (w <= 0.0f || h <= 0.0f) return;
    // The panel is the section grown by the blur and dropped by the offset, and the shadow is
    // sampled on a grid so every edge softens: the game's shader measures per fragment, and a
    // grid of 8 is the same plate at a section's size.
    constexpr int32_t kCells = 8;
    const farlands::ui::sheen::Rect section{x, y, w, h};
    const farlands::ui::sheen::Rect panel = farlands::ui::sheen::shadow_panel(
        section, farlands::ui::sheen::kShadowBlur, farlands::ui::sheen::kShadowOffset);
    const float cell_w = panel.w / static_cast<float>(kCells);
    const float cell_h = panel.h / static_cast<float>(kCells);
    for (int32_t row = 0; row < kCells; ++row) {
        for (int32_t col = 0; col < kCells; ++col) {
            const float cx = panel.x + (static_cast<float>(col) + 0.5f) * cell_w;
            const float cy = panel.y + (static_cast<float>(row) + 0.5f) * cell_h;
            const float alpha = farlands::ui::sheen::shadow_at(
                cx, cy, panel, farlands::ui::sheen::kShadowBlur,
                farlands::ui::sheen::kShadowAlpha);
            if (alpha <= 0.002f) continue;
            push_screen_quad(verts_, panel.x + static_cast<float>(col) * cell_w,
                             panel.y + static_cast<float>(row) * cell_h, cell_w, cell_h, 0.0f,
                             0.0f, 0.0f, alpha, extent);
        }
    }
}

} // namespace vk1
