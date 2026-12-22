// V1's 2D renderer: the batch builder. See vk_ui.hpp for the shape it has and
// why; vk_ui_device.cpp owns the pipeline, the images and their set.

#include "tools/vk/vk_ui.hpp"

#include "tools/vk/vk_context.hpp"
#include "tools/vk/vk_texture_sources.hpp"

#include "ui/inventory_effects.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace vk1 {
namespace detail {

namespace {

// The same numbers vk_ui_device.cpp sizes the buffer with. They are the batch's own
// contract, so both halves state them; a full batch drops the extra quads instead of
// writing past the buffer.
//
// A checker is one quad, not one per cell: the shader draws the pattern (`UiMode::kChecker`),
// which is how the game does it. A cell per quad filled the batch at the settings page's
// Advanced Rendering area and dropped the rows after the fill.
// A scrolling settings page is the heaviest frame the batch carries: at 2560x1440 it reached 3846
// quads, and a page whose rows and plates all cross an edge band went past the old 4096 and lost
// the quads drawn last -- the footer's buttons and the scrollbar's grabber.
constexpr uint32_t kMaxQuads = 8192;
constexpr uint32_t kVerticesPerQuad = 6;
// A quad that reaches into an edge band is cut into slices this tall, so the ramp is the game's
// own per-pixel one and not a straight line across a whole row.
constexpr float kFadeSlice = 2.0f;

// One colour between two, `t` of the way from `a` to `b`.
UiColour mix_colour(UiColour a, UiColour b, float t) {
    const auto lerp = [t](uint8_t p, uint8_t q) {
        return static_cast<uint8_t>(static_cast<float>(p) +
                                    (static_cast<float>(q) - static_cast<float>(p)) * t + 0.5f);
    };
    return UiColour{lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b), lerp(a.a, b.a)};
}

} // namespace

bool load_ui_image(const char* path, UiImage& out) {
    out = UiImage{};
    if (!decode_image_rgba8(path != nullptr ? path : "", out.width, out.height, out.pixels)) {
        std::fprintf(stderr, "ui: %s did not decode\n", path != nullptr ? path : "(null)");
        return false;
    }
    return out.width > 0 && out.height > 0;
}


float UiRenderer::fade_at(float y) const {
    if (fade_depth_ <= 0.0f) return 1.0f;
    namespace fx = farlands::ui::inventory_effects;
    return std::min(fx::smoothstep(0.0f, fade_depth_, y - fade_top_),
                    fx::smoothstep(0.0f, fade_depth_, fade_bottom_ - y));
}

void UiRenderer::fade_quads(std::size_t first) {
    if (fade_depth_ <= 0.0f) return;
    for (std::size_t i = first; i < vertices_.size(); ++i) {
        const float a = static_cast<float>(vertices_[i].a) * fade_at(vertices_[i].y);
        vertices_[i].a = static_cast<uint8_t>(a <= 0.0f ? 0.0f : (a >= 255.0f ? 255.0f : a + 0.5f));
    }
}

void UiRenderer::set_pane_fade(float top, float bottom, float depth) {
    fade_top_ = top;
    fade_bottom_ = bottom;
    fade_depth_ = std::max(depth, 0.0f);
    clip_top_ = top;
    clip_bottom_ = bottom;
    clip_on_ = bottom > top;
}

void UiRenderer::clear_pane_fade() {
    fade_top_ = 0.0f;
    fade_bottom_ = 0.0f;
    fade_depth_ = 0.0f;
    clip_on_ = false;
}

