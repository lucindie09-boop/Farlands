#include "core/crafting.hpp"

#include "core/item_registry.hpp"
#include "core/json_config.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace VoxelEngine {

namespace {

bool is_occupied(BlockID id) { return id != BlockIDs::AIR; }

// Bounding box of non-empty cells in a row-major grid. Returns false when the
// grid has no occupied cells.
bool grid_bounds(const BlockID* grid, int32_t size, int32_t& min_row,
                 int32_t& min_col, int32_t& max_row, int32_t& max_col) {
    min_row = min_col = size;
    max_row = max_col = -1;
    for (int32_t r = 0; r < size; ++r) {
        for (int32_t c = 0; c < size; ++c) {
            if (is_occupied(grid[r * size + c])) {
                min_row = std::min(min_row, r);
                min_col = std::min(min_col, c);
                max_row = std::max(max_row, r);
                max_col = std::max(max_col, c);
            }
        }
    }
    return max_row >= 0;
}

bool shaped_matches(const CraftingRecipe& recipe, const BlockID* grid,
                    int32_t size, bool mirrored) {
    int32_t min_row, min_col, max_row, max_col;
    if (!grid_bounds(grid, size, min_row, min_col, max_row, max_col)) {
        return false;
    }
    const int32_t w = max_col - min_col + 1;
    const int32_t h = max_row - min_row + 1;
    if (w != recipe.shape_width || h != recipe.shape_height) {
        return false;
    }
    for (int32_t r = 0; r < h; ++r) {
        for (int32_t c = 0; c < w; ++c) {
            const BlockID cell =
                grid[(min_row + r) * size + (min_col + c)];
            const int32_t col = mirrored ? (w - 1 - c) : c;
            const BlockID want = recipe.shaped_cells[r * recipe.shape_width + col];
            if (cell != want) {
                return false;
            }
        }
    }
    return true;
}

} // namespace

void RecipeBook::add_recipe(CraftingRecipe recipe) {
    // Derive per-ingredient consumption totals once.
    std::vector<InventorySlot> totals;
    auto add_unit = [&totals](BlockID id) {
        for (auto& slot : totals) {
            if (slot.block_id == id) {
                ++slot.count;
                return;
            }
        }
        totals.push_back({id, 1});
    };
    if (recipe.type == CraftingRecipe::Type::Shaped) {
        for (BlockID id : recipe.shaped_cells) {
            if (is_occupied(id)) add_unit(id);
        }
    } else {
        for (BlockID id : recipe.shapeless_items) add_unit(id);
    }
    recipe.ingredient_totals = std::move(totals);
    recipes_.push_back(std::move(recipe));
}

const CraftingRecipe* match_grid(const RecipeBook& book, const CraftCellState* cells,
                                 int32_t size) {
    BlockID ids[9] = {};
    for (int32_t i = 0; i < size * size; ++i) {
        // A cell whose count ran out is empty, whatever id it still carries.
        ids[i] = cells[i].count > 0 ? cells[i].id : BlockIDs::AIR;
    }
    const CraftingRecipe* recipe = book.match(ids, size);
    if (recipe == nullptr) {
        return nullptr;
    }
    // Show a result only when the ingredients are really there: ids alone would keep
    // showing one after a craft consumed the last of an ingredient.
    for (const InventorySlot& need : recipe->ingredient_totals) {
        int32_t available = 0;
        for (int32_t i = 0; i < size * size; ++i) {
            if (ids[i] == need.block_id) available += cells[i].count;
        }
        if (available < need.count) {
            return nullptr;
        }
    }
    return recipe;
}

bool consume_grid(const CraftingRecipe& recipe, CraftCellState* cells, int32_t size) {
    for (const InventorySlot& need : recipe.ingredient_totals) {
        int32_t available = 0;
        for (int32_t i = 0; i < size * size; ++i) {
            if (cells[i].count > 0 && cells[i].id == need.block_id) available += cells[i].count;
        }
        if (available < need.count) {
            return false;
        }
    }
    // The totals hold distinct ids, so taking them one ingredient at a time cannot
    // disturb another ingredient's cells.
    for (const InventorySlot& need : recipe.ingredient_totals) {
        int32_t remaining = need.count;
        for (int32_t i = 0; i < size * size && remaining > 0; ++i) {
            if (cells[i].count <= 0 || cells[i].id != need.block_id) continue;
            const int32_t take = std::min(cells[i].count, remaining);
            cells[i].count -= take;
            remaining -= take;
            if (cells[i].count <= 0) cells[i] = CraftCellState{};
        }
    }
    return true;
}

