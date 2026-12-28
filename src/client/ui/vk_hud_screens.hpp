#ifndef FARLANDS_VK_HUD_SCREENS_HPP
#define FARLANDS_VK_HUD_SCREENS_HPP

// -----------------------------------------------------------------------------
// The item screens: the 36-slot pack, the 2x2 craft grid it carries and the 3x3
// crafting table. One class because the three share the cursor's carried stack
// (`hand_`), the drag and the double-click -- state that was `Hud`'s until the
// screens moved out whole. `Hud` routes the pointer here and sets the draw
// order; everything a click on these screens can do lives in this file set
// (`vk_hud_inventory*.cpp`, `vk_hud_crafting*.cpp`, `vk_hud_shift.cpp`).
// -----------------------------------------------------------------------------

#include "core/campfire.hpp"
#include "core/crafting.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "ui/campfire_layout.hpp"
#include "ui/crafting_table_layout.hpp"
#include "ui/craft_cells.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {
class BlockEditor;
}

namespace vk1 {

class Window;

namespace detail {

class Hud;

class HudScreens {
public:
    explicit HudScreens(Hud* hud) : hud_(hud) {}

    // The recipes are the game's: the same document, parsed by the same code, so a
    // recipe added for the game shows up here with no second list to keep in step.
    // The recipes name the game's blocks, so the block table has to be the game's
    // too before the book is read: against the built-in subset every recipe would be
    // skipped as naming an unknown block.
    bool load();

    [[nodiscard]] bool inventory_open() const { return open_; }
    void set_inventory_open(bool open) { open_ = open; }
    [[nodiscard]] bool table_open() const { return table_open_; }
    void set_table_open(bool open) { table_open_ = open; }
    // The campfire's screen: its three stations are the fire's own slots in the
    // store, so closing the menu does not put the items back -- the fire keeps
    // them and keeps burning.
    [[nodiscard]] bool campfire_open() const { return campfire_open_; }
    void set_campfire_open(bool open) { campfire_open_ = open; }
    // Opens the fire at a world position, creating its state on first use, and
    // closes the pack and the table the way `open_table` closes them.
    void open_campfire(int32_t x, int32_t y, int32_t z);
    // Every fire's tick, once a frame from the world loop: the book's rules run
    // whether or not the menu is up, then each fire's lit flag is written back
    // to its block (campfire <-> campfire_lit) and a fire whose block is gone is
    // dropped. Needs the world's editor, which the HUD does not own.
    void tick_campfires(float dt, VoxelEngine::BlockEditor& editor);
    // The fire's state for the open menu, or nullptr when the store lost it.
    [[nodiscard]] VoxelEngine::CampfireState* open_fire();
    // The crafting table's 3x3 screen: its cells filled from the first recipe that needs a
    // wider grid, matched back through the game's own matcher (a printed line is the proof).
    bool open_table();

    void draw_inventory(VkExtent2D extent, const VoxelEngine::Inventory& inventory);
    void draw_table(VkExtent2D extent, const VoxelEngine::Inventory& inventory);
    void draw_campfire(VkExtent2D extent, const VoxelEngine::Inventory& inventory);
    // The tooltip's text for the hovered row or slot this frame; empty when nothing is
    // hovered. The box and its place beside the pointer are `ui/tooltip_box.hpp`'s.
    [[nodiscard]] std::vector<hud_detail::TooltipLine> tooltip_lines(
        const VoxelEngine::Inventory& inventory) const;

    // The open screen's pointer, in `vk_hud_inventory_input.cpp`: the hover, the four click
    // gestures, the double-click and the wheel. The table's own rules live in
    // `vk_hud_crafting_input.cpp`, reached through this one dispatch.
    void inventory_pointer(Window* window, VoxelEngine::Inventory& inventory, int& held_block,
                           double wheel_notches);

    // Shift on the screen (`vk_hud_shift.cpp`; the rule is `ui/inventory_quick_move.hpp`):
    // the whole stack goes to the other range. Each returns how many items moved.
    int32_t shift_move(VoxelEngine::Inventory& inventory, int32_t slot, int& held_block);
    // `v1_probes`' `--shift-demo` drives `shift_move` through the public surface a pointer
    // uses; the free function is a friend so the probe needs no wider API than the game.
    friend int run_shift_demo();

private:
    // The recipe the four cells make, or nullptr.
    [[nodiscard]] const VoxelEngine::CraftingRecipe* craft_preview() const;
    // The cells as the crafting code reads them.
    void craft_cells_state(VoxelEngine::CraftCellState* out) const;
    // A click on the output cell: takes one result into the hand when it fits, and says
    // whether it did -- the shift-click's craft-all takes it again and again.
    bool take_output();
    // A click on one of the 36 slots, on the press edge.
    void click_slot(VoxelEngine::Inventory& inventory, int32_t slot, bool right,
                    int& held_block);
    // A double-click: every matching stack goes into the hand (`collect_all_matching`).
    void collect_matching(VoxelEngine::Inventory& inventory, int& held_block);
    // A notch over a slot pushes one item to the other range, else pulls one in
    // (`handle_scroll_transfer`); over a grid cell, one unit between cell and zones
    // (`handle_craft_scroll_transfer`).
    void wheel_move(VoxelEngine::Inventory& inventory, int32_t slot, bool out);
    void wheel_craft(VoxelEngine::Inventory& inventory, int32_t cell, bool out);

