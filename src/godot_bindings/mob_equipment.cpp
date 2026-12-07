#include "godot_bindings/mob_equipment.hpp"

#include "godot_bindings/block_textures.hpp"

#include <godot_cpp/core/class_db.hpp>

#include <algorithm>
#include <string>
#include <unordered_map>

using namespace godot;

namespace {

[[nodiscard]] std::string to_utf8(const String& text) {
    const CharString bytes = text.utf8();
    return std::string(bytes.get_data());
}

// name -> id, built on first use. `std::string` keys rather than godot-typed ones: a
// static of a godot type is constructed at DLL load, before the extension's interface
// table exists, which is a crash rather than a warning.
std::unordered_map<std::string, int32_t>& id_cache() {
    static std::unordered_map<std::string, int32_t> ids;
    return ids;
}

} // namespace

int32_t MobEquipment::roll_offhand(const String& item_name, double chance, double roll) {
    if (item_name.is_empty() || chance <= 0.0) {
        return 0;
    }
    if (roll >= std::clamp(chance, 0.0, 1.0)) {
        return 0;
    }
    return item_id(item_name);
}

int32_t MobEquipment::item_id(const String& item_name) {
    std::unordered_map<std::string, int32_t>& ids = id_cache();
    const std::string key = to_utf8(item_name);
    const auto known = ids.find(key);
    if (known != ids.end()) {
        return known->second;
    }
    const int32_t resolved = std::max(BlockTextures::get_block_id_by_name(item_name), 0);
    ids[key] = resolved;
    return resolved;
}

void MobEquipment::_bind_methods() {
    ClassDB::bind_static_method("MobEquipment",
                                D_METHOD("roll_offhand", "item_name", "chance", "roll"),
                                &MobEquipment::roll_offhand);
    ClassDB::bind_static_method("MobEquipment", D_METHOD("item_id", "item_name"),
                                &MobEquipment::item_id);
}
