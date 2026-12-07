// The commands that move the world rather than the player: /time, /locatebiome, /paste,
// /squish, /texturepack, /version and /testicons. Every number and every message is the
// script's own; what changed is only where they are read from.

#include "godot_bindings/chat.hpp"

#include "godot_bindings/block_textures.hpp"
#include "godot_bindings/chat_internal.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/vector3i.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace detail = chat_detail;

namespace {

const char* time_value_for(const String& name, double* out) {
    for (const auto& when : detail::kTimeOfDay) {
        if (name == String(when.name)) {
            *out = when.value;
            return when.name;
        }
    }
    return nullptr;
}

}  // namespace

void Chat::command_time(const PackedStringArray& parts) {
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        add_message("World not available.", detail::color_error(), detail::no_spot(), String());
        return;
    }
    const String verb = parts.size() >= 2 ? String(parts[1]).to_lower() : String();
    if (verb == "set") {
        if (parts.size() < 3) {
            add_message(String("Usage: /time set ") + time_forms(), detail::color_error(),
                        detail::no_spot(), String());
            return;
        }
        const String when = String(parts[2]).to_lower();
        double value = 0.0;
        if (time_value_for(when, &value) != nullptr) {
            manager->set("day_time", value);
            add_message(String("Time set to ") + when + String(" (day_time ") +
                            String::num(value, 2) + String(")"),
                        detail::color_success(), detail::no_spot(), String());
            return;
        }
        const int32_t minutes = clock_minutes(when);
        if (minutes < 0) {
            String names;
            for (const auto& entry : detail::kTimeOfDay) {
                if (!names.is_empty()) {
                    names += String(", ");
                }
                names += String(entry.name);
            }
            add_message(String("Unknown time: ") + String(parts[2]) + String(" (") + names +
                            String(", or a clock time like 07:30)"),
                        detail::color_error(), detail::no_spot(), String());
            return;
        }
        manager->set("day_time", static_cast<double>(minutes) / detail::kClockMinutesPerDay);
        add_message(String("Time set to ") +
                        String::num_int64(minutes / 60).pad_zeros(2) + String(":") +
                        String::num_int64(minutes % 60).pad_zeros(2),
                    detail::color_success(), detail::no_spot(), String());
        return;
    }
    if (verb == "speed") {
        // Both ends of the range come from the engine (the cycle's own constant and
        // set_duration's floor), so neither is restated here.
        const double base = static_cast<double>(manager->call("get_default_day_duration"));
        const double duration = static_cast<double>(manager->get("day_duration"));
        if (parts.size() < 3) {
            add_message(String("Day speed ") + fmt_speed(base / duration) +
                            String("x: a full day takes ") + String::num(duration, 1) +
                            String("s. /time speed <multiplier> to change it."),
                        detail::color_system(), detail::no_spot(), String());
            return;
        }
        const double multiplier = String(parts[2]).to_float();
        if (!std::isfinite(multiplier) || multiplier <= 0.0) {
            add_message("Speed must be a positive number.", detail::color_error(),
                        detail::no_spot(), String());
            return;
        }
        // Refused rather than left to set_duration's clamp: the message would then name a
        // day the request did not ask for.
        const double shortest = static_cast<double>(manager->call("get_min_day_duration"));
        const double fastest = base / shortest;
        if (multiplier > fastest) {
            add_message(String("The fastest day is ") + fmt_speed(fastest) +
                            String("x: the engine's shortest day is ") + String::num(shortest, 2) +
                            String("s."),
                        detail::color_error(), detail::no_spot(), String());
            return;
        }
        manager->set("day_duration", base / multiplier);
        add_message(String("Day speed ") + fmt_speed(multiplier) + String("x: a full day takes ") +
                        String::num(base / multiplier, 1) + String("s (was ") +
                        String::num(duration, 1) + String("s)."),
                    detail::color_success(), detail::no_spot(), String());
        return;
    }
    add_message(String("Usage: /time set ") + time_forms() + String(" | /time speed [multiplier]"),
                detail::color_error(), detail::no_spot(), String());
}

