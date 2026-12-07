#include "godot_bindings/block_preview.hpp"

#include "godot_bindings/viewmodel_meshes.hpp"

#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/global_constants.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/light3d.hpp>
#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr const char* kBlockManagerPath = "/root/BlockManager";
constexpr const char* kUVOverlayShader = "res://assets/shaders/block_uv_overlay.gdshader";

} // namespace

Node* BlockPreview::block_manager() const {
    return get_node_or_null(kBlockManagerPath);
}

Ref<Image> BlockPreview::block_image() const {
    Node* const manager = block_manager();
    if (manager == nullptr) {
        return Ref<Image>();
    }
    return manager->call("get_image");
}

void BlockPreview::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_STOP);
    set_stretch(true);
    ensure_viewport();
    setup_scene();
    set_color(color_);
    set_tool(tool_);
}

void BlockPreview::ensure_viewport() {
    if (get_child_count() > 0) {
        return;
    }
    SubViewport* const viewport = memnew(SubViewport);
    viewport->set_name("Viewport");
    viewport->set_transparent_background(true);
    viewport->set_size(Vector2i(400, 400));
    viewport->set_msaa_3d(Viewport::MSAA_4X);
    add_child(viewport);

    // The same white studio the skin maker uses, so the two previews sit on the page as
    // one family rather than two lighting setups.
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
}

void BlockPreview::setup_scene() {
    SubViewport* const viewport = Object::cast_to<SubViewport>(get_child(0));
    if (viewport == nullptr) {
        return;
    }
    viewport->set_transparent_background(true);

    DirectionalLight3D* const sun = memnew(DirectionalLight3D);
    sun->set_param(Light3D::PARAM_ENERGY, 1.4);
    sun->set_rotation_degrees(Vector3(-45, -35, 0));
    viewport->add_child(sun);

    DirectionalLight3D* const fill = memnew(DirectionalLight3D);
    fill->set_param(Light3D::PARAM_ENERGY, 0.5);
    fill->set_rotation_degrees(Vector3(70, 140, 0));
    viewport->add_child(fill);

    cube_ = memnew(MeshInstance3D);
    cube_->set_mesh(build_cube_mesh());
    // A unit cube scaled to 12: the default distance (37) is about 90% of the way out,
    // and the closest zoom (12) is still farther than the cube's corner radius (~10.4),
    // so zooming in never clips through the block.
    cube_->set_scale(Vector3(12.0, 12.0, 12.0));
    viewport->add_child(cube_);

    if (cube_->get_mesh().is_valid()) {
        target_ = cube_->get_mesh()->get_aabb().get_center();
    }

    camera_ = memnew(Camera3D);
    camera_->set_fov(70.0);
    camera_->make_current();
    viewport->add_child(camera_);

    apply_block_texture();
    update_camera();
}

Ref<ArrayMesh> BlockPreview::build_cube_mesh() {
    // The shared cube geometry (ViewmodelMeshes): explicit UVs spanning 0-1 with
    // texture-top = world-top on every face, so a painted texel lands where the maker
    // shows it.
    const Dictionary data = ViewmodelMeshes::build_cube_mesh();
    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    if (data.is_empty()) {
        return mesh;
    }
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = data.get("verts", PackedVector3Array());
    arrays[Mesh::ARRAY_TEX_UV] = data.get("uvs", PackedVector2Array());
    arrays[Mesh::ARRAY_NORMAL] = data.get("normals", PackedVector3Array());
    arrays[Mesh::ARRAY_INDEX] = data.get("indices", PackedInt32Array());
    mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    return mesh;
}

void BlockPreview::apply_block_texture() {
    Node* const manager = block_manager();
    if (manager == nullptr || cube_ == nullptr) {
        return;
    }
    const Ref<Texture2D> texture = manager->call("get_texture");
    if (texture.is_null()) {
        return;
    }
    Ref<StandardMaterial3D> material;
    material.instantiate();
    material->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
    material->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
    material->set_albedo(Color(1, 1, 1, 1));
    material->set_roughness(1.0);

    if (uv_overlay_enabled_) {
        const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(kUVOverlayShader);
        const Ref<Shader> shader(Object::cast_to<Shader>(loaded.ptr()));
        if (shader.is_valid()) {
            Ref<ShaderMaterial> overlay;
            overlay.instantiate();
            overlay->set_shader(shader);
            overlay->set_shader_parameter("grid_color", Color(0.0, 0.0, 0.0, 0.9));
            overlay->set_shader_parameter("cells", 16.0);
            overlay->set_shader_parameter("line_thickness", 1.5);
            material->set_next_pass(overlay);
        }
    }
    cube_->set_surface_override_material(0, material);
}

