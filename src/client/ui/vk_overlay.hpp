#ifndef FARLANDS_VK_OVERLAY_HPP
#define FARLANDS_VK_OVERLAY_HPP

// -----------------------------------------------------------------------------
// What V1 draws on top of the world: the selected block's outline and the
// crosshair.
//
// Neither shape is invented here. The outline is `render/block_outline_mesh.hpp`'s
// own edge geometry -- the same builder the Godot outline node uses, so a slab and a
// full cube outline the way the game outlines them -- and the crosshair is
// `render/crosshair_shape.hpp`'s span maths, the port of scripts/crosshair.gd. This
// file only gets them onto the screen: one pipeline, one vertex buffer, two draws.
//
// One shader pair serves both (src/client/render/shaders/overlay.*). The difference between a
// world-space box and a screen-space reticle is the matrix in the push constant, so
// the outline gets the camera's view-projection and the crosshair gets the identity.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "src/client/render/vk_allocator.hpp"
#include "src/client/render/vk_context.hpp"
#include "src/client/render/vk_scene_pass.hpp"
#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class Context;

struct OverlaySettings {
    // Crosshair rows (`gui/cross_*`, `gui/dot_*`, `gui/top_line_enabled`).
    bool cross_enabled = true;
    farlands::Color cross_color{0.95f, 0.95f, 0.95f, 1.0f};
    int32_t cross_length = 9;
    int32_t cross_thickness = 2;
    float cross_opacity = 1.0f;
    int32_t cross_spacing = 0;
    double cross_rotation = 0.0;
    bool top_line_enabled = true;
    bool cross_contrast = true;
    bool dot_enabled = false;
    farlands::Color dot_color{0.95f, 0.95f, 0.95f, 1.0f};
    int32_t dot_size = 3;
    float dot_opacity = 1.0f;
    double dot_rotation = 0.0;
    bool cross_dot_collision = true;
    bool dot_contrast = false;

    // Block outline rows (`gui/outline_*`, `gui/fill_*`).
    bool outline_enabled = true;
    farlands::Color outline_color{0.05f, 0.05f, 0.05f, 1.0f};
    float outline_thickness = 0.1f;
    float outline_opacity = 1.0f;
    bool outline_pulse_enabled = false;
    float outline_pulse_speed = 2.0f;
    float outline_pulse_min_opacity = 0.3f;
    float outline_pulse_max_opacity = 1.0f;
    bool fill_enabled = false;
    farlands::Color fill_color{0.0f, 0.0f, 0.0f, 1.0f};
    float fill_opacity = 0.3f;
    bool fill_pulse_enabled = false;
    float fill_pulse_speed = 2.0f;
    float fill_pulse_min_opacity = 0.1f;
    float fill_pulse_max_opacity = 0.5f;
};

class Overlay {
public:
    // `shader_dir` is where `overlay.vert.spv` and `overlay.frag.spv` are read from,
    // the same directory the chunk pipeline takes.
    bool create(Context& context, const char* shader_dir);
    void destroy();

    // The outline of one block, in world space. Called before `record`; two calls in
    // one frame draw two boxes.
    void add_block_outline(float x, float y, float z, float opacity = 1.0f);
    void add_block_fill(float x, float y, float z, float opacity);

    // The break crack on the block being mined, in world space: stage 0 is the first
    // picture and stage 9 the last, from the game's own ten crack sprites. The geometry
    // is read from those pictures at create (vk_overlay_crack.cpp), so a stage shows the
    // game's crack and not a second pattern.
    void add_break_crack(float x, float y, float z, int32_t stage);

