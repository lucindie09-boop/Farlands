// The overlay's frame body: the history pairs swap one frame behind their pass, the
// camera effects write and undo the eye offset, and a resized window tells every pass
// how big the frame is. The builders are in shader_overlay_layers.cpp.

#include "godot_bindings/shader_overlay.hpp"

#include "godot_bindings/shader_overlay_internal.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

using namespace godot;

namespace {

constexpr const char* kStrengthKey = "camera_jitter_strength";
constexpr const char* kRateKey = "camera_jitter_rate";
constexpr double kDefaultStrength = 0.02;
constexpr double kDefaultRate = 24.0;
constexpr double kMinRate = 0.01;

}  // namespace

void ShaderOverlay::_process(double delta) {
    advance_histories();
    // Camera effects are movements of the eye rather than pictures, so their driver
    // runs here, where the engine is between frames and the write of the frame before
    // can be undone before the next one is made.
    for (LayerState& layer : layers_) {
        if (layer.kind != "camera") {
            continue;
        }
        if (is_enabled(layer.id)) {
            process_camera_effect(layer, delta);
        } else {
            camera_restore(layer);
        }
    }
}

void ShaderOverlay::advance_histories() {
    for (LayerState& layer : layers_) {
        HistoryState& history = layer.history;
        if (!history.active) {
            continue;
        }
        if (!is_enabled(layer.id)) {
            history.first->set_update_mode(SubViewport::UPDATE_DISABLED);
            history.second->set_update_mode(SubViewport::UPDATE_DISABLED);
            set_previous_frame(layer, blank_frame());
            continue;
        }
        if (history.priming > 0) {
            // One frame with a blank behind it, both viewports filling at once: the
            // trail starts from the frame the effect was switched on in.
            history.priming -= 1;
            history.first->set_update_mode(SubViewport::UPDATE_ALWAYS);
            history.second->set_update_mode(SubViewport::UPDATE_ALWAYS);
            set_previous_frame(layer, blank_frame());
            continue;
        }
        const int writing = history.writing;
        SubViewport* holding = writing == 0 ? history.second : history.first;
        SubViewport* capturing = writing == 0 ? history.first : history.second;
        holding->set_update_mode(SubViewport::UPDATE_DISABLED);
        capturing->set_update_mode(SubViewport::UPDATE_ALWAYS);
        // The one uniform a history pass is handed every frame rather than once:
        // which of its two viewports holds the frame before this one.
        set_previous_frame(layer, holding->get_texture());
        history.writing = 1 - writing;
    }
}

void ShaderOverlay::set_previous_frame(LayerState& layer,
                                       const Ref<Texture2D>& frame) {
    for (const Ref<ShaderMaterial>& material : layer.materials) {
        material->set_shader_parameter(kPreviousFrameUniform, frame);
    }
}

Ref<Texture2D> ShaderOverlay::blank_frame() {
    if (blank_.is_null()) {
        const Ref<Image> image = Image::create(1, 1, false, Image::FORMAT_RGBA8);
        image->fill(Color(0, 0, 0, 1));
        blank_ = ImageTexture::create_from_image(image);
    }
    return blank_;
}

void ShaderOverlay::resize_history(HistoryState& history, const Vector2& frame) {
    for (SubViewport* port : {history.first, history.second}) {
        port->set_size(Vector2i(frame));
        TextureRect* copied = Object::cast_to<TextureRect>(port->get_node_or_null("Frame"));
        if (copied != nullptr) {
            copied->set_size(frame);
        }
    }
}

void ShaderOverlay::push_frame_size() {
    Viewport* viewport = get_viewport();
    if (viewport == nullptr) {
        // Connected to `size_changed`, which can outlive tree membership; the script
        // only errored here, a native dereference would crash.
        return;
    }
    const Vector2 frame = viewport->get_visible_rect().size;
    // A pass is a full-rect child of this node, so a node without a size is a stack of
    // passes without one; the anchors are top-left on purpose, so this assignment is
    // the one that decides the frame.
    set_size(frame);
    for (LayerState& layer : layers_) {
        push(layer, "frame_size", frame);
        if (layer.history.active) {
            resize_history(layer.history, frame);
        }
    }
}

void ShaderOverlay::process_camera_effect(LayerState& layer, double delta) {
    Viewport* viewport = get_viewport();
    Camera3D* camera = viewport != nullptr ? viewport->get_camera_3d() : nullptr;
    if (camera == nullptr) {
        camera_restore(layer);
        return;
    }
    const Dictionary values = values_.get(layer.id, Dictionary());
    Vector2 motion;
    if (layer.id == "camera_jitter") {
        motion = camera_jitter_motion(layer, values, delta);
    }
    if (motion == Vector2()) {
        // Nothing this frame (and, with a zero strength, ever): the restore below
        // still runs, which keeps an enabled row with no motion free.
        camera_restore(layer);
        return;
    }
    // The write of the frame before is taken back off FIRST, and before the new one
    // is stored -- a restore that read the layer after it was updated would subtract
    // the step it is about to write, leaving the camera holding it with nothing left
    // to undo. `previous` is kept across the restore because the restore clears the
    // field, and the easing is from the step before, not from nothing.
    const Vector2 previous = layer.applied;
    camera_restore(layer);
    const Vector2 applied = previous.lerp(motion, 0.5);
    layer.applied = applied;
    // Added to the camera, not assigned over it: this is one more thing moving the
    // eye, and a value the player's own controls wrote between frames survives.
    camera->set_h_offset(camera->get_h_offset() + applied.x);
    camera->set_v_offset(camera->get_v_offset() + applied.y);
}

Vector2 ShaderOverlay::camera_jitter_motion(LayerState& layer, const Dictionary& values,
                                            double delta) {
    const double strength = float(values.get(kStrengthKey, kDefaultStrength));
    const double rate =
        std::max(static_cast<double>(float(values.get(kRateKey, kDefaultRate))), kMinRate);
    double clock = layer.clock + delta;
    if (clock >= 1.0 / rate) {
        // A fresh pair in -1..1, HELD until the next roll: a re-roll every frame is
        // noise, not a jitter.
        clock = 0.0;
        layer.offset = Vector2(UtilityFunctions::randf_range(-1.0, 1.0),
                               UtilityFunctions::randf_range(-1.0, 1.0));
    }
    layer.clock = clock;
    return layer.offset * strength;
}

void ShaderOverlay::camera_restore(LayerState& layer) {
    if (layer.applied == Vector2()) {
        return;
    }
    Viewport* viewport = get_viewport();
    Camera3D* camera = viewport != nullptr ? viewport->get_camera_3d() : nullptr;
    if (camera == nullptr) {
        return;
    }
    camera->set_h_offset(camera->get_h_offset() - layer.applied.x);
    camera->set_v_offset(camera->get_v_offset() - layer.applied.y);
    layer.applied = Vector2();
}
