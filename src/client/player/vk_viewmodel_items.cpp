// The held item's mesh: the game's extruded sprite, built from the item's own PNG.
//
// `viewmodel_item.cpp`'s `generate_item_mesh` feeds the texture's alpha field to
// `ViewmodelMeshes::build_item_mesh`, which `src/core/viewmodel_meshes.cpp` ports
// engine-free: every opaque texel gets front and back quads plus silhouette rims, so a
// sword is a sword and not a rectangle. V1 kept a thin six-face box here; this builds
// the real geometry once per item id and caches it.
//
// The UVs stay 0..1 over the item's own image, which is what the atlas layer holds:
// `vk_item_art` fit-nearest the same PNG into its layer, so a sprite UV lands on the
// same texel it would in the game.

#include "src/client/player/vk_viewmodel_rig.hpp"

#include "core/item_registry.hpp"
#include "src/client/render/vk_texture_sources.hpp"

#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace vk1 {
namespace detail {
namespace viewmodel_rig {
namespace {

constexpr const char* kItemTextureDir = "assets/textures/items/";

// id -> packed vertices; an empty vector is a cached failure (not an item, or art
// that would not decode), so a bad id is not retried every frame.
std::unordered_map<int32_t, std::vector<float>>& item_cache() {
    static std::unordered_map<int32_t, std::vector<float>> cache;
    return cache;
}

} // namespace

const std::vector<float>* item_vertices(int32_t id) {
    auto& cache = item_cache();
    const auto found = cache.find(id);
    if (found != cache.end()) {
        return found->second.empty() ? nullptr : &found->second;
    }

    std::vector<float> built;
    const auto block = static_cast<VoxelEngine::BlockID>(id);
    const VoxelEngine::ItemRegistry& items = VoxelEngine::ItemRegistry::get_instance();
    if (items.is_item(block)) {
        const char* texture = items.get_item_texture(block);
        if (texture != nullptr && texture[0] != '\0') {
            const std::string path = std::string(kItemTextureDir) + texture + ".png";
            std::vector<uint8_t> rgba;
            int width = 0;
            int height = 0;
            if (decode_image_rgba8(path, width, height, rgba) && width > 0 && height > 0) {
                const VoxelEngine::MeshGeometry geometry =
                    VoxelEngine::build_sprite_mesh(rgba.data(), width, height);
                if (!geometry.indices.empty()) {
                    // Every face samples the one sprite layer: the caller pushes the
                    // item layer into all three slots, so the selector is moot -- but 2
                    // ("a side") is the slot the block path already means "the texture".
                    built = pack_geometry(geometry, 2.0f);
                }
            } else {
                std::fprintf(stderr, "viewmodel: item %d's %s did not decode\n", id,
                             path.c_str());
            }
        }
    }
    const auto [it, inserted] = cache.emplace(id, std::move(built));
    (void)inserted;
    return it->second.empty() ? nullptr : &it->second;
}

} // namespace viewmodel_rig
} // namespace detail
} // namespace vk1
