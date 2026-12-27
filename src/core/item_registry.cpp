#include "core/item_registry.hpp"

#include "core/json_config.hpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace VoxelEngine {

namespace {

// A light colour is a fraction of full strength per channel; a fat-fingered 4.0
// would blow out every surface it touches, so it is clamped rather than trusted.
inline float clamp01(float v) noexcept {
    if (!(v > 0.0f)) return 0.0f;  // also catches NaN
    return v > 1.0f ? 1.0f : v;
}

// A name that does not resolve is reported through this rather than where it is
// found, because the resolver is a lambda: a message built and printed inside it
// is easy to lose among the entry warnings, and naming the reporter keeps the
// loader as the thing the line points at. (BlockRegistry's cross-block reference
// pass solves the same problem the other way round, building the message inside
// its lambda and printing it outside.)
void report_unresolved_name(const std::string& message) {
    std::fprintf(stderr, "ERROR: %s\n", message.c_str());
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
    const auto it = name_index_.find(name);
    if (it != name_index_.end() && is_item(it->second)) {
        return it->second;
    }
    const auto alias = alias_index_.find(name);
    if (alias != alias_index_.end() && is_item(alias->second)) {
        return alias->second;
    }
    return BlockIDs::AIR;
}

bool ItemRegistry::has_item_name(const char* name) const noexcept {
    if (name == nullptr) {
        return false;
    }
    const auto it = name_index_.find(name);
    if (it != name_index_.end() && is_item(it->second)) {
        return true;
    }
    const auto alias = alias_index_.find(name);
    return alias != alias_index_.end() && is_item(alias->second);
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

const ItemSheet* ItemRegistry::get_item_sheet(BlockID id) const noexcept {
    if (!is_item(id)) {
        return nullptr;
    }
    const ItemDef& def = items_[static_cast<size_t>(id - FIRST_ITEM_ID)];
    return def.sheet.is_sheet() ? &def.sheet : nullptr;
}

bool ItemRegistry::load_from_json(const std::string& text, std::string* error) {
    schematic::JsonValue root;
    if (!json_detail::parse_object_text(text, root, error)) {
        return false;
    }

    const schematic::JsonValue* items = json_config::member(root, "items");
    if (items == nullptr || !items->is_array()) {
        return true;  // no list at all: no items, which is what an empty Array gave
    }

    const std::vector<schematic::JsonValue>& entries = items->items();
    std::vector<std::pair<BlockID, std::string>> pending_aliases;
    for (size_t i = 0; i < entries.size(); ++i) {
        const schematic::JsonValue& entry = entries[i];
        std::string name;
        if (!json_config::as_text(json_config::member(entry, "name"), name) || name.empty()) {
            std::fprintf(stderr, "WARNING: items.json entry %lld: missing name, skipped\n",
                         static_cast<long long>(i));
            continue;
        }
        ItemDef def;
        def.name = name;
        // The texture defaults to the item's name, but only when items.json does
        // not state one: an explicitly empty "texture" stays empty, as it did.
        def.texture = name;
        // An absent "texture" keeps the name default; a non-string one clears it,
        // which is what the ignored return already did.
        (void)json_config::as_text(json_config::member(entry, "texture"), def.texture);

        // Optional "tool" stats: {"class": "pickaxe", "tier": 1, "speed": 2.0}.
        // Missing/empty class leaves the item a plain non-tool object.
        if (const schematic::JsonValue* tool = json_config::member(entry, "tool")) {
            std::string tool_class;
            (void)json_config::as_text(json_config::member(*tool, "class"), tool_class);
            if (!tool_class.empty()) {
                def.tool.tool_class = tool_class;
                def.tool.tier = static_cast<int32_t>(
                    json_config::variant_int(json_config::member(*tool, "tier"), 0));
                float speed = static_cast<float>(
                    json_config::variant_double(json_config::member(*tool, "speed"), 1.0));
                if (!(speed >= 1.0f)) speed = 1.0f;  // also catches NaN
                def.tool.speed = speed;
            }
        }
        // Optional "attack_damage": the damage the item states as its own, in the half-heart
        // units mobs.json "damage" uses. Anything not above zero -- missing, a string, a negative
        // (which would be a heal) -- reads as "states none", and a NaN fails the comparison too.
        if (const schematic::JsonValue* damage = json_config::member(entry, "attack_damage")) {
            const float amount = static_cast<float>(json_config::variant_double(damage, 0.0));
            def.attack_damage = amount > 0.0f ? amount : 0.0f;
        }
        // Optional "use" action: {"kind": "pour", "block": "water"}. Missing
        // leaves the item inert in the world (it can still be held and given).
        if (const schematic::JsonValue* use = json_config::member(entry, "use")) {
            std::string kind;
            (void)json_config::as_text(json_config::member(*use, "kind"), kind);
            const bool names_block = json_config::member(*use, "block") != nullptr;
            if (kind.empty()) {
                std::fprintf(stderr, "WARNING: items.json entry %s: \"use\" has no kind, ignored\n",
                             name.c_str());
            } else if (kind == "pour") {
                def.use.kind = "pour";
                std::string target;
                (void)json_config::as_text(json_config::member(*use, "block"), target);
                def.use.block_name = target;
                def.use.block =
                    BlockRegistry::get_instance().get_block_id_by_name(def.use.block_name.c_str());
                if (def.use.block == BlockIDs::AIR) {
                    std::fprintf(stderr,
                                 "ERROR: items.json entry %s: use.block \"%s\" is not a known "
                                 "block, so right-clicking it does nothing\n",
                                 name.c_str(), target.c_str());
                }
            } else if (kind == "fill") {
                // A fill has no target block: it takes what is already in the
                // world. A "block" alongside it would be ignored, so say so.
                def.use.kind = "fill";
                if (names_block) {
                    std::fprintf(stderr,
                                 "WARNING: items.json entry %s: \"use\" fills the held container, "
                                 "so its \"block\" is unused\n",
                                 name.c_str());
                }
            } else if (kind == "wand") {
                // A wand names no block either: it is a tool, and what it places
                // is chosen in game rather than fixed in the data.
                def.use.kind = "wand";
                if (names_block) {
                    std::fprintf(stderr,
                                 "WARNING: items.json entry %s: a wand's target is chosen in "
                                 "game, so its \"block\" is unused\n",
                                 name.c_str());
                }
            } else if (kind == "dummy") {
                // A spawn egg names no block: what it puts in the world is an
                // entity, not a voxel.
                def.use.kind = "dummy";
                if (names_block) {
                    std::fprintf(stderr,
                                 "WARNING: items.json entry %s: a dummy egg spawns an entity, so "
                                 "its \"block\" is unused\n",
                                 name.c_str());
                }
            } else if (kind == "goblin") {
                // The other entity this game builds in GDScript: the item asks the goblin spawn
                // tool, through PlayerController's `goblin_spawn` signal, for one where the
                // crosshair is aimed. No block, for the same reason a dummy egg has none.
                def.use.kind = "goblin";
                if (names_block) {
                    std::fprintf(stderr,
                                 "WARNING: items.json entry %s: a goblin egg spawns an entity, so "
                                 "its \"block\" is unused\n",
                                 name.c_str());
                }
            } else if (kind == "swap") {
                // A swap names another ITEM, not a block, and resolves after the
                // whole list is read (below): the partner may be an entry further
                // down the file than this one.
                def.use.kind = "swap";
                std::string partner;
                (void)json_config::as_text(json_config::member(*use, "item"), partner);
                if (partner.empty()) {
                    std::fprintf(stderr,
                                 "ERROR: items.json entry %s: \"use\" kind swap needs an \"item\" "
                                 "naming the partner, ignored\n",
                                 name.c_str());
                    def.use = ItemUseAction{};
                } else {
                    def.use.item_name = partner;
                }
                if (names_block) {
                    std::fprintf(stderr,
                                 "WARNING: items.json entry %s: a swap names an item, so its "
                                 "\"block\" is unused\n",
                                 name.c_str());
                }
            } else {
                std::fprintf(stderr,
                             "ERROR: items.json entry %s: unknown use kind \"%s\", ignored\n",
                             name.c_str(), kind.c_str());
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
        if (const schematic::JsonValue* place = json_config::member(entry, "place")) {
            const BlockRegistry& blocks = BlockRegistry::get_instance();
            const auto resolve_one = [&](const schematic::JsonValue& src, const char* key,
                                         BlockID& out) {
                std::string target;
                if (!json_config::as_text(json_config::member(src, key), target)
                    || target.empty()) {
                    return;
                }
                out = blocks.get_block_id_by_name(target.c_str());
                if (out == BlockIDs::AIR) {
                    std::string message = "items.json entry ";
                    message += name;
                    message += ": place \"";
                    message += key;
                    message += "\" names unknown block \"";
                    message += target;
                    message += "\", ignored";
                    report_unresolved_name(message);
                }
            };
            resolve_one(*place, "block", def.place.block);
            if (const schematic::JsonValue* wall = json_config::member(*place, "wall")) {
                // Order is the ItemPlace::resolve index order, not alphabetical.
                resolve_one(*wall, "n", def.place.wall[0]);
                resolve_one(*wall, "s", def.place.wall[1]);
                resolve_one(*wall, "e", def.place.wall[2]);
                resolve_one(*wall, "w", def.place.wall[3]);
            }
            def.has_place = def.place.any();
            if (!def.has_place) {
                std::fprintf(stderr,
                             "WARNING: items.json entry %s: \"place\" names no known block, "
                             "ignored\n",
                             name.c_str());
            }
        }
        // Optional "sheet" object: the texture PNG is a grid of square cells and the
        // item draws one of them -- {"columns": 2, "rows": 2, "frame": 0, "cell": 16}.
        // `cell` is the cell's edge in texels and must be positive; columns/rows default
        // to 1 and frame to 0, so a sheet can name only what differs from a single
        // sprite. A sheet that does not parse leaves the item a plain sprite, which is
        // what an absent "sheet" already is.
        if (const schematic::JsonValue* sheet = json_config::member(entry, "sheet")) {
            ItemSheet parsed;
            parsed.columns = static_cast<int32_t>(
                json_config::variant_int(json_config::member(*sheet, "columns"), 1));
            parsed.rows = static_cast<int32_t>(
                json_config::variant_int(json_config::member(*sheet, "rows"), 1));
            parsed.frame = static_cast<int32_t>(
                json_config::variant_int(json_config::member(*sheet, "frame"), 0));
            parsed.cell = static_cast<int32_t>(
                json_config::variant_int(json_config::member(*sheet, "cell"), 0));
            if (parsed.cell <= 0 || parsed.columns <= 0 || parsed.rows <= 0
                || parsed.frame < 0 || parsed.frame >= parsed.columns * parsed.rows) {
                std::fprintf(stderr,
                             "WARNING: items.json entry %s: \"sheet\" needs a positive \"cell\", "
                             "positive columns/rows and a frame inside the grid, ignored\n",
                             name.c_str());
            } else {
                def.sheet = parsed;
            }
        }
        // Optional held-item light: {"level": 14, "color": [1.0, 0.83, 0.6]}.
        // A colour is optional and defaults to warm white, so a torch can be
        // added with a level alone. Level 0 means "inert": it would force the
        // dynamic light on at zero strength, i.e. a light that lights nothing, so
        // it is treated as no light at all rather than silently disabling it.
        if (const schematic::JsonValue* light = json_config::member(entry, "light")) {
            const int64_t level = json_config::variant_int(json_config::member(*light, "level"), 0);
            if (level <= 0) {
                std::fprintf(stderr,
                             "WARNING: items.json entry %s: \"light\" level %lld lights nothing, "
                             "ignored\n",
                             name.c_str(), static_cast<long long>(level));
            } else {
                const int64_t clamped = level > 15 ? 15 : level;
                if (clamped != level) {
                    std::fprintf(stderr,
                                 "WARNING: items.json entry %s: \"light\" level %lld exceeds 15, "
                                 "clamped\n",
                                 name.c_str(), static_cast<long long>(level));
                }
                def.light.level = static_cast<int32_t>(clamped);
                if (const schematic::JsonValue* rgb = json_config::member(*light, "color")) {
                    if (rgb->is_array() && rgb->items().size() >= 3) {
                        def.light.r = clamp01(
                            static_cast<float>(json_config::variant_double(&rgb->items()[0], 0.0)));
                        def.light.g = clamp01(
                            static_cast<float>(json_config::variant_double(&rgb->items()[1], 0.0)));
                        def.light.b = clamp01(
                            static_cast<float>(json_config::variant_double(&rgb->items()[2], 0.0)));
                    } else {
                        std::fprintf(stderr,
                                     "WARNING: items.json entry %s: \"light\" color needs 3 "
                                     "components, using the default\n",
                                     name.c_str());
                    }
                }
                def.has_light = true;
            }
        }
        items_.push_back(std::move(def));
        const BlockID id = static_cast<BlockID>(FIRST_ITEM_ID + items_.size() - 1);
        name_index_.emplace(items_.back().name, id);
        // "aliases" wait for the second pass below: a canonical name later in
        // the file must win over an earlier entry's alias for the same spelling.
        if (const schematic::JsonValue* aliases = json_config::member(entry, "aliases")) {
            if (aliases->is_array()) {
                for (const schematic::JsonValue& alias : aliases->items()) {
                    if (alias.is_string()) {
                        pending_aliases.emplace_back(id, alias.as_string());
                    }
                }
            }
        }
    }
    for (const auto& [id, alias] : pending_aliases) {
        alias_index_.emplace(alias, id);
    }

    // Swap partners resolve last, once every entry exists: items name each other,
    // so the partner an early entry asks for may be the last one in the file.
    for (ItemDef& def : items_) {
        if (!def.use.is_swap()) continue;
        const BlockID partner = get_item_id_by_name(def.use.item_name.c_str());
        if (partner == BlockIDs::AIR) {
            report_unresolved_name("items.json entry " + def.name + ": use.item \""
                                   + def.use.item_name
                                   + "\" is not a known item, so right-clicking it does nothing");
            def.use = ItemUseAction{};
            continue;
        }
        def.use.item = partner;
    }
    return true;
}

} // namespace VoxelEngine