void BlockPreview::update_camera() {
    if (camera_ == nullptr) {
        return;
    }
    const double pitch_r = pitch_ * Math_PI / 180.0;
    const double yaw_r = yaw_ * Math_PI / 180.0;
    camera_->set_position(target_ + Vector3(dist_ * std::cos(pitch_r) * std::sin(yaw_r),
                                           dist_ * std::sin(pitch_r),
                                           dist_ * std::cos(pitch_r) * std::cos(yaw_r)));
    camera_->look_at(target_, Vector3(0, 1, 0));
}

bool BlockPreview::can_start_drag() const {
    // Don't steal presses that landed on an interactive control (the colour wheel, its
    // rows, the page's buttons). Empty page space and the preview itself are fair game.
    Viewport* const viewport = get_viewport();
    if (viewport == nullptr) {
        return false;
    }
    Control* const hovered = viewport->gui_get_hovered_control();
    if (hovered == nullptr || hovered == this || Object::cast_to<ColorRect>(hovered) != nullptr) {
        return true;
    }
    // Gui hover can lag one event right after a button press: the last-pressed button is
    // still "hovered" though the pointer already moved onto the preview, which would
    // refuse the very first drag. Geometry is the source of truth.
    const Vector2 pos = get_global_mouse_position();
    if (get_global_rect().has_point(pos) && !hovered->get_global_rect().has_point(pos)) {
        return true;
    }
    return false;
}

