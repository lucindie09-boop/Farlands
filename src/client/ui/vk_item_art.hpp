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
// sheet cell the registry names, or the whole image for a plain sprite. `frame` picks a
// sheet cell directly (-1 is the item's declared display frame), which is how the
// viewmodel asks for the cell a draw has reached. Every reader that turns an item id
// into pixels (the atlas layer, the viewmodel mesh, the dropped-item mesh) comes
// through here so a spritesheet never shows its neighbours. False for a non-item, an id
// with no texture, or a picture that does not decode.
bool decode_item_sprite(int32_t id, std::vector<uint8_t>& out, int& width, int& height,
                        int32_t frame = -1);

// The array layer of item `id`, or -1 when it is not an item or no art was loaded. A
// sheet item answers with its declared display frame's layer.
int32_t layer_for_item_id(int32_t id);

// The array layer of one sheet cell: `frame` is clamped into the grid, and a plain
// sprite answers the same layer `layer_for_item_id` does. This is the draw animation's
// swap -- the atlas carries every cell, so a frame change is an index change.
int32_t layer_for_item_frame(int32_t id, int32_t frame);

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
