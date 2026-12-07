#include "godot_bindings/item_poses.hpp"

#include "godot_bindings/block_textures.hpp"
#include "schematic/minimal_json.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <string>
#include <unordered_map>

using namespace godot;

namespace {

constexpr const char* kItemsPath = "res://data/items.json";

struct Entry {
    std::string name;
    std::string pose;
};

[[nodiscard]] std::string to_utf8(const String& text) {
    const CharString bytes = text.utf8();
    return std::string(bytes.get_data());
}

[[nodiscard]] String to_string(const std::string& text) {
    return String(text.c_str());
}

// One pass over the file: every entry that names a pose, keyed by the id its NAME resolves
// to. An id of 0 or less is a name nothing spawns, so it is dropped rather than carried.
void load_into(std::unordered_map<int32_t, Entry>& into) {
    const Ref<FileAccess> file = FileAccess::open(kItemsPath, FileAccess::READ);
    if (file.is_null()) {
        return;
    }
    const std::string text = to_utf8(file->get_as_text());
    file->close();

    VoxelEngine::schematic::JsonValue root;
    std::string error;
    if (!VoxelEngine::schematic::parse_json(text, root, &error)) {
        UtilityFunctions::print("Failed to parse items.json: ", to_string(error));
        return;
    }
    if (!root.is_object()) {
        return;
    }
    const VoxelEngine::schematic::JsonValue* items = root.member("items");
    if (items == nullptr || !items->is_array()) {
        return;
    }
    for (const VoxelEngine::schematic::JsonValue& item : items->items()) {
        if (!item.is_object()) {
            continue;
        }
        const VoxelEngine::schematic::JsonValue* pose_v = item.member("pose");
        if (pose_v == nullptr || !pose_v->is_string()) {
            continue;
        }
        // Upper-cased once, here: both consumers compare against "ITEM2".
        const String pose = to_string(pose_v->as_string()).to_upper();
        if (pose.is_empty()) {
            continue;
        }
        const VoxelEngine::schematic::JsonValue* name_v = item.member("name");
        const String name = name_v != nullptr && name_v->is_string()
                                ? to_string(name_v->as_string())
                                : String();
        const int32_t id = BlockTextures::get_block_id_by_name(name);
        if (id > 0) {
            into[id] = Entry{to_utf8(name), to_utf8(pose)};
        }
    }
}

// id -> entry, read on first use and kept: the file does not change while the game runs.
// Function-local and std-typed; a godot-typed static would be built at DLL load.
const std::unordered_map<int32_t, Entry>& table() {
    static std::unordered_map<int32_t, Entry> entries;
    static bool loaded = false;
    if (!loaded) {
        // Raised BEFORE the read, as the script did: a missing or unparsable file is one
        // message, not one per caller.
        loaded = true;
        load_into(entries);
    }
    return entries;
}

} // namespace

Dictionary ItemPoses::by_id() {
    Dictionary out;
    for (const auto& [id, entry] : table()) {
        Dictionary row;
        row["name"] = String(entry.name.c_str());
        row["pose"] = String(entry.pose.c_str());
        out[static_cast<int64_t>(id)] = row;
    }
    return out;
}

String ItemPoses::pose_for(int32_t id) {
    const auto known = table().find(id);
    return known == table().end() ? String() : String(known->second.pose.c_str());
}

void ItemPoses::_bind_methods() {
    ClassDB::bind_static_method("ItemPoses", D_METHOD("by_id"), &ItemPoses::by_id);
    ClassDB::bind_static_method("ItemPoses", D_METHOD("pose_for", "id"), &ItemPoses::pose_for);
}
