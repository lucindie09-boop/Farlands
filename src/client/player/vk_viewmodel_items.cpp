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
#include "src/client/ui/vk_item_art.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace vk1 {
namespace detail {
namespace viewmodel_rig {
namespace {

// (id, frame) -> packed vertices; an empty vector is a cached failure (not an item, or
// art that would not decode), so a bad id is not retried every frame. The frame is part
// of the key because a sheet item's cells extrude to different geometry.
std::unordered_map<int64_t, std::vector<float>>& item_cache() {
    static std::unordered_map<int64_t, std::vector<float>> cache;
    return cache;
}

// Half a turn so the hand poses see the sprite's other edge facing forward: about the
// handle (bottom-left to top-right) for tools, about the vertical for upright art. Both are
// rotations, so winding and UVs hold. The mesh sits half a texel off the origin in x and y,
// hence the one-texel shift.
void turn_sprite(std::vector<float>& vertices, float texel, SpriteTurn turn) {
    if (turn == SpriteTurn::kNone) return;
    for (std::size_t v = 0; v + 8 < vertices.size(); v += 9) {
        if (turn == SpriteTurn::kHandle) {
            const float x = vertices[v];
            vertices[v] = vertices[v + 1] - texel;
            vertices[v + 1] = x + texel;
            std::swap(vertices[v + 3], vertices[v + 4]);
        } else {
            vertices[v] = -vertices[v] - texel;
            vertices[v + 3] = -vertices[v + 3];
        }
        vertices[v + 2] = -vertices[v + 2];
        vertices[v + 5] = -vertices[v + 5];
    }
}

} // namespace

const std::vector<float>* item_vertices(int32_t id, int32_t frame, SpriteTurn turn) {
    auto& cache = item_cache();
    const int64_t key = (static_cast<int64_t>(id) << 10) |
                        (static_cast<int64_t>(turn) << 8) |
                        static_cast<int64_t>(frame & 0xff);
    const auto found = cache.find(key);
    if (found != cache.end()) {
        return found->second.empty() ? nullptr : &found->second;
    }

    std::vector<float> built;
    std::vector<uint8_t> rgba;
    int width = 0;
    int height = 0;
    if (item_art::decode_item_sprite(id, rgba, width, height, frame)) {
        const VoxelEngine::MeshGeometry geometry =
            VoxelEngine::build_sprite_mesh(rgba.data(), width, height);
        if (!geometry.indices.empty()) {
            // Every face samples the one sprite layer: the caller pushes the
            // item layer into all three slots, so the selector is moot -- but 2
            // ("a side") is the slot the block path already means "the texture".
            built = pack_geometry(geometry, 2.0f);
            turn_sprite(built, 1.0f / static_cast<float>(std::max(width, height)), turn);
        }
    } else {
        std::fprintf(stderr, "viewmodel: item %d's art did not decode\n", id);
    }
    const auto [it, inserted] = cache.emplace(key, std::move(built));
    (void)inserted;
    return it->second.empty() ? nullptr : &it->second;
}

} // namespace viewmodel_rig
} // namespace detail
} // namespace vk1
