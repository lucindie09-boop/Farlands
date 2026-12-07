#include "godot_bindings/skin_preview.hpp"

#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/global_constants.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/light3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr const char* kModelScene = "res://assets/models/player_model.tscn";
constexpr const char* kSkinManagerPath = "/root/SkinManager";

} // namespace

void SkinPreview::_ready() {
    // The camera must NOT be a child of the model: it would orbit with it, freezing the
    // view while the world-fixed lights play over the faces. The model stays put and the
    // camera orbits its AABB centre (the glb's origin is at the feet, not the middle).
    set_mouse_filter(Control::MOUSE_FILTER_STOP);
    set_stretch(true);
    build_viewport();
    build_model();
}

void SkinPreview::build_viewport() {
    SubViewport* const viewport = memnew(SubViewport);
    viewport->set_name("Viewport");
    viewport->set_transparent_background(true);
    viewport->set_msaa_3d(Viewport::MSAA_4X);
    add_child(viewport);

    Ref<Environment> env;
    env.instantiate();
    env->set_background(Environment::BG_COLOR);
    env->set_bg_color(Color(1, 1, 1, 1));
    env->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
    env->set_ambient_light_color(Color(1, 1, 1, 1));
    env->set_ambient_light_energy(0.35);
    Ref<World3D> world;
    world.instantiate();
    world->set_environment(env);
    viewport->set_world_3d(world);

    DirectionalLight3D* const sun = memnew(DirectionalLight3D);
    sun->set_param(Light3D::PARAM_ENERGY, 1.4);
    sun->set_rotation_degrees(Vector3(-45, -35, 0));
    viewport->add_child(sun);

    DirectionalLight3D* const fill = memnew(DirectionalLight3D);
    fill->set_param(Light3D::PARAM_ENERGY, 0.5);
    fill->set_rotation_degrees(Vector3(70, 140, 0));
    viewport->add_child(fill);
}

void SkinPreview::build_model() {
    SubViewport* const viewport = Object::cast_to<SubViewport>(get_child(0));
    if (viewport == nullptr) {
        return;
    }
    const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(kModelScene);
    const Ref<PackedScene> scene(Object::cast_to<PackedScene>(loaded.ptr()));
    if (scene.is_null()) {
        return;
    }
    Node* const node = scene->instantiate();
    model_ = Object::cast_to<Node3D>(node);
    if (model_ == nullptr) {
        if (node != nullptr) {
            node->queue_free();
        }
        return;
    }
    model_->set_scale(Vector3(0.9, 0.9, 0.9));
    viewport->add_child(model_);

    // A preview is a still: the native body's pose driver sways an idle body and the
    // head tracks the aim, and both are motion in a window whose whole job is showing a
    // texture. The flag also stops the body pose, so it stands as it was authored.
    model_->set("skip_head_look", true);
    model_->call("set_paint_color", paint_color_);
    model_->connect("texel_painted", Callable(this, "record_texel"));

    // Every glb mesh's vertex data starts at its own local origin (its segment's bottom)
    // and the node transform lifts each part, so `get_aabb()` on the mesh alone reports
    // raw geometry and the merged extent collapses to the legs. Compose the path
    // transform or the camera orbits the knees.
    AABB total;
    bool first = true;
    const Array children = model_->find_children("", "MeshInstance3D", true, false);
    for (int32_t i = 0; i < children.size(); ++i) {
        MeshInstance3D* const part = Object::cast_to<MeshInstance3D>(children[i]);
        if (part == nullptr || part->get_mesh().is_null()) {
            continue;
        }
        const AABB box =
            transform_aabb(part->get_mesh()->get_aabb(), model_->get_transform() * part->get_transform());
        if (first) {
            total = box;
            first = false;
        } else {
            total = total.merge(box);
        }
    }
    if (!first) {
        target_ = total.get_center();
    }

    camera_ = memnew(Camera3D);
    camera_->set_fov(70.0);
    camera_->make_current();
    viewport->add_child(camera_);
    update_camera();
}

AABB SkinPreview::transform_aabb(const AABB& box, const Transform3D& xform) {
    const Vector3 mn = box.position;
    const Vector3 mx = box.position + box.size;
    AABB out(xform.xform(mn), Vector3(0, 0, 0));
    out = out.expand(xform.xform(Vector3(mx.x, mn.y, mn.z)));
    out = out.expand(xform.xform(Vector3(mn.x, mx.y, mn.z)));
    out = out.expand(xform.xform(Vector3(mn.x, mn.y, mx.z)));
    out = out.expand(xform.xform(Vector3(mx.x, mx.y, mn.z)));
    out = out.expand(xform.xform(Vector3(mx.x, mn.y, mx.z)));
    out = out.expand(xform.xform(Vector3(mn.x, mx.y, mx.z)));
    out = out.expand(xform.xform(Vector3(mx.x, mx.y, mx.z)));
    return out;
}

