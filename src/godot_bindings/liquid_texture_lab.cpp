#include "godot_bindings/liquid_texture_lab.hpp"

#include "godot_bindings/liquid_texture_gen.hpp"
#include "godot_bindings/liquid_texture_lab_internal.hpp"

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/rect2i.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace godot;
namespace lab = VoxelEngine::liquid_lab;

namespace {
std::string key_of(const String& key) {
    return std::string(key.utf8().get_data());
}
}  // namespace

void LiquidTextureLab::_bind_methods() {
    ClassDB::bind_method(D_METHOD("open"), &LiquidTextureLab::open);
    ClassDB::bind_method(D_METHOD("_show_lab"), &LiquidTextureLab::show_lab);
    ClassDB::bind_method(D_METHOD("_hide_lab"), &LiquidTextureLab::hide_lab);
    ClassDB::bind_method(D_METHOD("_regenerate"), &LiquidTextureLab::regenerate);
    ClassDB::bind_method(D_METHOD("_advance"), &LiquidTextureLab::advance);
    ClassDB::bind_method(D_METHOD("_update_previews"), &LiquidTextureLab::update_previews);
    ClassDB::bind_method(D_METHOD("_update_sheet"), &LiquidTextureLab::update_sheet);
    ClassDB::bind_method(D_METHOD("_update_thumbs"), &LiquidTextureLab::update_thumbs);
    ClassDB::bind_method(D_METHOD("_slice_frames"), &LiquidTextureLab::slice_frames);
    ClassDB::bind_method(D_METHOD("_measure_flatness"), &LiquidTextureLab::measure_flatness);
    ClassDB::bind_method(D_METHOD("_report_status"), &LiquidTextureLab::report_status);
    ClassDB::bind_method(D_METHOD("_apply_style", "style_name"), &LiquidTextureLab::apply_style);
    ClassDB::bind_method(D_METHOD("_cycle_style"), &LiquidTextureLab::cycle_style);
    ClassDB::bind_method(D_METHOD("_mark_dirty"), &LiquidTextureLab::mark_dirty);
    ClassDB::bind_method(D_METHOD("_commit_seed"), &LiquidTextureLab::commit_seed);
    ClassDB::bind_method(D_METHOD("_set_ramp_stop", "index", "color"),
                         &LiquidTextureLab::set_ramp_stop);
    ClassDB::bind_method(D_METHOD("_toggle_play"), &LiquidTextureLab::toggle_play);
    ClassDB::bind_method(D_METHOD("_refresh_play_button"), &LiquidTextureLab::refresh_play_button);
    ClassDB::bind_method(D_METHOD("_save"), &LiquidTextureLab::save_strip);
    ClassDB::bind_method(D_METHOD("_load_selected"), &LiquidTextureLab::load_selected);
    ClassDB::bind_method(D_METHOD("_delete"), &LiquidTextureLab::delete_selected);
    ClassDB::bind_method(D_METHOD("_refresh_load_list", "prefer_name"),
                         &LiquidTextureLab::refresh_load_list,
                         DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("_refresh_widgets"), &LiquidTextureLab::refresh_widgets);
    ClassDB::bind_method(D_METHOD("_live_target"), &LiquidTextureLab::live_target);
    ClassDB::bind_method(D_METHOD("_set_live", "value"), &LiquidTextureLab::set_live);
    ClassDB::bind_method(D_METHOD("_prepare_live_layer"), &LiquidTextureLab::prepare_live_layer);
    ClassDB::bind_method(D_METHOD("_restore_compression"), &LiquidTextureLab::restore_compression);
    ClassDB::bind_method(D_METHOD("_push_frame"), &LiquidTextureLab::push_frame);
    ClassDB::bind_method(D_METHOD("_set_live_owner", "target"),
                         &LiquidTextureLab::set_owner_liquid);
    ClassDB::bind_method(D_METHOD("_bind_to_world"), &LiquidTextureLab::bind_to_world);
    ClassDB::bind_method(D_METHOD("_set_world_animation", "value"),
                         &LiquidTextureLab::set_world_animation);
    ClassDB::bind_method(D_METHOD("_report_world"), &LiquidTextureLab::report_world);
    ClassDB::bind_method(D_METHOD("_report_live_target"), &LiquidTextureLab::report_live_target);

    ClassDB::bind_method(D_METHOD("get_settings"), &LiquidTextureLab::get_settings);
    ClassDB::bind_method(D_METHOD("set_settings", "value"), &LiquidTextureLab::set_settings);
    // The probe-facing fields' accessors. `ADD_PROPERTY` needs a bound method to call:
    // without these the properties below exist but answer nothing, which is what
    // `ClassDB::add_property` was reporting at every start-up.
    ClassDB::bind_method(D_METHOD("get_checks_p"), &LiquidTextureLab::get_checks_p);
    ClassDB::bind_method(D_METHOD("get_frame_p"), &LiquidTextureLab::get_frame_p);
    ClassDB::bind_method(D_METHOD("get_frames_p"), &LiquidTextureLab::get_frames_p);
    ClassDB::bind_method(D_METHOD("get_kernel_pick_p"), &LiquidTextureLab::get_kernel_pick_p);
    ClassDB::bind_method(D_METHOD("get_layer_p"), &LiquidTextureLab::get_layer_p);
    ClassDB::bind_method(D_METHOD("get_live_label_p"), &LiquidTextureLab::get_live_label_p);
    ClassDB::bind_method(D_METHOD("get_live_preview_p"), &LiquidTextureLab::get_live_preview_p);
    ClassDB::bind_method(D_METHOD("get_live_toggle_p"), &LiquidTextureLab::get_live_toggle_p);
    ClassDB::bind_method(D_METHOD("get_load_pick_p"), &LiquidTextureLab::get_load_pick_p);
    ClassDB::bind_method(D_METHOD("get_looped_p"), &LiquidTextureLab::get_looped_p);
    ClassDB::bind_method(D_METHOD("is_open"), &LiquidTextureLab::is_open);
    ClassDB::bind_method(D_METHOD("is_live"), &LiquidTextureLab::is_live);
    ClassDB::bind_method(D_METHOD("is_playing"), &LiquidTextureLab::is_playing);
    ClassDB::bind_method(D_METHOD("get_name_edit_p"), &LiquidTextureLab::get_name_edit_p);
    ClassDB::bind_method(D_METHOD("get_play_button_p"), &LiquidTextureLab::get_play_button_p);
    ClassDB::bind_method(D_METHOD("get_ramp_buttons_p"), &LiquidTextureLab::get_ramp_buttons_p);
    ClassDB::bind_method(D_METHOD("get_seed_edit_p"), &LiquidTextureLab::get_seed_edit_p);
    ClassDB::bind_method(D_METHOD("get_sheet_preview_p"), &LiquidTextureLab::get_sheet_preview_p);
    ClassDB::bind_method(D_METHOD("get_sliders_p"), &LiquidTextureLab::get_sliders_p);
    ClassDB::bind_method(D_METHOD("get_status_label_p"), &LiquidTextureLab::get_status_label_p);
    ClassDB::bind_method(D_METHOD("get_strip_p"), &LiquidTextureLab::get_strip_p);
    ClassDB::bind_method(D_METHOD("get_target_pick_p"), &LiquidTextureLab::get_target_pick_p);
    ClassDB::bind_method(D_METHOD("get_thumbs_p"), &LiquidTextureLab::get_thumbs_p);
    ClassDB::bind_method(D_METHOD("get_tiled_preview_p"), &LiquidTextureLab::get_tiled_preview_p);
    ClassDB::bind_method(D_METHOD("get_world_label_p"), &LiquidTextureLab::get_world_label_p);
    ClassDB::bind_method(D_METHOD("get_world_toggle_p"), &LiquidTextureLab::get_world_toggle_p);
    ClassDB::bind_method(D_METHOD("set_frame_p", "value"), &LiquidTextureLab::set_frame_p);
    ClassDB::bind_method(D_METHOD("set_name_edit_p", "value"), &LiquidTextureLab::set_name_edit_p);

    // The script's own fields. A probe can only see what is bound, and these are the
    // handles it holds the panel to, so the underscore names are the property names.
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "settings"), "set_settings", "get_settings");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_strip", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_strip_p");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_frames", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_frames_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_layer", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_layer_p");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_sliders", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_sliders_p");
    ADD_PROPERTY(PropertyInfo(Variant::DICTIONARY, "_checks", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_checks_p");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_ramp_buttons", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_ramp_buttons_p");
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_thumbs", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_thumbs_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_live_preview", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_live_preview_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_tiled_preview", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_tiled_preview_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_sheet_preview", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_sheet_preview_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_name_edit", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "set_name_edit_p", "get_name_edit_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_load_pick", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_load_pick_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_target_pick", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_target_pick_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_kernel_pick", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_kernel_pick_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_seed_edit", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_seed_edit_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_play_button", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_play_button_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_live_toggle", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_live_toggle_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_world_toggle", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_world_toggle_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_status", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_status_label_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_live_label", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_live_label_p");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_world_label", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "get_world_label_p");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_looped", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_looped_p");
    ADD_PROPERTY(PropertyInfo(Variant::INT, "_frame", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "set_frame_p", "get_frame_p");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_open", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "is_open");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_live", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "is_live");
    ADD_PROPERTY(PropertyInfo(Variant::BOOL, "_playing", PROPERTY_HINT_NONE, "",
                              PROPERTY_USAGE_NONE),
                 "", "is_playing");
}