const CraftingRecipe* RecipeBook::match(const BlockID* grid,
                                        int32_t size) const {
    for (const CraftingRecipe& recipe : recipes_) {
        if (recipe.type == CraftingRecipe::Type::Shapeless) {
            std::vector<BlockID> present;
            for (int32_t i = 0; i < size * size; ++i) {
                if (is_occupied(grid[i])) present.push_back(grid[i]);
            }
            if (present.size() != recipe.shapeless_items.size()) continue;
            std::vector<BlockID> wanted = recipe.shapeless_items;
            std::sort(present.begin(), present.end());
            std::sort(wanted.begin(), wanted.end());
            if (present == wanted) return &recipe;
        } else {
            if (shaped_matches(recipe, grid, size, false) ||
                shaped_matches(recipe, grid, size, true)) {
                return &recipe;
            }
        }
    }
    return nullptr;
}

bool craft_item(const CraftingRecipe& recipe, Inventory& inv) {
    // All-or-nothing: verify availability and output space before mutating.
    for (const InventorySlot& need : recipe.ingredient_totals) {
        if (inv.get_total_count(need.block_id) < need.count) return false;
    }
    if (!inv.can_add_block(recipe.result.block_id, recipe.result.count)) {
        return false;
    }
    for (const InventorySlot& need : recipe.ingredient_totals) {
        if (!inv.consume_block(need.block_id, need.count)) return false;
    }
    return inv.add_block(recipe.result.block_id, recipe.result.count);
}

using schematic::JsonValue;

namespace {

// Blocks and items share the recipe namespace: a recipe may name a stick.
BlockID resolve_name(const std::string& name) {
    BlockID id = BlockRegistry::get_instance().get_block_id_by_name(name.c_str());
    if (id == BlockIDs::AIR) {
        id = ItemRegistry::get_instance().get_item_id_by_name(name.c_str());
    }
    return id;
}

// A key entry may name one ingredient or LIST several that any of which fills
// the cell (e.g. every plank type). Matching is deliberately id-exact — the
// preview gate and the consumption path both compare ids — so the loader
// EXPANDS such a recipe into one concrete recipe per combination instead of
// teaching the matcher about tags. A symbol keeps ONE choice across the whole
// pattern (a pickaxe is oak throughout, never oak head on a pine handle),
// which is why the expansion is over symbols and not over cells.
constexpr int64_t kMaxShapedVariants = 32;

// Trims empty border rows/columns so matching only sees the core.
void trim_shaped_borders(CraftingRecipe& recipe) {
    while (recipe.shape_height > 0) {
        bool empty = true;
        for (int32_t c = 0; c < recipe.shape_width; ++c) {
            if (recipe.shaped_cells[c] != BlockIDs::AIR) empty = false;
        }
        if (!empty) break;
        recipe.shaped_cells.erase(
            recipe.shaped_cells.begin(),
            recipe.shaped_cells.begin() + recipe.shape_width);
        --recipe.shape_height;
    }
    while (recipe.shape_width > 0) {
        bool empty = true;
        for (int32_t r = 0; r < recipe.shape_height; ++r) {
            if (recipe.shaped_cells[static_cast<size_t>(r) * recipe.shape_width] != BlockIDs::AIR) empty = false;
        }
        if (!empty) break;
        for (int32_t r = recipe.shape_height - 1; r >= 0; --r) {
            recipe.shaped_cells.erase(
                recipe.shaped_cells.begin() + static_cast<ptrdiff_t>(r) * recipe.shape_width);
        }
        --recipe.shape_width;
    }
}

// The entry-index prefix the engine's WARN_PRINT produced, on stderr instead:
// these loaders also run in the test binary and the tools, which have no engine
// log to write to, and this is the form the worldgen loaders took first.
void warn_entry(int64_t index, const char* message) {
    std::fprintf(stderr, "WARNING: recipes.json entry %lld: %s\n", static_cast<long long>(index),
                 message);
}

} // namespace