void UiRenderer::push_quad(float x, float y, float w, float h, float u0, float v0, float u1,
                           float v1, UiColour colour, UiMode mode, uint8_t layer) {
    if (!clip_on_ || h == 0.0f) {
        push_quad_raw(x, y, w, h, u0, v0, u1, v1, colour, mode, layer);
        return;
    }
    // The pane's edge, both halves of the game's treatment: nothing past the edge at all, and
    // what reaches into the band thins out over it (`pane_fade_texture`'s smoothstep). The v
    // moves with the cut, so a nine-slice keeps the rows of its art that are still showing.
    const float top = std::max(std::min(y, y + h), clip_top_);
    const float bottom = std::min(std::max(y, y + h), clip_bottom_);
    if (!(bottom > top)) return;
    const auto v_at = [&](float at) { return v0 + (v1 - v0) * ((at - y) / h); };
    const auto draw = [&](float from, float to, int32_t slices) {
        if (!(to > from)) return;
        const float span = to - from;
        for (int32_t i = 0; i < slices; ++i) {
            const float a = from + span * static_cast<float>(i) / static_cast<float>(slices);
            const float b = from + span * static_cast<float>(i + 1) / static_cast<float>(slices);
            const std::size_t first = vertices_.size();
            push_quad_raw(x, a, w, b - a, u0, v_at(a), u1, v_at(b), colour, mode, layer);
            fade_quads(first);
        }
    };
    const auto slices_for = [](float from, float to) {
        const float span = to - from;
        return span <= 0.0f ? 1
                            : std::max(1, static_cast<int32_t>(span / kFadeSlice + 0.999f));
    };
    if (fade_depth_ <= 0.0f) {
        draw(top, bottom, 1);
        return;
    }
    // Only the two bands are sliced, so each slice carries the band's own alpha at its own y
    // and everything between the bands stays one quad: a batch has no room for a row drawn a
    // hundred times over.
    const float band_end = std::clamp(fade_top_ + fade_depth_, top, bottom);
    const float middle_end = std::clamp(fade_bottom_ - fade_depth_, band_end, bottom);
    draw(top, band_end, slices_for(top, band_end));
    draw(band_end, middle_end, 1);
    draw(middle_end, bottom, slices_for(middle_end, bottom));
}

void UiRenderer::push_quad_raw(float x, float y, float w, float h, float u0, float v0, float u1,
                               float v1, UiColour colour, UiMode mode, uint8_t layer) {
    if (quad_count_ >= kMaxQuads) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            std::fprintf(stderr, "[vk] ui batch full: %u quads\n", quad_count_);
        }
        return;  // the batch is full: a frame that needs more than this is a bug
    }
    // Two triangles, in the order the UI has always been wound: clockwise on screen
    // with y down, which the pipeline's state says.
    const float corners[4][2] = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
    const float uvs[4][2] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (const int corner : order) {
        UiVertex vertex{};
        vertex.x = corners[corner][0];
        vertex.y = corners[corner][1];
        vertex.u = uvs[corner][0];
        vertex.v = uvs[corner][1];
        vertex.r = colour.r;
        vertex.g = colour.g;
        vertex.b = colour.b;
        vertex.a = colour.a;
        vertex.layer = layer;
        vertex.mode = static_cast<uint8_t>(mode);
        vertices_.push_back(vertex);
    }
    ++quad_count_;
}

void UiRenderer::add_rect(float x, float y, float w, float h, UiColour colour) {
    push_quad(x, y, w, h, 0.0f, 0.0f, 0.0f, 0.0f, colour, UiMode::kSolid, 0);
}

void UiRenderer::add_checker(float x, float y, float w, float h, float cell) {
    // The pattern is the shader's, so the quad is one whatever the row's size: `layer` carries
    // the cell in pixels, which is the game's 4 units at the row's scale.
    const uint8_t size = static_cast<uint8_t>(cell < 1.0f ? 1.0f : (cell > 255.0f ? 255.0f : cell));
    push_quad(x, y, w, h, 0.0f, 0.0f, 0.0f, 0.0f, UiColour{}, UiMode::kChecker, size);
}

void UiRenderer::add_gui(float x, float y, float w, float h, float u0, float v0, float u1,
                         float v1, UiColour colour) {
    push_quad(x, y, w, h, u0, v0, u1, v1, colour, UiMode::kGui, 0);
}

void UiRenderer::add_gui_mask(float x, float y, float w, float h, float u0, float v0, float u1,
                              float v1, UiColour colour) {
    push_quad(x, y, w, h, u0, v0, u1, v1, colour, UiMode::kMask, 0);
}

void UiRenderer::add_gui_tint(float x, float y, float w, float h, float u0, float v0, float u1,
                              float v1, UiColour colour) {
    push_quad(x, y, w, h, u0, v0, u1, v1, colour, UiMode::kGuiTint, 0);
}

void UiRenderer::add_panel(float x, float y, float w, float h, float u0, float v0, float u1,
                           float v1, UiColour colour) {
    push_quad(x, y, w, h, u0, v0, u1, v1, colour, UiMode::kPanel, 0);
}

void UiRenderer::add_wheel(float x, float y, float size, float v, UiColour colour) {
    const auto level = static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
    push_quad(x, y, size, size, 0.0f, 0.0f, 1.0f, 1.0f, colour, UiMode::kWheel, level);
}

void UiRenderer::add_hotbar(float x, float y, float width, float height) {
    add_gui(x, y, width, height, hotbar_.u0, hotbar_.v0, hotbar_.u1, hotbar_.v1, UiColour{});
}

void UiRenderer::add_heart(float x, float y, float size, int32_t state) {
    const GuiSprite& sprite =
        heart_[state < 0 ? 0u : (state > 2 ? 2u : static_cast<size_t>(state))];
    add_gui(x, y, size, size, sprite.u0, sprite.v0, sprite.u1, sprite.v1, UiColour{});
}

