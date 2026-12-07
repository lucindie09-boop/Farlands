#include "godot_bindings/inventory.hpp"

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/variant/aabb.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/world3d.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace inv = VoxelEngine::inventory;

// The player viewport: an isolated SubViewport with its own world (so the game's sun and fog
// do not touch it), a frozen copy of the body and a camera in front of it. Its texture is
// drawn into the panel's black field by `_draw`, which keeps it under the slots and under the
// stack being dragged; a TextureRect child would draw over both.
void Inventory::build_preview() {
    if (preview_ != nullptr) {
        return;
    }
    preview_ = memnew(SubViewport);
    preview_->set_name("PreviewViewport");
    preview_->set_transparent_background(true);
    preview_->set_msaa_3d(Viewport::MSAA_4X);
    preview_->set_update_mode(SubViewport::UPDATE_DISABLED);
    const double scale = ui_scale();
    preview_->set_size(Vector2i(static_cast<int32_t>(std::llround(inv::kPreviewTw * scale)),
                                static_cast<int32_t>(std::llround(inv::kPreviewTh * scale))));
    add_child(preview_);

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
    preview_->set_world_3d(world);

    DirectionalLight3D* const sun = memnew(DirectionalLight3D);
    sun->set_param(Light3D::PARAM_ENERGY, 1.4);
    sun->set_rotation_degrees(Vector3(-45, -35, 0));
    preview_->add_child(sun);
    DirectionalLight3D* const fill = memnew(DirectionalLight3D);
    fill->set_param(Light3D::PARAM_ENERGY, 0.5);
    fill->set_rotation_degrees(Vector3(70, 140, 0));
    preview_->add_child(fill);

    const Ref<PackedScene> scene =
        ResourceLoader::get_singleton()->load(inv::kPreviewScenePath);
    if (scene.is_null()) {
        return;
    }
    Node* const made = scene->instantiate();
    Node3D* const model = Object::cast_to<Node3D>(made);
    if (model == nullptr) {
        if (made != nullptr) {
            made->queue_free();
        }
        return;
    }
    model->set_name("PreviewPlayer");
    model->set_scale(Vector3(0.9, 0.9, 0.9));
    preview_->add_child(model);
    preview_model_ = model;
    // A preview is a still, not a body idling in a window: skip_head_look also stops the
    // native pose driver, so the model stands exactly as authored.
    model->set("skip_head_look", true);
    preview_head_ = Object::cast_to<Node3D>(model->find_child("head", true, false));
    if (preview_head_ != nullptr) {
        preview_head_base_ = preview_head_->get_rotation();
    }
    // The camera fits the body: the same centre and extents the script measured, off the
    // meshes' own boxes.
    Vector3 center(0.0, 16.0, 0.0);
    AABB total;
    bool first = true;
    const Array meshes = model->find_children("", "MeshInstance3D", true, false);
    for (int64_t i = 0; i < meshes.size(); ++i) {
        MeshInstance3D* const instance = Object::cast_to<MeshInstance3D>(meshes[i]);
        if (instance == nullptr || instance->get_mesh().is_null()) {
            continue;
        }
        const AABB box = instance->get_global_transform().xform(instance->get_mesh()->get_aabb());
        if (first) {
            total = box;
            first = false;
        } else {
            total = total.merge(box);
        }
    }
    if (!first) {
        center = total.get_center();
    }

    Camera3D* const camera = memnew(Camera3D);
    camera->set_name("PreviewCamera");
    // Orthographic, straight on: the vanilla screen's preview has no perspective, and the tall
    // field fits the whole body by its width, leaving the margins top and bottom.
    camera->set_projection(Camera3D::PROJECTION_ORTHOGONAL);
    camera->set_near(0.05);
    camera->set_far(200.0);
    const double aspect = inv::kPreviewTw / inv::kPreviewTh;
    const double across = std::max<double>(total.size.x, total.size.z) * inv::kPreviewFit;
    const double down = total.size.y * inv::kPreviewFit;
    camera->set_size(std::max(down, across / aspect) / inv::kPreviewScale);
    preview_->add_child(camera);
    const Vector3 target(center.x, center.y, center.z);
    camera->look_at_from_position(target + Vector3(0.0, 0.0, inv::kPreviewCameraDist), target,
                                  Vector3(0.0, 1.0, 0.0));
    camera->make_current();
    preview_texture_ = preview_->get_texture();
    preview_->set_update_mode(is_open_ && is_visible() ? SubViewport::UPDATE_ALWAYS
                                                       : SubViewport::UPDATE_DISABLED);
}

// Where the black field lands on screen, in the same pixels as the panel.
Rect2 Inventory::preview_screen_rect(double texture_x, double texture_y) const {
    const double scale = ui_scale();
    return Rect2(texture_x + inv::kPreviewTx * scale, texture_y + inv::kPreviewTy * scale,
                 inv::kPreviewTw * scale, inv::kPreviewTh * scale);
}

void Inventory::update_preview(const Rect2& rect) {
    preview_rect_ = rect;
    if (preview_ == nullptr) {
        return;
    }
    const Vector2i pixels(std::max(1, static_cast<int32_t>(std::llround(rect.size.x))),
                          std::max(1, static_cast<int32_t>(std::llround(rect.size.y))));
    if (preview_->get_size() != pixels) {
        preview_->set_size(pixels);
    }
}

// The body and head turn toward the cursor: the horizontal offset from the field's centre,
// atan by the screen's own 40-unit reference, then the vanilla-sized 20-degree body swing. The
// head gets its own 20 on top, so it turns twice as far as the body and pitches with the
// vertical offset.
void Inventory::turn_preview(const Vector2& mouse) {
    preview_mouse_ = mouse;
    if (preview_model_ == nullptr) {
        return;
    }
    const double offset = mouse.x - preview_rect_.get_center().x;
    const double turn =
        std::atan(offset / (inv::kPreviewMouseRef * ui_scale())) * inv::kPreviewBodyTurn;
    preview_model_->set_rotation(Vector3(0.0, Math::deg_to_rad(turn), 0.0));
    apply_head_look();
}

// Applied every frame, after the native body's rest write: the head's look is positional, not
// an event, and skip_head_look's rest pose would erase it.
void Inventory::apply_head_look() {
    if (preview_head_ == nullptr) {
        return;
    }
    const Vector2 center = preview_rect_.get_center();
    const double reference = inv::kPreviewMouseRef * ui_scale();
    const bool no_mouse = preview_mouse_.x == INFINITY;
    const Vector2 mouse = no_mouse ? center : preview_mouse_;
    const double yaw = std::atan((mouse.x - center.x) / reference) * inv::kPreviewBodyTurn;
    const double pitch = std::atan((mouse.y - center.y) / reference) * inv::kPreviewHeadPitch;
    preview_head_->set_rotation(preview_head_base_ +
                                Vector3(Math::deg_to_rad(pitch),
                                        Math::deg_to_rad(yaw), 0.0));
}
