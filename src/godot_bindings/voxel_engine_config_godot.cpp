// The half of the controller's configuration work that needs the engine: the reads of
// data/*.json through `FileAccess`, and the one warning that has to say two seeds in the
// engine's own string.
//
// Moved out of engine/voxel_engine_config.cpp, which keeps the pure delegation (save and
// load of the metadata and the inventory, the flush, the biome lookup). The read has to be
// `FileAccess`: an exported build keeps data/*.json inside the .pck, where a plain disk
// read cannot reach it, and the loaders themselves must not know that.
//
// Split out of voxel_engine_controller.cpp, which keeps the lifecycle and the per-frame
// update.

#include "engine/voxel_engine_controller.hpp"

#include "core/item_registry.hpp"
#include "engine/voxel_engine_internal.hpp"
#include "godot_bindings/loot_tables.hpp"
#include "godot_bindings/mob_behaviors.hpp"
#include "worldgen/biome_config.hpp"
#include "worldgen/vegetation_config.hpp"

#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstring>
#include <mutex>
#include <string>

namespace VoxelEngine {
using namespace godot;

void VoxelEngineController::load_world_configs() {
    TerrainParams params = world_updater.get_terrain_params();
    // Read here and parse in the loader, as biomes and vegetation already do: the
    // file may live inside the exported .pck.
    const CharString terrain_json =
        FileAccess::get_file_as_string("res://data/terrain_config.json").utf8();
    params.load_from_text(terrain_json.get_data(), std::strlen(terrain_json.get_data()));
    world_updater.set_terrain_params(params);

    // Read through FileAccess and parse with the loader's own pure reader: the
    // file may live inside the exported .pck, where a plain disk read cannot
    // reach it, and the loader itself must not know that.
    BiomeConfig biomes;
    const CharString biome_json = FileAccess::get_file_as_string("res://data/biomes.json").utf8();
    if (!BiomeConfig::load_from_text(biome_json.get_data(),
                                     std::strlen(biome_json.get_data()), biomes)) {
        biomes.reset_defaults();
    }
    world_updater.set_biome_config(biomes);

    VegetationConfig vegetation;
    const CharString vegetation_json =
        FileAccess::get_file_as_string("res://data/vegetation.json").utf8();
    vegetation.load_from_text(vegetation_json.get_data(),
                              std::strlen(vegetation_json.get_data()));
    world_updater.set_vegetation_config(vegetation);

    const CharString items_json = FileAccess::get_file_as_string("res://data/items.json").utf8();
    if (!ItemRegistry::get_instance().load_from_json(
            std::string(items_json.get_data(), std::strlen(items_json.get_data())))) {
        WARN_PRINT("items.json missing or unparseable; item recipes will not resolve");
    }
    // Blocks load before items, so a block whose "drops" names an item (the torch
    // block drops the torch item) could not be resolved then. Finish those now that
    // the item ids exist.
    BlockRegistry::get_instance().resolve_pending_drops([](const char* name) {
        return ItemRegistry::get_instance().get_item_id_by_name(name);
    });

    // After items.json, because a table names its entries the way the registry does;
    // the ids are resolved at roll time, so only the file's own shape is checked here.
    LootTables::load("res://data/loot_tables.json");

    // A mob's own numbers and its behaviour, read once and TOGETHER: a walker asks
    // the registry for its entry on the first tick it runs, so both files have to be
    // in before a body is spawned, and every value neither finds there falls back
    // to the body's own constant. The pair is all or nothing -- a behaviours file
    // that does not parse or that names a profile nothing defines leaves the
    // previous configuration in force rather than half of the mobs updated.
    MobBehaviors::load("res://data/mobs.json", "res://data/behaviors.json");

    recipe_book.clear();
    const CharString recipes_json = FileAccess::get_file_as_string("res://data/recipes.json").utf8();
    if (!recipe_book.load_from_json(
            std::string(recipes_json.get_data(), std::strlen(recipes_json.get_data())))) {
        WARN_PRINT("recipes.json missing or unparseable; crafting disabled");
    }
}

bool VoxelEngineController::load_world_metadata() {
    TerrainParams params;
    int32_t chunk_version;
    if (!chunk_world.load_world_metadata(params, chunk_version)) {
        return false;
    }
    // Check for seed mismatch before applying
    if (params.seed != seed) {
        WARN_PRINT("World metadata seed mismatch: saved=" + String::num_int64(params.seed) + ", current=" + String::num_int64(seed) + ". Loading saved world may generate incoherent terrain.");
    }
    // Apply loaded params to controller state
    seed = params.seed;
    sea_level = params.sea_level;
    biome_size = params.biome_size;
    // Update world_updater with loaded params
    world_updater.set_seed(seed);
    world_updater.set_sea_level(sea_level);
    world_updater.set_biome_size(biome_size);
    return true;
}

void bootstrap_block_registry() {
    static std::once_flag registry_init_flag;
    // ERR_PRINT expands to _err_print_error(__FUNCTION__, ...), and inside the
    // lambda __FUNCTION__ would name the call operator, not this function.
    const char* const function_name = __FUNCTION__;
    std::call_once(registry_init_flag, [function_name]() {
        // The loaders walk bytes now (core/json_file.hpp), so the engine reads the
        // file: an exported build keeps data/*.json inside the .pck, where a plain
        // fopen cannot reach them.
        const auto read_text = [](const char* path) -> std::string {
            const CharString text = FileAccess::get_file_as_string(path).utf8();
            return std::string(text.get_data(), std::strlen(text.get_data()));
        };
        auto& registry = BlockRegistry::get_instance();
        std::string error;
        // A missing shape file is not fatal: the blocks then load as full cubes,
        // which is what an absent "shape" key gives them anyway.
        if (!registry.load_shapes_from_json(read_text("res://data/block_shapes.json"), &error)
            && !error.empty()) {
            _err_print_error(function_name, __FILE__, __LINE__,
                             "BlockRegistry: " + String(error.c_str()));
        }
        error.clear();
        if (!registry.load_from_json(read_text("res://data/block_definitions.json"), &error)) {
            if (!error.empty()) {
                _err_print_error(function_name, __FILE__, __LINE__,
                                 "BlockRegistry: " + String(error.c_str()));
            }
            registry.initialize_default_blocks();
        }
    });
}

} // namespace VoxelEngine
