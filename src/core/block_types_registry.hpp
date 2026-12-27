#ifndef FARLANDS_BLOCK_TYPES_REGISTRY_HPP
#define FARLANDS_BLOCK_TYPES_REGISTRY_HPP

// The BlockRegistry singleton, split out of core/block_types.hpp: the header
// keeps BlockType and the fluid-surface predicate, this one the name/family
// tables and the registration API. It includes block_types.hpp for BlockType;
// block_types.hpp includes this file at its end, so either include order lands
// on a complete BlockType.

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/block_model.hpp"
#include "core/block_types.hpp"

namespace VoxelEngine {

// -----------------------------------------------------------------------------
// Block Registry (Singleton)
// -----------------------------------------------------------------------------
class BlockRegistry {
public:
    static constexpr size_t MAX_BLOCK_TYPES = 256;

    [[nodiscard]] static BlockRegistry& get_instance() noexcept {
        static BlockRegistry instance;
        return instance;
    }

    BlockRegistry(const BlockRegistry&) = delete;
    BlockRegistry& operator=(const BlockRegistry&) = delete;

    // NOTE: not nodiscard — called for side-effects; return value is optional.
    BlockID register_block(const BlockType& block_type) noexcept {
        if (count >= MAX_BLOCK_TYPES) {
            return 0;
        }
        block_types[count] = block_type;
        block_types[count].id = static_cast<BlockID>(count);
        if (block_type.name != nullptr) name_index_.emplace(block_type.name, block_types[count].id);
        ++count;
        return block_types[count - 1].id;
    }

    // An old name a block still answers to ("aliases" in block_definitions.json).
    void add_block_alias(const std::string& alias, BlockID id) noexcept;

    // Unchecked fast access for hot paths where id is guaranteed valid.
    // In debug builds, asserts id is in range; in release builds, no overhead.
    [[nodiscard]] const BlockType& get_block_fast(BlockID id) const noexcept {
        assert(id < MAX_BLOCK_TYPES && "get_block_fast: id out of range");
        return block_types[id];
    }

    // Safe access with bounds checking.
    [[nodiscard]] const BlockType& get_block(BlockID id) const noexcept {
        if (id >= count) {
            return empty_block;
        }
        return block_types[id];
    }

    // Mutable access for post-registration patching (e.g. texture indices).
    [[nodiscard]] BlockType* get_block_mutable(BlockID id) noexcept {
        if (id >= count) {
            return nullptr;
        }
        return &block_types[id];
    }

    [[nodiscard]] size_t get_count() const noexcept {
        return count;
    }

    // Data-driven slab family: each family groups a bottom half, top half, and
    // merged full block so the placement code can orient and merge generically
    // without hardcoding IDs.  Built from "slab_family" fields in the JSON.
    struct SlabFamily {
        BlockID bottom = 0;
        BlockID top    = 0;
        BlockID full   = 0;
    };
    struct StairFamily {
        BlockID base = 0;  // stair/n (inventory variant)
        BlockID s = 0, e = 0, w = 0;
        BlockID n_up = 0, s_up = 0, e_up = 0, w_up = 0;
    };
    // A wall family is two ids, not five. The four per-material orientations all
    // carry the same connected shape (`wall/all`): which way a wall runs is a
    // property of the cells around it, resolved when the chunk is meshed, so the id
    // a wall was placed as no longer says anything about what it draws. What the
    // family still has to answer is what the shapes cannot: which id a mined wall
    // drops, and which id a wall thickens into.
    struct WallFamily {
        BlockID base = 0;  // the body the inventory offers
        BlockID full = 0;  // the solid block a wall thickens into
    };
    [[nodiscard]] const SlabFamily* get_slab_family(BlockID id) const noexcept;
    [[nodiscard]] const StairFamily* get_stair_family(BlockID id) const noexcept;
    [[nodiscard]] const WallFamily* get_wall_family(BlockID id) const noexcept;

    // Resolves a block name (or alias) to its id; AIR (0) when unknown — also
    // for "air" itself, so id-0 hits vs misses ask has_block_name.
    [[nodiscard]] BlockID get_block_id_by_name(const char* name) const noexcept;
    [[nodiscard]] bool has_block_name(const char* name) const noexcept;

    // A block that exists only as a PLACEMENT VARIANT of another: a stair's other
    // seven orientations, a slab's top half or a merged full slab. Such a block is
    // never a thing to hand a player -- the family's inventory variant is what you
    // pick up, and the orientation is chosen when it is placed -- though its id
    // stays in the positional save format and the placement code still writes it.
    //
    // Walls are deliberately EXCLUDED: a wall's `_full` is not an orientation but a
    // real solid block (and stone's is kept reachable on purpose), so wall hiding
    // stays a data flag rather than a family rule. A block already flagged hidden
    // is hidden either way, so the two mechanisms cannot fight.
    [[nodiscard]] bool is_family_variant(BlockID id) const noexcept {
        if (id == 0 /* AIR */ || id >= MAX_BLOCK_TYPES) return false;
        if (const StairFamily* f = get_stair_family(id); f != nullptr && f->base != 0) {
            return id != f->base;
        }
        if (const SlabFamily* f = get_slab_family(id); f != nullptr && f->bottom != 0) {
            return id != f->bottom;
        }
        return false;
    }