    // One flat triangle in world space: a mob's part. Colour per triangle, no texture and no
    // light of its own -- the caller shades the face, because it knows which way the face points.
    void add_triangle(const farlands::Vec3& a, const farlands::Vec3& b, const farlands::Vec3& c,
                      const float colour[3]);
    // One quad as four corners and two triangles, in the same vertex format `add_triangle`
    // writes. A face built from two separate `add_triangle` calls came out with one of the
    // two triangles in the wrong place; four corners and six indices is the form the
    // outline's edges use, and it draws correctly.
    void add_quad(const farlands::Vec3& a, const farlands::Vec3& b, const farlands::Vec3& c,
                  const farlands::Vec3& d, const float colour[3]);
    // One quad drawn as geometry rather than as a mark: it writes depth, so a figure built from
    // many of them hides its own far faces instead of painting them over its near ones. The
    // marks' pipeline cannot do that (a mark must not occlude anything), so these go to a
    // second pipeline with only the depth write changed.
    void add_solid_quad(const farlands::Vec3& a, const farlands::Vec3& b, const farlands::Vec3& c,
                        const farlands::Vec3& d, const float colour[3]);

    // The pose path's cell markers (`pose_clone_debug.cpp:225-230`): one filled cube per
    // route cell, its own colour's alpha included. They go to a third pipeline that adds
    // light instead of blending towards the frame and tests no depth, because the game's
    // marker material sets exactly those three flags -- additive, depth test off, depth
    // write off -- so a marker inside a hill still reads and overlapping cells brighten.
    void add_path_cube(const farlands::Vec3& min, const farlands::Vec3& max,
                       const float colour[4]);

    // A box's twelve edges, in world space, as thin quads: the debug overlays' one shape
    // (`render/debug_marks.hpp`). Each edge is two quads in two planes, so it reads from any
    // side; `thickness` is in blocks, and 0.02 is a line a block wide at arm's length.
    void add_box_outline(const farlands::Vec3& min, const farlands::Vec3& max,
                         const float colour[3], float thickness = 0.02f);

    // The reticle is no longer this class's: it is drawn as screen pixels after the world is
    // final, so each of its pixels reads the frame under itself (`draw_crosshair_marks`, in
    // vk_overlay_marks.cpp, through the HUD's rectangle batching).

    // A sheen band across a card's face, in screen pixels: the band's own light, sliced along
    // the sweep so its two edges fade rather than ending on a straight cut. `seconds` is the
    // run's clock and `unit` the GUI scale in pixels; the rule is `ui/sheen_math.hpp`'s.
    void add_sheen(float x, float y, float w, float h, float seconds, float unit,
                   VkExtent2D extent);

    // The drop shadow behind a block of settings rows, in screen pixels: the plate the rows
    // stand on, fading out over the blur. `ui/sheen_math.hpp`'s rounded box, sampled on a
    // grid so all four edges soften.
    void add_section_shadow(float x, float y, float w, float h, VkExtent2D extent);

    // Records the frame's marks. Called AFTER the world's own draws, so the outline
    // tests against the depth the terrain wrote and is hidden by a hill in front of it.
    // `has_block` puts a box around that block, `breaking` its crack at `break_stage`.
    // `boxes` is the block's resolved selection shape (six floats per box: min xyz,
    // max xyz) and `box_count` how many; null or zero outlines the whole cell.
    void draw_frame(VkCommandBuffer cmd, const float view_projection[16], bool has_block,
                    float block_x, float block_y, float block_z, bool breaking,
                    int32_t break_stage, float seconds = 0.0f, const float* boxes = nullptr,
                    int32_t box_count = 0);
    // Chooses the shape the outline and the fill are built from: the edge mesh and
    // the fill bounds are rebuilt only when the box set or the thickness differs.
    void set_outline_shape(const float* boxes, int32_t box_count);
    void rebuild_outline_shape_();
    // The shape the current outline was built from: six floats a box, and its fill bounds.
    std::vector<float> built_boxes_;
    float fill_lo_[3] = {0.0f, 0.0f, 0.0f};
    float fill_hi_[3] = {1.0f, 1.0f, 1.0f};

    [[nodiscard]] OverlaySettings& settings() { return settings_; }
    [[nodiscard]] const OverlaySettings& settings() const { return settings_; }
    void set_outline_thickness(float thickness);

    void record(VkCommandBuffer cmd, const float view_projection[16]);

