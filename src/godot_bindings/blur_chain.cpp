#include "godot_bindings/blur_chain.hpp"

#include "godot_bindings/shader_overlay.hpp"
#include "godot_bindings/variant_util.hpp"

#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {

// The passes in front of the registry's blur entry, in draw order: the three downsample levels
// (scales 1, 2, 4) and the two upsamples between the widest level and the registry's final one
// (scales 4, 2). The registry's pass is the third upsample (scale 1), which is why the chain is six
// passes long.
struct ChainStep {
    const char* name;
    bool downsample;
    double scale;
};

constexpr ChainStep kChain[] = {
    {"blurDown1", true, 1.0},
    {"blurDown2", true, 2.0},
    {"blurDown3", true, 4.0},
    {"blurUp1", false, 4.0},
    {"blurUp2", false, 2.0},
};

// The kernels and the reach are the reference dual Kawase's; a pure blur, so no earlier, narrower
// level is left as a faint echo under a wider one at a high-contrast edge.
Ref<Shader> downsample_shader() {
    static const Ref<Shader> shader = []() {
        const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(
            "res://assets/shaders/blur_downsample.gdshader");
        return Ref<Shader>(Object::cast_to<Shader>(loaded.ptr()));
    }();
    return shader;
}

Ref<Shader> upsample_shader() {
    static const Ref<Shader> shader = []() {
        const Ref<Resource> loaded =
            ResourceLoader::get_singleton()->load("res://assets/shaders/blur.gdshader");
        return Ref<Shader>(Object::cast_to<Shader>(loaded.ptr()));
    }();
    return shader;
}

} // namespace

// --------------------------------------------------------------------------
// Bindings
// --------------------------------------------------------------------------

void BlurChain::_bind_methods() {
    // The script's own names: the inventory, the settings menu and the Shaders page all reach the
    // chain through `call(...)`, and four of the five are in this file's callers already.
    ClassDB::bind_method(D_METHOD("set_under_hud", "on"), &BlurChain::set_under_hud);
    ClassDB::bind_method(D_METHOD("begin_panel_blur", "panel_amount", "panel_radius"),
                         &BlurChain::begin_panel_blur);
    ClassDB::bind_method(D_METHOD("end_panel_blur"), &BlurChain::end_panel_blur);
    ClassDB::bind_method(D_METHOD("note_player_switch", "on"), &BlurChain::note_player_switch);
    ClassDB::bind_method(D_METHOD("player_blur_state"), &BlurChain::player_blur_state);
}

// --------------------------------------------------------------------------
// Lifecycle
// --------------------------------------------------------------------------

void BlurChain::_ready() {
    overlay_ = Object::cast_to<ShaderOverlay>(get_parent());
    build();
}

void BlurChain::_process(double /*delta*/) {
    if (built_) {
        sync();
    }
}

void BlurChain::build() {
    if (overlay_ == nullptr) {
        return;
    }
    last_rect_ = Object::cast_to<ColorRect>(overlay_->get_node_or_null(NodePath(kLastPassName)));
    last_copy_ = Object::cast_to<BackBufferCopy>(overlay_->get_node_or_null(NodePath(kLastCopyName)));
    // The two branches of a conditional have to agree on one type, and `get_material()` answers
    // `Ref<Material>` while this field is `Ref<ShaderMaterial>`: each converts to the other, so
    // MSVC picks one silently while clang and GCC call the conditional ambiguous. Converted in
    // steps instead, which is the same value written down once.
    last_material_ = Ref<ShaderMaterial>();
    if (last_rect_ != nullptr) {
        last_material_ = Ref<ShaderMaterial>(
            Object::cast_to<ShaderMaterial>(last_rect_->get_material().ptr()));
    }
    if (last_rect_ == nullptr || last_copy_ == nullptr || last_material_.is_null()) {
        UtilityFunctions::push_warning("blur_chain: no blur pass to build the chain around");
        return;
    }
    pass_z_ = last_rect_->get_z_index();
    const auto last_index = last_copy_->get_index();
    int32_t slot = 0;
    for (const ChainStep& step : kChain) {
        // Everything is inserted immediately before the registry's own copy, so the six passes draw
        // one after the other and the registry's pass stays last.
        BackBufferCopy* copy = memnew(BackBufferCopy);
        copy->set_name(String(step.name) + String("BackBuffer"));
        copy->set_copy_mode(BackBufferCopy::COPY_MODE_DISABLED);
        copy->set_z_index(last_rect_->get_z_index());
        overlay_->add_child(copy);
        overlay_->move_child(copy, last_index + slot);
        ++slot;
        ColorRect* rect = memnew(ColorRect);
        rect->set_name(step.name);
        rect->set_anchors_preset(Control::PRESET_FULL_RECT);
        rect->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
        rect->set_color(Color(0.0, 0.0, 0.0, 0.0));
        rect->set_z_index(last_rect_->get_z_index());
        Ref<ShaderMaterial> material;
        material.instantiate();
        const Ref<Shader> shader = step.downsample ? downsample_shader() : upsample_shader();
        if (shader.is_valid()) {
            material->set_shader(shader);
        }
        material->set_shader_parameter("blur_scale", step.scale);
        rect->set_material(material);
        overlay_->add_child(rect);
        overlay_->move_child(rect, last_index + slot);
        ++slot;
        copies_.push_back(copy);
        rects_.push_back(rect);
        materials_.push_back(material);
    }
    // The registry's pass is the chain's last upsample; the pyramid level its shader needs but the
    // registry does not offer as a row is set here.
    last_material_->set_shader_parameter("blur_scale", 1.0);
    built_ = true;
    sync();
}

