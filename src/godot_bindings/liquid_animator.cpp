#include "godot_bindings/liquid_animator.hpp"

#include "godot_bindings/liquid_texture_gen.hpp"
#include "godot_bindings/liquid_texture_lab_internal.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/variant/rect2i.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>

using namespace godot;
namespace lab = VoxelEngine::liquid_lab;

namespace {
constexpr const char* kLiquids[] = {"water", "lava", "acid"};
constexpr int32_t kDefaultResolution = 16;

std::string key_of(const String& liquid) {
    return std::string(liquid.utf8().get_data());
}
}  // namespace

void LiquidAnimator::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_enabled", "value"), &LiquidAnimator::set_enabled);
    ClassDB::bind_method(D_METHOD("is_enabled"), &LiquidAnimator::is_enabled);
    ClassDB::bind_method(D_METHOD("reload", "liquid"), &LiquidAnimator::reload);
    ClassDB::bind_method(D_METHOD("pause", "liquid"), &LiquidAnimator::pause);
    ClassDB::bind_method(D_METHOD("resume", "liquid"), &LiquidAnimator::resume);
    ClassDB::bind_method(D_METHOD("bound_name", "liquid"), &LiquidAnimator::bound_name);
    ClassDB::bind_method(D_METHOD("get_status"), &LiquidAnimator::get_status);
    ClassDB::bind_method(D_METHOD("set_allow_compression_flip", "value"),
                         &LiquidAnimator::set_allow_compression_flip);
    ClassDB::bind_method(D_METHOD("get_allow_compression_flip"),
                         &LiquidAnimator::get_allow_compression_flip);

    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "enabled"), "set_enabled", "is_enabled");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "allow_compression_flip"),
                 "set_allow_compression_flip", "get_allow_compression_flip");
}

void LiquidAnimator::_ready() {
    set_process_mode(Node::PROCESS_MODE_ALWAYS);
}

void LiquidAnimator::_process(double delta) {
    if (!enabled_) {
        return;
    }
    Node* const manager = chunk_manager();
    if (manager == nullptr) {
        return;
    }
    for (const char* const liquid_name : kLiquids) {
        const String liquid = liquid_name;
        State& state = state_for(liquid);
        if (state.paused) {
            continue;
        }
        if (!state.ready && !prepare(liquid, state)) {
            continue;
        }
        advance(state, delta);
        if (state.pushed != state.frame) {
            const size_t index = static_cast<size_t>(state.frame) % state.frames.size();
            if (static_cast<bool>(manager->call("push_texture_frame", liquid, state.frames[index]))) {
                state.pushed = state.frame;
            }
        }
    }
}

LiquidAnimator::State& LiquidAnimator::state_for(const String& liquid) {
    const std::string key = key_of(liquid);
    const auto found = states_.find(key);
    if (found != states_.end()) {
        return found->second;
    }
    State state;
    state.note = "not prepared yet";
    return states_.emplace(key, std::move(state)).first->second;
}

void LiquidAnimator::reset(State& state) {
    state.frames.clear();
    state.ready = false;
    state.frame = 0;
    state.pushed = -1;
    state.accum = 0.0;
    state.note = "not prepared yet";
}

void LiquidAnimator::set_enabled(bool value) {
    if (enabled_ == value) {
        return;
    }
    enabled_ = value;
    if (value) {
        return;  // nothing to do: the next tick prepares each liquid again
    }
    Node* const manager = chunk_manager();
    for (const char* const liquid_name : kLiquids) {
        State& state = state_for(liquid_name);
        if (manager != nullptr && state.ready) {
            manager->call("restore_texture_layer", String(liquid_name));
        }
        reset(state);
    }
    restore_compression();
}

void LiquidAnimator::reload(const String& liquid) {
    State& state = state_for(liquid);
    reset(state);
    if (!enabled_) {
        return;
    }
    Node* const manager = chunk_manager();
    if (manager != nullptr && state.ready) {
        manager->call("restore_texture_layer", liquid);
    }
}

void LiquidAnimator::pause(const String& liquid) {
    state_for(liquid).paused = true;
}

void LiquidAnimator::resume(const String& liquid) {
    State& state = state_for(liquid);
    state.paused = false;
    if (enabled_ && state.ready) {
        state.pushed = -1;  // force a push on the next tick
    }
}

String LiquidAnimator::bound_name(const String& liquid) const {
    const auto found = states_.find(key_of(liquid));
    if (found == states_.end()) {
        return String();
    }
    return found->second.source;
}

Dictionary LiquidAnimator::get_status() const {
    Dictionary out;
    for (const char* const liquid_name : kLiquids) {
        State state;
        const auto found = states_.find(key_of(String(liquid_name)));
        if (found != states_.end()) {
            state = found->second;
        }
        Dictionary entry;
        entry["source"] = state.source;
        entry["frames"] = static_cast<int64_t>(state.frames.size());
        entry["frame"] = state.frame;
        // The frame the last successful push wrote into the world's array, or -1 when
        // nothing has been pushed yet. This is the field that says the animation is
        // reaching the world and not just counting frames.
        entry["pushed"] = state.pushed;
        entry["hold"] = state.hold;
        entry["looped"] = state.looped;
        entry["animating"] = enabled_ && state.ready && !state.paused;
        entry["paused"] = state.paused;
        entry["note"] = state.note;
        out[liquid_name] = entry;
    }
    out["enabled"] = enabled_;
    out["compression_flipped"] = compression_flipped_;
    return out;
}