// --------------------------------------------------------------------------
// Node lifecycle
// --------------------------------------------------------------------------

void LiquidTextureLab::_ready() {
    set_process_mode(Node::PROCESS_MODE_ALWAYS);
    // `load` hands back a Resource; a Ref<Resource> does not convert down to Ref<Font>,
    // so the cast is explicit (the same route hotbar.cpp takes for its art).
    font_ = Ref<Font>(
        Object::cast_to<Font>(ResourceLoader::get_singleton()->load(lab::kFontPath).ptr()));
    ensure_settings();
}

// The defaults come from the C++ side (one copy of the schema), resolved lazily so the
// node is safe to instantiate before the extension is up (headless probes, restarts).
void LiquidTextureLab::ensure_settings() {
    if (!settings_.is_empty()) {
        return;
    }
    settings_ = LiquidTextureGen::default_settings("water", 16);
}

// Escape closes the panel, read in `_input` rather than `_unhandled_input`: the name
// field can hold the keyboard focus, and a focused field would take the key first.
void LiquidTextureLab::_input(const Ref<InputEvent>& event) {
    if (!open_ || event.is_null() || !event->is_action_pressed("ui_cancel") || event->is_echo()) {
        return;
    }
    hide_lab();
    get_viewport()->set_input_as_handled();
}

