// The native reticle preview card. Every number it draws is read off the live
// `Crosshair` node, and the drawing itself is that node's own static.

#include "godot_bindings/crosshair_preview.hpp"

#include "godot_bindings/crosshair.hpp"

#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>

using namespace godot;

namespace {

// The gate's primes: one per field the card draws, so a change to any of them moves
// the signature. Ported as they are; the exact values only have to be distinct.
constexpr int64_t kSizeXPrime = 73856093;
constexpr int64_t kSizeYPrime = 19349663;
constexpr int64_t kCrossEnabledPrime = 104729;
constexpr int64_t kThicknessPrime = 4051;
constexpr int64_t kLengthPrime = 521;
constexpr int64_t kSpacingPrime = 3329;
constexpr int64_t kCrossOpacityPrime = 617;
constexpr int64_t kCrossColourPrime = 19;
constexpr int64_t kTopLinePrime = 3559;
constexpr int64_t kCrossRotationPrime = 8929;
constexpr int64_t kCrossContrastPrime = 7669;
constexpr int64_t kDotEnabledPrime = 10037;
constexpr int64_t kDotSizePrime = 577;
constexpr int64_t kDotOpacityPrime = 191;
constexpr int64_t kDotColourPrime = 3359;
constexpr int64_t kDotContrastPrime = 8117;
constexpr int64_t kCollisionPrime = 6221;
constexpr int64_t kDotRotationPrime = 4967;

int64_t scaled_round(double value, double factor) {
    return static_cast<int64_t>(std::round(value * factor));
}

}  // namespace

CrosshairPreview::CrosshairPreview() {
    contrast_shader_ =
        ResourceLoader::get_singleton()->load("res://assets/shaders/crosshair_contrast.gdshader");
}

void CrosshairPreview::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &CrosshairPreview::step);
    ClassDB::bind_method(D_METHOD("draw_signature"), &CrosshairPreview::draw_signature);
    ClassDB::bind_method(D_METHOD("sync_material"), &CrosshairPreview::sync_material);
    ClassDB::bind_method(D_METHOD("get_last_signature"), &CrosshairPreview::get_last_signature);
    ClassDB::bind_method(D_METHOD("get_preview_material"), &CrosshairPreview::get_preview_material);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_material"), "", "get_preview_material");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_last_signature"), "", "get_last_signature");
}

void CrosshairPreview::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    material_.instantiate();
    material_->set_shader(contrast_shader_);
}

Node* CrosshairPreview::source() const {
    return get_node_or_null(kSourcePath);
}

void CrosshairPreview::_process(double delta) {
    (void)delta;
    if (is_visible_in_tree()) {
        const int64_t signature = draw_signature();
        if (signature != last_signature_) {
            last_signature_ = signature;
            queue_redraw();
            sync_material();
        }
    }
}

int64_t CrosshairPreview::draw_signature() const {
    Crosshair* src = Object::cast_to<Crosshair>(source());
    if (src == nullptr) {
        return 0;
    }
    int64_t hash = static_cast<int64_t>(std::round(get_size().x)) * kSizeXPrime ^
                   static_cast<int64_t>(std::round(get_size().y)) * kSizeYPrime;
    hash ^= (src->get_cross_enabled() ? 1 : 0) * kCrossEnabledPrime;
    hash ^= scaled_round(src->get_cross_thickness(), 8.0) * kThicknessPrime;
    hash ^= scaled_round(src->get_cross_length(), 8.0) * kLengthPrime;
    hash ^= scaled_round(src->get_cross_spacing(), 8.0) * kSpacingPrime;
    hash ^= scaled_round(src->get_cross_opacity(), 32.0) * kCrossOpacityPrime;
    hash ^= static_cast<int64_t>(src->get_cross_color().to_rgba32()) * kCrossColourPrime;
    hash ^= (src->get_top_line_enabled() ? 1 : 0) * kTopLinePrime;
    hash ^= scaled_round(src->get_cross_rotation(), 8.0) * kCrossRotationPrime;
    hash ^= (src->get_cross_contrast() ? 1 : 0) * kCrossContrastPrime;
    hash ^= (src->get_dot_enabled() ? 1 : 0) * kDotEnabledPrime;
    hash ^= scaled_round(src->get_dot_size(), 8.0) * kDotSizePrime;
    hash ^= scaled_round(src->get_dot_opacity(), 32.0) * kDotOpacityPrime;
    hash ^= static_cast<int64_t>(src->get_dot_color().to_rgba32()) * kDotColourPrime;
    hash ^= (src->get_dot_contrast() ? 1 : 0) * kDotContrastPrime;
    hash ^= (src->get_cross_dot_collision() ? 1 : 0) * kCollisionPrime;
    hash ^= scaled_round(src->get_dot_rotation(), 8.0) * kDotRotationPrime;
    return hash;
}

void CrosshairPreview::sync_material() {
    Crosshair* src = Object::cast_to<Crosshair>(source());
    if (src == nullptr) {
        return;
    }
    const bool marker_mode = src->get_cross_contrast() || src->get_dot_contrast();
    if (marker_mode) {
        if (get_material().ptr() != material_.ptr()) {
            set_material(material_);
        }
        material_->set_shader_parameter("cross_color", src->get_cross_color());
        material_->set_shader_parameter("cross_opacity", src->get_cross_opacity());
        material_->set_shader_parameter("cross_contrast", src->get_cross_contrast());
        material_->set_shader_parameter("dot_color", src->get_dot_color());
        material_->set_shader_parameter("dot_opacity", src->get_dot_opacity());
        material_->set_shader_parameter("dot_contrast", src->get_dot_contrast());
    } else if (get_material().is_valid()) {
        set_material(Ref<Material>());
    }
}

void CrosshairPreview::_draw() {
    Crosshair* src = Object::cast_to<Crosshair>(source());
    if (src == nullptr) {
        return;
    }
    const int32_t cx = static_cast<int32_t>(std::round(get_size().x / 2.0));
    const int32_t cy = static_cast<int32_t>(std::round(get_size().y / 2.0));
    Crosshair::draw_crosshair(
        this, cx, cy, src->get_cross_enabled(),
        std::max<int32_t>(1, static_cast<int32_t>(std::round(src->get_cross_thickness()))),
        static_cast<int32_t>(std::round(src->get_cross_length())),
        static_cast<int32_t>(std::round(src->get_cross_spacing())), src->get_cross_color(),
        src->get_cross_opacity(), src->get_top_line_enabled(), src->get_dot_enabled(),
        static_cast<int32_t>(std::round(src->get_dot_size())), src->get_dot_color(),
        src->get_dot_opacity(), src->get_cross_rotation(), src->get_dot_rotation(),
        src->get_cross_dot_collision(), src->get_cross_contrast() || src->get_dot_contrast());
}
