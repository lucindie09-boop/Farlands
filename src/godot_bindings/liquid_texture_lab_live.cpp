#include "godot_bindings/liquid_texture_lab.hpp"

#include "godot_bindings/liquid_texture_lab_internal.hpp"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/option_button.hpp>

#include <algorithm>
#include <cstdint>

using namespace godot;
namespace lab = VoxelEngine::liquid_lab;

String LiquidTextureLab::live_target() const {
    if (target_pick_ == nullptr) {
        return "water";
    }
    const int32_t selected = std::clamp<int32_t>(target_pick_->get_selected(), 0, 2);
    return lab::kTargets[selected];
}

// Live writes frames into one layer at a time, and the world animator would be writing to
// the same layer, so it is handed over for as long as Live owns that liquid.
void LiquidTextureLab::set_owner_liquid(const String& target) {
    Node* const world = animator();
    if (!live_owner_.is_empty() && live_owner_ != target) {
        if (world != nullptr) {
            world->call("resume", live_owner_);
        }
        live_owner_ = String();
    }
    if (!target.is_empty()) {
        if (world != nullptr) {
            world->call("pause", target);
        }
        live_owner_ = target;
    }
    report_world();
}

void LiquidTextureLab::set_live(bool value) {
    live_ = value;
    set_owner_liquid(value ? live_target() : String());
    Node* const manager = chunk_manager();
    if (manager == nullptr) {
        live_ = false;
        if (live_toggle_ != nullptr) {
            live_toggle_->set_pressed_no_signal(false);
        }
        if (live_label_ != nullptr) {
            live_label_->set_text("live: no world loaded");
        }
        return;
    }
    if (!value) {
        const String target = live_target();
        const bool restored = static_cast<bool>(manager->call("restore_texture_layer", target));
        restore_compression();
        if (live_label_ != nullptr) {
            live_label_->set_text(restored ? String("live: ") + target + String(" restored from disk")
                                           : String("live: off (") + target + String(" had no layer to restore)"));
        }
        return;
    }
    if (!prepare_live_layer()) {
        live_ = false;
        if (live_toggle_ != nullptr) {
            live_toggle_->set_pressed_no_signal(false);
        }
        return;
    }
    push_frame();
    report_live_target();
    if (compression_flipped_ && live_label_ != nullptr) {
        live_label_->set_text(live_label_->get_text() +
                              "   [compression off for the preview; restored when Live is off]");
    }
}

// A GPU-compressed layer (texture compression in the settings) cannot take a raw RGBA
// frame, and nothing on the CPU can produce a matching DXT chain for it. The array
// rebuilds from the same small PNGs in a few milliseconds, so live previewing flips
// compression off for its duration and puts the user's setting back when it stops.
bool LiquidTextureLab::prepare_live_layer() {
    Node* const manager = chunk_manager();
    if (manager == nullptr) {
        return false;
    }
    const String target = live_target();
    Dictionary info = manager->call("get_texture_layer_info", target);
    if (!static_cast<bool>(info.get("found", false))) {
        report_live_target();
        return false;
    }
    if (static_cast<bool>(info.get("writable", false))) {
        return true;
    }
    if (!compression_flipped_) {
        compression_was_ = static_cast<bool>(manager->call("get_compression_enabled"));
        manager->call("set_compression_enabled", false);
        compression_flipped_ = true;
    }
    info = manager->call("get_texture_layer_info", target);
    return static_cast<bool>(info.get("writable", false));
}

void LiquidTextureLab::restore_compression() {
    if (!compression_flipped_) {
        return;
    }
    Node* const manager = chunk_manager();
    compression_flipped_ = false;
    if (manager != nullptr &&
        static_cast<bool>(manager->call("get_compression_enabled")) != compression_was_) {
        manager->call("set_compression_enabled", compression_was_);
    }
}

void LiquidTextureLab::push_frame() {
    if (!live_ || frames_.empty()) {
        return;
    }
    Node* const manager = chunk_manager();
    if (manager == nullptr) {
        return;
    }
    const size_t index = static_cast<size_t>(frame_) % frames_.size();
    manager->call("push_texture_frame", live_target(), frames_[index]);
}