void Chat::command_locate_biome(const PackedStringArray& parts) {
    if (parts.size() < 2) {
        add_message("Usage: /locatebiome <biome>", detail::color_error(), detail::no_spot(),
                    String());
        return;
    }
    const String biome_name = String(parts[1]).to_lower();
    bool known = false;
    for (const char* biome : detail::kBiomeNames) {
        known = known || biome_name == String(biome);
    }
    if (!known) {
        add_message(String("Unknown biome: ") + String(parts[1]) + String(" (ocean, hills, plains)"),
                    detail::color_error(), detail::no_spot(), String());
        return;
    }
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        add_message("World not available.", detail::color_error(), detail::no_spot(), String());
        return;
    }
    Node3D* body = Object::cast_to<Node3D>(player_controller_);
    const Vector3 position = body != nullptr ? body->get_global_position() : Vector3();
    // Ask for what the search can actually walk: a larger radius only makes its give-up
    // message disagree with the number it searched.
    int32_t radius = detail::kBiomeSearchRadiusFallback;
    if (manager->has_method("get_biome_search_radius")) {
        radius = static_cast<int32_t>(manager->call("get_biome_search_radius"));
    }
    start_biome_search(manager, biome_name, static_cast<int32_t>(position.x),
                       static_cast<int32_t>(position.z), radius);
}

void Chat::command_squish(const PackedStringArray& parts) {
    // Test toggle: compress the whole vertical relief into a kept region of chunk slices, so
    // a column has that region instead of a full-height band of them. Not a world type, and
    // not persisted. The world is regenerated so the change is visible at once.
    Node* manager = chunk_manager();
    if (manager == nullptr) {
        add_message("World not available.", detail::color_error(), detail::no_spot(), String());
        return;
    }
    const int32_t chunk_w = static_cast<int32_t>(manager->call("get_chunk_size"));
    const int32_t slices = static_cast<int32_t>(manager->call("get_world_slices"));
    const bool has_mode = parts.size() >= 3;
    const String mode = has_mode ? String(parts[1]).to_lower() : String();
    if (has_mode && mode == "slice") {
        const int32_t slice = static_cast<int32_t>(String(parts[2]).to_int());
        if (slice < 0 || slice >= slices) {
            add_message(String("Slice must be 0-") + String::num_int64(slices - 1) +
                            String(" (the world is ") + String::num_int64(slices) +
                            String(" chunks tall)."),
                        detail::color_error(), detail::no_spot(), String());
            return;
        }
        manager->call("set_squish_slice", slice);
        add_message(String("Squish slice ") + String::num_int64(slice) +
                        String(": terrain compressed into y ") +
                        String::num_int64(slice * chunk_w) + String("-") +
                        String::num_int64(slice * chunk_w + chunk_w - 1) +
                        String(". Regenerating."),
                    detail::color_success(), detail::no_spot(), String());
    } else if (has_mode && mode == "span") {
        // The kept region's height in slices: 1 is the one-chunk squish, 8 is a 256-block
        // world. Clamped here the same way the engine clamps it, so the message names the
        // span that will actually generate.
        const int32_t span = static_cast<int32_t>(String(parts[2]).to_int());
        if (span < 1 || span > slices) {
            add_message(String("Span must be 1-") + String::num_int64(slices) +
                            String(" slices (1 = one chunk, 8 = 256 blocks)."),
                        detail::color_error(), detail::no_spot(), String());
            return;
        }
        manager->call("set_squish_span", span);
        const int32_t from_slice = static_cast<int32_t>(manager->call("get_squish_slice"));
        const int32_t effective = std::min(span, slices - from_slice);
        add_message(String("Squish span ") + String::num_int64(effective) +
                        String(" slices: terrain compressed into y ") +
                        String::num_int64(from_slice * chunk_w) + String("-") +
                        String::num_int64(from_slice * chunk_w + effective * chunk_w - 1) +
                        String(". Regenerating."),
                    detail::color_success(), detail::no_spot(), String());
    } else {
        bool on = !static_cast<bool>(manager->call("get_squish_enabled"));
        if (parts.size() >= 2) {
            const String word = String(parts[1]).to_lower();
            if (word == "on") {
                on = true;
            } else if (word == "off") {
                on = false;
            } else {
                add_message("Usage: /squish [on|off|slice <n>|span <n>]", detail::color_error(),
                            detail::no_spot(), String());
                return;
            }
        }
        manager->call("set_squish_enabled", on);
        if (on) {
            const int32_t bottom = static_cast<int32_t>(manager->call("get_squish_slice")) * chunk_w;
            const int32_t span = static_cast<int32_t>(manager->call("get_squish_span"));
            add_message(String("Squish ON: terrain compressed into ") + String::num_int64(span) +
                            String(" slice(s), y ") + String::num_int64(bottom) + String("-") +
                            String::num_int64(bottom + span * chunk_w - 1) +
                            String(". Regenerating."),
                        detail::color_success(), detail::no_spot(), String());
        } else {
            add_message("Squish OFF: normal terrain. Regenerating.", detail::color_success(),
                        detail::no_spot(), String());
        }
    }
    manager->call("clear_editor_chunks");
}

