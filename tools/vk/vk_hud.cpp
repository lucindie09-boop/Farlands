// The HUD. See vk_hud.hpp for the geometry it borrows and what it does not decide.

#include "tools/vk/vk_hud.hpp"

#include "core/block_types.hpp"
#include "ui/block_icon_art.hpp"
#include "ui/item_names.hpp"

#include <GLFW/glfw3.h>

#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

// hotbar.png's own numbers, in its texture units: a one-unit border around nine
// 20-unit cells.
constexpr float kCell = 20.0f;
constexpr float kBorder = 1.0f;
constexpr float kStripHeight = 22.0f;
constexpr int32_t kSlots = VoxelEngine::Inventory::HOTBAR_SIZE;

// The name's colour, and the frame around the selected slot: the game's own white on
// a soft black, which reads on grass and on sky.
const UiColour kNameColour{255, 255, 255, 235};
const UiColour kFrameColour{255, 255, 255, 220};
const UiColour kShadowColour{0, 0, 0, 120};
const UiColour kCountColour{255, 255, 255, 255};

} // namespace

bool Hud::create(Context& context, VkDescriptorSetLayout block_layout, const char* shader_dir) {
    return ui_.create(context, block_layout, shader_dir);
}

void Hud::destroy() { ui_.destroy(); }

void Hud::frame(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    ui_.begin(extent);

    // Bigger windows get a bigger bar: the strip is 3x on a 648-pixel-tall window and
    // grows with the screen, which is what a player expects of a HUD.
    scale_ = static_cast<float>(extent.height) / 216.0f;
    if (scale_ < 2.0f) scale_ = 2.0f;

    const float strip_width = (kBorder * 2.0f + kCell * static_cast<float>(kSlots)) * scale_;
    const float strip_height = kStripHeight * scale_;
    const float strip_x = (static_cast<float>(extent.width) - strip_width) * 0.5f;
    const float strip_y = static_cast<float>(extent.height) - strip_height
                        - 8.0f * scale_;

    // The bar itself: the game's own atlas, one quad.
    ui_.add_gui(strip_x, strip_y, strip_width, strip_height, 0.0f, 0.0f, 1.0f, 1.0f,
                UiColour{});

    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    for (int32_t slot = 0; slot < kSlots; ++slot) {
        const float cell_x = strip_x + (kBorder + kCell * static_cast<float>(slot)) * scale_;
        const float cell_y = strip_y + kBorder * scale_;
        const float cell_side = kCell * scale_;

        const VoxelEngine::InventorySlot& item = inventory.get_hotbar_slot(slot);
        if (!item.is_empty()) {
            const auto block = static_cast<VoxelEngine::BlockID>(item.block_id);
            const VoxelEngine::BlockType& type = registry.get_block(block);
            // The top face is the picture a block is recognised by, which is the one
            // the icon shows.
            const int layer = type.texture_indices[2];
            const VoxelEngine::IconBox box =
                VoxelEngine::icon_box(cell_x, cell_y, cell_side, cell_side, scale_);
            ui_.add_block_icon(static_cast<float>(box.x), static_cast<float>(box.y),
                               static_cast<float>(box.size), static_cast<uint8_t>(layer),
                               UiColour{});
            if (item.count > 1) {
                const std::string count = std::to_string(item.count);
                const float text_scale = scale_ * 0.5f;
                const float width =
                    static_cast<float>(text_width(ui_.font(), count.c_str())) * text_scale;
                ui_.add_text(cell_x + cell_side - width - 2.0f * scale_,
                             cell_y + cell_side - 9.0f * scale_, count, kCountColour,
                             text_scale);
            }
        }

        if (slot == inventory.get_selected_slot()) {
            // A one-pixel frame, drawn as four thin rectangles: the atlas has no
            // selection sprite of its own that this build decodes, and a frame reads
            // the same at every scale.
            const float thin = scale_;
            ui_.add_rect(cell_x - thin, cell_y - thin, cell_side + 2.0f * thin, thin,
                         kFrameColour);
            ui_.add_rect(cell_x - thin, cell_y + cell_side, cell_side + 2.0f * thin, thin,
                         kFrameColour);
            ui_.add_rect(cell_x - thin, cell_y, thin, cell_side, kFrameColour);
            ui_.add_rect(cell_x + cell_side, cell_y, thin, cell_side, kFrameColour);
        }
    }

    // The selected item's name, centred above the bar, with a shadow so it reads on
    // grass as well as on sky.
    const VoxelEngine::BlockID selected = inventory.get_selected_block();
    if (selected != VoxelEngine::BlockIDs::AIR) {
        const VoxelEngine::BlockType& type = registry.get_block(selected);
        const std::string name = VoxelEngine::name_for(
            static_cast<int32_t>(selected), type.name != nullptr ? type.name : "", {});
        if (!name.empty()) {
            const float text_scale = scale_ * 0.75f;
            const float width = static_cast<float>(
                detail::text_width(ui_.font(), name.c_str())) * text_scale;
            const float text_x = (static_cast<float>(extent.width) - width) * 0.5f;
            const float text_y = strip_y - 22.0f * scale_;
            ui_.add_text(text_x + text_scale, text_y + text_scale, name, kShadowColour,
                         text_scale);
            ui_.add_text(text_x, text_y, name, kNameColour, text_scale);
        }
    }
}

void Hud::draw(VkCommandBuffer cmd, VkDescriptorSet block_set) { ui_.draw(cmd, block_set); }

void Hud::handle_keys(GLFWwindow* window, VoxelEngine::Inventory& inventory, int& held_block) {
    if (window == nullptr) {
        return;
    }
    for (int32_t digit = 0; digit < kSlots; ++digit) {
        const bool down = glfwGetKey(window, GLFW_KEY_1 + digit) == GLFW_PRESS;
        if (down && !slot_key_down_[digit]) {
            inventory.select_slot(digit);
            held_block = static_cast<int>(inventory.get_selected_block());
        }
        slot_key_down_[digit] = down;
    }
}

void Hud::seed(VoxelEngine::Inventory& inventory) {
    inventory.set_hotbar_slot(0, VoxelEngine::BlockIDs::STONE, 64);
    inventory.set_hotbar_slot(1, VoxelEngine::BlockIDs::DIRT, 32);
    inventory.set_hotbar_slot(2, VoxelEngine::BlockIDs::GRASS, 12);
    inventory.set_hotbar_slot(3, VoxelEngine::BlockIDs::SAND, 6);
    inventory.set_inventory_slot(0, VoxelEngine::BlockIDs::MUD, 64);
}

} // namespace detail
} // namespace vk1