void SkinPreview::update_camera() {
    if (camera_ == nullptr) {
        return;
    }
    const double pitch_r = pitch_ * Math_PI / 180.0;
    const double yaw_r = yaw_ * Math_PI / 180.0;
    const Vector3 dir(dist_ * std::cos(pitch_r) * std::sin(yaw_r), dist_ * std::sin(pitch_r),
                      dist_ * std::cos(pitch_r) * std::cos(yaw_r));
    camera_->set_global_position(target_ + dir);
    camera_->look_at(target_, Vector3(0, 1, 0));
}

bool SkinPreview::can_start_drag() const {
    Viewport* const viewport = get_viewport();
    if (viewport == nullptr) {
        return false;
    }
    Control* const hovered = viewport->gui_get_hovered_control();
    if (hovered == nullptr || hovered == this || Object::cast_to<ColorRect>(hovered) != nullptr) {
        return true;
    }
    // Gui hover can lag one event right after a button press: the last-pressed control is
    // still "hovered" though the pointer moved onto the preview, which would refuse the
    // very first drag. Geometry is the source of truth.
    const Vector2 pos = get_global_mouse_position();
    if (get_global_rect().has_point(pos) && !hovered->get_global_rect().has_point(pos)) {
        return true;
    }
    return false;
}

void SkinPreview::_input(const Ref<InputEvent>& event) {
    if (!is_visible_in_tree()) {
        return;
    }
    const Ref<InputEventKey> key = event;
    if (key.is_valid()) {
        if (key->is_pressed() && key->get_keycode() == Key::KEY_Z &&
            key->is_command_or_control_pressed()) {
            undo_last();
        }
        return;
    }

    const Ref<InputEventMouseButton> button = event;
    if (button.is_valid()) {
        const bool left = button->get_button_index() == MouseButton::MOUSE_BUTTON_LEFT;
        const bool right = button->get_button_index() == MouseButton::MOUSE_BUTTON_RIGHT;
        if (left && button->is_pressed()) {
            if (!can_start_drag()) {
                return;
            }
            get_viewport()->set_input_as_handled();
            handle_left_press();
        } else if (left) {
            if (painting_ || rotating_ || boxing_) {
                get_viewport()->set_input_as_handled();
            }
            handle_left_release();
        } else if (right && button->is_pressed()) {
            if (!can_start_drag()) {
                return;
            }
            get_viewport()->set_input_as_handled();
            zooming_ = true;
        } else if (right) {
            if (zooming_) {
                get_viewport()->set_input_as_handled();
            }
            zooming_ = false;
        }
        return;
    }

    const Ref<InputEventMouseMotion> motion = event;
    if (!motion.is_valid()) {
        return;
    }
    if (rotating_) {
        yaw_ -= motion->get_relative().x * 0.35;
        pitch_ = std::clamp(pitch_ - motion->get_relative().y * 0.35, -85.0, 85.0);
        update_camera();
        get_viewport()->set_input_as_handled();
    } else if (zooming_) {
        dist_ = std::clamp(dist_ - motion->get_relative().y * kZoomSpeed, kZoomMin, kZoomMax);
        update_camera();
        get_viewport()->set_input_as_handled();
    } else if (painting_) {
        paint_at_cursor();
        get_viewport()->set_input_as_handled();
    } else if (boxing_) {
        const Vector2 uv = raycast_uv();
        if (uv != Vector2(INFINITY, INFINITY)) {
            fill_box_live(uv);
        }
        get_viewport()->set_input_as_handled();
    }
}

// The left button behaves per tool; pressing empty space always orbits, whatever the
// tool.
void SkinPreview::handle_left_press() {
    const Vector2 uv = raycast_uv();
    if (uv == Vector2(INFINITY, INFINITY)) {
        rotating_ = true;
        return;
    }
    if (tool_ == kToolFill) {
        fill_face();
        return;
    }
    if (tool_ == kToolBox) {
        boxing_ = true;
        box_anchor_uv_ = uv;
        box_last_uv_ = uv;
        const Rect2 face = hit_face_rect();
        box_face_min_ = face.position;
        box_face_max_ = face.get_end();
        if (model_ != nullptr) {
            const Ref<Image> image = model_->call("get_paint_image");
            if (image.is_valid()) {
                const Ref<Resource> copy = image->duplicate();
                box_base_ = Ref<Image>(Object::cast_to<Image>(copy.ptr()));
            }
        }
        box_touched_.clear();
        fill_box_live(uv);
        return;
    }
    painting_ = true;
    stroke_.clear();
    // A new stroke must not interpolate from the previous one's last UV, or the first
    // paint draws a line.
    last_paint_uv_ = Vector2(INFINITY, INFINITY);
    prev_hit_mesh_ = nullptr;
    paint_at_cursor();
}

void SkinPreview::handle_left_release() {
    rotating_ = false;
    painting_ = false;
    if (boxing_) {
        finish_box();
    }
    commit_stroke();
}

