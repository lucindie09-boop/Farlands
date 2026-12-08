#pragma once

// Which texture names a texture array is built from, and in which order its layers
// are laid out, without an Image or an engine: the walk over the block registry the
// albedo and the emissive builds both do.
//
// The order IS the layer index every block face records (BlockType::texture_indices
// / emissive_texture_indices), so it has to be stable run to run -- a std::set is,
// and the names are ASCII, which is why byte order and code-point order agree with
// the engine container the builds used before.

#include <set>
#include <string>

#include "core/block_types.hpp"

namespace VoxelEngine {
namespace render {

// Every distinct non-empty texture name on any face of any registered block.
// `emissive` selects the emissive name per face instead of the albedo one; an
// emissive name is never a stone fallback, so an empty one simply contributes no
// layer.
[[nodiscard]] inline std::set<std::string> unique_texture_names(const BlockRegistry& registry,
                                                               bool emissive) {
    std::set<std::string> names;
    const size_t block_count = registry.get_count();
    for (size_t i = 0; i < block_count; ++i) {
        const BlockType& block = registry.get_block_fast(static_cast<BlockID>(i));
        for (int face = 0; face < 6; ++face) {
            const std::string& name =
                emissive ? block.emissive_texture_names[face] : block.texture_names[face];
            if (!name.empty()) {
                names.insert(name);
            }
        }
    }
    return names;
}

} // namespace render
} // namespace VoxelEngine
