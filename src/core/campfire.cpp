#include "core/campfire.hpp"

#include "core/item_registry.hpp"
#include "core/json_config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace VoxelEngine {

namespace {

// The engine's stack ceiling, the same 64 the inventory and the craft cells use.
constexpr int32_t kSlotMax = 64;

// Blocks and items share the namespace, as recipes.json's do: a fuel may be a
// log (a block) or a piece of coal (an item).
int32_t resolve_name(const std::string& name) {
    int32_t id = static_cast<int32_t>(
        BlockRegistry::get_instance().get_block_id_by_name(name.c_str()));
    if (id == static_cast<int32_t>(BlockIDs::AIR)) {
        id = static_cast<int32_t>(
            ItemRegistry::get_instance().get_item_id_by_name(name.c_str()));
    }
    return id;
}

void warn_entry(const char* what, const std::string& name) {
    std::fprintf(stderr, "WARNING: campfire.json %s \"%s\" did not resolve, skipped\n",
                 what, name.c_str());
}

// The output takes another of `id` while it is empty or the same item and not
// yet a full stack -- the furnace's own room rule.
bool output_accepts(const CampfireSlot& out, int32_t id) {
    return out.count < kSlotMax && (out.id == 0 || out.id == id);
}

void add_to_slot(CampfireSlot& slot, int32_t id) {
    if (slot.id == 0) slot.id = id;
    ++slot.count;
}

} // namespace

void CampfireBook::clear() {
    fuels_.clear();
    recipes_.clear();
}

bool CampfireBook::load_from_json(const std::string& text, std::string* error) {
    using schematic::JsonValue;
    JsonValue root;
    if (!json_detail::parse_object_text(text, root, error)) {
        return false;
    }
    clear();

    if (const JsonValue* fuels = json_config::member(root, "fuels");
        fuels != nullptr && fuels->is_object()) {
        for (const auto& [name, value] : fuels->members()) {
            const double seconds = json_config::variant_double(&value, 0.0);
            const int32_t id = resolve_name(name);
            if (id == static_cast<int32_t>(BlockIDs::AIR) || seconds <= 0.0) {
                warn_entry("fuel", name);
                continue;
            }
            fuels_[id] = static_cast<float>(seconds);
        }
    }

    if (const JsonValue* recipes = json_config::member(root, "recipes");
        recipes != nullptr && recipes->is_array()) {
        for (const JsonValue& entry : recipes->items()) {
            std::string input_name;
            std::string output_name;
            (void)json_config::as_text(json_config::member(entry, "input"), input_name);
            (void)json_config::as_text(json_config::member(entry, "output"), output_name);
            const double seconds =
                json_config::variant_double(json_config::member(entry, "seconds"), 0.0);
            const int32_t input = resolve_name(input_name);
            const int32_t output = resolve_name(output_name);
            if (input == static_cast<int32_t>(BlockIDs::AIR) ||
                output == static_cast<int32_t>(BlockIDs::AIR) || seconds <= 0.0) {
                warn_entry("recipe", input_name.empty() ? output_name : input_name);
                continue;
            }
            recipes_.push_back(CampfireRecipe{input, output, static_cast<float>(seconds)});
        }
    }
    return true;
}

float CampfireBook::fuel_seconds(int32_t id) const {
    const auto it = fuels_.find(id);
    return it != fuels_.end() ? it->second : 0.0f;
}

const CampfireRecipe* CampfireBook::recipe_for(int32_t id) const {
    for (const CampfireRecipe& recipe : recipes_) {
        if (recipe.input == id) return &recipe;
    }
    return nullptr;
}

namespace {

// What the fire can do this tick: an input the book cooks, and an output with
// room for one more of the result.
bool can_cook(const CampfireState& fire, const CampfireBook& book,
              const CampfireRecipe*& recipe) {
    recipe = nullptr;
    if (fire.input.count <= 0) return false;
    recipe = book.recipe_for(fire.input.id);
    if (recipe == nullptr) return false;
    return output_accepts(fire.output, recipe->output);
}

} // namespace

void cook_tick(CampfireState& fire, float dt, const CampfireBook& book) {
    const CampfireRecipe* recipe = nullptr;
    const bool cookable = can_cook(fire, book, recipe);

    // Light: only while there is something to cook AND fuel to spend, one piece
    // per light. A lit fire is never re-ignited, so burn_total keeps the piece's
    // own length for the flame overlay.
    if (!fire.lit() && cookable && fire.fuel.count > 0) {
        const float seconds = book.fuel_seconds(fire.fuel.id);
        if (seconds > 0.0f) {
            --fire.fuel.count;
            if (fire.fuel.count <= 0) fire.fuel.id = 0;
            fire.burn_total = seconds;
            fire.burn_left = seconds;
        }
    }
    fire.burn_left = std::max(0.0f, fire.burn_left - dt);

    if (!cookable) {
        // The input was taken out or the output filled: the arrow resets, but a
        // lit fire keeps burning -- the flame does not care what is in the slots.
        fire.cook_left = 0.0f;
        fire.cook_total = 0.0f;
        return;
    }
    fire.cook_total = recipe->seconds;
    if (!fire.lit() || fire.cook_total <= 0.0f) {
        // Unlit fires hold their progress; a zero-length recipe never advances.
        fire.cook_left = std::min(fire.cook_left, fire.cook_total);
        return;
    }
    fire.cook_left = std::min(fire.cook_left + dt, fire.cook_total * 64.0f);
    // One item per cook_total, re-checking room each time so a nearly-full
    // output stops the line mid-tick rather than overflowing it.
    while (fire.cook_left >= fire.cook_total) {
        if (fire.input.count <= 0 || !output_accepts(fire.output, recipe->output)) break;
        fire.cook_left -= fire.cook_total;
        --fire.input.count;
        if (fire.input.count <= 0) fire.input.id = 0;
        add_to_slot(fire.output, recipe->output);
    }
    fire.cook_left = std::min(fire.cook_left, fire.cook_total);
}

void CampfireStore::tick_all(float dt, const CampfireBook& book) {
    for (auto& [key, fire] : fires_) {
        (void)key;
        cook_tick(fire, dt, book);
    }
}

CampfireState& CampfireStore::at(int32_t x, int32_t y, int32_t z) {
    const uint64_t k = key(x, y, z);
    auto it = fires_.find(k);
    if (it != fires_.end()) return it->second;
    CampfireState& fire = fires_[k];
    fire.x = x;
    fire.y = y;
    fire.z = z;
    return fire;
}

CampfireState* CampfireStore::find(int32_t x, int32_t y, int32_t z) {
    const auto it = fires_.find(key(x, y, z));
    return it != fires_.end() ? &it->second : nullptr;
}

const CampfireState* CampfireStore::find(int32_t x, int32_t y, int32_t z) const {
    const auto it = fires_.find(key(x, y, z));
    return it != fires_.end() ? &it->second : nullptr;
}

void CampfireStore::erase(int32_t x, int32_t y, int32_t z) { fires_.erase(key(x, y, z)); }

} // namespace VoxelEngine
