// `--biome x,z` and `--nearest-biome <name>`: see vk_scene_session.hpp. The generator's
// own answers, printed; no window and no world.

#include "src/client/platform/vk_options.hpp"
#include "src/client/render/vk_scene_session.hpp"
#include "world/worldgen_files.hpp"

namespace vk1 {
namespace detail {

int run_biome_probe(const Options& options) {
    const VoxelEngine::ChunkGenerator generator = VoxelEngine::make_generator();
    if (options.biome_fields == 2) {
        VoxelEngine::print_biome_at(generator, static_cast<int32_t>(options.biome_at[0]),
                       static_cast<int32_t>(options.biome_at[1]));
    }
    if (!options.nearest_biome.empty()) {
        VoxelEngine::print_nearest_biome(generator, options.nearest_biome.c_str(),
                            static_cast<int32_t>(options.biome_at[0]),
                            static_cast<int32_t>(options.biome_at[1]));
    }
    return 0;
}

} // namespace detail
} // namespace vk1