    // How many verts the block outline is made of, for the run's own log line: an
    // outline that quietly became empty would otherwise look like a thin box nobody
    // could see.
    [[nodiscard]] uint32_t outline_vertex_count() const {
        return static_cast<uint32_t>(cube_positions_.size() / 3);
    }

    // Follows the scene pass (see ChunkPipeline::sync_scene_pass). All of this class's pipelines
    // name it -- the marks', the solid quads' and the path markers' -- so all are rebuilt together.
    void sync_scene_pass(VkRenderPass pass, uint64_t generation);

private:
    bool ensure_capacity(VkDeviceSize bytes);
    bool ensure_path_capacity(VkDeviceSize bytes);
    // The path markers' own draw, split to vk_overlay_path.cpp at the line cap; `record`
    // calls it last.
    void record_path_markers(VkCommandBuffer cmd, const float view_projection[16]);
    // The pipeline objects against `pass`: the buffer, the layout and the unit cube built in
    // `create` do not name a render pass and are not rebuilt with it.
    bool build_pipelines(VkRenderPass pass);

    Context* context_ = nullptr;
    std::string shader_dir_;
    detail::ScenePassStamp stamp_{};
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    // The same pipeline with the depth write on, for the quads `add_solid_quad` collects.
    VkPipeline solid_pipeline_ = VK_NULL_HANDLE;
    // The pose path's own: additive blend and no depth test at all, the game's marker
    // material's three settings. Its geometry rides a second buffer because it is drawn
    // after the marks' own runs, not between them.
    VkPipeline path_pipeline_ = VK_NULL_HANDLE;
    // Both host-written buffers exist once per in-flight slot (`Context::kFrameSlots`): a
    // frame writes into the slot `frame_slot()` names, whose previous GPU use is two frames
    // back and already waited on by `begin_frame`. Growth in `ensure_capacity` destroys
    // only the current slot's old buffer, which is safe for the same reason.
    VkBuffer buffer_[Context::kFrameSlots] = {};
    VmaAllocation allocation_[Context::kFrameSlots] = {};
    VkDeviceSize capacity_[Context::kFrameSlots] = {};
    // The mark buffer stays mapped for the run: a frame writes straight into it and flushes
    // only the range it filled, instead of mapping, flushing every byte ever staged and
    // unmapping. The path buffer is mapped per record instead (vk_overlay_path.cpp).
    void* mapped_[Context::kFrameSlots] = {};
    VkBuffer path_buffer_[Context::kFrameSlots] = {};
    VmaAllocation path_allocation_[Context::kFrameSlots] = {};
    VkDeviceSize path_capacity_[Context::kFrameSlots] = {};

    // The unit-cube outline, built once: xyz triplets and indices, in the vertex format
    // this pipeline reads (position only is not the format; the colour is added when the
    // frame's buffer is filled).
    std::vector<float> cube_positions_;
    std::vector<uint32_t> cube_indices_;
    // The cell's six faces, for the fill row: the same unit box, drawn as surfaces.
    std::vector<float> fill_positions_;
    std::vector<uint32_t> fill_indices_;
    OverlaySettings settings_{};
    float built_outline_thickness_ = 0.1f;

    // The ten crack stages, in the same form: a stage's positions in block-local space,
    // shifted by the mined block's cell when the frame is filled.
    std::vector<std::vector<float>> crack_positions_;
    std::vector<std::vector<uint32_t>> crack_indices_;

    // This frame's buffer contents: the boxes, the crack and the bodies.
    std::vector<float> verts_;
    std::vector<uint32_t> indices_;
    // The solid quads' own run of indices, drawn with `solid_pipeline_`.
    uint32_t solid_first_ = 0;
    uint32_t solid_count_ = 0;

    // The path markers' own buffer contents, drawn last with `path_pipeline_`.
    std::vector<float> path_verts_;
    std::vector<uint32_t> path_indices_;
};

} // namespace vk1

#endif // FARLANDS_VK_OVERLAY_HPP
