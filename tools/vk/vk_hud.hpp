#ifndef FARLANDS_VK_HUD_HPP
#define FARLANDS_VK_HUD_HPP

// -----------------------------------------------------------------------------
// The HUD: the hotbar, its items, the selection and the selected item's name.
//
// The first screen of step 4, and the one that changes every frame. The geometry is
// the game's: `assets/textures/gui/hotbar.png` is nine 20-unit cells with a one-unit
// border (182 = 2 + 9 * 20), and an item's icon is `ui/block_icon_art.hpp`'s
// `icon_box` -- 16 art units centred in the cell -- painted from the block texture
// array at the layer the registry gives the block's top face. The slots and their
// contents come from `core/inventory.hpp`, the same `Inventory` the game persists.
//
// The name over the bar is `ui/item_names.hpp`'s, so the HUD says what the game
// says. Nothing here decides what an item is called or where a slot sits.
// -----------------------------------------------------------------------------

#include "core/inventory.hpp"
#include "tools/vk/vk_ui.hpp"

#include <cstdint>
#include <string>

struct GLFWwindow;

namespace vk1 {

class Context;

namespace detail {

class ScenePasses;

class Hud {
public:
    bool create(Context& context, VkDescriptorSetLayout block_layout, const char* shader_dir);
    void destroy();

    // Builds the frame's quads: the bar scaled for the screen, every slot's icon and
    // count, a frame around the selected slot, and the name above it.
    void frame(VkExtent2D extent, const VoxelEngine::Inventory& inventory);

    void draw(VkCommandBuffer cmd, VkDescriptorSet block_set);

    // The digits 1..9 pick a hotbar slot on the press edge, and `held_block` follows the
    // selection so the editor places what the bar shows.
    void handle_keys(GLFWwindow* window, VoxelEngine::Inventory& inventory, int& held_block);

    // A bar V1 can show before there is any mining to fill it: a few blocks in the
    // first slots and one in the pack, so the icons, the counts and the selection all
    // have something to put on screen.
    static void seed(VoxelEngine::Inventory& inventory);

    [[nodiscard]] uint32_t quad_count() const { return ui_.quad_count(); }
    [[nodiscard]] bool font_ready() const { return ui_.font_ready(); }

private:
    friend class ScenePasses;
    UiRenderer ui_;
    // The bar's scale, chosen so the strip is a readable size on a 720p-per-100%
    // window and grows with the screen: 3x at 648 px tall.
    float scale_ = 3.0f;
    bool slot_key_down_[VoxelEngine::Inventory::HOTBAR_SIZE] = {};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_HPP