void SkinPreview::set_uv_overlay(bool enabled) {
    if (model_ != nullptr && model_->has_method("set_uv_overlay")) {
        model_->call("set_uv_overlay", enabled);
    }
}

void SkinPreview::set_paint_color(const Color& color) {
    paint_color_ = color;
    if (model_ != nullptr && model_->has_method("set_paint_color")) {
        model_->call("set_paint_color", color);
    }
}

// Cycle the left-button tool. Any gesture in progress is finished first, so nothing
// already painted is lost.
void SkinPreview::set_tool(int32_t tool) {
    if (boxing_) {
        finish_box();
    }
    painting_ = false;
    commit_stroke();
    tool_ = tool;
}

void SkinPreview::set_noise(double severity) {
    if (model_ == nullptr || !model_->has_method("set_noise")) {
        return;
    }
    model_->call("set_noise", severity);
}

bool SkinPreview::save_skin(const String& path) {
    if (model_ == nullptr || !model_->has_method("get_paint_image")) {
        return false;
    }
    Node* const manager = get_node_or_null(kSkinManagerPath);
    if (manager == nullptr) {
        return false;
    }
    // The CLEAN (noise-free) image, so the noise slider stays reversible.
    Ref<Image> image;
    if (manager->has_method("get_clean_image")) {
        image = manager->call("get_clean_image");
    }
    if (image.is_null()) {
        image = model_->call("get_paint_image");
    }
    if (image.is_null()) {
        return false;
    }
    return image->save_png(path) == OK;
}

bool SkinPreview::load_skin(const String& path) {
    if (model_ == nullptr || !model_->has_method("load_skin_image")) {
        return false;
    }
    const Ref<Image> image = Image::load_from_file(path);
    if (image.is_null()) {
        return false;
    }
    // The undo history refers to the previous image's pixels, so it goes with it.
    rotating_ = false;
    painting_ = false;
    boxing_ = false;
    box_last_uv_ = Vector2(INFINITY, INFINITY);
    box_touched_.clear();
    box_base_ = Ref<Image>();
    commit_stroke();
    stroke_.clear();
    undo_.clear();
    last_paint_uv_ = Vector2(INFINITY, INFINITY);
    prev_hit_mesh_ = nullptr;
    // Noise is NOT reset here: the loaded image is clean and the menu re-applies the
    // sidecar value after loading.
    model_->call("load_skin_image", image);
    emit_signal("paint_history_changed", false);
    return true;
}

void SkinPreview::record_texel(int64_t px, int64_t py, const Color& old_color,
                               const Color& new_color) {
    stroke_.push_back(
        {static_cast<int32_t>(px), static_cast<int32_t>(py), old_color, new_color});
}

void SkinPreview::commit_stroke() {
    if (stroke_.empty()) {
        return;
    }
    undo_.push_back(stroke_);
    stroke_.clear();
    emit_signal("paint_history_changed", true);
}

void SkinPreview::undo_last() {
    commit_stroke();
    if (undo_.empty() || model_ == nullptr) {
        return;
    }
    // Revert in reverse paint order, so a texel painted twice in one stroke ends at its
    // pre-stroke colour rather than the stale "old" value of the earlier entry.
    Stroke stroke = undo_.back();
    undo_.pop_back();
    for (std::size_t i = stroke.size(); i > 0; --i) {
        const TexelEdit& edit = stroke[i - 1];
        model_->call("undo_texel", edit.x, edit.y, edit.old_color);
    }
    emit_signal("paint_history_changed", !undo_.empty());
}

void SkinPreview::_bind_methods() {
    ADD_SIGNAL(MethodInfo("paint_history_changed", PropertyInfo(Variant::BOOL, "has_undo")));
    ClassDB::bind_method(D_METHOD("set_paint_color", "color"), &SkinPreview::set_paint_color);
    ClassDB::bind_method(D_METHOD("set_tool", "tool"), &SkinPreview::set_tool);
    ClassDB::bind_method(D_METHOD("set_uv_overlay", "enabled"), &SkinPreview::set_uv_overlay);
    ClassDB::bind_method(D_METHOD("set_noise", "severity"), &SkinPreview::set_noise);
    ClassDB::bind_method(D_METHOD("save_skin", "path"), &SkinPreview::save_skin);
    ClassDB::bind_method(D_METHOD("load_skin", "path"), &SkinPreview::load_skin);
    ClassDB::bind_method(D_METHOD("undo_last"), &SkinPreview::undo_last);
    ClassDB::bind_method(D_METHOD("record_texel", "px", "py", "old_color", "new_color"),
                         &SkinPreview::record_texel);
    ClassDB::bind_method(D_METHOD("get_tool"), &SkinPreview::get_tool);
    ClassDB::bind_method(D_METHOD("get_paint_color"), &SkinPreview::get_paint_color);
    ClassDB::bind_method(D_METHOD("get_undo_depth"), &SkinPreview::get_undo_depth);
}
