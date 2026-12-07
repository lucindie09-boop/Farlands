#ifndef FARLANDS_GODOT_BINDINGS_SKIN_PREVIEW_HPP
#define FARLANDS_GODOT_BINDINGS_SKIN_PREVIEW_HPP

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/sub_viewport_container.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/transform3d.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cmath>
#include <cstdint>
#include <unordered_set>
#include <vector>

// Drag-to-orbit preview of the player body, the skin maker's canvas, native (ported from
// scripts/skin_preview.gd, now deleted).
//
// The body is a real `player_model.tscn` instance with its pose driver switched off
// (`skip_head_look`), because a preview is a still: an idle sway and a head that tracks
// the aim are motion in a window whose whole job is showing a texture.
//
// Painting happens on the model's own 64x64 skin atlas, through the methods
// `PlayerModel` already binds (`paint_texel`, `fill_uv_rect`, `undo_texel`,
// `get_paint_image`, `load_skin_image`, `set_noise`, `set_uv_overlay`) and its
// `texel_painted` signal. Three things there are the script's and stay:
//  - the raycast walks every body mesh's TRIANGLES (a MeshInstance3D has no physics
//    geometry) and remembers which mesh was hit;
//  - a drag only interpolates between samples on the SAME mesh, because the atlas packs
//    each body part into its own island and a straight line across atlas space would
//    paint a streak through every island on the way;
//  - the box tool paints live and trims on release from a pre-drag snapshot, so one undo
//    step matches what is on screen.
class SkinPreview : public godot::SubViewportContainer {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(SkinPreview, godot::SubViewportContainer)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    static constexpr double kZoomSpeed = 0.25;
    static constexpr double kZoomMin = 8.0;
    static constexpr double kZoomMax = 70.0;
    // The skin atlas is 64x64.
    static constexpr int32_t kAtlas = 64;
    static constexpr double kTexel = 1.0 / 64.0;
    // A UV gap beyond which two samples are on different islands, so a drag must not
    // bridge them (it would be a long streak down the atlas).
    static constexpr double kUVBreakDistance = 2.0 / 64.0;
    static constexpr int32_t kToolDraw = 0;
    static constexpr int32_t kToolFill = 1;
    static constexpr int32_t kToolBox = 2;

    SkinPreview() = default;

    static void _bind_methods();

    void _ready() override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;

    // --- the settings menu's surface ------------------------------------------------------
    void set_paint_color(const godot::Color& color);
    void set_tool(int32_t tool);
    void set_uv_overlay(bool enabled);
    void set_noise(double severity);
    bool save_skin(const godot::String& path);
    bool load_skin(const godot::String& path);
    void undo_last();
    // The model's `texel_painted` signal: every edit the model makes is one stroke entry.
    void record_texel(int64_t px, int64_t py, const godot::Color& old_color,
                      const godot::Color& new_color);

    // Probe surface: the tool, the brush and the undo depth the menu's button follows.
    [[nodiscard]] int32_t get_tool() const { return tool_; }
    [[nodiscard]] godot::Color get_paint_color() const { return paint_color_; }
    [[nodiscard]] int32_t get_undo_depth() const {
        return static_cast<int32_t>(undo_.size());
    }

private:
    struct TexelEdit {
        int32_t x = 0;
        int32_t y = 0;
        godot::Color old_color;
        godot::Color new_color;
    };
    using Stroke = std::vector<TexelEdit>;
    using CellSet = std::unordered_set<int32_t>;

    void build_viewport();
    void build_model();
    [[nodiscard]] static godot::AABB transform_aabb(const godot::AABB& box,
                                                    const godot::Transform3D& xform);
    void update_camera();
    [[nodiscard]] bool can_start_drag() const;
    void handle_left_press();
    void handle_left_release();

    [[nodiscard]] godot::Vector2 raycast_uv();
    void paint_at_cursor();
    void fill_face();
    [[nodiscard]] godot::Rect2 hit_face_rect() const;
    [[nodiscard]] bool uv_on_box_face(const godot::Vector2& uv) const;
    void fill_box_live(const godot::Vector2& uv);
    [[nodiscard]] CellSet box_cell_set(const godot::Vector2& uv) const;
    void finish_box();
    void commit_box_stroke();
    void commit_stroke();

    godot::Camera3D* camera_ = nullptr;
    godot::Node3D* model_ = nullptr;
    godot::Vector3 target_ = godot::Vector3(0, 16, 0);
    double yaw_ = -35.0;
    double pitch_ = 14.0;
    double dist_ = 34.0;
    bool rotating_ = false;
    bool zooming_ = false;
    bool painting_ = false;
    godot::Color paint_color_ = godot::Color(1, 1, 1, 1);
    godot::Vector2 last_paint_uv_ = godot::Vector2(INFINITY, INFINITY);
    godot::MeshInstance3D* last_hit_mesh_ = nullptr;
    godot::MeshInstance3D* prev_hit_mesh_ = nullptr;
    godot::PackedVector2Array last_hit_uvs_;
    int32_t tool_ = kToolDraw;

    bool boxing_ = false;
    godot::Vector2 box_anchor_uv_;
    godot::Vector2 box_last_uv_ = godot::Vector2(INFINITY, INFINITY);
    godot::Vector2 box_face_min_;
    godot::Vector2 box_face_max_;
    godot::Ref<godot::Image> box_base_;
    CellSet box_touched_;

    Stroke stroke_;
    std::vector<Stroke> undo_;
};

#endif // FARLANDS_GODOT_BINDINGS_SKIN_PREVIEW_HPP
