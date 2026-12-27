#ifndef FARLANDS_CRAFTING_HPP
#define FARLANDS_CRAFTING_HPP

#include "core/block_types.hpp"
#include "core/inventory.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {

struct CraftingRecipe {
    enum class Type : uint8_t { Shaped, Shapeless };

    Type type = Type::Shapeless;

    // Shaped: trimmed pattern cells, row-major, shape_height rows of
    // shape_width entries. AIR (0) = empty cell. Mirrored variants are
    // matched automatically at match time, not stored separately.
    int32_t shape_width = 0;
    int32_t shape_height = 0;
    std::vector<BlockID> shaped_cells;

    // Shapeless: one entry per required unit (duplicates allowed).
    std::vector<BlockID> shapeless_items;

    InventorySlot result;

    // Distinct ingredients with per-unit consumption counts, derived at
    // add_recipe time so crafting never re-walks the raw cells.
    std::vector<InventorySlot> ingredient_totals;
};

class RecipeBook {
public:
    // Default grid the GUI should present (loaded from recipes.json).
    int32_t grid_size = 2;

    void add_recipe(CraftingRecipe recipe);
    void clear() { recipes_.clear(); }
    const std::vector<CraftingRecipe>& recipes() const { return recipes_; }

    // grid: row-major size*size BlockIDs (AIR = empty). Returns nullptr when
    // nothing matches. Shaped patterns also match mirrored placements.
    [[nodiscard]] const CraftingRecipe* match(const BlockID* grid, int32_t size) const;

    // Parses a whole recipes.json document. `text` is the file's BYTES: the client
    // reads them through the platform's file interface (a packaged build keeps
    // the data inside its pack, where a plain file read cannot reach it) and the
    // tools and the test binary read the same file off disk.
    // Missing/unparseable text returns false and leaves the current recipes
    // untouched; a document with no "recipes" key is an empty book and true.
    // Individual recipes naming an unknown block are skipped with a warning.
    [[nodiscard]] bool load_from_json(const std::string& text, std::string* error = nullptr);

private:
    std::vector<CraftingRecipe> recipes_;
};

// Consumes the recipe's ingredients from inv and adds the result. Returns
// false (without mutating anything) when the inventory lacks ingredients or
// cannot fit the output.
[[nodiscard]] bool craft_item(const CraftingRecipe& recipe, Inventory& inv);

// A crafting screen's grid: one cell of a 2x2 or 3x3 square, row-major. Both the
// inventory's small grid and the table's large one are arrays of these, so the two
// steps that read a grid -- find the recipe, deduct for one craft -- are here once
// rather than in each screen.
struct CraftCellState {
    BlockID id = BlockIDs::AIR;
    int32_t count = 0;
};

// The recipe the grid makes, or nullptr. The ids alone are not enough: a cell
// drained by an earlier craft can keep its id, so a result is shown only when the
// recipe's ingredient totals are really in the grid.
[[nodiscard]] const CraftingRecipe* match_grid(const RecipeBook& book,
                                               const CraftCellState* cells, int32_t size);

// Deduct one craft's ingredients from the grid, greedily and per ingredient. False
// and the grid untouched when the totals do not fit.
[[nodiscard]] bool consume_grid(const CraftingRecipe& recipe, CraftCellState* cells,
                                int32_t size);

} // namespace VoxelEngine

#endif // FARLANDS_CRAFTING_HPP
