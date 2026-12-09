#include "tools/vk/vk_blocks.hpp"

#include "core/block_types.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1::detail {

bool load_block_table() {
    // The two halves are separate statics so the answer of the first caller is the
    // answer every later caller gets.
    static bool loaded = false;
    static bool ok = true;
    if (loaded) {
        return ok;
    }
    loaded = true;

    VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    std::ifstream file("data/block_definitions.json", std::ios::binary);
    if (!file) {
        std::fprintf(stderr, "[v1] blocks: data/block_definitions.json not found, "
                             "using the built-in table\n");
        registry.initialize_default_blocks();
        return ok;
    }
    std::ostringstream bytes;
    bytes << file.rdbuf();
    std::string error;
    if (!registry.load_from_json(bytes.str(), &error)) {
        std::fprintf(stderr, "[v1] blocks: %s, using the built-in table\n", error.c_str());
        registry.initialize_default_blocks();
        return ok;
    }
    std::printf("[v1] blocks: %zu from data/block_definitions.json\n", registry.get_count());
    return ok;
}

} // namespace vk1::detail