void LiquidTextureLab::_process(double delta) {
    if (dirty_ && open_) {
        dirty_delay_ -= delta;
        if (dirty_delay_ <= 0.0) {
            regenerate();
        }
    }
    if (strip_.is_null() || frames_.empty()) {
        return;
    }
    // Playback runs whether or not the panel is open, so a Live texture keeps animating
    // in the world while the player walks away from the tool.
    if (playing_) {
        accum_ += delta;
        const double hold = std::max(1.0, setting_number("frame_time", 3.0)) / lab::kTickRate;
        int32_t guard = 0;
        while (accum_ >= hold && guard < 64) {
            accum_ -= hold;
            advance();
            ++guard;
        }
    }
    if (!open_) {
        if (live_) {
            push_frame();
        }
        return;
    }
    update_previews();
    if (live_) {
        report_live_target();
    }
    // The world animator runs on its own clock, so its readout is refreshed a few times
    // a second rather than every frame.
    world_report_ -= delta;
    if (world_report_ <= 0.0) {
        world_report_ = 0.25;
        report_world();
    }
    if (live_) {
        push_frame();
    }
}

// --------------------------------------------------------------------------
// Opening and closing
// --------------------------------------------------------------------------

void LiquidTextureLab::open() {
    if (!open_) {
        show_lab();
    }
}