// --------------------------------------------------------------------------
// The panel's loan of the pass
// --------------------------------------------------------------------------

void BlurChain::set_under_hud(bool on) {
    if (!built_) {
        return;
    }
    const int32_t z = on ? -1 : pass_z_;
    for (size_t index = 0; index < rects_.size(); ++index) {
        rects_[index]->set_z_index(z);
        copies_[index]->set_z_index(z);
    }
    last_rect_->set_z_index(z);
    last_copy_->set_z_index(z);
}

void BlurChain::begin_panel_blur(double panel_amount, double panel_radius) {
    if (overlay_ == nullptr) {
        return;
    }
    if (hold_depth_ == 0) {
        // Two holders keep the first snapshot; the screens restore the values themselves, so this
        // only tracks the truth.
        held_enabled_ = overlay_->is_enabled(kBlurId);
        held_amount_ = static_cast<double>(overlay_->get_value(kBlurId, "blur_amount"));
        held_radius_ = static_cast<double>(overlay_->get_value(kBlurId, "blur_radius"));
        player_switch_ = -1;
    }
    panel_amount_ = panel_amount;
    panel_radius_ = panel_radius;
    ++hold_depth_;
}

void BlurChain::end_panel_blur() {
    if (hold_depth_ > 0) {
        --hold_depth_;
    }
}

void BlurChain::note_player_switch(bool on) {
    player_switch_ = on ? 1 : 0;
}

Dictionary BlurChain::player_blur_state() const {
    if (overlay_ == nullptr) {
        return Dictionary();
    }
    bool enabled = overlay_->is_enabled(kBlurId);
    double amount = static_cast<double>(overlay_->get_value(kBlurId, "blur_amount"));
    double radius = static_cast<double>(overlay_->get_value(kBlurId, "blur_radius"));
    if (hold_depth_ > 0) {
        // While a panel is borrowing the pass, its numbers are the panel's where the player has not
        // replaced them -- their switch, or a strength they dragged on the Shaders page, wins.
        enabled = player_switch_ < 0 ? held_enabled_ : player_switch_ == 1;
        if (Math::is_equal_approx(amount, panel_amount_)) {
            amount = held_amount_;
        }
        if (Math::is_equal_approx(radius, panel_radius_)) {
            radius = held_radius_;
        }
    }
    Dictionary state;
    state["enabled"] = enabled;
    state["blur_amount"] = amount;
    state["blur_radius"] = radius;
    return state;
}

// --------------------------------------------------------------------------
// Following the registry
// --------------------------------------------------------------------------

void BlurChain::sync() {
    const bool on = overlay_->is_enabled(kBlurId);
    const double amount = static_cast<double>(overlay_->get_value(kBlurId, "blur_amount"));
    const double radius = static_cast<double>(overlay_->get_value(kBlurId, "blur_radius"));
    if (on != on_) {
        on_ = on;
        show_passes(on);
    }
    if (!Math::is_equal_approx(amount, amount_) || !Math::is_equal_approx(radius, radius_)) {
        amount_ = amount;
        radius_ = radius;
        push(amount, radius);
    }
}

void BlurChain::push(double amount, double radius) {
    for (const Ref<ShaderMaterial>& material : materials_) {
        material->set_shader_parameter("blur_amount", amount);
        material->set_shader_parameter("blur_radius", radius);
    }
    // The registry's own material is pushed by its `set_value`, but the chain's first sync is the
    // values the entry was built with, which that path never saw.
    last_material_->set_shader_parameter("blur_amount", amount);
    last_material_->set_shader_parameter("blur_radius", radius);
}

void BlurChain::show_passes(bool on) {
    for (size_t index = 0; index < rects_.size(); ++index) {
        rects_[index]->set_visible(on);
        copies_[index]->set_visible(on);
        // An off chain makes no copy, exactly like an off registry pass: it costs nothing and does
        // not stand between an on pass and the one before it.
        copies_[index]->set_copy_mode(on ? BackBufferCopy::COPY_MODE_VIEWPORT
                                         : BackBufferCopy::COPY_MODE_DISABLED);
    }
}
