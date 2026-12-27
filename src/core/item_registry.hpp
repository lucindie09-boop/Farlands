#ifndef FARLANDS_ITEM_REGISTRY_HPP
#define FARLANDS_ITEM_REGISTRY_HPP

#include "core/block_types.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <utility>

namespace VoxelEngine {

// Optional tool stats on an item (items.json "tool" object). A plain item
// leaves tool_class empty, which reports is_tool() == false. `speed` is the
// break-speed multiplier applied when the tool's class matches a block's
// preferred tool; `tier` is the harvest level that block's min_tier gates on.
struct ItemToolStats {
    std::string tool_class;  // "pickaxe", "axe", "shovel", ... ("" = not a tool)
    int32_t tier = 0;        // harvest tier; 0 = hand level
    float speed = 1.0f;      // break multiplier vs. bare hand (>= 1.0)

    [[nodiscard]] bool is_tool() const noexcept { return !tool_class.empty(); }
};

// Optional held-item light (items.json "light" object). While an item with one
// of these is in the selected hotbar slot, it drives the player's dynamic light
// (see PlayerController::update_held_light): level and colour come from here and
// the light is forced on. `level` is the usual 0-15 light scale; the colour is a
// plain linear RGB triple rather than the engine's colour type, so the registry
// is usable where there is no engine at all (the test binary and the fuzzers).
struct ItemLight {
    int32_t level = 0;   // 0-15, clamped on read by the light itself
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
};

// Optional in-world use action on an item (items.json "use" object). An item
// with no "use" entry does nothing when right-clicked; see
// PlayerController::use_item(). `kind` selects the behaviour:
//   "pour" — write the fluid source named by `block` into the cell the crosshair
//            is against.
//   "fill" — pick up the fluid SOURCE the crosshair is on, emptying the cell.
//   "dummy" — put a combat dummy on the block the crosshair is looking at (the
//            pose-clone tool in GDScript builds it; see player_controller.cpp's
//            `dummy_spawn` signal).
//   "goblin" — the same, for a goblin: `goblin_spawn` and the goblin spawn tool,
//            which owns the mesh, the rig and the entity's script.
//   "swap" — replace the held item with `item`, keeping the stack's count: what a
//            cast/retract pair needs (a rod and its thrown version are two items,
//            so the cast is a swap rather than a state flag on one).
// `block` is what a pour writes, resolved from `block_name` at load time; a fill
// has no block and leaves it AIR. `item` is a swap's partner, resolved from
// `item_name` after the whole file is read — items reference each other, so the
// partner may be an entry further down than the one naming it.
//
// Resolution happens here rather than at use because blocks are loaded before
// items (VoxelEngineController), and it is deliberately NOT resolved lazily: a
// name that does not resolve is a data mistake and has to be visible at startup
// rather than silently doing nothing the first time someone right-clicks.
struct ItemUseAction {
    std::string kind;        // "pour"/"fill"/"wand"/"dummy"/"swap", or empty for no in-world use
    std::string block_name;  // the target as written in items.json
    BlockID block = 0;       // resolved block id; AIR = the name did not resolve
    std::string item_name;   // a swap's partner as written in items.json
    BlockID item = 0;        // resolved partner item id; AIR = the name did not resolve