bool RecipeBook::load_from_json(const std::string& text, std::string* error) {
    schematic::JsonValue root;
    if (!json_detail::parse_object_text(text, root, error)) {
        return false;
    }

    const int64_t requested_grid =
        json_config::variant_int(json_config::member(root, "grid_size"), 0);
    if (requested_grid >= 1 && requested_grid <= 3) {
        grid_size = static_cast<int32_t>(requested_grid);
    }

    const JsonValue* recipes = json_config::member(root, "recipes");
    if (recipes == nullptr || !recipes->is_array()) {
        return true;  // no list at all: an empty book, which is what an empty Array gave
    }
    const std::vector<JsonValue>& entries = recipes->items();
    for (size_t i = 0; i < entries.size(); ++i) {
        const int64_t index = static_cast<int64_t>(i);
        const JsonValue& entry = entries[i];

        std::string type_str = "shapeless";
        // A non-string "type" keeps the shapeless default; failure is fine here.
        (void)json_config::as_text(json_config::member(entry, "type"), type_str);

        // Result (required)
        const JsonValue* result = json_config::member(entry, "result");
        if (result == nullptr) {
            warn_entry(index, "missing result, skipped");
            continue;
        }
        CraftingRecipe recipe;
        std::string result_block;
        // A missing/non-string "block" resolves to AIR below and the entry is skipped.
        (void)json_config::as_text(json_config::member(*result, "block"), result_block);
        recipe.result.block_id = resolve_name(result_block);
        recipe.result.count =
            static_cast<int>(json_config::variant_int(json_config::member(*result, "count"), 1));
        if (recipe.result.block_id == BlockIDs::AIR || recipe.result.count <= 0) {
            warn_entry(index, "unknown result block or bad count, skipped");
            continue;
        }

        if (type_str != "shaped") {
            recipe.type = CraftingRecipe::Type::Shapeless;
            bool ok = true;
            const JsonValue* ingredients = json_config::member(entry, "ingredients");
            if (ingredients != nullptr && ingredients->is_array()) {
                for (const JsonValue& ingredient : ingredients->items()) {
                    std::string name;
                    (void)json_config::as_text(&ingredient, name);
                    const BlockID id = resolve_name(name);
                    if (id == BlockIDs::AIR) {
                        warn_entry(index, "unknown ingredient, skipped");
                        ok = false;
                        break;
                    }
                    recipe.shapeless_items.push_back(id);
                }
            }
            if (!ok) {
                continue;
            }
            if (recipe.shapeless_items.empty()) {
                warn_entry(index, "no ingredients, skipped");
                continue;
            }
            add_recipe(std::move(recipe));
            continue;
        }

        const JsonValue* pattern = json_config::member(entry, "pattern");
        const JsonValue* key = json_config::member(entry, "key");
        const size_t rows =
            (pattern != nullptr && pattern->is_array()) ? pattern->items().size() : 0;
        if (rows == 0) {
            warn_entry(index, "empty shaped pattern, skipped");
            continue;
        }
        std::string first_row;
        // A non-string row reads as empty and is caught by the size check below.
        (void)json_config::as_text(&pattern->items()[0], first_row);
        const int64_t raw_w = static_cast<int64_t>(first_row.size());
        // The grid is at most 3x3 (the crafting table), so a wider or taller
        // pattern could never be filled — report it instead of loading a
        // recipe that silently never matches.
        if (raw_w <= 0 || raw_w > 3 || rows > 3) {
            warn_entry(index, "pattern is not 1..3 cells on a side, skipped");
            continue;
        }

        // Pass 1: resolve each DISTINCT key symbol to the list of ids it
        // accepts, and remember which symbol each cell holds.
        std::vector<std::pair<char, std::vector<BlockID>>> symbols;
        std::vector<int32_t> cell_symbol;
        cell_symbol.reserve(static_cast<size_t>(raw_w) * rows);
        bool ok = true;
        auto symbol_slot = [&symbols](char ch) {
            for (size_t s = 0; s < symbols.size(); ++s) {
                if (symbols[s].first == ch) return static_cast<int32_t>(s);
            }
            symbols.emplace_back(ch, std::vector<BlockID>{});
            return static_cast<int32_t>(symbols.size() - 1);
        };
        for (size_t r = 0; r < rows && ok; ++r) {
            std::string row;
            if (!json_config::as_text(&pattern->items()[r], row)
                || static_cast<int64_t>(row.size()) != raw_w) {
                warn_entry(index, "ragged pattern row, skipped");
                ok = false;
                break;
            }
            for (int64_t c = 0; c < raw_w; ++c) {
                const char ch = row[static_cast<size_t>(c)];
                if (ch == ' ') {
                    cell_symbol.push_back(-1);
                    continue;
                }
                const int32_t slot = symbol_slot(ch);
                if (!symbols[static_cast<size_t>(slot)].second.empty()) {
                    cell_symbol.push_back(slot);
                    continue;  // already resolved by an earlier cell
                }
                const std::string symbol(1, ch);
                // No "key" object at all is not a crash: every symbol is then
                // unresolved, which is the warning the engine's empty dictionary
                // produced for this file.
                const JsonValue* value = key == nullptr
                                             ? nullptr
                                             : json_config::member(*key, symbol.c_str());
                std::vector<BlockID> ids;
                if (value != nullptr && value->is_array()) {
                    const std::vector<JsonValue>& names = value->items();
                    for (size_t k = 0; k < names.size() && ok; ++k) {
                        std::string name;
                        (void)json_config::as_text(&names[k], name);
                        const BlockID id = resolve_name(name);
                        if (id == BlockIDs::AIR) {
                            std::fprintf(stderr,
                                         "WARNING: recipes.json entry %lld: unknown ingredient "
                                         "'%s', skipped\n",
                                         static_cast<long long>(index), name.c_str());
                            ok = false;
                            break;
                        }
                        ids.push_back(id);
                    }
                    if (ok && ids.empty()) {
                        std::fprintf(stderr,
                                     "WARNING: recipes.json entry %lld: key '%c' accepts no "
                                     "ingredients, skipped\n",
                                     static_cast<long long>(index), ch);
                        ok = false;
                    }
                } else {
                    std::string name;
                    (void)json_config::as_text(value, name);
                    const BlockID id = resolve_name(name);
                    if (id == BlockIDs::AIR) {
                        std::fprintf(stderr,
                                     "WARNING: recipes.json entry %lld: unknown ingredient '%s', "
                                     "skipped\n",
                                     static_cast<long long>(index), name.c_str());
                        ok = false;
                    } else {
                        ids.push_back(id);
                    }
                }
                if (!ok) {
                    break;
                }
                symbols[static_cast<size_t>(slot)].second = std::move(ids);
                cell_symbol.push_back(slot);
            }
        }
        if (!ok) {
            continue;
        }

        // Pass 2: one concrete recipe per combination of symbol choices.
        int64_t variants = 1;
        for (const auto& choices : symbols) {
            variants *= static_cast<int64_t>(choices.second.size());
        }
        if (variants > kMaxShapedVariants) {
            std::fprintf(stderr,
                         "WARNING: recipes.json entry %lld: %lld ingredient combinations exceed "
                         "the limit, skipped\n",
                         static_cast<long long>(index), static_cast<long long>(variants));
            continue;
        }
        std::vector<size_t> pick(symbols.size(), 0);
        for (int64_t v = 0; v < variants; ++v) {
            CraftingRecipe variant;
            variant.type = CraftingRecipe::Type::Shaped;
            variant.shape_height = static_cast<int32_t>(rows);
            variant.shape_width = static_cast<int32_t>(raw_w);
            variant.result = recipe.result;
            variant.shaped_cells.reserve(cell_symbol.size());
            for (int32_t slot : cell_symbol) {
                variant.shaped_cells.push_back(
                    slot < 0 ? BlockIDs::AIR
                             : symbols[static_cast<size_t>(slot)]
                                   .second[pick[static_cast<size_t>(slot)]]);
            }
            trim_shaped_borders(variant);
            add_recipe(std::move(variant));
            for (size_t s = 0; s < pick.size(); ++s) {
                if (++pick[s] < symbols[s].second.size()) break;
                pick[s] = 0;
            }
        }
    }
    return true;
}

} // namespace VoxelEngine
