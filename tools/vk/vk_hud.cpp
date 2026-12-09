// The HUD. See vk_hud.hpp for the geometry it borrows and what it does not decide.

#include "tools/vk/vk_hud.hpp"

#include "core/block_types.hpp"
#include "tools/vk/vk_blocks.hpp"
#include "core/item_registry.hpp"
#include "ui/block_icon_art.hpp"
#include "ui/inventory_layout.hpp"

#include <fstream>
#include <sstream>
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
// The inventory panel's own size in its atlas (`assets/textures/gui/inventory.png`).
constexpr float kPanelUnitsW = 218.0f;
constexpr float kPanelUnitsH = 207.0f;
// One stack's limit, the number the game's screens pass to the same click rules.
constexpr int32_t kMaxStack = 64;
const UiColour kDimColour{0, 0, 0, 140};
const UiColour kHoverColour{255, 255, 255, 60};

} // namespace

bool Hud::create(Context& context, VkDescriptorSetLayout block_layout, const char* shader_dir) {
    if (!ui_.create(context, block_layout, shader_dir)) {
        return false;
    }
    // The recipes are the game's: the same document, parsed by the same code, so a
    // recipe added for the game shows up here with no second list to keep in step.
    // The recipes name the game's blocks, so the block table has to be the game's
    // too before the book is read: against the built-in subset every recipe would be
    // skipped as naming an unknown block.
    detail::load_block_table();
    // The grid starts with four planks, which the game's own recipes turn into a
    // crafting table: V1 cannot mine yet, so without this the grid would always be
    // empty and the recipe preview would have nothing to show.
    const VoxelEngine::BlockID planks =
        VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name("oak_planks");
    for (auto& cell : craft_) {
        cell.id = static_cast<int32_t>(planks);
        cell.count = planks != VoxelEngine::BlockIDs::AIR ? 1 : 0;
    }
    std::ifstream file("data/recipes.json", std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    std::string error;
    if (!file || !recipes_.load_from_json(text.str(), &error)) {
        std::fprintf(stderr, "[v1] recipes: none (%s)\n", error.c_str());
    } else {
        std::printf("[v1] recipes: %zu loaded, %d-wide grid\n", recipes_.recipes().size(),
                    recipes_.grid_size);
    }
    return true;
}

void Hud::destroy() { ui_.destroy(); }

void Hud::frame(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    extent_ = extent;
    ui_.begin(extent);
    if (open_) {
        draw_inventory(extent, inventory);
    }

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

    for (int32_t slot = 0; slot < kSlots; ++slot) {
        const float cell_x = strip_x + (kBorder + kCell * static_cast<float>(slot)) * scale_;
        const float cell_y = strip_y + kBorder * scale_;
        const float cell_side = kCell * scale_;

        draw_slot_contents(inventory.get_hotbar_slot(slot), cell_x, cell_y, cell_side, scale_);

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
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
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

void Hud::draw_slot_contents(const VoxelEngine::InventorySlot& item, float x, float y,
                             float side, float icon_scale) {
    if (item.is_empty()) {
        return;
    }
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const auto block = static_cast<VoxelEngine::BlockID>(item.block_id);
    // The top face is the picture a block is recognised by, which is the one the icon
    // shows, in the box every surface puts a slot's icon in.
    const int layer = registry.get_block(block).texture_indices[2];
    const VoxelEngine::IconBox box = VoxelEngine::icon_box(x, y, side, side, icon_scale);
    ui_.add_block_icon(static_cast<float>(box.x), static_cast<float>(box.y),
                       static_cast<float>(box.size), static_cast<uint8_t>(layer), UiColour{});
    if (item.count > 1) {
        const std::string count = std::to_string(item.count);
        const float text_scale = icon_scale * 0.5f;
        const float width =
            static_cast<float>(text_width(ui_.font(), count.c_str())) * text_scale;
        ui_.add_text(x + side - width - 2.0f * icon_scale, y + side - 9.0f * icon_scale, count,
                     kCountColour, text_scale);
    }
}

void Hud::panel_geometry(float& x, float& y, float& scale) const {
    // 218 x 207 units of the panel's own atlas, drawn at three quarters of the
    // window's height, which keeps it inside the frame at every size.
    scale = static_cast<float>(extent_.height) * 0.75f / kPanelUnitsH;
    x = (static_cast<float>(extent_.width) - kPanelUnitsW * scale) * 0.5f;
    y = (static_cast<float>(extent_.height) - kPanelUnitsH * scale) * 0.5f;
}

void Hud::draw_stack(const farlands::ui::craft_cells::Stack& stack, float x, float y,
                     float side, float icon_scale) {
    if (!farlands::ui::craft_cells::holding(stack)) {
        return;
    }
    VoxelEngine::InventorySlot item;
    item.block_id = stack.id;
    item.count = stack.count;
    draw_slot_contents(item, x, y, side, icon_scale);
}

void Hud::craft_cells_state(VoxelEngine::CraftCellState* out) const {
    for (int32_t i = 0; i < 4; ++i) {
        const bool filled = farlands::ui::craft_cells::holding(craft_[i]);
        out[i].id = filled ? static_cast<VoxelEngine::BlockID>(craft_[i].id)
                           : VoxelEngine::BlockIDs::AIR;
        out[i].count = filled ? craft_[i].count : 0;
    }
}

const VoxelEngine::CraftingRecipe* Hud::craft_preview() const {
    VoxelEngine::CraftCellState cells[4];
    craft_cells_state(cells);
    return VoxelEngine::match_grid(recipes_, cells, 2);
}

void Hud::take_output() {
    const VoxelEngine::CraftingRecipe* recipe = preview_;
    if (recipe == nullptr) {
        return;
    }
    const int32_t result_id = static_cast<int32_t>(recipe->result.block_id);
    if (farlands::ui::craft_cells::holding(hand_) && hand_.id != result_id) {
        return;
    }
    if (hand_.count + recipe->result.count > kMaxStack) {
        return;
    }
    VoxelEngine::CraftCellState cells[4];
    craft_cells_state(cells);
    if (!VoxelEngine::consume_grid(*recipe, cells, 2)) {
        return;
    }
    for (int32_t i = 0; i < 4; ++i) {
        craft_[i].id = static_cast<int32_t>(cells[i].id);
        craft_[i].count = cells[i].count;
        if (cells[i].count <= 0) farlands::ui::craft_cells::clear(craft_[i]);
    }
    hand_.id = result_id;
    hand_.count += recipe->result.count;
}

void Hud::click_slot(VoxelEngine::Inventory& inventory, int32_t slot, bool right,
                     int& held_block) {
    const bool hotbar = slot < VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& current =
        hotbar ? inventory.get_hotbar_slot(slot)
               : inventory.get_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE);
    farlands::ui::craft_cells::Stack cell{};
    cell.id = current.count > 0 ? current.block_id : 0;
    cell.count = current.count;
    if (right) {
        farlands::ui::craft_cells::right_click(cell, hand_, kMaxStack);
    } else {
        farlands::ui::craft_cells::left_click(cell, hand_, kMaxStack);
    }
    const int32_t id = cell.count > 0 ? cell.id : 0;
    const int32_t count = cell.count > 0 ? cell.count : 0;
    if (hotbar) {
        inventory.set_hotbar_slot(slot, id, count);
    } else {
        inventory.set_inventory_slot(slot - VoxelEngine::Inventory::HOTBAR_SIZE, id, count);
    }
    held_block = static_cast<int>(inventory.get_selected_block());
}

void Hud::draw_inventory(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    namespace layout = farlands::ui::inventory_layout;

    // A dim behind the panel so the world does not read through the slots.
    ui_.add_rect(0.0f, 0.0f, static_cast<float>(extent.width),
                 static_cast<float>(extent.height), kDimColour);

    const float panel_w = kPanelUnitsW;
    const float panel_h = kPanelUnitsH;
    float panel_x = 0.0f;
    float panel_y = 0.0f;
    float ui_scale = 1.0f;
    panel_geometry(panel_x, panel_y, ui_scale);
    ui_.add_panel(panel_x, panel_y, panel_w * ui_scale, panel_h * ui_scale, 0.0f, 0.0f, 1.0f,
                  1.0f, UiColour{});

    // The hover sits under the icon: over the atlas the slot already drew, but a tint
    // is the only mark the screen needs for "this is the slot the cursor is on".
    if (hover_slot_ >= 0) {
        const layout::Rect hover = layout::slot_rect(hover_slot_, panel_x, panel_y, ui_scale);
        ui_.add_rect(static_cast<float>(hover.x), static_cast<float>(hover.y),
                     static_cast<float>(hover.w), static_cast<float>(hover.h), kHoverColour);
    }

    // The 36 slots in the atlas's own order: the hotbar is its first row, the pack
    // the three rows below, so slot < 9 is the bar and the rest is the pack.
    for (int32_t slot = 0; slot < layout::kTotalSlots; ++slot) {
        const layout::Rect rect = layout::slot_rect(slot, panel_x, panel_y, ui_scale);
        const VoxelEngine::InventorySlot& item =
            slot < layout::kHotbarSize ? inventory.get_hotbar_slot(slot)
                                       : inventory.get_inventory_slot(slot - layout::kHotbarSize);
        draw_slot_contents(item, static_cast<float>(rect.x), static_cast<float>(rect.y),
                           static_cast<float>(rect.w), ui_scale);
        if (slot == inventory.get_selected_slot()) {
            const float thin = ui_scale;
            ui_.add_rect(static_cast<float>(rect.x) - thin, static_cast<float>(rect.y) - thin,
                         static_cast<float>(rect.w) + 2.0f * thin, thin, kFrameColour);
            ui_.add_rect(static_cast<float>(rect.x) - thin,
                         static_cast<float>(rect.y + rect.h), static_cast<float>(rect.w) + 2.0f * thin,
                         thin, kFrameColour);
            ui_.add_rect(static_cast<float>(rect.x) - thin, static_cast<float>(rect.y), thin,
                         static_cast<float>(rect.h), kFrameColour);
            ui_.add_rect(static_cast<float>(rect.x + rect.w), static_cast<float>(rect.y), thin,
                         static_cast<float>(rect.h), kFrameColour);
        }
    }

    // The crafting grid: the four inputs, then the result the game's recipe book makes
    // from them, then the stack the cursor carries.
    preview_ = craft_preview();
    for (int32_t i = 0; i < layout::kCraftCells; ++i) {
        const layout::Rect cell = layout::craft_rect(i, panel_x, panel_y, ui_scale);
        draw_stack(craft_[i], static_cast<float>(cell.x), static_cast<float>(cell.y),
                   static_cast<float>(cell.w), ui_scale);
    }
    if (preview_ != nullptr) {
        const layout::Rect out =
            layout::craft_rect(layout::kCraftOutput, panel_x, panel_y, ui_scale);
        farlands::ui::craft_cells::Stack result{};
        result.id = static_cast<int32_t>(preview_->result.block_id);
        result.count = preview_->result.count;
        draw_stack(result, static_cast<float>(out.x), static_cast<float>(out.y),
                   static_cast<float>(out.w), ui_scale);
    }
    if (farlands::ui::craft_cells::holding(hand_)) {
        const float side = 16.0f * ui_scale;
        draw_stack(hand_, cursor_x_ - side * 0.5f, cursor_y_ - side * 0.5f, side, ui_scale);
    }

    // The heading, in the game's font, in the panel's empty band above the crafting
    // grid: the atlas has no title area, and the left of the panel is the helmet and the
    // character preview.
    const char* title = "Inventory";
    const float text_scale = ui_scale * 0.6f;
    const float title_x = panel_x + 118.0f * ui_scale;
    const float title_y = panel_y + 14.0f * ui_scale;
    ui_.add_text(title_x + text_scale, title_y + text_scale, title, kShadowColour, text_scale);
    ui_.add_text(title_x, title_y, title, kNameColour, text_scale);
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

    // E opens the screen and closes it again, on the press edge; Escape only closes.
    const bool e_down = glfwGetKey(window, GLFW_KEY_E) == GLFW_PRESS;
    if (e_down && !e_down_) {
        open_ = !open_;
    }
    e_down_ = e_down;
    const bool escape_down = glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS;
    if (escape_down && !escape_down_) {
        open_ = false;
    }
    escape_down_ = escape_down;
    if (!open_) {
        hover_slot_ = -1;
        return;
    }

    // With the screen open the cursor picks: hovering marks a slot, and a click on a
    // bar slot selects it, so the editor then places that block.
    int win_w = 0;
    int win_h = 0;
    glfwGetWindowSize(window, &win_w, &win_h);
    glfwGetCursorPos(window, &mouse_x_, &mouse_y_);
    if (win_w <= 0 || win_h <= 0) {
        hover_slot_ = -1;
        return;
    }
    // The cursor is in window pixels; the screen is drawn in framebuffer pixels, and
    // the ratio between them is the display scale. The panel geometry is the one the
    // last frame drew, so the mark lands where the cursor is.
    const float px = static_cast<float>(mouse_x_) * static_cast<float>(extent_.width)
                   / static_cast<float>(win_w);
    const float py = static_cast<float>(mouse_y_) * static_cast<float>(extent_.height)
                   / static_cast<float>(win_h);
    float panel_x = 0.0f;
    float panel_y = 0.0f;
    float panel_scale = 1.0f;
    panel_geometry(panel_x, panel_y, panel_scale);
    hover_slot_ = farlands::ui::inventory_layout::slot_at(px, py, panel_x, panel_y, panel_scale);
    cursor_x_ = px;
    cursor_y_ = py;

    // A click on the press edge: the crafting cells take the game's click rules, the
    // output takes one result, and the 36 slots move their stacks the same way.
    const bool select = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    const bool right = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
    const bool left_edge = select && !select_down_;
    const bool right_edge = right && !right_down_;
    if (left_edge || right_edge) {
        const bool is_right = right_edge;
        const int32_t craft_cell = farlands::ui::inventory_layout::craft_slot_at(
            px, py, panel_x, panel_y, panel_scale);
        if (craft_cell >= 0 && craft_cell < farlands::ui::inventory_layout::kCraftCells) {
            const auto cell = static_cast<size_t>(craft_cell);
            if (is_right) {
                farlands::ui::craft_cells::right_click(craft_[cell], hand_, kMaxStack);
            } else {
                farlands::ui::craft_cells::left_click(craft_[cell], hand_, kMaxStack);
            }
        } else if (craft_cell == farlands::ui::inventory_layout::kCraftOutput) {
            if (!is_right) {
                take_output();
            }
        } else if (hover_slot_ >= 0) {
            click_slot(inventory, hover_slot_, is_right, held_block);
        }
    }
    select_down_ = select;
    right_down_ = right;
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