    [[nodiscard]] bool has_use() const noexcept { return !kind.empty(); }
    [[nodiscard]] bool is_pour() const noexcept { return kind == "pour"; }
    [[nodiscard]] bool is_fill() const noexcept { return kind == "fill"; }
    // A wand does not touch the world itself: it is a tool whose clicks are
    // answered by the game's own layer (see PlayerController's wand signals),
    // because what it does is choose a thing and then place it where you look.
    [[nodiscard]] bool is_wand() const noexcept { return kind == "wand"; }
    // A spawn egg puts no voxel in the world: it asks the layer that owns the
    // entity to make one.
    [[nodiscard]] bool is_dummy() const noexcept { return kind == "dummy"; }
    // A goblin egg is the dummy egg's shape again, for the other entity this game spawns: the
    // item asks the GDScript tool that owns the goblin to put one in the world.
    [[nodiscard]] bool is_goblin_egg() const noexcept { return kind == "goblin"; }
    // A swap touches neither the world nor an entity: it changes what is held.
    [[nodiscard]] bool is_swap() const noexcept { return kind == "swap"; }
};

// Optional "place" on an item (items.json "place" object): the block it puts in
// the world when right-clicked. Normally an item is never placeable — its id lives
// in its own space above the block registry and must stay out of voxels — so this
// is the one declared bridge between the two. `block` is what a horizontal face
// places (a torch standing on a surface); the optional `wall` variants are what a
// vertical face places, keyed by the face the piece HUGS, in the same n/s/e/w
// spelling data/block_shapes.json uses: n = -Z, s = +Z, e = +X, w = -X. A face
// with no variant falls back to `block`.
struct ItemPlace {
    BlockID block = 0;                    // the block a top face places; AIR = none
    BlockID wall[4] = {0, 0, 0, 0};       // n, s, e, w wall-hugging variants; AIR = fall back

    [[nodiscard]] bool any() const noexcept {
        return block != BlockIDs::AIR || wall[0] != BlockIDs::AIR || wall[1] != BlockIDs::AIR
            || wall[2] != BlockIDs::AIR || wall[3] != BlockIDs::AIR;
    }

    // The block to put in the world for a click on the face whose outward normal is
    // (nx, ny, nz) — the raycast's hit_normal, which points away from the clicked
    // block and so into the cell being placed into. A horizontal face (|ny| > 0.5)
    // places `block`; a vertical face picks the variant that hugs the wall it is
    // attached to (clicking the +Z face puts the piece on the new cell's -Z side,
    // which is the n variant). AIR means "this shape does not offer that face".
    [[nodiscard]] BlockID resolve(float nx, float ny, float nz) const noexcept {
        const float ax = nx < 0.0f ? -nx : nx;
        const float ay = ny < 0.0f ? -ny : ny;
        const float az = nz < 0.0f ? -nz : nz;
        if (ay > 0.5f) return block;
        int idx;
        if (az >= ax) idx = (nz > 0.0f) ? 0 : 1;   // +Z face -> n (-Z), -Z face -> s (+Z)
        else          idx = (nx > 0.0f) ? 3 : 2;   // +X face -> w (-X), -X face -> e (+X)
        return wall[idx] != BlockIDs::AIR ? wall[idx] : block;
    }
};

// Optional spritesheet on an item (items.json "sheet" object): the texture PNG
// is a grid of `columns` x `rows` square cells and the item draws cell `frame`
// (row-major, so a 2x2 sheet's cells are 0 top-left, 1 top-right, 2 bottom-left,
// 3 bottom-right). `cell` is the cell's edge in texels; 0 means "not a sheet",
// which every plain 16x16 sprite is. The frame is what every reader crops to --
// the atlas layer, the viewmodel mesh and the dropped-item mesh all sample the
// same cell, so the sheet can grow an animation later without the art moving.
struct ItemSheet {
    int32_t columns = 0;
    int32_t rows = 0;
    int32_t frame = 0;
    int32_t cell = 0;  // texels per cell edge; the PNG is columns*cell by rows*cell

    [[nodiscard]] bool is_sheet() const noexcept { return cell > 0 && columns > 0 && rows > 0; }
};

// Non-placeable inventory objects (sticks, tools, ...) living in their own ID
// space above the block registry: item ids start at FIRST_ITEM_ID, so a single
// Inventory slot id can address either without changing any storage or stack
// logic. Loaded once at startup from res://data/items.json (entry order = id).
class ItemRegistry {
public:
    static constexpr uint16_t FIRST_ITEM_ID = 1024;

