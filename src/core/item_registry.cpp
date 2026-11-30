#include "core/item_registry.hpp"

#include "core/json_config.hpp"

#include <cstring>

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4505) // json_config inline helper unused in fuzz builds
#endif

namespace VoxelEngine {

namespace {

// A light colour is a fraction of full strength per channel; a fat-fingered 4.0
// would blow out every surface it touches, so it is clamped rather than trusted.
inline float clamp01(float v) noexcept {
    if (!(v > 0.0f)) return 0.0f;  // also catches NaN
    return v > 1.0f ? 1.0f : v;
}

// A name that does not resolve is reported through this rather than with ERR_PRINT
// where it is found, because the resolver below is a lambda and ERR_PRINT expands
// to __FUNCTION__, which inside a lambda names its call operator: the log would
// say "operator()" instead of which loader found the problem. Naming the reporter
// is what gives the message a real function to point at. (The same problem, solved
// the other way round by BlockRegistry's cross-block reference pass, which builds
// its message inside the lambda and prints it outside.)
void report_unresolved_name(const godot::String& message) {
    ERR_PRINT(message);
}

} // namespace

ItemRegistry& ItemRegistry::get_instance() {
    static ItemRegistry instance;
    return instance;
}

BlockID ItemRegistry::get_item_id_by_name(const char* name) const noexcept {
    if (name == nullptr) {
        return BlockIDs::AIR;
    }
    for (size_t i = 0; i < items_.size(); ++i) {
        if (std::strcmp(items_[i].name.c_str(), name) == 0) {
            return static_cast<BlockID>(FIRST_ITEM_ID + i);
        }
    }
    return BlockIDs::AIR;
}

const char* ItemRegistry::get_item_name(BlockID id) const noexcept {
    if (!is_item(id)) {
        return nullptr;
    }
    return items_[static_cast<size_t>(id - FIRST_ITEM_ID)].name.c_str();
}

const char* ItemRegistry::get_item_texture(BlockID id) const noexcept {
    if (!is_item(id)) {
        return nullptr;
    }
    return items_[static_cast<size_t>(id - FIRST_ITEM_ID)].texture.c_str();
}

float ItemRegistry::get_item_attack_damage(BlockID id) const noexcept {
    if (!is_item(id)) {
        return 0.0f;
    }
    return items_[static_cast<size_t>(id - FIRST_ITEM_ID)].attack_damage;
}

const ItemToolStats* ItemRegistry::get_item_tool(BlockID id) const noexcept {
    if (!is_item(id)) {
        return nullptr;
    }
    return &items_[static_cast<size_t>(id - FIRST_ITEM_ID)].tool;
}

const ItemUseAction* ItemRegistry::get_item_use(BlockID id) const noexcept {
    if (!is_item(id)) {
        return nullptr;
    }
    return &items_[static_cast<size_t>(id - FIRST_ITEM_ID)].use;
}

const ItemLight* ItemRegistry::get_item_light(BlockID id) const noexcept {
    if (!is_item(id)) {
        return nullptr;
    }
    const ItemDef& def = items_[static_cast<size_t>(id - FIRST_ITEM_ID)];
    return def.has_light ? &def.light : nullptr;
}

const ItemPlace* ItemRegistry::get_item_place(BlockID id) const noexcept {
    if (!is_item(id)) {
        return nullptr;
    }
    const ItemDef& def = items_[static_cast<size_t>(id - FIRST_ITEM_ID)];
    return def.has_place ? &def.place : nullptr;
}

#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION

bool ItemRegistry::load_from_json(const godot::String& json_path) noexcept {
    std::optional<godot::Dictionary> root_opt = read_json_dictionary(json_path);
    if (!root_opt.has_value()) {
        return false;
    }
    const godot::Dictionary& root = *root_opt;

    if (!root.has("items")) {
        return true;
    }

    const godot::Array entries = root["items"];
    for (int64_t i = 0; i < entries.size(); ++i) {
        const godot::Dictionary entry = entries[static_cast<int>(i)];
        const godot::String name = entry.get("name", godot::String());
        if (name.is_empty()) {
            WARN_PRINT("items.json entry " + godot::String::num_int64(i) + ": missing name, skipped");
            continue;
        }
        ItemDef def;
        def.name = name.utf8().get_data();
        def.texture = godot::String(entry.get("texture", name)).utf8().get_data();

        // Optional "tool" stats: {"class": "pickaxe", "tier": 1, "speed": 2.0}.
        // Missing/empty class leaves the item a plain non-tool object.
        if (entry.has("tool")) {
            const godot::Dictionary tool = entry["tool"];
            const godot::String tool_class = tool.get("class", godot::String());
            if (!tool_class.is_empty()) {
                def.tool.tool_class = tool_class.utf8().get_data();
                def.tool.tier = static_cast<int32_t>(static_cast<int64_t>(tool.get("tier", 0)));
                float speed = static_cast<float>(static_cast<double>(tool.get("speed", 1.0)));
                if (!(speed >= 1.0f)) speed = 1.0f;  // also catches NaN
                def.tool.speed = speed;
            }
        }
        // Optional "attack_damage": the damage the item states as its own, in the half-heart
        // units mobs.json "damage" uses. Anything not above zero -- missing, a string, a negative
        // (which would be a heal) -- reads as "states none", and a NaN fails the comparison too.
        if (entry.has("attack_damage")) {
            const float damage = static_cast<float>(static_cast<double>(entry["attack_damage"]));
            def.attack_damage = damage > 0.0f ? damage : 0.0f;
        }
        // Optional "use" action: {"kind": "pour", "block": "water"}. Missing
        // leaves the item inert in the world (it can still be held and given).
        if (entry.has("use")) {
            const godot::Dictionary use = entry["use"];
            const godot::String kind = use.get("kind", godot::String());
            if (kind.is_empty()) {
                WARN_PRINT("items.json entry " + name + ": \"use\" has no kind, ignored");
            } else if (kind == "pour") {
                def.use.kind = "pour";
                const godot::String target = use.get("block", godot::String());
                def.use.block_name = target.utf8().get_data();
                def.use.block = BlockRegistry::get_instance()
                                    .get_block_id_by_name(def.use.block_name.c_str());
                if (def.use.block == BlockIDs::AIR) {
                    ERR_PRINT("items.json entry " + name + ": use.block \"" + target
                              + "\" is not a known block, so right-clicking it does nothing");
                }
            } else if (kind == "fill") {
                // A fill has no target block: it takes what is already in the
                // world. A "block" alongside it would be ignored, so say so.
                def.use.kind = "fill";
                if (use.has("block")) {
                    WARN_PRINT("items.json entry " + name
                               + ": \"use\" fills the held container, so its \"block\" is unused");
                }
            } else if (kind == "wand") {
                // A wand names no block either: it is a tool, and what it places
                // is chosen in game rather than fixed in the data.
                def.use.kind = "wand";
                if (use.has("block")) {
                    WARN_PRINT("items.json entry " + name
                               + ": a wand's target is chosen in game, so its \"block\" is unused");
                }
            } else if (kind == "dummy") {
                // A spawn egg names no block: what it puts in the world is an
                // entity, not a voxel.
                def.use.kind = "dummy";
                if (use.has("block")) {
                    WARN_PRINT("items.json entry " + name
                               + ": a dummy egg spawns an entity, so its \"block\" is unused");
                }
            } else if (kind == "goblin") {
                // The other entity this game builds in GDScript: the item asks the goblin spawn
                // tool, through PlayerController's `goblin_spawn` signal, for one where the
                // crosshair is aimed. No block, for the same reason a dummy egg has none.
                def.use.kind = "goblin";
                if (use.has("block")) {
                    WARN_PRINT("items.json entry " + name
                               + ": a goblin egg spawns an entity, so its \"block\" is unused");
                }
            } else if (kind == "swap") {
                // A swap names another ITEM, not a block, and resolves after the
                // whole list is read (below): the partner may be an entry further
                // down the file than this one.
                def.use.kind = "swap";
                const godot::String partner = use.get("item", godot::String());
                if (partner.is_empty()) {
                    ERR_PRINT("items.json entry " + name
                              + ": \"use\" kind swap needs an \"item\" naming the partner, ignored");
                    def.use = ItemUseAction{};
                } else {
                    def.use.item_name = partner.utf8().get_data();
                }
                if (use.has("block")) {
                    WARN_PRINT("items.json entry " + name
                               + ": a swap names an item, so its \"block\" is unused");
                }
            } else {
                ERR_PRINT("items.json entry " + name + ": unknown use kind \"" + kind
                          + "\", ignored");
            }
        }
        // Optional "place" object: an item that itself puts a BLOCK in the world
        // when right-clicked, the one declared bridge from the item space into the
        // block space (the torch item places a torch block). `block` is what a
        // horizontal face places; the optional "wall" object names the four
        // variants a vertical face picks from, keyed by the face the piece hugs
        // (n = -Z, s = +Z, e = +X, w = -X), the same spelling block_shapes.json
        // uses for the wall-torch shapes. Names resolve here rather than at use for
        // the same reason a pour's does: a typo has to be visible at startup.
        if (entry.has("place")) {
            const godot::Dictionary place = entry["place"];
            const BlockRegistry& blocks = BlockRegistry::get_instance();
            const auto resolve_one = [&](const godot::Dictionary& src, const char* key,
                                         BlockID& out) {
                const godot::String target = src.get(key, godot::String());
                if (target.is_empty()) return;
                out = blocks.get_block_id_by_name(target.utf8().get_data());
                if (out == BlockIDs::AIR) {
                    report_unresolved_name("items.json entry " + name + ": place \"" +
                                           godot::String(key) + "\" names unknown block \"" +
                                           target + "\", ignored");
                }
            };
            resolve_one(place, "block", def.place.block);
            if (place.has("wall")) {
                // Order is the ItemPlace::resolve index order, not alphabetical.
                const godot::Dictionary wall = place["wall"];
                resolve_one(wall, "n", def.place.wall[0]);
                resolve_one(wall, "s", def.place.wall[1]);
                resolve_one(wall, "e", def.place.wall[2]);
                resolve_one(wall, "w", def.place.wall[3]);
            }
            def.has_place = def.place.any();
            if (!def.has_place) {
                WARN_PRINT("items.json entry " + name
                           + ": \"place\" names no known block, ignored");
            }
        }
        // Optional held-item light: {"level": 14, "color": [1.0, 0.83, 0.6]}.
        // A colour is optional and defaults to warm white, so a torch can be
        // added with a level alone. Level 0 means "inert": it would force the
        // dynamic light on at zero strength, i.e. a light that lights nothing, so
        // it is treated as no light at all rather than silently disabling it.
        if (entry.has("light")) {
            const godot::Dictionary light = entry["light"];
            const int64_t level = static_cast<int64_t>(light.get("level", 0));
            if (level <= 0) {
                WARN_PRINT("items.json entry " + name + ": \"light\" level "
                           + godot::String::num_int64(level) + " lights nothing, ignored");
            } else {
                const int64_t clamped = level > 15 ? 15 : level;
                if (clamped != level) {
                    WARN_PRINT("items.json entry " + name + ": \"light\" level "
                               + godot::String::num_int64(level) + " exceeds 15, clamped");
                }
                def.light.level = static_cast<int32_t>(clamped);
                if (light.has("color")) {
                    const godot::Array rgb = light["color"];
                    if (rgb.size() >= 3) {
                        def.light.r = clamp01(static_cast<float>(static_cast<double>(rgb[0])));
                        def.light.g = clamp01(static_cast<float>(static_cast<double>(rgb[1])));
                        def.light.b = clamp01(static_cast<float>(static_cast<double>(rgb[2])));
                    } else {
                        WARN_PRINT("items.json entry " + name
                                   + ": \"light\" color needs 3 components, using the default");
                    }
                }
                def.has_light = true;
            }
        }
        items_.push_back(std::move(def));
    }

    // Swap partners resolve last, once every entry exists: items name each other,
    // so the partner an early entry asks for may be the last one in the file.
    for (ItemDef& def : items_) {
        if (!def.use.is_swap()) continue;
        const BlockID partner = get_item_id_by_name(def.use.item_name.c_str());
        if (partner == BlockIDs::AIR) {
            report_unresolved_name("items.json entry " + godot::String(def.name.c_str())
                                   + ": use.item \"" + godot::String(def.use.item_name.c_str())
                                   + "\" is not a known item, so right-clicking it does nothing");
            def.use = ItemUseAction{};
            continue;
        }
        def.use.item = partner;
    }
    return true;
}

#endif // !FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION

} // namespace VoxelEngine

#ifdef _MSC_VER
#pragma warning(pop)
#endif
