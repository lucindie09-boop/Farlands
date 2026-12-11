#include "core/item_pose_table.hpp"

#include "core/item_registry.hpp"
#include "core/json_config.hpp"

#include <cctype>
#include <utility>

namespace VoxelEngine {

namespace {

[[nodiscard]] std::string upper(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

[[nodiscard]] ItemPose pose_from_name(std::string_view upper_name) noexcept {
    if (upper_name == "ITEM") return ItemPose::kItem;
    if (upper_name == "ITEM2") return ItemPose::kItem2;
    if (upper_name == "ITEM3") return ItemPose::kItem3;
    return ItemPose::kNone;
}

} // namespace

const char* pose_name(ItemPose pose) noexcept {
    switch (pose) {
        case ItemPose::kItem: return "ITEM";
        case ItemPose::kItem2: return "ITEM2";
        case ItemPose::kItem3: return "ITEM3";
        case ItemPose::kNone: break;
    }
    return "";
}

bool ItemPoseTable::load_from_json(std::string_view text, std::string* error) {
    schematic::JsonValue root;
    if (!json_detail::parse_object_text(std::string(text), root, error)) {
        return false;
    }
    // Built aside and swapped in: a document that fails part way is not a half-read table.
    std::unordered_map<std::string, ItemPose> parsed;
    const schematic::JsonValue* items = json_config::member(root, "items");
    if (items == nullptr || !items->is_array()) {
        poses_.clear();
        return true;  // no list at all: no poses, which is what an empty Array gave
    }
    for (const schematic::JsonValue& entry : items->items()) {
        std::string name;
        if (!json_config::as_text(json_config::member(entry, "name"), name) || name.empty()) {
            continue;
        }
        std::string pose;
        if (!json_config::as_text(json_config::member(entry, "pose"), pose)) {
            continue;
        }
        const std::string key = upper(pose);
        if (key.empty()) {
            continue;
        }
        const ItemPose named = pose_from_name(key);
        // A pose the game does not define is the same as no pose: the file may grow one
        // before the renderers know it, and a typo must not turn into a wrong hand.
        if (named == ItemPose::kNone) {
            continue;
        }
        parsed[upper(name)] = named;
    }
    poses_ = std::move(parsed);
    return true;
}

ItemPose ItemPoseTable::pose_for_name(std::string_view name) const {
    if (name.empty()) {
        return ItemPose::kNone;
    }
    const auto known = poses_.find(upper(name));
    return known == poses_.end() ? ItemPose::kNone : known->second;
}

ItemPose ItemPoseTable::pose_for_id(BlockID id) const {
    if (id < ItemRegistry::FIRST_ITEM_ID) {
        return ItemPose::kNone;  // a block: blocks are never posed
    }
    const char* name = ItemRegistry::get_instance().get_item_name(id);
    return name == nullptr ? ItemPose::kNone : pose_for_name(name);
}

} // namespace VoxelEngine
