// data/block_shapes.json then data/block_definitions.json into the one
// BlockRegistry, in that order. See block_table.hpp for why the order is
// load-bearing.

#include "core/block_table.hpp"

#include "core/block_types.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace VoxelEngine {

bool load_block_table() {
    // The two halves are separate statics so the answer of the first caller is the
    // answer every later caller gets.
    static bool loaded = false;
    static bool ok = true;
    if (loaded) {
        return ok;
    }
    loaded = true;

    BlockRegistry& registry = BlockRegistry::get_instance();
    std::string error;

    // The shapes FIRST, and the order is load-bearing: a block's "shape" key is
    // resolved against this table while block_definitions.json is read, so a table
    // that arrives afterwards leaves every slab, stair, wall, fence and torch a full
    // cube -- in the mesh, in collision and in the held block. The client's own
    // bootstrap reads them in this same order.
    //
    // A missing or unreadable file is not fatal: the blocks then keep full-cube
    // geometry, which is what an absent "shape" key gives them anyway.
    std::ifstream shapes_file("data/block_shapes.json", std::ios::binary);
    if (!shapes_file) {
        std::fprintf(stderr, "[v1] shapes: data/block_shapes.json not found, "
                             "every block keeps full-cube geometry\n");
    } else {
        std::ostringstream shapes_bytes;
        shapes_bytes << shapes_file.rdbuf();
        if (!registry.load_shapes_from_json(shapes_bytes.str(), &error)) {
            std::fprintf(stderr, "[v1] shapes: %s, every block keeps full-cube geometry\n",
                         error.empty() ? "the shapes file could not be read" : error.c_str());
        } else {
            std::printf("[v1] shapes: read data/block_shapes.json\n");
        }
        error.clear();
    }

    // The baked models next, for the same reason: a block's "model" key is
    // resolved while block_definitions.json is read. Missing file means no model
    // blocks -- an absent "model" key is what every other block carries anyway.
    std::ifstream models_file("data/block_models.json", std::ios::binary);
    if (!models_file) {
        // silent: most worlds have no model blocks
    } else {
        std::ostringstream models_bytes;
        models_bytes << models_file.rdbuf();
        if (!registry.load_models_from_json(models_bytes.str(), &error)) {
            std::fprintf(stderr, "[v1] models: %s, model keys fall back to cube geometry\n",
                         error.empty() ? "the models file could not be read" : error.c_str());
        }
        error.clear();
    }

    std::ifstream file("data/block_definitions.json", std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "[v1] blocks: data/block_definitions.json not found, "
                             "using the built-in table\n");
        registry.initialize_default_blocks();
        return ok;
    }
    std::ostringstream bytes;
    bytes << file.rdbuf();
    if (!registry.load_from_json(bytes.str(), &error)) {
        std::fprintf(stderr, "[v1] blocks: %s, using the built-in table\n", error.c_str());
        registry.initialize_default_blocks();
        return ok;
    }
    // The count of blocks whose geometry is not the plain cube is the whole evidence
    // that the shapes table above was applied: with no shape file it is zero, because
    // an unshaped block has an empty box list.
    int32_t shaped = 0;
    for (size_t id = 0; id < registry.get_count(); ++id) {
        if (!registry.get_block(static_cast<BlockID>(id)).selection_boxes.empty()) {
            ++shaped;
        }
    }
    std::printf("[v1] blocks: %zu from data/block_definitions.json, %d with their own shape\n",
                registry.get_count(), shaped);
    return ok;
}

} // namespace VoxelEngine