void BlockPreview::_input(const Ref<InputEvent>& event) {
    if (!is_visible_in_tree()) {
        return;
    }
    const Ref<InputEventKey> key = event;
    if (key.is_valid()) {
        if (key->is_pressed() && key->get_keycode() == Key::KEY_Z &&
            key->is_command_or_control_pressed()) {
            undo();
            get_viewport()->set_input_as_handled();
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
            handle_left_click();
        } else if (left) {
            if (painting_ || rotating_ || box_active_) {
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
        handle_paint_motion();
        get_viewport()->set_input_as_handled();
    } else if (box_active_) {
        // A drag outside the face keeps the last good rectangle: the box never collapses
        // to the anchor pixel because the cursor crossed another face.
        const Vector2 uv = local_uv_from_mouse();
        if (uv != Vector2(INFINITY, INFINITY)) {
            fill_box_live(uv);
        }
        get_viewport()->set_input_as_handled();
    }
}

void BlockPreview::handle_left_click() {
    const Vector2 uv = local_uv_from_mouse();
    if (uv == Vector2(INFINITY, INFINITY)) {
        rotating_ = true;
        return;
    }
    painting_ = true;

    if (tool_ == "DRAW") {
        stroke_.clear();
        // A new stroke must not interpolate from the previous one's last UV, or the
        // first paint draws a line.
        last_paint_uv_ = Vector2(INFINITY, INFINITY);
        paint_at_cursor();
    } else if (tool_ == "FILL") {
        flood_fill();
    } else if (tool_ == "BOX") {
        box_anchor_uv_ = uv;
        box_last_uv_ = uv;
        const Rect2 face = hit_face_rect();
        if (face.size.x > 0 && face.size.y > 0) {
            box_face_min_ = face.position;
            box_face_max_ = face.get_end();
        } else {
            // Fallback: the whole texture, if face detection failed.
            box_face_min_ = Vector2(0, 0);
            box_face_max_ = Vector2(1, 1);
        }
        Node* const manager = block_manager();
        const Ref<Image> image = block_image();
        if (manager != nullptr && image.is_valid()) {
            const Ref<Resource> copy = image->duplicate();
            box_base_ = Ref<Image>(Object::cast_to<Image>(copy.ptr()));
        } else {
            box_base_ = Ref<Image>();
        }
        box_touched_.clear();
        fill_box_live(uv);
        box_active_ = true;
    }
}

void BlockPreview::handle_left_release() {
    rotating_ = false;
    painting_ = false;
    if (box_active_) {
        finish_box();
        box_active_ = false;
        box_anchor_uv_ = Vector2(INFINITY, INFINITY);
        box_last_uv_ = Vector2(INFINITY, INFINITY);
        box_face_min_ = Vector2(INFINITY, INFINITY);
        box_face_max_ = Vector2(INFINITY, INFINITY);
    }
    commit_stroke();
}

void BlockPreview::handle_paint_motion() {
    if (tool_ == "DRAW") {
        paint_at_cursor();
    } else if (tool_ == "BOX" && box_active_) {
        const Vector2 uv = local_uv_from_mouse();
        if (uv != Vector2(INFINITY, INFINITY)) {
            fill_box_live(uv);
        }
    }
}

void BlockPreview::set_tool(const String& tool_name) {
    // Finish any in-progress box when switching tools, so nothing already painted is
    // lost and nothing is left half-recorded.
    if (box_active_) {
        finish_box();
        box_active_ = false;
        box_anchor_uv_ = Vector2(INFINITY, INFINITY);
        box_last_uv_ = Vector2(INFINITY, INFINITY);
        box_face_min_ = Vector2(INFINITY, INFINITY);
        box_face_max_ = Vector2(INFINITY, INFINITY);
    }
    painting_ = false;
    rotating_ = false;
    commit_stroke();
    tool_ = tool_name;
}

void BlockPreview::set_color(const Color& color) { color_ = color; }

void BlockPreview::set_uv_overlay(bool enabled) {
    uv_overlay_enabled_ = enabled;
    apply_block_texture();
}

void BlockPreview::set_noise(double severity) {
    Node* const manager = block_manager();
    if (manager != nullptr && manager->has_method("set_noise")) {
        manager->call("set_noise", severity);
    }
    apply_block_texture();
}

bool BlockPreview::save_block(const String& path) {
    Node* const manager = block_manager();
    if (manager == nullptr) {
        return false;
    }
    // Save the CLEAN (noise-free) image, so the noise slider stays reversible.
    Ref<Image> image;
    if (manager->has_method("get_clean_image")) {
        image = manager->call("get_clean_image");
    }
    if (image.is_null()) {
        image = manager->call("get_image");
    }
    if (image.is_null()) {
        return false;
    }
    return image->save_png(path) == OK;
}

bool BlockPreview::load_block(const String& path) {
    Node* const manager = block_manager();
    if (manager == nullptr) {
        return false;
    }
    const Ref<Image> image = Image::load_from_file(path);
    if (image.is_null()) {
        return false;
    }
    manager->call("set_from_image", image);
    // The loaded image is clean: reset the noise base so the sidecar value can be
    // applied from scratch.
    if (manager->has_method("reset_noise_base")) {
        manager->call("reset_noise_base");
    }
    apply_block_texture();
    undo_.clear();
    emit_signal("paint_history_changed", false);
    return true;
}

void BlockPreview::_bind_methods() {
    ADD_SIGNAL(MethodInfo("paint_history_changed", PropertyInfo(Variant::BOOL, "has_undo")));
    ClassDB::bind_method(D_METHOD("set_tool", "tool_name"), &BlockPreview::set_tool);
    ClassDB::bind_method(D_METHOD("set_color", "color"), &BlockPreview::set_color);
    ClassDB::bind_method(D_METHOD("set_uv_overlay", "enabled"), &BlockPreview::set_uv_overlay);
    ClassDB::bind_method(D_METHOD("set_noise", "severity"), &BlockPreview::set_noise);
    ClassDB::bind_method(D_METHOD("save_block", "path"), &BlockPreview::save_block);
    ClassDB::bind_method(D_METHOD("load_block", "path"), &BlockPreview::load_block);
    ClassDB::bind_method(D_METHOD("undo"), &BlockPreview::undo);
    ClassDB::bind_method(D_METHOD("get_tool"), &BlockPreview::get_tool);
    ClassDB::bind_method(D_METHOD("get_color"), &BlockPreview::get_color);
    ClassDB::bind_method(D_METHOD("get_undo_depth"), &BlockPreview::get_undo_depth);
}