void UiRenderer::add_bubble(float x, float y, float size, bool filled) {
    // A depleted bubble is the same sprite under a dark modulate, the game's own choice: it keeps
    // one file per row rather than two.
    const UiColour colour = filled ? UiColour{} : UiColour{71, 77, 92, 255};
    add_gui(x, y, size, size, bubble_.u0, bubble_.v0, bubble_.u1, bubble_.v1, colour);
}

void UiRenderer::add_lit_face(const float (&corners)[4][2], uint8_t layer, float gain,
                              float sheen, uint8_t alpha) {
    // `push_quad` keeps the mask off: a corner's alpha is only right once the quad is placed.
    const auto byte = [](float value) {
        return static_cast<uint8_t>(value <= 0.0f ? 0.0f : (value >= 1.0f ? 255.0f
                                                                          : value * 255.0f + 0.5f));
    };
    const UiColour light{byte(gain * 0.5f), byte(sheen * 8.0f), 0, alpha};
    const std::size_t first = vertices_.size();
    push_quad(0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, light, UiMode::kLit, layer);
    // The quad's six vertices, moved onto the face's corners in push_quad's own winding.
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (std::size_t i = first, k = 0; i < vertices_.size(); ++i, ++k) {
        vertices_[i].x = corners[order[k]][0];
        vertices_[i].y = corners[order[k]][1];
    }
}

void UiRenderer::add_block_icon(float x, float y, float size, uint8_t layer, UiColour colour) {
    push_quad(x, y, size, size, 0.0f, 0.0f, 1.0f, 1.0f, colour, UiMode::kBlock, layer);
}

void UiRenderer::add_icon_quad(const float (&corners)[4][2], uint8_t layer, UiColour colour) {
    const std::size_t first = vertices_.size();
    // The uvs go down with the square in push_quad's own order, so moving only the positions
    // leaves each corner on its own texel.
    push_quad(0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, colour, UiMode::kBlock, layer);
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    for (std::size_t i = first, k = 0; i < vertices_.size(); ++i, ++k) {
        vertices_[i].x = corners[order[k]][0];
        vertices_[i].y = corners[order[k]][1];
    }
}

void UiRenderer::push_colour_quad(const float (&corners)[4][2], const UiColour (&colours)[4]) {
    if (quad_count_ >= kMaxQuads) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            std::fprintf(stderr, "[vk] ui batch full: %u quads\n", quad_count_);
        }
        return;
    }
    // The six vertices at the shape's own corners, each with its own corner's colour, in the
    // winding `push_quad_raw` uses.
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    const std::size_t first = vertices_.size();
    for (const int corner : order) {
        UiVertex vertex{};
        vertex.x = corners[corner][0];
        vertex.y = corners[corner][1];
        vertex.r = colours[corner].r;
        vertex.g = colours[corner].g;
        vertex.b = colours[corner].b;
        vertex.a = colours[corner].a;
        vertex.mode = static_cast<uint8_t>(UiMode::kSolid);
        vertices_.push_back(vertex);
    }
    ++quad_count_;
    fade_quads(first);
}

void UiRenderer::add_solid_quad(const float (&corners)[4][2], UiColour colour) {
    const UiColour colours[4] = {colour, colour, colour, colour};
    add_solid_quad_colours(corners, colours);
}

void UiRenderer::add_solid_polygon(const float* xy, int32_t count, UiColour colour) {
    if (count < 3 || quad_count_ + (count - 2) > kMaxQuads) {
        return;
    }
    // A triangle fan: the polygon's vertex 0 and each pair after it. The batch's quads are
    // two triangles wound the same way, and the UI pipeline culls nothing, so the fan's
    // own order is the whole rule.
    for (int32_t i = 1; i + 1 < count; ++i) {
        const float tri[3][2] = {{xy[0], xy[1]}, {xy[i * 2], xy[i * 2 + 1]},
                                 {xy[(i + 1) * 2], xy[(i + 1) * 2 + 1]}};
        for (const auto& v : tri) {
            UiVertex vertex{};
            vertex.x = v[0];
            vertex.y = v[1];
            vertex.u = 0.0f;
            vertex.v = 0.0f;
            vertex.r = colour.r;
            vertex.g = colour.g;
            vertex.b = colour.b;
            vertex.a = colour.a;
            vertex.layer = 0;
            vertex.mode = static_cast<uint8_t>(UiMode::kSolid);
            vertices_.push_back(vertex);
        }
        quad_count_ += 1;  // counted in quads' units: three vertices is half a quad
    }
}