    static ItemRegistry& get_instance();

    // Parses a whole items.json document. `text` is the file's BYTES: the game
    // reads them through FileAccess (an exported .pck has no filesystem path for
    // data/*.json) and the tools and the test binary read the same file off disk.
    // Missing/unparseable text returns false and leaves the current items
    // untouched; entries without a name are skipped.
    [[nodiscard]] bool load_from_json(const std::string& text, std::string* error = nullptr);

    // AIR (0) when unknown — and AIR is never an item, so a miss and a hit on
    // id 0 cannot be confused here; has_item_name exists for symmetry with the
    // block registry's lookups.
    [[nodiscard]] BlockID get_item_id_by_name(const char* name) const noexcept;
    [[nodiscard]] bool has_item_name(const char* name) const noexcept;
    // nullptr when the id is not an item.
    [[nodiscard]] const char* get_item_name(BlockID id) const noexcept;
    // nullptr when the id is not an item. Returns the texture filename, which
    // defaults to the item name when items.json omits it.
    [[nodiscard]] const char* get_item_texture(BlockID id) const noexcept;
    // nullptr when the id is not an item. The returned stats report
    // is_tool() == false for plain items with no "tool" entry.
    [[nodiscard]] const ItemToolStats* get_item_tool(BlockID id) const noexcept;
    // 0 when the id is not an item, or when the item states no damage of its own. What the
    // item adds to a swing, in the same half-heart units `data/mobs.json` "damage" is written
    // in (2 is one half-heart, so a bare hand's 1 is `scripts/goblin.gd::PUNCH_DAMAGE`). The
    // inventory's tooltip is the reader.
    [[nodiscard]] float get_item_attack_damage(BlockID id) const noexcept;
    // nullptr when the id is not an item. The returned action reports
    // has_use() == false for an item with no "use" entry.
    [[nodiscard]] const ItemUseAction* get_item_use(BlockID id) const noexcept;
    // nullptr when the id is not an item, or when the item lights nothing. The
    // returned light reports level 0 for an item with no "light" entry.
    [[nodiscard]] const ItemLight* get_item_light(BlockID id) const noexcept;
    // nullptr when the id is not an item, or when the item places no block. The
    // returned placement names the block (and its wall-hugging variants) that a
    // right-click puts in the world instead of the item staying out of voxels.
    [[nodiscard]] const ItemPlace* get_item_place(BlockID id) const noexcept;
    // nullptr when the id is not an item, or when its texture is not a sheet. The
    // returned sheet names the grid the PNG is laid out on and the cell this item
    // shows; see ItemSheet.
    [[nodiscard]] const ItemSheet* get_item_sheet(BlockID id) const noexcept;
    [[nodiscard]] size_t get_item_count() const noexcept {
        return items_.size();
    }
    [[nodiscard]] bool is_item(BlockID id) const noexcept {
        return id >= FIRST_ITEM_ID && static_cast<size_t>(id - FIRST_ITEM_ID) < items_.size();
    }

private:
    struct ItemDef {
        std::string name;
        std::string texture;
        ItemToolStats tool;
        // "attack_damage": 0 is "states none", which is every item that is not a weapon or a
        // tool -- a tooltip then says nothing about damage rather than claiming a bare hand's.
        float attack_damage = 0.0f;
        ItemUseAction use;
        ItemLight light;
        bool has_light = false;
        ItemPlace place;
        bool has_place = false;
        ItemSheet sheet;
    };
    std::deque<ItemDef> items_;  // deque: name pointers stay valid on growth

    // Name -> id lookups, filled as entries load: canonical names plus the
    // "aliases" list, so a rename does not strand saves that spell it the old
    // way. Maps, not scans, for the same reason the block registry keeps them.
    std::unordered_map<std::string, BlockID> name_index_;
    std::unordered_map<std::string, BlockID> alias_index_;
};

} // namespace VoxelEngine
#endif