    // Shift on a crafting cell: its stack goes to the pack and the cell keeps the rest.
    int32_t shift_craft_to_pack(VoxelEngine::Inventory& inventory, int32_t cell);
    // Shift on the output: the grid is taken again and again while it still makes a result.
    int32_t shift_craft_all();
    // A plan's writes, applied to the 36 slots in the screen's order.
    void apply_shift_plan(VoxelEngine::Inventory& inventory,
                          const farlands::ui::quick_move::Plan& plan);

    // The table screen's pointer, in `vk_hud_crafting_input.cpp`: the 36 slots the panel's
    // own art carries, the nine cells, the output, the wheel's zone transfers, the
    // double-click gather and the drag across both zones -- the game's `_gui_input`.
    void table_pointer(Window* window, VoxelEngine::Inventory& inventory, int& held_block,
                       float px, float py, double wheel_notches);
    // The campfire screen's pointer, in `vk_hud_campfire_input.cpp`: the three
    // stations (the output is take-only), the 36 slots the panel's art carries,
    // the wheel's zone transfers, the double-click gather and the drag.
    void campfire_pointer(Window* window, VoxelEngine::Inventory& inventory,
                          int& held_block, float px, float py, double wheel_notches);
    // One press on a campfire station: the shared click rules on input and fuel,
    // the take rules on the output.
    void campfire_station_click(int32_t station, bool right);
    // Shift on a campfire station's stack: the whole stack goes to the pack.
    int32_t campfire_shift_station(VoxelEngine::Inventory& inventory, int32_t station);
    // A wheel notch over a station: down pushes one unit into the zones, up pulls
    // one matching unit out; the output only gives.
    void campfire_wheel_station(VoxelEngine::Inventory& inventory, int32_t station,
                                bool out);
    // One press on the table screen's output: takes results into the hand, again and
    // again while `craft_all` (the game's `take_craft_output`).
    void table_take_output(bool craft_all);
    // A double-click on a table slot: every matching stack, cells included, into the hand
    // (`collect_all_matching`).
    void table_collect_all(VoxelEngine::Inventory& inventory, int& held_block);
    // Shift on a table cell: its stack goes to the inventory, hotbar first then the pack,
    // and the cell keeps what did not fit (`shift_craft_input_to_inventory`).
    int32_t table_shift_cell(VoxelEngine::Inventory& inventory, int32_t cell);
    // A wheel notch over a table cell: down pushes one unit into the zones, up pulls one
    // matching unit out (`handle_craft_scroll_transfer`).
    void table_wheel_cell(VoxelEngine::Inventory& inventory, int32_t cell, bool out);
    // The grid read back through the game's matcher, after any change to a cell: the preview and
    // the take both need the same answer, so it is computed in one place.
    bool refresh_table_result();

    // The HUD this screen borrows its batch, scale and pointer from; never null after
    // construction, and the HUD outlives it.
    Hud* hud_;

    bool open_ = false;
    // The table's grid, the stack its output cell shows, and whether the screen is up. The cells
    // are the layout rule's own count, not a 9 written here.
    bool table_open_ = false;
    std::array<farlands::ui::craft_cells::Stack,
               static_cast<size_t>(farlands::ui::crafting_table_layout::kCellCount)>
        table_cells_{};
    farlands::ui::craft_cells::Stack table_result_{};
    // The recipe the grid currently matches, so the output's take consumes the cells the preview
    // was computed from. Null when the grid matches nothing, which is what disables the take.
    const VoxelEngine::CraftingRecipe* table_recipe_ = nullptr;
    // The seeded recipe's width, for the line a grid that matches nothing prints.
    int32_t seeded_shape_width_ = 0;
    // The inventory slot the table's pointer is over (-1 for none), for the hover art.
    int32_t table_hover_slot_ = -1;
    // The campfire screen's state: whether it is up and which block it belongs
    // to. The fire's own contents are NOT here -- they live in `campfires_`,
    // keyed by the position, so they survive the menu closing.
    bool campfire_open_ = false;
    int32_t campfire_x_ = 0;
    int32_t campfire_y_ = 0;
    int32_t campfire_z_ = 0;
    // The station and pack slot the pointer is over (-1 for none), for the
    // hover art. The pack slot has its own member for the table's reason:
    // `inventory_pointer` clears `pointer_.hover_slot` after the screen's own
    // pointer runs, so the shared field never survives to the draw.
    int32_t campfire_hover_station_ = -1;
    int32_t campfire_hover_slot_ = -1;
    // The cook book (data/campfire.json) and every fire's state this session.
    VoxelEngine::CampfireBook campfire_book_;
    VoxelEngine::CampfireStore campfires_;
    // The recipes the game ships, read from the same data/recipes.json the game reads.
    VoxelEngine::RecipeBook recipes_;
    // The 2x2 grid, row-major, and the stack the cursor carries -- shared by the pack's slots
    // and the grid's cells, which is why the screens are one class.
    farlands::ui::craft_cells::Stack craft_[4];
    farlands::ui::craft_cells::Stack hand_;
    const VoxelEngine::CraftingRecipe* preview_ = nullptr;
    float cursor_x_ = 0.0f;
    float cursor_y_ = 0.0f;
    // The drag's button, shift, last target and move count: `hud_detail::HudDragState`.
    hud_detail::HudDragState drag_{};
    // The double-click's last left press: the same slot inside 0.35 s gathers instead.
    int32_t last_press_slot_ = -1;
    double last_press_time_ = -1.0e9;
    // Above the 36 slots, so one number names either kind of target.
    static constexpr int32_t kDragCraftBase = 100;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_SCREENS_HPP
