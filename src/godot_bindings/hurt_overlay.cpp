#include "godot_bindings/hurt_overlay.hpp"

#include "ui/hurt_beat.hpp"

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/string_name.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr const char* kShaderPath = "res://assets/shaders/hurt_vignette.gdshader";
constexpr const char* kPlayerPath = "/root/Main/Player";

} // namespace

void HurtOverlay::_ready() {
    set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    set_anchors_preset(Control::PRESET_FULL_RECT);
    // A scene that already carries a material keeps it: the shader is only supplied when
    // the node has none, as the script did.
    if (get_material().is_null()) {
        const Ref<Resource> loaded = ResourceLoader::get_singleton()->load(kShaderPath);
        const Ref<Shader> shader = loaded;
        if (shader.is_valid()) {
            material_.instantiate();
            material_->set_shader(shader);
            set_material(material_);
        }
    } else {
        material_ = get_material();
    }

    player_ = get_node_or_null(kPlayerPath);
    if (player_ != nullptr && player_->has_signal("damaged")) {
        player_->connect("damaged", Callable(this, "on_damaged"));
    }
    push();
}

int32_t HurtOverlay::health() const {
    if (player_ == nullptr) {
        return 0;
    }
    return static_cast<int32_t>(player_->get("health"));
}

void HurtOverlay::on_damaged(int32_t amount) {
    flash_ = std::max(flash_, VoxelEngine::hurt_flash_for(amount));
}

void HurtOverlay::_process(double delta) {
    flash_ = std::max(0.0, flash_ - delta / VoxelEngine::kHurtFlashSeconds);

    // The beat only runs while there is health left to lose: at zero the death screen
    // takes the frame, and a heart that keeps beating under it is a lie.
    const int32_t current = health();
    double beat = 0.0;
    if (VoxelEngine::hurt_beat_amplitude(current) > 0.0) {
        beat_phase_ = std::fmod(beat_phase_ + delta / VoxelEngine::kHurtBeatPeriod, 1.0);
        beat = VoxelEngine::hurt_beat(beat_phase_) * VoxelEngine::hurt_beat_amplitude(current);
    }
    // Falls away with the last beat instead of cutting off the instant health crosses
    // the line.
    pulse_ = beat >= pulse_ ? beat : std::max(beat, pulse_ - delta * 2.0);
    push();
}

// A per-frame uniform write is a per-frame material update for a value that is zero most
// of the time, so only a moved one is pushed.
void HurtOverlay::push() {
    if (!material_.is_valid()) {
        return;
    }
    if (flash_ != push_flash_) {
        push_flash_ = flash_;
        material_->set_shader_parameter("flash", flash_);
    }
    if (pulse_ != push_pulse_) {
        push_pulse_ = pulse_;
        material_->set_shader_parameter("pulse", pulse_);
    }
}

void HurtOverlay::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &HurtOverlay::step);
    ClassDB::bind_method(D_METHOD("on_damaged", "amount"), &HurtOverlay::on_damaged);
    ClassDB::bind_method(D_METHOD("get_flash"), &HurtOverlay::get_flash);
    ClassDB::bind_method(D_METHOD("get_pulse"), &HurtOverlay::get_pulse);
    ClassDB::bind_method(D_METHOD("get_beat_phase"), &HurtOverlay::get_beat_phase);
}
