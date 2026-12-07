#include "godot_bindings/item_names.hpp"

#include "godot_bindings/block_textures.hpp"
#include "ui/item_names.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

using namespace godot;

namespace {

constexpr const char* kChunkManagerPath = "/root/Main/ChunkManager";
constexpr const char* kItemsPath = "res://data/items.json";

[[nodiscard]] std::string to_utf8(const String& text) {
    const CharString bytes = text.utf8();
    return std::string(bytes.get_data());
}

} // namespace

// The two registries are asked for their names, not for their ids: `get_block_names`
// lists blocks then items in id order, and each listed name answers its own id, so
// one pass covers both. Items live above the block range and `ChunkManager` only
// knows blocks — it answers "air" for a torch, which is what used to be drawn.
const std::unordered_map<int32_t, std::string>& ItemNames::names() {
    // Function-local and std-typed: a godot-typed static would be constructed at DLL
    // load, before the extension's interface table exists.
    static std::unordered_map<int32_t, std::string> table;
    if (table.empty()) {
        const PackedStringArray listed = BlockTextures::get_block_names();
        for (int64_t i = 0; i < listed.size(); ++i) {
            const String& name = listed[i];
            const int32_t id = BlockTextures::get_block_id_by_name(name);
            if (id > 0) {
                table[id] = to_utf8(name);
            }
        }
    }
    return table;
}

const std::unordered_map<std::string, std::string>& ItemNames::display_names() {
    static std::unordered_map<std::string, std::string> table;
    static bool built = false;
    if (!built) {
        const Ref<FileAccess> file = FileAccess::open(kItemsPath, FileAccess::READ);
        if (file.is_valid()) {
            table = VoxelEngine::parse_display_names(to_utf8(file->get_as_text()));
            built = true;
        }
    }
    return table;
}

String ItemNames::display_name(Node* from, int32_t block_id) {
    if (block_id <= 0) {
        return String();
    }
    std::string raw;
    const auto known = names().find(block_id);
    if (known != names().end()) {
        raw = known->second;
    }
    if (raw.empty() && from != nullptr) {
        Node* manager = from->get_node_or_null(kChunkManagerPath);
        if (manager != nullptr && manager->has_method("get_block_name")) {
            raw = to_utf8(String(manager->call("get_block_name", block_id)));
        }
    }
    return String(VoxelEngine::name_for(block_id, raw, display_names()).c_str());
}

String ItemNames::title_case(const String& text) {
    return String(VoxelEngine::title_case(to_utf8(text)).c_str());
}

void ItemNames::_bind_methods() {
    ClassDB::bind_static_method("ItemNames", D_METHOD("display_name", "from", "block_id"),
                                &ItemNames::display_name);
    ClassDB::bind_static_method("ItemNames", D_METHOD("title_case", "text"), &ItemNames::title_case);
}