void Chat::command_texturepack(const PackedStringArray& parts) {
    if (player_controller_ == nullptr) {
        return;
    }
    const String first = parts.size() >= 2 ? String(parts[1]) : String();
    if (parts.size() >= 2 && (first == "off" || first == "clear" || first.is_empty())) {
        player_controller_->call("set_active_texture_pack", String(""));
        BlockTextures::invalidate_cache();
        refresh_icon_ui();
        add_message("Texture pack cleared (built-in textures)", detail::color_system(),
                    detail::no_spot(), String());
        return;
    }
    if (parts.size() >= 2) {
        if (static_cast<bool>(player_controller_->call("set_active_texture_pack", first))) {
            BlockTextures::invalidate_cache();
            refresh_icon_ui();
            add_message(String("Texture pack activated: ") + first, detail::color_success(),
                        detail::no_spot(), String());
        } else {
            add_message(String("Unknown texture pack: ") + first +
                            String(" (use /texturepack to list)"),
                        detail::color_error(), detail::no_spot(), String());
        }
        return;
    }
    const PackedStringArray packs = player_controller_->call("get_installed_pack_names");
    if (packs.is_empty()) {
        add_message("No texture packs installed (check user://packs/). Built-in textures active.",
                    detail::color_system(), detail::no_spot(), String());
        return;
    }
    add_message("Installed texture packs:", detail::color_system(), detail::no_spot(), String());
    for (int i = 0; i < packs.size(); ++i) {
        add_message(String("  - ") + String(packs[i]), detail::color_system(), detail::no_spot(),
                    String());
    }
    add_message("Use /texturepack <name> to activate, /texturepack off to clear.",
                detail::color_system(), detail::no_spot(), String());
}

void Chat::command_version() {
    // The stamp is here so "which build am I testing?" is answerable in one command: a
    // GDExtension is NOT hot-reloaded, so whatever loaded this library keeps running it
    // until the game (and the editor, which holds its own copy) restarts.
    Node* engine = chunk_manager();
    String stamp("unknown build");
    if (engine != nullptr && engine->has_method("engine_build_stamp")) {
        stamp = static_cast<String>(engine->call("engine_build_stamp"));
    }
    add_message(String("Farlands - Godot 4 + C++ GDExtension (") + stamp + String(")"),
                detail::color_system(), detail::no_spot(), String());
}

void Chat::command_testicons() {
    Node* renderer = get_node_or_null("/root/BlockIconRenderer");
    if (renderer == nullptr) {
        add_message("BlockIconRenderer not found!", detail::color_error(), detail::no_spot(),
                    String());
        return;
    }
    renderer->call("test_render_icons");
    add_message("Block icon test complete. Check user:// for saved PNG files.",
                detail::color_success(), detail::no_spot(), String());
}

// The build files the folders hold, for /paste list and for tab completion: the lookup
// itself still lives in schematic_files.gd, shared with the wand's menu.
PackedStringArray Chat::list_schematic_files() const {
    if (schematic_files_.is_null()) {
        return PackedStringArray();
    }
    return static_cast<PackedStringArray>(schematic_files_->call("list"));
}

String Chat::resolve_paste_path(const String& file_name) const {
    if (schematic_files_.is_null()) {
        return String();
    }
    return static_cast<String>(schematic_files_->call("resolve", file_name));
}
