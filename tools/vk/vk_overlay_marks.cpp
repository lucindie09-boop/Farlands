// The overlay's geometry: every mark it pushes into the frame's one vertex buffer.
// Split from vk_overlay.cpp at the line cap along its own responsibility -- that file owns
// the pipeline and the buffer, this one owns what goes into the buffer.
//
// The shapes are not invented here: the outline is the game's own edge mesh, the crack its
// own ten pictures, and the reticle `render/crosshair_shape.hpp`'s span maths. This file
// turns each into triangles and reads the Gui page's rows for the colour, width and pulse.

#include "tools/vk/vk_overlay.hpp"

#include "render/block_outline_mesh.hpp"
#include "render/crosshair_contrast.hpp"
#include "tools/vk/vk_overlay_marks.hpp"
#include "render/crosshair_shape.hpp"
#include "tools/vk/vk_overlay_internal.hpp"
#include "ui/sheen_math.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {

namespace {

// The colour the reticle sits on. Mid-grey is the value that reads on both ends, so a run
// that never sets it gets a white reticle, which is the default everyone already saw.
farlands::Color g_crosshair_background{0.25f, 0.25f, 0.25f, 1.0f};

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

// One pixel rectangle from a crosshair span. The script draws a line of `thickness`
// pixels between two points; the pipeline draws triangles, so the line becomes the
// rectangle it covered: expanded by half the thickness on both sides. A turned cross is
// local to the centre, and each corner is rotated about it before the pixel-to-clip
// conversion; an unturned one is already in screen pixels.
void push_crosshair_quad(std::vector<float>& out, const VoxelEngine::CrosshairSpan& span,
                         int32_t thickness, VkExtent2D extent, bool turned, double degrees,
                         float centre_x, float centre_y, const farlands::Color& colour,
                         float opacity) {
    const float half = static_cast<float>(thickness) * 0.5f;
    float xs[2] = {static_cast<float>(std::min(span.x0, span.x1)) - half,
                   static_cast<float>(std::max(span.x0, span.x1)) + half};
    float ys[2] = {static_cast<float>(std::min(span.y0, span.y1)) - half,
                   static_cast<float>(std::max(span.y0, span.y1)) + half};
    if (turned) {
        const double radians = degrees * 3.14159265358979323846 / 180.0;
        const float c = static_cast<float>(std::cos(radians));
        const float s = static_cast<float>(std::sin(radians));
        for (int i = 0; i < 2; ++i) {
            const float x = xs[i];
            const float y = ys[i];
            xs[i] = centre_x + x * c - y * s;
            ys[i] = centre_y + x * s + y * c;
        }
    }
    const float w = static_cast<float>(extent.width);
    const float h = static_cast<float>(extent.height);
    // Pixels to clip space, and the near plane: z 0 is the closest the depth range
    // goes, so the reticle is never behind anything.
    const auto clip_x = [w](float px) { return 2.0f * px / w - 1.0f; };
    const auto clip_y = [h](float py) { return 1.0f - 2.0f * py / h; };
    const float ax = clip_x(xs[0]), bx = clip_x(xs[1]), ay = clip_y(ys[0]), by = clip_y(ys[1]);
    const float a = colour.a * opacity;
    push_colour(out, ax, ay, 0.0f, colour.r, colour.g, colour.b, a);
    push_colour(out, bx, ay, 0.0f, colour.r, colour.g, colour.b, a);
    push_colour(out, bx, by, 0.0f, colour.r, colour.g, colour.b, a);
    push_colour(out, ax, ay, 0.0f, colour.r, colour.g, colour.b, a);
    push_colour(out, bx, by, 0.0f, colour.r, colour.g, colour.b, a);
    push_colour(out, ax, by, 0.0f, colour.r, colour.g, colour.b, a);
}

// One rotated square, for a turned dot: the corners are local to its own centre and the
// rotation is the dot's own row.
void push_dot_quad(std::vector<float>& out, float left, float top, float size, bool turned,
                   double degrees, float centre_x, float centre_y, VkExtent2D extent,
                   const farlands::Color& colour, float opacity) {
    const float half = size * 0.5f;
    const float cx = left + half;
    const float cy = top + half;
    float corners[4][2] = {{-half, -half}, {half, -half}, {half, half}, {-half, half}};
    const double radians = degrees * 3.14159265358979323846 / 180.0;
    const float c = static_cast<float>(std::cos(radians));
    const float s = static_cast<float>(std::sin(radians));
    const float w = static_cast<float>(extent.width);
    const float h = static_cast<float>(extent.height);
    for (auto& corner : corners) {
        float x = corner[0];
        float y = corner[1];
        if (turned) {
            const float rx = x * c - y * s;
            const float ry = x * s + y * c;
            x = rx;
            y = ry;
        }
        const float px = (turned ? centre_x : cx) + x;
        const float py = (turned ? centre_y : cy) + y;
        corner[0] = 2.0f * px / w - 1.0f;
        corner[1] = 1.0f - 2.0f * py / h;
    }
    const int order[6] = {0, 1, 2, 0, 2, 3};
    for (const int index : order) {
        push_colour(out, corners[index][0], corners[index][1], 0.0f, colour.r, colour.g,
                    colour.b, colour.a * opacity);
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
    const VoxelEngine::OutlineMeshData cube =
        VoxelEngine::build_outline_mesh({{0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f}},
                                        settings_.outline_thickness);
    built_outline_thickness_ = settings_.outline_thickness;
    cube_positions_ = cube.verts;
    cube_indices_ = cube.indices;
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
    for (size_t i = 0; i + 2 < fill_positions_.size(); i += 3) {
        push_colour(verts_, fill_positions_[i] + x, fill_positions_[i + 1] + y,
                    fill_positions_[i + 2] + z, settings_.fill_color.r, settings_.fill_color.g,
                    settings_.fill_color.b, alpha);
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

float crosshair_background_luminance() {
    return farlands::render::crosshair::luminance(
        {g_crosshair_background.r, g_crosshair_background.g, g_crosshair_background.b});
}

farlands::Color crosshair_contrast_colour() {
    // The shader's own rule: `abs(bg - cross_color.rgb)` with the row's colour. The
    // marks pass the row's colour in; this default is the shader's white.
    const farlands::render::crosshair::Rgb mark = farlands::render::crosshair::against(
        {g_crosshair_background.r, g_crosshair_background.g, g_crosshair_background.b},
        {1.0f, 1.0f, 1.0f});
    return farlands::Color{mark.r, mark.g, mark.b, 1.0f};
}

void Overlay::add_crosshair(VkExtent2D extent) {
    if (extent.width == 0 || extent.height == 0 || !settings_.cross_enabled) {
        return;
    }
    const float centre_x = static_cast<float>(extent.width / 2);
    const float centre_y = static_cast<float>(extent.height / 2);
    const VoxelEngine::CrosshairShape shape = VoxelEngine::shape_of(
        static_cast<int32_t>(centre_x), static_cast<int32_t>(centre_y), settings_.cross_enabled,
        settings_.cross_thickness, settings_.cross_length, settings_.cross_spacing,
        settings_.top_line_enabled, settings_.dot_enabled, settings_.dot_size,
        settings_.cross_rotation, settings_.dot_rotation, settings_.cross_dot_collision);
    // The settings' own numbers, printed when one of them moves: a run that sets a crosshair row
    // says what the mark it draws is, which is the binding's only visible proof.
    {
        static int32_t reported_length = -1;
        static int32_t reported_thickness = -1;
        static int32_t reported_spacing = -1;
        static bool reported_dot = false;
        if (settings_.cross_length != reported_length ||
            settings_.cross_thickness != reported_thickness ||
            settings_.cross_spacing != reported_spacing || settings_.dot_enabled != reported_dot) {
            reported_length = settings_.cross_length;
            reported_thickness = settings_.cross_thickness;
            reported_spacing = settings_.cross_spacing;
            reported_dot = settings_.dot_enabled;
            std::printf("[v1] crosshair: cross %d px long, %d thick, %d gap, %.1f deg; dot %s "
                        "%d px; contrast %s\n",
                        settings_.cross_length, settings_.cross_thickness, settings_.cross_spacing,
                        settings_.cross_rotation, settings_.dot_enabled ? "on" : "off",
                        settings_.dot_size, settings_.cross_contrast ? "on" : "off");
            std::fflush(stdout);
        }
    }
    crosshair_first_ = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex);
    // Dynamic contrast: the mark takes the colour the shader draws against the block
    // under the aim (`abs(bg - chosen)`), and a halo in the other one keeps its edge
    // visible on the seam between two blocks. The game samples the frame; this samples
    // the aim's block (vk_crosshair_target.cpp).
    const farlands::Color contrast = crosshair_contrast_colour();
    const farlands::Color mark = settings_.cross_contrast ? contrast : settings_.cross_color;
    const farlands::render::crosshair::Rgb edge = farlands::render::crosshair::halo(
        {g_crosshair_background.r, g_crosshair_background.g, g_crosshair_background.b});
    const farlands::Color halo{edge.r, edge.g, edge.b, 1.0f};
    if (shape.has_cross) {
        for (int32_t i = 0; i < shape.span_count; ++i) {
            if (settings_.cross_contrast) {
                push_crosshair_quad(verts_, shape.spans[i], settings_.cross_thickness + 2, extent,
                                    shape.cross_turned, shape.cross_degrees, centre_x, centre_y,
                                    halo, settings_.cross_opacity * 0.7f);
            }
            push_crosshair_quad(verts_, shape.spans[i], settings_.cross_thickness, extent,
                                shape.cross_turned, shape.cross_degrees, centre_x, centre_y, mark,
                                settings_.cross_opacity);
        }
    }
    if (shape.has_dot) {
        const float size = static_cast<float>(shape.dot_size);
        if (settings_.dot_contrast) {
            push_dot_quad(verts_, static_cast<float>(shape.dot_x) - 1.0f,
                          static_cast<float>(shape.dot_y) - 1.0f, size + 2.0f, shape.dot_turned,
                          shape.dot_degrees, centre_x, centre_y, extent, halo,
                          settings_.dot_opacity * 0.7f);
        }
        push_dot_quad(verts_, static_cast<float>(shape.dot_x), static_cast<float>(shape.dot_y),
                      size, shape.dot_turned, shape.dot_degrees, centre_x, centre_y, extent,
                      settings_.cross_contrast ? contrast : settings_.dot_color,
                      settings_.dot_opacity);
    }
    crosshair_count_ = static_cast<uint32_t>(verts_.size() / kFloatsPerVertex) - crosshair_first_;
}

void Overlay::draw_frame(VkCommandBuffer cmd, const float view_projection[16], VkExtent2D extent,
                         bool has_block, float block_x, float block_y, float block_z,
                         bool breaking, int32_t break_stage, bool show_crosshair,
                         float seconds) {
    if (has_block) {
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
    if (show_crosshair) {
        add_crosshair(extent);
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
