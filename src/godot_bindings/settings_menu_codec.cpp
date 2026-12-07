// The two node-backed share codes (crosshair, block outline) and the general
// one, native. A code is the version byte, the area's bytes and base32; the
// importers write straight onto the native nodes, so an imported code lands on
// the live reticle and outline without the rows being touched.

#include "godot_bindings/settings_menu.hpp"

#include "godot_bindings/block_outline.hpp"
#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/crosshair.hpp"

#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

// The bytes both node codes start with: a version byte, then one flags byte with
// the switches in the order the script numbered them.
constexpr int32_t kCodeVersion = 1;

// `"".join(parts.slice(1))`: everything after the prefix is the payload, dashes
// included (they are dropped by the join).
String join_tail(const PackedStringArray& parts) {
    String joined;
    for (int64_t i = 1; i < parts.size(); ++i) {
        joined += parts[i];
    }
    return joined;
}

bool alive(const Object* object) {
    return object != nullptr &&
           UtilityFunctions::is_instance_id_valid(static_cast<int64_t>(object->get_instance_id()));
}

}  // namespace

// --- The crosshair ----------------------------------------------------------

String SettingsMenu::export_crosshair_code() {
    Crosshair* const cross = Object::cast_to<Crosshair>(crosshair_node());
    if (cross == nullptr) {
        return String();
    }

    PackedByteArray data;
    // Version byte (1).
    data.push_back(kCodeVersion);

    // Six switches in the low six bits of one byte.
    int32_t flags = 0;
    flags |= (cross->get_cross_enabled() ? 1 : 0) << 0;
    flags |= (cross->get_top_line_enabled() ? 1 : 0) << 1;
    flags |= (cross->get_cross_contrast() ? 1 : 0) << 2;
    flags |= (cross->get_dot_enabled() ? 1 : 0) << 3;
    flags |= (cross->get_dot_contrast() ? 1 : 0) << 4;
    flags |= (cross->get_cross_dot_collision() ? 1 : 0) << 5;
    data.push_back(flags);

    // Eight scaled uint16s.
    data.append_array(pack_float16(cross->get_cross_length(), 0.0, 40.0, 100.0));
    data.append_array(pack_float16(cross->get_cross_thickness(), 0.0, 10.0, 100.0));
    data.append_array(pack_float16(cross->get_cross_opacity(), 0.0, 1.0, 100.0));
    data.append_array(pack_float16(cross->get_cross_spacing(), 0.0, 10.0, 100.0));
    data.append_array(pack_float16(cross->get_cross_rotation(), 0.0, 360.0, 10.0));
    data.append_array(pack_float16(cross->get_dot_size(), 0.0, 40.0, 100.0));
    data.append_array(pack_float16(cross->get_dot_opacity(), 0.0, 1.0, 100.0));
    data.append_array(pack_float16(cross->get_dot_rotation(), 0.0, 45.0, 10.0));

    // Two 32-bit colours.
    data.append_array(pack_color32(cross->get_cross_color()));
    data.append_array(pack_color32(cross->get_dot_color()));

    return format_cs_code(String("FC"), base32_encode(data));
}

bool SettingsMenu::import_crosshair_code(const String& code) {
    Crosshair* const cross = Object::cast_to<Crosshair>(crosshair_node());
    if (cross == nullptr) {
        return false;
    }

    const PackedStringArray parts = code.split(String("-"));
    if (parts.size() < 2 || !String(parts[0]).begins_with(String("FC"))) {
        return false;
    }
    const PackedByteArray data = base32_decode(join_tail(parts));

    // version(1) + flags(1) + 8*float16(16) + 2*color32(8) = 26 bytes.
    if (data.size() < 26 || data.get(0) != kCodeVersion) {
        return false;
    }

    int64_t index = 1;
    const int32_t flags = static_cast<int32_t>(data.get(index));
    index += 1;
    cross->set_cross_enabled((flags & (1 << 0)) != 0);
    cross->set_top_line_enabled((flags & (1 << 1)) != 0);
    cross->set_cross_contrast((flags & (1 << 2)) != 0);
    cross->set_dot_enabled((flags & (1 << 3)) != 0);
    cross->set_dot_contrast((flags & (1 << 4)) != 0);
    cross->set_cross_dot_collision((flags & (1 << 5)) != 0);

    cross->set_cross_length(unpack_float16(data, static_cast<int32_t>(index), 0.0, 40.0, 100.0));
    index += 2;
    cross->set_cross_thickness(unpack_float16(data, static_cast<int32_t>(index), 0.0, 10.0, 100.0));
    index += 2;
    cross->set_cross_opacity(unpack_float16(data, static_cast<int32_t>(index), 0.0, 1.0, 100.0));
    index += 2;
    cross->set_cross_spacing(unpack_float16(data, static_cast<int32_t>(index), 0.0, 10.0, 100.0));
    index += 2;
    cross->set_cross_rotation(unpack_float16(data, static_cast<int32_t>(index), 0.0, 360.0, 10.0));
    index += 2;
    cross->set_dot_size(unpack_float16(data, static_cast<int32_t>(index), 0.0, 40.0, 100.0));
    index += 2;
    cross->set_dot_opacity(unpack_float16(data, static_cast<int32_t>(index), 0.0, 1.0, 100.0));
    index += 2;
    cross->set_dot_rotation(unpack_float16(data, static_cast<int32_t>(index), 0.0, 45.0, 10.0));
    index += 2;

    cross->set_cross_color(unpack_color32(data, static_cast<int32_t>(index)));
    index += 4;
    cross->set_dot_color(unpack_color32(data, static_cast<int32_t>(index)));

    schedule_save();
    return true;
}