    // Whether the block is not a thing to offer in the inventory: flagged "hidden"
    // in block_definitions.json, or a placement-only family variant (see
    // is_family_variant). Either way its id still exists in the positional save
    // format, and this is what /give and its autocomplete key off.
    [[nodiscard]] bool is_hidden(BlockID id) const noexcept {
        return id < MAX_BLOCK_TYPES && (hidden_[id] || is_family_variant(id));
    }

    // Finishes the "drops" references that were not a block when the file loaded.
    // A block can drop an ITEM (the torch block drops the torch item), and items
    // load after blocks, so any unresolved drop name waits here until the caller
    // can offer an item lookup. Unknown names at that point are logged and left
    // AIR (drop the block itself).
    void resolve_pending_drops(const std::function<BlockID(const char*)>& item_lookup) noexcept;

    void initialize_default_blocks() noexcept;
    bool load_shapes_from_json(const std::string& text, std::string* error = nullptr) noexcept;
    // data/block_models.json: the baked geometry "model" keys resolve against.
    // Called between the shapes and the definitions, like load_shapes_from_json.
    bool load_models_from_json(const std::string& text, std::string* error = nullptr) noexcept;
    bool load_from_json(const std::string& text, std::string* error = nullptr) noexcept;

    // The baked model a name resolves to, or null -- the "model" key's lookup.
    [[nodiscard]] const BlockModel* find_model(const std::string& name) const noexcept;
    // Every model whose "texture" is this name takes the layer index the model
    // texture array gave it (vk_texture_sources.cpp's walk).
    void set_model_texture_index(const std::string& texture, int index) noexcept;
    [[nodiscard]] const std::unordered_map<std::string, BlockModel>& models() const noexcept {
        return models_;
    }

private:
    BlockRegistry() = default;

    // The passes load_from_json runs once every entry is registered. They are
    // members because each writes one of the private tables below, and they live
    // in core/block_types_families.cpp, next to the comments that explain them.
    void resolve_block_references(const schematic::JsonValue& blocks) noexcept;
    void build_slab_families(const schematic::JsonValue& blocks) noexcept;
    void build_stair_families(const schematic::JsonValue& blocks) noexcept;
    void build_wall_families(const schematic::JsonValue& blocks) noexcept;

    std::array<BlockType, MAX_BLOCK_TYPES> block_types{};
    size_t count = 0;
    std::unordered_map<std::string, BlockShape> shapes{};
    // Baked models by name (data/block_models.json): BlockType::model points
    // into this map, whose node addresses outlive any rehash.
    std::unordered_map<std::string, BlockModel> models_{};

    // Name -> id (canonical names and "aliases" alike): a map, not a scan.
    std::unordered_map<std::string, BlockID> name_index_;

    // Slab family lookup: maps block id → 1-indexed family (0 = not in any).
    std::vector<SlabFamily> families_;
    std::vector<std::string> family_names_;
    std::unordered_map<std::string, size_t> family_index_;
    std::array<BlockID, MAX_BLOCK_TYPES> slab_family_map_{};

    // "hidden" flag per block id, parsed from block_definitions.json.
    std::array<bool, MAX_BLOCK_TYPES> hidden_{};

    // "drops" names that were not a block at load time, waiting for the item
    // registry (which loads after blocks) before they can be resolved.
    std::vector<std::pair<BlockID, std::string>> pending_drops_;

    // Stair family lookup: maps block id → 1-indexed family (0 = not in any).
    std::vector<StairFamily> stair_families_;
    std::vector<std::string> stair_family_names_;
    std::unordered_map<std::string, size_t> stair_family_index_;
    std::array<BlockID, MAX_BLOCK_TYPES> stair_family_map_{};

    // Wall family lookup: maps block id → 1-indexed family (0 = not in any).
    std::vector<WallFamily> wall_families_;
    std::vector<std::string> wall_family_names_;
    std::unordered_map<std::string, size_t> wall_family_index_;
    std::array<BlockID, MAX_BLOCK_TYPES> wall_family_map_{};

    // Pre-constructed empty block for out-of-bounds queries.
    static inline BlockType empty_block = []() {
        BlockType bt{};
        bt.id = 0;
        bt.name = "air";
        bt.properties = BlockProperty::None;
        bt.visible_faces = {false, false, false, false, false, false};
        bt.light_pattern = LightEmissionPattern::Diamond;
        bt.slipperiness = 0.6f;
        bt.full_cube_ = true;
        return bt;
    }();
};

} // namespace VoxelEngine

#endif // FARLANDS_BLOCK_TYPES_REGISTRY_HPP