Node* LiquidAnimator::chunk_manager() {
    // The cached pointer outlives the node it names if the world was rebuilt, so it is
    // asked about by id: `ObjectDB` holds nothing for a freed object, which is what the
    // script's `is_instance_valid` tested.
    if (manager_ == nullptr || ObjectDB::get_instance(manager_->get_instance_id()) == nullptr) {
        manager_ = get_node_or_null(lab::kChunkManagerPath);
    }
    return manager_;
}

// Everything that can stop a liquid animating, checked once per attempt rather than per
// frame: the layer has to exist (a block has to use assets/textures/<name>.png) and it has
// to be writable (an uncompressed array).
bool LiquidAnimator::prepare(const String& liquid, State& state) {
    Node* const manager = chunk_manager();
    if (manager == nullptr) {
        return false;
    }
    Dictionary info = manager->call("get_texture_layer_info", liquid);
    if (!static_cast<bool>(info.get("found", false))) {
        state.note = String("no texture layer named \"") + liquid + String("\"");
        return false;
    }
    if (!static_cast<bool>(info.get("writable", false))) {
        if (!allow_compression_flip_) {
            state.note = "layer is GPU-compressed; animation needs compression off";
            return false;
        }
        flip_compression(manager);
        info = manager->call("get_texture_layer_info", liquid);
        if (!static_cast<bool>(info.get("writable", false))) {
            state.note = "layer is GPU-compressed and could not be made writable";
            return false;
        }
    }
    return build(liquid, state);
}

// Re-generating the settings the Lab would show is the whole load path: the generator is
// deterministic, so a saved strip is reproduced from its JSON alone.
bool LiquidAnimator::build(const String& liquid, State& state) {
    Dictionary settings;
    String source;
    const String path = String(lab::kSaveDir) + String("/") + liquid + String(".json");
    if (FileAccess::file_exists(path)) {
        Ref<FileAccess> file = FileAccess::open(path, FileAccess::READ);
        if (file.is_valid()) {
            const Variant parsed = JSON::parse_string(file->get_as_text());
            file->close();
            if (parsed.get_type() == Variant::DICTIONARY) {
                settings = parsed;
                source = liquid + String(".json");
            } else {
                UtilityFunctions::push_warning(String("LiquidAnimator: ") + path +
                                               " is not a settings dictionary; using the preset");
            }
        }
    }
    if (settings.is_empty()) {
        settings = LiquidTextureGen::default_settings(liquid, kDefaultResolution);
        source = "preset";
    }
    // JSON hands the ramp back as a plain Array; the C++ side wants floats.
    settings["ramp"] = static_cast<PackedFloat32Array>(settings.get("ramp", PackedFloat32Array()));
    const Ref<Image> strip = LiquidTextureGen::generate_strip(settings);
    if (strip.is_null() || strip->get_width() <= 0 || strip->get_height() <= 0) {
        state.note = "generating the strip failed";
        return false;
    }
    const int32_t size = strip->get_width();
    const int32_t count = static_cast<int32_t>(strip->get_height() / static_cast<double>(size));
    state.frames.clear();
    for (int32_t index = 0; index < count; ++index) {
        state.frames.push_back(strip->get_region(Rect2i(0, index * size, size, size)));
    }
    if (state.frames.empty()) {
        state.note = "the strip held no frames";
        return false;
    }
    const Dictionary described = LiquidTextureGen::describe(settings);
    state.settings = settings;
    state.looped = static_cast<bool>(described.get("looped", false));
    state.hold = std::max(1, static_cast<int32_t>(settings.get("frame_time", 3)));
    state.frame = 0;
    state.pushed = -1;
    state.accum = 0.0;
    state.source = source;
    state.note = String();
    state.ready = true;
    return true;
}

// One playback step per `hold` ticks, the same rule the Lab's preview uses — a looping
// strip's last frame is the first frame's image, so the frame after it is index 1.
void LiquidAnimator::advance(State& state, double delta) {
    state.accum += delta;
    const double hold = std::max(1.0, static_cast<double>(state.hold)) / lab::kTickRate;
    int32_t guard = 0;
    while (state.accum >= hold && guard < 64) {
        state.accum -= hold;
        advance_frame(state);
        ++guard;
    }
}

void LiquidAnimator::advance_frame(State& state) {
    int32_t next = state.frame + 1;
    if (next >= static_cast<int32_t>(state.frames.size())) {
        next = (state.looped && state.frames.size() > 1) ? 1 : 0;
    }
    state.frame = next;
}

void LiquidAnimator::flip_compression(Node* manager) {
    if (compression_flipped_) {
        return;
    }
    compression_was_ = static_cast<bool>(manager->call("get_compression_enabled"));
    manager->call("set_compression_enabled", false);
    compression_flipped_ = true;
    UtilityFunctions::push_warning(
        "LiquidAnimator: texture compression off while liquids animate; it comes back when "
        "world animation is turned off.");
}

void LiquidAnimator::restore_compression() {
    if (!compression_flipped_) {
        return;
    }
    compression_flipped_ = false;
    Node* const manager = chunk_manager();
    if (manager != nullptr &&
        static_cast<bool>(manager->call("get_compression_enabled")) != compression_was_) {
        manager->call("set_compression_enabled", compression_was_);
    }
}
