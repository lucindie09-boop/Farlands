#ifndef FARLANDS_GODOT_BINDINGS_BLOCK_PREVIEW_HPP
#define FARLANDS_GODOT_BINDINGS_BLOCK_PREVIEW_HPP

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/sub_viewport_container.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <cmath>
#include <cstdint>
#include <unordered_set>
#include <vector>

// Drag-to-orbit preview of a block for the block maker, native (ported from
// scripts/block_preview.gd, now deleted). The settings menu builds it once per page and
// calls the same handful of methods the script had.
//
// It is the skin maker's preview with one texture instead of an atlas: a unit cube
// scaled to 12, a colour wheel's colour as the brush, and three tools on the left
// button — DRAW paints the texel under the cursor, FILL floods the clicked FACE, BOX
// drags a rectangle. Right-drag always zooms, and pressing empty space always orbits.
//
// Two behaviours are worth knowing before touching this:
//  - the face is found by raycasting the cube's TRIANGLES, not by physics: a
//    MeshInstance3D has no collision geometry, so the hit triangle's UV corners are what
//    tells FILL which texels to paint.
//  - the box tool paints live and then trims on release. Cells pulled back out of the
//    rectangle are restored from a pre-drag snapshot, so the undo step matches what is
//    on screen rather than the last mouse position before release.
//
// The paint itself belongs to BlockManager (one 16x16 Image and the texture every cube
// points at), which outlives the page: closing and reopening the maker keeps the block
// and the noise slider exactly as they were.
class BlockPreview : public godot::SubViewportContainer {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(BlockPreview, godot::SubViewportContainer)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr double kZoomSpeed = 0.25;
    static constexpr double kZoomMin = 12.0;
    static constexpr double kZoomMax = 40.0;
    // Block textures are 16x16, and the cube maps every face onto the same 0..1 space.
    static constexpr int32_t kAtlas = 16;
    static constexpr double kTexel = 1.0 / 16.0;

    BlockPreview() = default;

    static void _bind_methods();

    void _ready() override;
    // All pointer handling lives here rather than in `_gui_input`, so a drag works
    // anywhere on the block page and a release outside the window still ends it.
    void _input(const godot::Ref<godot::InputEvent>& event) override;

    // --- the settings menu's surface ------------------------------------------------------
    void set_tool(const godot::String& tool_name);
    void set_color(const godot::Color& color);
    void set_uv_overlay(bool enabled);
    void set_noise(double severity);
    bool save_block(const godot::String& path);
    bool load_block(const godot::String& path);
    void undo();

    // Probe surface: the tool, the brush, and the undo depth the menu's button follows.
    [[nodiscard]] godot::String get_tool() const { return tool_; }
    [[nodiscard]] godot::Color get_color() const { return color_; }
    [[nodiscard]] int32_t get_undo_depth() const {
        return static_cast<int32_t>(undo_.size());
    }

private:
    // One texel of one stroke: where it is, and the colour either side of the edit.
    struct TexelEdit {
        int32_t x = 0;
        int32_t y = 0;
        godot::Color old_color;
        godot::Color new_color;
    };
    using Stroke = std::vector<TexelEdit>;
    using CellSet = std::unordered_set<int32_t>;

    void ensure_viewport();
    void setup_scene();
    [[nodiscard]] godot::Ref<godot::ArrayMesh> build_cube_mesh();
    void apply_block_texture();
    void update_camera();
    [[nodiscard]] bool can_start_drag() const;

    void handle_left_click();
    void handle_left_release();
    void handle_paint_motion();

    void paint_at_cursor();
    // Records the hit triangle's UV corners as a side effect, which is what FILL paints.
    godot::Vector2 local_uv_from_mouse();
    void paint_texel(double u, double v);
    void flood_fill();
    [[nodiscard]] godot::Rect2 hit_face_rect() const;
    [[nodiscard]] bool uv_on_box_face(const godot::Vector2& uv) const;
    void fill_box_live(const godot::Vector2& uv);
    [[nodiscard]] CellSet box_cell_set(const godot::Vector2& uv) const;
    void finish_box();
    void commit_box_stroke();
    void record_stroke_texel(int32_t px, int32_t py, const godot::Color& old_color,
                             const godot::Color& new_color);
    void commit_stroke();

    // BlockManager, when the page is up. Null is normal (a probe with no menu).
    [[nodiscard]] godot::Node* block_manager() const;
    [[nodiscard]] godot::Ref<godot::Image> block_image() const;

    godot::Camera3D* camera_ = nullptr;
    godot::MeshInstance3D* cube_ = nullptr;
    godot::Vector3 target_;
    double yaw_ = -35.0;
    double pitch_ = 14.0;
    double dist_ = 37.0;
    bool rotating_ = false;
    bool zooming_ = false;
    bool painting_ = false;
    godot::Vector2 last_paint_uv_ = godot::Vector2(INFINITY, INFINITY);
    godot::String tool_ = "DRAW";
    godot::Color color_ = godot::Color(1, 1, 1, 1);
    // The hit triangle's UV corners, which is what makes FILL the clicked face.
    godot::PackedVector2Array last_hit_uvs_;

    bool box_active_ = false;
    godot::Vector2 box_anchor_uv_ = godot::Vector2(INFINITY, INFINITY);
    godot::Vector2 box_last_uv_ = godot::Vector2(INFINITY, INFINITY);
    godot::Vector2 box_face_min_ = godot::Vector2(INFINITY, INFINITY);
    godot::Vector2 box_face_max_ = godot::Vector2(INFINITY, INFINITY);
    godot::Ref<godot::Image> box_base_;
    CellSet box_touched_;

    Stroke stroke_;
    std::vector<Stroke> undo_;
    bool uv_overlay_enabled_ = false;
};

#endif // FARLANDS_GODOT_BINDINGS_BLOCK_PREVIEW_HPP