void LiquidTextureLab::show_lab() {
    ensure_settings();
    if (layer_ == nullptr) {
        build_ui();
    }
    refresh_widgets();
    // Every open, not just after a save: the strips live in a directory that outlives
    // the process, so the picker has to be filled from disk on the first open.
    refresh_load_list(name_edit_ != nullptr ? name_edit_->get_text().strip_edges() : String());
    dirty_ = true;
    dirty_delay_ = 0.0;
    open_ = true;
    if (layer_ != nullptr) {
        layer_->set_visible(true);
    }
    if (Node* const player_node = player(); player_node != nullptr) {
        player_node->call("set_settings_open", true);
    }
}

void LiquidTextureLab::hide_lab() {
    open_ = false;
    if (layer_ != nullptr) {
        layer_->set_visible(false);
    }
    if (!live_) {
        // Live keeps animating in the world while the panel is closed, so the
        // compression flip has to outlive the panel exactly as long as Live does.
        restore_compression();
    }
    if (Node* const player_node = player(); player_node != nullptr) {
        player_node->call("set_settings_open", false);
    }
    // Back to the Tools page that handed the screen over, instead of dropping the player
    // into the game still paused.
    if (is_inside_tree()) {
        Node* const menu = get_node_or_null(lab::kSettingsMenuPath);
        if (menu != nullptr && menu->has_method("open_tools_page")) {
            menu->call("open_tools_page");
        }
    }
}

Node* LiquidTextureLab::player() const {
    return get_node_or_null(lab::kPlayerPath);
}

Node* LiquidTextureLab::chunk_manager() const {
    return get_node_or_null(lab::kChunkManagerPath);
}

Node* LiquidTextureLab::animator() const {
    return get_node_or_null(lab::kAnimatorPath);
}

// --------------------------------------------------------------------------
// Settings helpers
// --------------------------------------------------------------------------

double LiquidTextureLab::setting_number(const char* key, double fallback) const {
    if (!settings_.has(key)) {
        return fallback;
    }
    return static_cast<double>(settings_.get(key, fallback));
}

bool LiquidTextureLab::setting_flag(const char* key, bool fallback) const {
    if (!settings_.has(key)) {
        return fallback;
    }
    return static_cast<bool>(settings_.get(key, fallback));
}

void LiquidTextureLab::mark_dirty() {
    dirty_ = true;
    dirty_delay_ = lab::kDebounceSeconds;  // dragging a slider must not regenerate per pixel
}

void LiquidTextureLab::apply_style(const String& style_name) {
    const int32_t resolution = static_cast<int32_t>(setting_number("resolution", 16.0));
    settings_ = LiquidTextureGen::default_settings(style_name, resolution);
    refresh_widgets();
    dirty_delay_ = 0.0;
    regenerate();
}

void LiquidTextureLab::cycle_style() {
    const String current = settings_.has("style") ? static_cast<String>(settings_.get("style", "water"))
                                                  : String("water");
    int32_t index = 0;
    for (int32_t i = 0; i < 3; ++i) {
        if (current == lab::kStyles[i]) {
            index = i;
        }
    }
    apply_style(lab::kStyles[(index + 1) % 3]);
}

void LiquidTextureLab::commit_seed() {
    if (seed_edit_ == nullptr) {
        return;
    }
    const String text = seed_edit_->get_text().strip_edges();
    if (text.is_valid_int()) {
        settings_["seed"] = static_cast<int64_t>(std::abs(text.to_int()));
        mark_dirty();
    } else {
        refresh_widgets();
    }
}

void LiquidTextureLab::set_ramp_stop(int32_t index, const Color& color) {
    PackedFloat32Array ramp = settings_.has("ramp")
                                  ? static_cast<PackedFloat32Array>(settings_.get("ramp", PackedFloat32Array()))
                                  : PackedFloat32Array();
    if (ramp.size() < 16) {
        ramp.resize(16);
    }
    ramp[index * 4 + 0] = color.r;
    ramp[index * 4 + 1] = color.g;
    ramp[index * 4 + 2] = color.b;
    ramp[index * 4 + 3] = color.a;
    settings_["ramp"] = ramp;
    mark_dirty();
}

void LiquidTextureLab::show_value(const String& key, const String& text) {
    const auto found = value_labels_.find(key_of(key));
    if (found != value_labels_.end() && found->second != nullptr) {
        found->second->set_text(text);
    }
}

