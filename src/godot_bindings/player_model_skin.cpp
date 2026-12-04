// The skin half of the native PlayerModel: the body material, the albedo, and the
// Skin Maker's image/texture operations.

#include "godot_bindings/player_model.hpp"

#include "godot_bindings/block_textures.hpp"

#include <godot_cpp/classes/base_material3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr int32_t kAtlasDim = 64;

}  // namespace

Ref<ShaderMaterial> PlayerModel::make_body_material() {
    Ref<ShaderMaterial> material;
    material.instantiate();
    material->set_shader(body_shader_);
    material->set_shader_parameter("albedo_texture", skin_albedo());
    material->set_shader_parameter("alpha_scissor", 0.0);
    return material;
}

Ref<Texture2D> PlayerModel::skin_albedo() {
    if (script_has("_skin_albedo")) {
        const Variant value = call_script("_skin_albedo");
        if (value.get_type() == Variant::OBJECT) {
            const Ref<Texture2D> texture = value;
            if (texture.is_valid()) {
                return texture;
            }
        }
    }
    if (Node* const mgr = manager(); mgr != nullptr) {
        const Variant texture = mgr->call("get_texture");
        if (texture.get_type() == Variant::OBJECT) {
            const Ref<Texture2D> found = texture;
            if (found.is_valid()) {
                return found;
            }
        }
    }
    return skin_texture_;
}

Node* PlayerModel::manager() const {
    return owner_ != nullptr && owner_->is_inside_tree()
               ? owner_->get_node_or_null("/root/SkinManager")
               : nullptr;
}

void PlayerModel::apply_skin_texture() {
    const Ref<Texture2D> albedo = skin_albedo();
    if (body_material_.is_valid()) {
        body_material_->set_shader_parameter("albedo_texture", albedo);
        return;
    }
    const Array instances = owner_ != nullptr
                                ? owner_->find_children("", "MeshInstance3D", true, false)
                                : Array();
    for (int64_t i = 0; i < instances.size(); ++i) {
        MeshInstance3D* const mi = Object::cast_to<MeshInstance3D>(instances[i]);
        if (mi == nullptr || mi->get_mesh().is_null()) {
            continue;
        }
        const Ref<Mesh> mesh = mi->get_mesh();
        for (int64_t surface = 0; surface < mesh->get_surface_count(); ++surface) {
            Ref<Material> material = mi->get_surface_override_material(surface);
            if (material.is_null()) {
                material = mesh->surface_get_material(surface);
            }
            StandardMaterial3D* const standard = Object::cast_to<StandardMaterial3D>(material.ptr());
            if (standard == nullptr) {
                continue;
            }
            standard->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, albedo);
            standard->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_NEAREST);
            if (mi->get_surface_override_material(surface).is_null()) {
                mi->set_surface_override_material(surface, material);
            }
        }
    }
}

void PlayerModel::set_uv_overlay(bool enabled) {
    uv_overlay_enabled_ = enabled;
    if (enabled && uv_overlay_material_.is_null()) {
        uv_overlay_material_.instantiate();
        uv_overlay_material_->set_shader(uv_overlay_shader_);
        uv_overlay_material_->set_shader_parameter("cells", 64.0);
    }
    const Array instances = owner_ != nullptr
                                ? owner_->find_children("", "MeshInstance3D", true, false)
                                : Array();
    for (int64_t i = 0; i < instances.size(); ++i) {
        MeshInstance3D* const mi = Object::cast_to<MeshInstance3D>(instances[i]);
        if (mi == nullptr || mi->get_mesh().is_null()) {
            continue;
        }
        const Ref<Mesh> mesh = mi->get_mesh();
        for (int64_t surface = 0; surface < mesh->get_surface_count(); ++surface) {
            Ref<Material> material = mi->get_surface_override_material(surface);
            if (material.is_null()) {
                material = mesh->surface_get_material(surface);
            }
            if (material.is_valid()) {
                material->set_next_pass(enabled ? Ref<Material>(uv_overlay_material_) : Ref<Material>());
            }
        }
    }
}

void PlayerModel::paint_texel(const Vector2& uv, const Color& color) {
    const int32_t px = std::clamp(static_cast<int32_t>(uv.x * kAtlasDim), 0, kAtlasDim - 1);
    const int32_t py = std::clamp(static_cast<int32_t>(uv.y * kAtlasDim), 0, kAtlasDim - 1);
    if (Node* const mgr = manager(); mgr != nullptr) {
        const Ref<Image> image = mgr->call("get_image");
        if (image.is_valid()) {
            const Color old = image->get_pixel(px, py);
            if (static_cast<bool>(mgr->call("set_pixel", px, py, color))) {
                emit_signal("texel_painted", px, py, old, color);
            }
        }
        return;
    }
    ensure_paint_texture();
    if (paint_image_.is_null()) {
        return;
    }
    const Color old = paint_image_->get_pixel(px, py);
    if (old.is_equal_approx(color)) {
        return;
    }
    paint_image_->set_pixel(px, py, color);
    if (paint_texture_.is_valid()) {
        paint_texture_->update(paint_image_);
    }
    emit_signal("texel_painted", px, py, old, color);
}

