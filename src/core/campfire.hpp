#ifndef FARLANDS_CAMFIRE_HPP
#define FARLANDS_CAMFIRE_HPP

// -----------------------------------------------------------------------------
// The campfire's cook book and one fire's state: fuel in, progress, result out.
//
// Engine-free so the rules are testable (`tests/test_campfire.cpp`). The client
// owns the per-position store and the lit/unlit block swap; this file owns only
// what a fire IS and what one tick of it does. The rules are the menu's own
// pseudocode:
//
//   * with a cookable input, room in the output and fuel to spend, one fuel is
//     taken and the fire lights;
//   * the flame drains from full; while lit and cookable the arrow fills;
//   * a full arrow spends one input and adds one result, then resets;
//   * a new fuel is taken only while there is still something to cook, but a
//     lit fire keeps burning when the input runs out or the output fills;
//   * the arrow resets when the input is gone or the output is full.
//
// State does NOT persist: a `CampfireStore` lives in the client's HUD screens,
// so a fire's contents are gone on reload while its lit block id survives in
// the edit map. The client copes by WIPING the entry rather than dropping it
// when its chunk unloads (`CampfireState::wipe`): the position stays known,
// so a `campfire_lit` block that comes back is downgraded by the sync pass,
// and a `campfire_lit` with no entry at all is downgraded when the menu opens.
// -----------------------------------------------------------------------------

#include "core/block_types.hpp"

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace VoxelEngine {

// One of the fire's three slots. `id` is a block OR item id -- the same
// shared namespace the inventory and the recipe book use.
struct CampfireSlot {
    int32_t id = 0;
    int32_t count = 0;
};

struct CampfireRecipe {
    int32_t input = 0;
    int32_t output = 0;
    float seconds = 0.0f;
};

// data/campfire.json: "fuels" maps a block-or-item name to the seconds one
// piece burns; "recipes" lists { "input", "output", "seconds" }.
class CampfireBook {
public:
    void clear();
    // Parses a whole campfire.json document. Same contract as
    // RecipeBook::load_from_json: bad text returns false and leaves the book
    // untouched, unknown names are skipped with a warning.
    [[nodiscard]] bool load_from_json(const std::string& text, std::string* error = nullptr);

    // Seconds one piece of `id` burns; <= 0 means `id` is not fuel.
    [[nodiscard]] float fuel_seconds(int32_t id) const;
    // The recipe `id` cooks into, or nullptr when it is not cookable.
    [[nodiscard]] const CampfireRecipe* recipe_for(int32_t id) const;

    [[nodiscard]] size_t fuel_count() const { return fuels_.size(); }
    [[nodiscard]] size_t recipe_count() const { return recipes_.size(); }

private:
    std::unordered_map<int32_t, float> fuels_;
    std::vector<CampfireRecipe> recipes_;
};

struct CampfireState {
    // The block position the fire stands at, so the store's key can stay opaque.
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
    // The three stations the menu shows, top to bottom: what cooks, what burns,
    // what comes out.
    CampfireSlot input;
    CampfireSlot fuel;
    CampfireSlot output;
    // Seconds of the current fuel piece left, and the piece's own length (the
    // flame overlay's height is burn_left / burn_total of it).
    float burn_left = 0.0f;
    float burn_total = 0.0f;
    // Progress toward the next item, and one item's time (the arrow's width).
    float cook_left = 0.0f;
    float cook_total = 0.0f;

    [[nodiscard]] bool lit() const { return burn_left > 0.0f; }

    // Empties the fire but keeps its position: an unloaded chunk reads as air,
    // and walking away wipes what was in it. The entry itself stays so the
    // client's sync pass can still downgrade a lit block when the chunk comes
    // back -- erasing it would strand `campfire_lit` with nothing behind it.
    void wipe() {
        input = CampfireSlot{};
        fuel = CampfireSlot{};
        output = CampfireSlot{};
        burn_left = 0.0f;
        burn_total = 0.0f;
        cook_left = 0.0f;
        cook_total = 0.0f;
    }
};

// One tick of the rules above. `dt` is seconds; callers clamp hitches themselves.
void cook_tick(CampfireState& fire, float dt, const CampfireBook& book);

// Every placed campfire's state, keyed by world position. In-memory only: see
// the file header for why nothing here reaches the save format.
class CampfireStore {
public:
    // x and z keep their low 21 bits (a +-1M-block range around the origin,
    // far past any render distance), y its low 11 (the world is 1024 tall).
    [[nodiscard]] static uint64_t key(int32_t x, int32_t y, int32_t z) {
        return (static_cast<uint64_t>(static_cast<uint32_t>(x) & 0x1FFFFFu) << 32) |
               (static_cast<uint64_t>(static_cast<uint32_t>(z) & 0x1FFFFFu) << 11) |
               static_cast<uint64_t>(static_cast<uint32_t>(y) & 0x7FFu);
    }

    // The fire at a position, created empty on first use.
    CampfireState& at(int32_t x, int32_t y, int32_t z);
    [[nodiscard]] CampfireState* find(int32_t x, int32_t y, int32_t z);
    [[nodiscard]] const CampfireState* find(int32_t x, int32_t y, int32_t z) const;
    void erase(int32_t x, int32_t y, int32_t z);
    void clear() { fires_.clear(); }

    void tick_all(float dt, const CampfireBook& book);

    [[nodiscard]] size_t size() const { return fires_.size(); }
    // The client sync pass walks this: lit state -> block id, missing block ->
    // erase. Mutable because the pass also drops fires whose block is gone.
    std::unordered_map<uint64_t, CampfireState>& fires() { return fires_; }
    [[nodiscard]] const std::unordered_map<uint64_t, CampfireState>& fires() const {
        return fires_;
    }

private:
    std::unordered_map<uint64_t, CampfireState> fires_;
};

} // namespace VoxelEngine

#endif // FARLANDS_CAMFIRE_HPP