void UiRenderer::add_solid_quad_colours(const float (&corners)[4][2],
                                        const UiColour (&colours)[4]) {
    const float top = std::min(std::min(corners[0][1], corners[1][1]),
                               std::min(corners[2][1], corners[3][1]));
    const float bottom = std::max(std::max(corners[0][1], corners[1][1]),
                                  std::max(corners[2][1], corners[3][1]));
    const float cut_top = clip_on_ ? std::max(top, clip_top_) : top;
    const float cut_bottom = clip_on_ ? std::min(bottom, clip_bottom_) : bottom;
    if (!(cut_bottom > cut_top)) {
        return;  // wholly outside the pane: the game's clip drops it too
    }
    const bool in_band = fade_depth_ > 0.0f &&
                         (cut_top < fade_top_ + fade_depth_ || cut_bottom > fade_bottom_ - fade_depth_);
    if (!clip_on_ && !in_band) {
        push_colour_quad(corners, colours);
        return;
    }
    // A shape that the pane cuts or the band reaches is drawn in slices: each one's left and
    // right edges and their colours are read at its own y, so a plate fades with the rows that
    // stand on it instead of thinning out as one quad.
    const auto edge = [&](int32_t a, int32_t b, float y, float& x, UiColour& colour) {
        const float dy = corners[b][1] - corners[a][1];
        const float t = dy == 0.0f ? 0.0f : std::clamp((y - corners[a][1]) / dy, 0.0f, 1.0f);
        x = corners[a][0] + (corners[b][0] - corners[a][0]) * t;
        colour = mix_colour(colours[a], colours[b], t);
    };
    const auto band = [](float y0, float y1) {
        const float span = y1 - y0;
        return span <= 0.0f ? 1 : std::max(1, static_cast<int32_t>(span / kFadeSlice + 0.999f));
    };
    const auto draw = [&](float y0, float y1, int32_t slices) {
        if (!(y1 > y0)) return;
        const float span = y1 - y0;
        for (int32_t i = 0; i < slices; ++i) {
            const float a = y0 + span * static_cast<float>(i) / static_cast<float>(slices);
            const float b = y0 + span * static_cast<float>(i + 1) / static_cast<float>(slices);
            float xl0 = 0.0f, xl1 = 0.0f, xr0 = 0.0f, xr1 = 0.0f;
            UiColour cl0{}, cl1{}, cr0{}, cr1{};
            // The left edge is top-left (0) to bottom-left (3), the right one top-right (1) to
            // bottom-right (2), in the corner order the callers use.
            edge(0, 3, a, xl0, cl0);
            edge(0, 3, b, xl1, cl1);
            edge(1, 2, a, xr0, cr0);
            edge(1, 2, b, xr1, cr1);
            const float slice[4][2] = {{xl0, a}, {xr0, a}, {xr1, b}, {xl1, b}};
            const UiColour slice_colours[4] = {cl0, cr0, cr1, cl1};
            push_colour_quad(slice, slice_colours);
        }
    };
    if (fade_depth_ <= 0.0f) {
        draw(cut_top, cut_bottom, 1);
        return;
    }
    // Only the two bands are sliced; everything between them is one quad, so a plate is not a
    // hundred pieces of itself. The three pieces have to stay inside the shape: a cell of the
    // plate's grid is often shorter than a band, and a middle piece measured from the far band
    // stretched that cell down the whole pane.
    const float band_end = std::clamp(fade_top_ + fade_depth_, cut_top, cut_bottom);
    const float middle_end = std::clamp(fade_bottom_ - fade_depth_, band_end, cut_bottom);
    draw(cut_top, band_end, band(cut_top, band_end));
    draw(band_end, middle_end, 1);
    draw(middle_end, cut_bottom, band(middle_end, cut_bottom));
}

int32_t UiRenderer::add_text(float x, float y, const std::string& text, UiColour colour,
                             float scale) {
    if (!font_.valid) {
        return 0;
    }
    const float start_x = x;
    for (const char c : text) {
        const int index = static_cast<int>(static_cast<unsigned char>(c)) - kFirstGlyph;
        if (index < 0 || index >= kGlyphCount) {
            continue;
        }
        const Glyph& glyph = font_.glyphs[index];
        if (glyph.width > 0 && glyph.height > 0) {
            push_quad(x + static_cast<float>(glyph.bearing_x) * scale,
                      y + static_cast<float>(font_.ascent - glyph.bearing_y) * scale,
                      static_cast<float>(glyph.width) * scale,
                      static_cast<float>(glyph.height) * scale, glyph.u0, glyph.v0, glyph.u1,
                      glyph.v1, colour, UiMode::kFont, 0);
        }
        x += static_cast<float>(glyph.advance) * scale;
    }
    return static_cast<int32_t>(x - start_x);
}