// --- The block outline ------------------------------------------------------

String SettingsMenu::export_block_outline_code() {
    BlockOutline* const outline = Object::cast_to<BlockOutline>(block_outline_node());
    if (outline == nullptr) {
        return String();
    }

    PackedByteArray data;
    data.push_back(kCodeVersion);

    // Four switches in the low four bits of one byte.
    int32_t flags = 0;
    flags |= (outline->get_outline_enabled() ? 1 : 0) << 0;
    flags |= (outline->get_outline_pulse_enabled() ? 1 : 0) << 1;
    flags |= (outline->get_fill_enabled() ? 1 : 0) << 2;
    flags |= (outline->get_fill_pulse_enabled() ? 1 : 0) << 3;
    data.push_back(flags);

    data.append_array(pack_float16(outline->get_outline_thickness(), 0.0, 0.99, 100.0));
    data.append_array(pack_float16(outline->get_outline_opacity(), 0.0, 1.0, 100.0));
    data.append_array(pack_float16(outline->get_outline_pulse_speed(), 0.5, 10.0, 10.0));
    data.append_array(pack_float16(outline->get_outline_pulse_min_opacity(), 0.0, 1.0, 100.0));
    data.append_array(pack_float16(outline->get_outline_pulse_max_opacity(), 0.0, 1.0, 100.0));
    data.append_array(pack_float16(outline->get_fill_opacity(), 0.0, 1.0, 100.0));
    data.append_array(pack_float16(outline->get_fill_pulse_speed(), 0.5, 10.0, 10.0));
    data.append_array(pack_float16(outline->get_fill_pulse_min_opacity(), 0.0, 1.0, 100.0));
    data.append_array(pack_float16(outline->get_fill_pulse_max_opacity(), 0.0, 1.0, 100.0));
    data.append_array(pack_float16(outline->get_reach_distance(), 0.0, 10.0, 10.0));

    data.append_array(pack_color32(outline->get_outline_color()));
    data.append_array(pack_color32(outline->get_fill_color()));

    return format_cs_code(String("FO"), base32_encode(data));
}

bool SettingsMenu::import_block_outline_code(const String& code) {
    BlockOutline* const outline = Object::cast_to<BlockOutline>(block_outline_node());
    if (outline == nullptr) {
        return false;
    }

    const PackedStringArray parts = code.split(String("-"));
    if (parts.size() < 2 || !String(parts[0]).begins_with(String("FO"))) {
        return false;
    }
    const PackedByteArray data = base32_decode(join_tail(parts));

    // version(1) + flags(1) + 10*float16(20) + 2*color32(8) = 30 bytes.
    if (data.size() < 30 || data.get(0) != kCodeVersion) {
        return false;
    }

    int64_t index = 1;
    const int32_t flags = static_cast<int32_t>(data.get(index));
    index += 1;
    outline->set_outline_enabled((flags & (1 << 0)) != 0);
    outline->set_outline_pulse_enabled((flags & (1 << 1)) != 0);
    outline->set_fill_enabled((flags & (1 << 2)) != 0);
    outline->set_fill_pulse_enabled((flags & (1 << 3)) != 0);

    outline->set_outline_thickness(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.0, 0.99, 100.0)));
    index += 2;
    outline->set_outline_opacity(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.0, 1.0, 100.0)));
    index += 2;
    outline->set_outline_pulse_speed(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.5, 10.0, 10.0)));
    index += 2;
    outline->set_outline_pulse_min_opacity(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.0, 1.0, 100.0)));
    index += 2;
    outline->set_outline_pulse_max_opacity(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.0, 1.0, 100.0)));
    index += 2;
    outline->set_fill_opacity(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.0, 1.0, 100.0)));
    index += 2;
    outline->set_fill_pulse_speed(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.5, 10.0, 10.0)));
    index += 2;
    outline->set_fill_pulse_min_opacity(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.0, 1.0, 100.0)));
    index += 2;
    outline->set_fill_pulse_max_opacity(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.0, 1.0, 100.0)));
    index += 2;
    outline->set_reach_distance(
        static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.0, 10.0, 10.0)));
    index += 2;

    outline->set_outline_color(unpack_color32(data, static_cast<int32_t>(index)));
    index += 4;
    outline->set_fill_color(unpack_color32(data, static_cast<int32_t>(index)));

    schedule_save();
    return true;
}