void PlayerModel::undo_texel(int64_t px, int64_t py, const Color& color) {
    if (Node* const mgr = manager(); mgr != nullptr) {
        mgr->call("set_pixel", px, py, color);
        return;
    }
    ensure_paint_texture();
    if (paint_image_.is_null()) {
        return;
    }
    const int32_t x = std::clamp(static_cast<int32_t>(px), 0, kAtlasDim - 1);
    const int32_t y = std::clamp(static_cast<int32_t>(py), 0, kAtlasDim - 1);
    if (paint_image_->get_pixel(x, y).is_equal_approx(color)) {
        return;
    }
    paint_image_->set_pixel(x, y, color);
    paint_texture_->update(paint_image_);
}

void PlayerModel::ensure_paint_texture() {
    if (paint_texture_.is_valid()) {
        return;
    }
    Ref<Image> image;
    if (skin_texture_.is_valid()) {
        image = skin_texture_->get_image();
    }
    if (image.is_null()) {
        image = Image::load_from_file("res://assets/textures/skin.png");
    }
    if (image.is_null()) {
        return;
    }
    paint_image_ = Ref<Image>(Object::cast_to<Image>(image->duplicate().ptr()));
    paint_texture_ = ImageTexture::create_from_image(paint_image_);
    swap_albedo_texture(paint_texture_);
}

Ref<Image> PlayerModel::get_paint_image() {
    if (Node* const mgr = manager(); mgr != nullptr) {
        const Ref<Image> image = mgr->call("get_image");
        if (image.is_valid()) {
            return image;
        }
    }
    ensure_paint_texture();
    if (paint_image_.is_valid()) {
        return paint_image_;
    }
    return skin_texture_.is_valid() ? skin_texture_->get_image() : Ref<Image>();
}

void PlayerModel::load_skin_image(const Ref<Image>& image) {
    if (image.is_null()) {
        return;
    }
    if (Node* const mgr = manager(); mgr != nullptr) {
        mgr->call("set_from_image", image);
        if (mgr->has_method("reset_noise_base")) {
            mgr->call("reset_noise_base");
        }
        const Variant texture = mgr->call("get_texture");
        if (texture.get_type() == Variant::OBJECT) {
            swap_albedo_texture(Ref<Texture2D>(texture));
        }
        return;
    }
    paint_image_ = Ref<Image>(Object::cast_to<Image>(image->duplicate().ptr()));
    paint_texture_ = ImageTexture::create_from_image(paint_image_);
    swap_albedo_texture(paint_texture_);
}

void PlayerModel::apply_gray_noise(const Ref<Image>& base, const Ref<Image>& noise_map,
                                   double amount) {
    if (Node* const mgr = manager(); mgr != nullptr && mgr->has_method("apply_gray_noise")) {
        mgr->call("apply_gray_noise", base, noise_map, amount);
    }
}

void PlayerModel::set_noise(double severity) {
    if (Node* const mgr = manager(); mgr != nullptr && mgr->has_method("set_noise")) {
        mgr->call("set_noise", severity);
    }
}

void PlayerModel::fill_uv_rect(const Vector2& lo, const Vector2& hi, const Color& color) {
    if (Node* const mgr = manager(); mgr != nullptr && mgr->has_method("fill_uv_rect")) {
        mgr->call("fill_uv_rect", lo, hi, color);
        return;
    }
    fill_box_local(lo, hi, color);
}

void PlayerModel::fill_box_local(const Vector2& lo, const Vector2& hi, const Color& color) {
    ensure_paint_texture();
    if (paint_image_.is_null()) {
        return;
    }
    const int32_t x0 = std::clamp(
        static_cast<int32_t>(std::ceil(lo.x * kAtlasDim - 0.5)), 0, kAtlasDim - 1);
    const int32_t x1 = std::clamp(
        static_cast<int32_t>(std::ceil(hi.x * kAtlasDim - 0.5)) - 1, 0, kAtlasDim - 1);
    const int32_t y0 = std::clamp(
        static_cast<int32_t>(std::ceil(lo.y * kAtlasDim - 0.5)), 0, kAtlasDim - 1);
    const int32_t y1 = std::clamp(
        static_cast<int32_t>(std::ceil(hi.y * kAtlasDim - 0.5)) - 1, 0, kAtlasDim - 1);
    if (x1 < x0 || y1 < y0) {
        return;
    }
    bool changed = false;
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            if (!paint_image_->get_pixel(x, y).is_equal_approx(color)) {
                paint_image_->set_pixel(x, y, color);
                changed = true;
            }
        }
    }
    if (changed && paint_texture_.is_valid()) {
        paint_texture_->update(paint_image_);
    }
}

void PlayerModel::swap_albedo_texture(const Ref<Texture2D>& texture) {
    if (body_material_.is_valid()) {
        body_material_->set_shader_parameter("albedo_texture", texture);
        return;
    }
    const Array instances = owner_ != nullptr
                                ? owner_->find_children("", "MeshInstance3D", true, false)
                                : Array();
    for (int64_t i = 0; i < instances.size(); ++i) {
        MeshInstance3D* const mi = Object::cast_to<MeshInstance3D>(instances[i]);
        if (mi == nullptr || mi->get_mesh().is_null()) {
            continue;
        }
        const Ref<Mesh> mesh = mi->get_mesh();
        for (int64_t surface = 0; surface < mesh->get_surface_count(); ++surface) {
            Ref<Material> material = mi->get_surface_override_material(surface);
            if (material.is_null()) {
                material = mesh->surface_get_material(surface);
            }
            StandardMaterial3D* const standard = Object::cast_to<StandardMaterial3D>(material.ptr());
            if (standard != nullptr) {
                standard->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, texture);
            }
        }
    }
}