// Binding saves the current strip under the LIQUID's own name, which is the file the
// animator loads: what animates in the world from now on is exactly what the panel is
// showing, and it survives a restart.
void LiquidTextureLab::bind_to_world() {
    if (strip_.is_null()) {
        return;
    }
    const String target = live_target();
    DirAccess::make_dir_recursive_absolute(lab::kSaveDir);
    const String base = String(lab::kSaveDir) + String("/") + target;
    const Error error = strip_->save_png(base + String(".png"));
    if (error != OK) {
        if (live_label_ != nullptr) {
            live_label_->set_text("bind failed: " +
                                  String::num_int64(static_cast<int64_t>(error)));
        }
        return;
    }
    Ref<FileAccess> file = FileAccess::open(base + String(".json"), FileAccess::WRITE);
    if (file.is_null()) {
        if (live_label_ != nullptr) {
            live_label_->set_text("bind failed: settings file");
        }
        return;
    }
    file->store_string(JSON::stringify(settings_, "  "));
    file->close();
    if (name_edit_ != nullptr) {
        name_edit_->set_text(target);
    }
    Node* const world = animator();
    if (world != nullptr) {
        world->call("reload", target);
    }
    refresh_load_list(target);
    if (live_label_ != nullptr) {
        live_label_->set_text(String("bound ") + target + String(" -> the world animator (user://liquids/") +
                              target + String(".json)"));
    }
    report_world();
}

void LiquidTextureLab::set_world_animation(bool value) {
    Node* const world = animator();
    if (world != nullptr) {
        world->call("set_enabled", value);
    }
    report_world();
}

void LiquidTextureLab::report_world() {
    if (world_label_ == nullptr) {
        return;
    }
    Node* const world = animator();
    if (world == nullptr) {
        world_label_->set_text("world: animator not running");
        return;
    }
    const Dictionary status = world->call("get_status");
    const String target = live_target();
    const Dictionary entry = status.get(target, Dictionary());
    const bool running = static_cast<bool>(status.get("enabled", false));
    if (entry.is_empty() || !running) {
        world_label_->set_text(String("world: ") + target + String(" paused (animator off)"));
        return;
    }
    const String source = static_cast<String>(entry.get("source", ""));
    if (!static_cast<bool>(entry.get("animating", false))) {
        world_label_->set_text(String("world: ") + target + String(" idle (") +
                               static_cast<String>(entry.get("note", "?")) + String(")"));
        return;
    }
    const int64_t frames = static_cast<int64_t>(entry.get("frames", 0));
    String text = String("world: ") + target + String(" <- ") +
                  (source == "preset" ? String("preset") : source) + String(", ") +
                  String::num_int64(frames) + String(" frames, frame ") +
                  String::num_int64(static_cast<int64_t>(entry.get("frame", 0)) + 1) + String("/") +
                  String::num_int64(frames);
    if (static_cast<bool>(entry.get("paused", false))) {
        text += String("  [Live owns it]");
    }
    world_label_->set_text(text);
}

void LiquidTextureLab::report_live_target() {
    if (live_label_ == nullptr) {
        return;
    }
    Node* const manager = chunk_manager();
    if (manager == nullptr) {
        live_label_->set_text("live: no world loaded");
        return;
    }
    const String target = live_target();
    const Dictionary info = manager->call("get_texture_layer_info", target);
    if (!static_cast<bool>(info.get("found", false))) {
        live_label_->set_text(String("live: no layer named \"") + target +
                              String("\" (no block uses assets/textures/") + target + String(".png)"));
        return;
    }
    String text = String("live: ") + target + String(" -> layer ") +
                  String::num_int64(static_cast<int64_t>(info.get("index", -1))) + String(" of ") +
                  String::num_int64(static_cast<int64_t>(info.get("layers", 0))) + String(" (") +
                  String::num_int64(static_cast<int64_t>(info.get("width", 0))) + String("x") +
                  String::num_int64(static_cast<int64_t>(info.get("height", 0))) +
                  (static_cast<bool>(info.get("mipmaps", false)) ? String(", mipmaps") : String("")) +
                  String(") frame ") +
                  String::num_int64(frame_ + 1) + String("/") +
                  String::num_int64(static_cast<int64_t>(std::max<size_t>(1, frames_.size())));
    if (!static_cast<bool>(info.get("writable", false))) {
        text += String("  [READ-ONLY: layer is GPU-compressed]");
    }
    live_label_->set_text(text);
}