// --- Section codes ----------------------------------------------------------

void SettingsMenu::export_section_code(const Dictionary& codec) {
    String code;
    if (codec.has(String("export"))) {
        const Callable exporter = Callable(codec.get("export", Variant()));
        if (!exporter.is_null()) {
            code = String(exporter.call());
        }
    }
    if (code.is_empty()) {
        section_message(codec, String("Export failed"));
        return;
    }
    DisplayServer::get_singleton()->clipboard_set(code);
    section_message(codec, String("Code copied to clipboard!"));
}

void SettingsMenu::import_section_code(const Dictionary& codec) {
    const String clipboard = DisplayServer::get_singleton()->clipboard_get().strip_edges();
    if (clipboard.is_empty()) {
        section_message(codec, String("Clipboard is empty"));
        return;
    }
    const Callable importer = codec.has(String("import")) ? Callable(codec.get("import", Variant()))
                                                         : Callable();
    if (importer.is_null() || !static_cast<bool>(importer.call(clipboard))) {
        section_message(codec, String("Invalid code format"));
        return;
    }
    if (codec.has(String("refresh"))) {
        const Callable refresh = Callable(codec.get("refresh", Variant()));
        if (!refresh.is_null()) {
            refresh.call();
        }
    }
    section_message(codec, String("Code imported successfully!"));
}

void SettingsMenu::section_message(const Dictionary& codec, const String& text) {
    Label* const hint = Object::cast_to<Label>(codec.get("hint", Variant()));
    if (!alive(hint)) {
        return;
    }
    set_hint_text(hint, text);
    expire_hint(hint);
}

// A section code is checked against the area it is dropped on: the prefix must
// name it, and the payload must have arrived whole, so a truncated code is
// refused rather than applied halfway.
PackedByteArray SettingsMenu::decode_section_code(const String& code, const String& prefix,
                                                  int32_t payload_size, int32_t max_version) {
    const PackedStringArray parts = code.strip_edges().split(String("-"));
    if (parts.size() < 2 || String(parts[0]).to_upper() != prefix) {
        return PackedByteArray();
    }
    const PackedByteArray data = base32_decode(join_tail(parts));
    if (data.size() < payload_size + 1 || data.get(0) < 1 || data.get(0) > max_version) {
        return PackedByteArray();
    }
    return data;
}

// --- General: GUI scale, render distance, FPS cap ---------------------------

String SettingsMenu::export_general_code() {
    VoxelEngine::ChunkManager* const world =
        Object::cast_to<VoxelEngine::ChunkManager>(chunk_manager());
    PackedByteArray data;
    data.push_back(kCodeVersion);
    data.push_back(std::clamp(static_cast<int32_t>(std::round(global_scale())), 1, 4));
    data.push_back(world != nullptr ? std::clamp(world->get_render_distance(), 2, 64) : 32);
    data.append_array(pack_float16(static_cast<double>(fps_cap_), 0.0, 300.0, 1.0));
    return format_cs_code(String("FG"), base32_encode(data));
}

bool SettingsMenu::import_general_code(const String& code) {
    const PackedByteArray data = decode_section_code(code, String("FG"), 4);
    if (data.is_empty()) {
        return false;
    }
    set_global_scale(static_cast<double>(std::clamp(static_cast<int32_t>(data.get(1)), 1, 4)));
    VoxelEngine::ChunkManager* const world =
        Object::cast_to<VoxelEngine::ChunkManager>(chunk_manager());
    if (world != nullptr) {
        world->set_render_distance(std::clamp(static_cast<int32_t>(data.get(2)), 2, 64));
    }
    fps_cap_ = std::clamp(static_cast<int32_t>(std::round(unpack_float16(data, 3, 0.0, 300.0, 1.0))),
                          0, 300);
    Engine::get_singleton()->set_max_fps(fps_cap_);
    schedule_save();
    return true;
}