void UiRenderer::begin(VkExtent2D extent) {
    quad_count_ = 0;
    vertices_.clear();
    extent_width_ = static_cast<float>(extent.width);
    extent_height_ = static_cast<float>(extent.height);
}

void UiRenderer::draw(VkCommandBuffer cmd, VkDescriptorSet block_set) {
    if (pipeline_ == VK_NULL_HANDLE || quad_count_ == 0 || context_ == nullptr) {
        return;
    }
    // Inside the frame window, so `frame_slot()` names the slot this frame owns.
    const uint32_t slot = context_->frame_slot();
    if (mapped_[slot] == nullptr) {
        return;
    }
    const std::size_t bytes = vertices_.size() * sizeof(UiVertex);
    std::memcpy(mapped_[slot], vertices_.data(), bytes);

    const VkDescriptorSet sets[2] = {block_set, set_};
    const VkDeviceSize offset = 0;
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 2, sets, 0,
                            nullptr);
    vkCmdBindVertexBuffers(cmd, 0, 1, vertex_buffer_ + slot, &offset);
    const float screen[4] = {extent_width_, extent_height_, 0.0f, 0.0f};
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT, 0,
                       static_cast<uint32_t>(sizeof(screen)), screen);
    vkCmdDraw(cmd, static_cast<uint32_t>(vertices_.size()), 1, 0, 0);
}

void UiRenderer::destroy() {
    if (context_ == nullptr) {
        return;
    }
    const VkDevice device = context_->device();
    if (pipeline_ != VK_NULL_HANDLE) {
        vkDestroyPipeline(device, pipeline_, nullptr);
        pipeline_ = VK_NULL_HANDLE;
    }
    if (layout_ != VK_NULL_HANDLE) {
        vkDestroyPipelineLayout(device, layout_, nullptr);
        layout_ = VK_NULL_HANDLE;
    }
    for (uint32_t slot = 0; slot < Context::kFrameSlots; ++slot) {
        if (vertex_buffer_[slot] != VK_NULL_HANDLE) {
            vmaDestroyBuffer(context_->allocator(), vertex_buffer_[slot],
                             vertex_allocation_[slot]);
            vertex_buffer_[slot] = VK_NULL_HANDLE;
            vertex_allocation_[slot] = VK_NULL_HANDLE;
            mapped_[slot] = nullptr;
        }
    }
    if (pool_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorPool(device, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
        set_ = VK_NULL_HANDLE;
    }
    if (set_layout_ != VK_NULL_HANDLE) {
        vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
        set_layout_ = VK_NULL_HANDLE;
    }
    if (sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, sampler_, nullptr);
        sampler_ = VK_NULL_HANDLE;
    }
    if (font_sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, font_sampler_, nullptr);
        font_sampler_ = VK_NULL_HANDLE;
    }
    if (wheel_sampler_ != VK_NULL_HANDLE) {
        vkDestroySampler(device, wheel_sampler_, nullptr);
        wheel_sampler_ = VK_NULL_HANDLE;
    }
    if (wheel_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, wheel_view_, nullptr);
        wheel_view_ = VK_NULL_HANDLE;
    }
    if (wheel_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), wheel_image_, wheel_allocation_);
        wheel_image_ = VK_NULL_HANDLE;
        wheel_allocation_ = VK_NULL_HANDLE;
    }
    if (panel_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, panel_view_, nullptr);
        panel_view_ = VK_NULL_HANDLE;
    }
    if (panel_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), panel_image_, panel_allocation_);
        panel_image_ = VK_NULL_HANDLE;
        panel_allocation_ = VK_NULL_HANDLE;
    }
    if (font_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, font_view_, nullptr);
        font_view_ = VK_NULL_HANDLE;
    }
    if (font_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), font_image_, font_allocation_);
        font_image_ = VK_NULL_HANDLE;
        font_allocation_ = VK_NULL_HANDLE;
    }
    if (gui_view_ != VK_NULL_HANDLE) {
        vkDestroyImageView(device, gui_view_, nullptr);
        gui_view_ = VK_NULL_HANDLE;
    }
    if (gui_image_ != VK_NULL_HANDLE) {
        vmaDestroyImage(context_->allocator(), gui_image_, gui_allocation_);
        gui_image_ = VK_NULL_HANDLE;
        gui_allocation_ = VK_NULL_HANDLE;
    }
    context_ = nullptr;
}

} // namespace detail
} // namespace vk1

