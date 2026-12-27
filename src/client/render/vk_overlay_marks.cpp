// The overlay's geometry: every mark it pushes into the frame's one vertex buffer.
// Split from vk_overlay.cpp at the line cap along its own responsibility -- that file owns
// the pipeline and the buffer, this one owns what goes into the buffer.
//
// The shapes are not invented here: the outline is the game's own edge mesh, the crack its
// own ten pictures. This file turns each into triangles and reads the Gui page's rows for
// the colour, width and pulse. The reticle's pixels are the UI side's job and live in
// ui/vk_overlay_marks.cpp.

#include "src/client/render/vk_overlay.hpp"

#include "src/client/render/vk_overlay_internal.hpp"
#include "ui/sheen_math.hpp"

#include <algorithm>
#include <cmath>

namespace vk1 {

namespace {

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
