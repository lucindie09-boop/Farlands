#ifndef FARLANDS_VK_ITEM_ART_HPP
#define FARLANDS_VK_ITEM_ART_HPP

// Item sprites in the world's texture array.
//
// The block array has spare layers above the block art, and an item's picture is a small
// PNG under `assets/textures/items/`. This loads those pictures into the spare layers and
// keeps the layer for each item id (items start at `ItemRegistry::FIRST_ITEM_ID`), so a
// HUD icon, a drop and the first-person hand can all sample the same array the world does.
// The block layers keep their indices: the items are added at the END and nothing is
// inserted.

#include "core/item_body_shape.hpp"
#include "core/viewmodel_meshes.hpp"
#include "src/client/render/vk_texture_sources.hpp"

#include <cstdint>

namespace vk1 {
namespace item_art {

// Appends one layer per registered item above the block layers, within `layer_count`.
// `block_layers` is how many layers the block walk used. Returns how many decoded.
uint32_t append_item_layers(uint32_t layer_size, uint32_t layer_count, uint32_t block_layers,
                            BlockTextures& out);

// The item's own sprite pixels -- the PNG under `assets/textures/items/` cropped to the
// sheet cell the registry names, or the whole image for a plain sprite. Every reader that
// turns an item id into pixels (the atlas layer, the viewmodel mesh, the dropped-item
// mesh) comes through here so a spritesheet never shows its neighbours. False for a
// non-item, an id with no texture, or a picture that does not decode.
bool decode_item_sprite(int32_t id, std::vector<uint8_t>& out, int& width, int& height);

// The array layer of item `id`, or -1 when it is not an item or no art was loaded.
int32_t layer_for_item_id(int32_t id);

// The layer an inventory id draws with: an item's sprite, or a block's top face.
int32_t layer_for_id(int32_t id);

// The game's dropped-item mesh for an item id (`viewmodel_meshes.cpp::build_sprite_mesh`):
// the sprite voxelised into front, back and rim quads at unit size, built once per id.
// Null for a non-item, an id with no art, or a picture that does not decode -- the caller
// then draws the flat plate the body is solved as.
const VoxelEngine::MeshGeometry* sprite_mesh(int32_t id);

// The body box a dropped item is solved as (`DroppedItems::raw_boxes`): the sprite mesh's
// own bounds, each axis no thinner than `item_body::kItemThickness`, centred on the origin.
// An item with no art gets the game's `Vector3(1, 1, 1)` box.
VoxelEngine::item_body::Box drop_box(int32_t id);

} // namespace item_art
} // namespace vk1

#endif // FARLANDS_VK_ITEM_ART_HPP
