// `--schematic <file>`: see vk_paste.hpp. One block file decoded, translated and planned,
// printed; no window and no GPU.

#include "src/client/platform/vk_options.hpp"
#include "src/client/player/vk_paste.hpp"
#include "src/client/platform/vk_platform.hpp"

#include <cstdio>

namespace vk1 {
namespace detail {

int run_schematic_probe(const Options& options) {
    install(options.user_dir);
    VoxelEngine::schematic::SchematicData file;
    VoxelEngine::schematic::PastePlan plan;
    std::string error;
    if (!plan_paste_file(options.schematic_path, 0, 0, 0, VoxelEngine::schematic::PasteOptions{}, file, plan,
                         error)) {
        std::fprintf(stderr, "vulkan_v1: %s\n", error.c_str());
        return 3;
    }
    std::printf("[v1] %s\n", paste_preview(options.schematic_path, file, plan).c_str());
    std::printf("[v1] schematic: plan only, no world to write into\n");
    return 0;
}

} // namespace detail
} // namespace vk1
