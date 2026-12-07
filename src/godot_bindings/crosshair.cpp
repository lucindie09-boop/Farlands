// The native crosshair's lifecycle: the material sync, the redraw gate and the
// draw. The geometry is render/crosshair_shape.cpp and the drawing itself is
// crosshair_draw.cpp; the property bindings are crosshair_bindings.cpp.

#include "godot_bindings/crosshair.hpp"

#include "godot_bindings/player_controller.hpp"

#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr const char* kContrastShader = "res://assets/shaders/crosshair_contrast.gdshader";

} // namespace

Crosshair::Crosshair() = default;

void Crosshair::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    const Ref<Resource> shader = ResourceLoader::get_singleton()->load(kContrastShader);
    const Ref<Shader> contrast = shader;
    if (contrast.is_valid()) {
        marker_material_.instantiate();
        marker_material_->set_shader(contrast);
    }
    set_player_controller(get_node_or_null("/root/Main/Player"));
}

void Crosshair::set_player_controller(Node* node) {
    player_controller_ = node;
    player_native_ = Object::cast_to<PlayerController>(node);
}

// The four flags are the compass's four as well: two readouts that shared them at
// different rates would disagree about whether a menu is up for a frame or two.
//
// Read through the typed pointer when there is one — the four getters are bound
// methods, so the fallback below is only for a stub player in a probe.
Crosshair::MenuFlags Crosshair::read_menu_flags() const {
    MenuFlags flags;
    if (player_native_ != nullptr) {
        flags.chat = player_native_->is_chat_open();
        flags.inventory = player_native_->is_inventory_open();
        flags.settings = player_native_->is_settings_open();
        flags.table_menu = player_native_->is_table_menu_open();
        return flags;
    }
    if (player_controller_ == nullptr) {
        return flags;
    }
    flags.chat = static_cast<bool>(player_controller_->call("is_chat_open"));
    flags.inventory = static_cast<bool>(player_controller_->call("is_inventory_open"));
    flags.settings = static_cast<bool>(player_controller_->call("is_settings_open"));
    flags.table_menu = static_cast<bool>(player_controller_->call("is_table_menu_open"));
    return flags;
}

bool Crosshair::is_blocked() const { return read_menu_flags().any(); }

// The script's `_draw_signature`, term for term and multiplier for multiplier. It is
// a hash, not an equality test — a collision would skip a needed redraw — but it is
// the same hash, so the gate redraws on exactly the frames the script did.
int64_t Crosshair::compute_signature(const MenuFlags& flags) const {
    const Vector2 size = get_size();
    int64_t h = static_cast<int64_t>(std::llround(static_cast<double>(size.x))) * 73856093 ^
                static_cast<int64_t>(std::llround(static_cast<double>(size.y))) * 19349663;
    h ^= static_cast<int64_t>(flags.chat ? 1 : 0) * 2654435761LL;
    h ^= static_cast<int64_t>(flags.inventory ? 1 : 0) * 40503;
    h ^= static_cast<int64_t>(flags.settings ? 1 : 0) * 2246822519;
    h ^= static_cast<int64_t>(flags.table_menu ? 1 : 0) * 3266489917LL;
    h ^= static_cast<int64_t>(cross_enabled_ ? 1 : 0) * 104729;
    h ^= static_cast<int64_t>(std::llround(cross_thickness_ * 8.0)) * 4051;
    h ^= static_cast<int64_t>(std::llround(cross_length_ * 8.0)) * 521;
    h ^= static_cast<int64_t>(std::llround(cross_spacing_ * 8.0)) * 3329;
    h ^= static_cast<int64_t>(std::llround(cross_opacity_ * 32.0)) * 617;
    h ^= static_cast<int64_t>(cross_color_.to_rgba32()) * 19;
    h ^= static_cast<int64_t>(top_line_enabled_ ? 1 : 0) * 3559;
    h ^= static_cast<int64_t>(std::llround(cross_rotation_ * 8.0)) * 8929;
    h ^= static_cast<int64_t>(cross_contrast_ ? 1 : 0) * 7669;
    h ^= static_cast<int64_t>(dot_enabled_ ? 1 : 0) * 10037;
    h ^= static_cast<int64_t>(std::llround(dot_size_ * 8.0)) * 577;
    h ^= static_cast<int64_t>(std::llround(dot_opacity_ * 32.0)) * 191;
    h ^= static_cast<int64_t>(dot_color_.to_rgba32()) * 3359;
    h ^= static_cast<int64_t>(dot_contrast_ ? 1 : 0) * 8117;
    h ^= static_cast<int64_t>(cross_dot_collision_ ? 1 : 0) * 6221;
    h ^= static_cast<int64_t>(std::llround(dot_rotation_ * 8.0)) * 4967;
    return h;
}

int64_t Crosshair::get_signature() const { return compute_signature(read_menu_flags()); }

// The marker mode hands its six inputs to the contrast shader, which turns the
// reticle into `abs(background - colour)`; with it off the node draws its own
// colours and the material comes off.
void Crosshair::sync_material() {
    const bool marker = cross_contrast_ || dot_contrast_;
    if (!marker) {
        if (material_assigned_) {
            set_material(Ref<Material>());
            material_assigned_ = false;
        }
        return;
    }
    if (!marker_material_.is_valid()) {
        return;
    }
    if (!material_assigned_) {
        set_material(marker_material_);
        material_assigned_ = true;
    }
    marker_material_->set_shader_parameter("cross_color", cross_color_);
    marker_material_->set_shader_parameter("cross_opacity", cross_opacity_);
    marker_material_->set_shader_parameter("cross_contrast", cross_contrast_);
    marker_material_->set_shader_parameter("dot_color", dot_color_);
    marker_material_->set_shader_parameter("dot_opacity", dot_opacity_);
    marker_material_->set_shader_parameter("dot_contrast", dot_contrast_);
}

void Crosshair::_process(double delta) {
    (void)delta;
    sync_material();
    // One read of the four flags serves both consumers: the gate hashes them and the
    // draw asks whether any is up.
    frame_flags_ = read_menu_flags();
    const int64_t signature = compute_signature(frame_flags_);
    if (signature != last_signature_) {
        last_signature_ = signature;
        ++redraw_count_;
        queue_redraw();
    }
}

void Crosshair::_draw() {
    if (frame_flags_.any()) {
        return;
    }
    const Vector2 size = get_size();
    const int32_t centre_x = static_cast<int32_t>(std::llround(static_cast<double>(size.x) / 2.0));
    const int32_t centre_y = static_cast<int32_t>(std::llround(static_cast<double>(size.y) / 2.0));
    draw_crosshair(this, centre_x, centre_y, cross_enabled_,
                   std::max(1, static_cast<int32_t>(std::llround(cross_thickness_))),
                   static_cast<int32_t>(std::llround(cross_length_)),
                   static_cast<int32_t>(std::llround(cross_spacing_)), cross_color_, cross_opacity_,
                   top_line_enabled_, dot_enabled_,
                   static_cast<int32_t>(std::llround(dot_size_)), dot_color_, dot_opacity_,
                   cross_rotation_, dot_rotation_, cross_dot_collision_,
                   cross_contrast_ || dot_contrast_);
}
