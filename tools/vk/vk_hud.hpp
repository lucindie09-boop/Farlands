#ifndef FARLANDS_VK_HUD_HPP
#define FARLANDS_VK_HUD_HPP

// -----------------------------------------------------------------------------
// The HUD: the hotbar, its items, the selection and the selected item's name.
//
// The geometry is the game's: `assets/textures/gui/hotbar.png` is nine 20-unit cells with a
// one-unit border (182 = 2 + 9 * 20), and an icon is `ui/block_icon_art.hpp`'s `icon_box` drawn
// as the game's three-face render (vk_hud_icon.cpp). The slots come from `core/inventory.hpp`,
// and the name over the bar is `ui/item_names.hpp`'s: nothing here decides either.
// -----------------------------------------------------------------------------

#include "core/inventory.hpp"
#include "tools/vk/vk_block_gallery.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_hud_shatter.hpp"
#include "tools/vk/vk_liquid_screen.hpp"
#include "tools/vk/vk_skin_maker.hpp"
#include "tools/vk/vk_tools_screen.hpp"
#include "tools/vk/vk_chat.hpp"
#include "tools/vk/vk_launcher.hpp"
#include "tools/vk/vk_menu.hpp"
#include "tools/vk/vk_actions.hpp"
#include "tools/vk/vk_ui.hpp"

#include "core/crafting.hpp"
#include "ui/crafting_table_layout.hpp"
#include "ui/screen_stack.hpp"
#include "ui/vitals_bar.hpp"
#include "ui/craft_cells.hpp"
#include "ui/debug_mobs_page.hpp"
#include "ui/debug_report_page.hpp"
#include "ui/icon_throw.hpp"
#include "ui/shatter_motion.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {
class ChunkMap;
}

// The shift transfer's plan is passed by reference only; `vk_hud_shift.cpp` reads its header.
namespace farlands::ui::quick_move {
struct Plan;
}

namespace vk1 {

class Context;
class Window;

namespace detail {

// The tooltip row and the grouped state structs live in vk_hud_internal.hpp at the cap.
using hud_detail::TooltipLine;

class ScenePasses;

class ItemDrops;

// `--ui-rules-demo`: brief 40's rules with no window and no GPU (compass, tooltip, shards).
int run_ui_rules_demo();

class Hud {
public:
    bool create(Context& context, VkDescriptorSetLayout block_layout, const char* shader_dir);
    void destroy();

    // Builds the frame's quads: the bar scaled for the screen, every slot's icon and
    // count, the selected slot's lit fill, and the held item's name above it.
    void frame(VkExtent2D extent, const VoxelEngine::Inventory& inventory);
    // The item drops' billboards, in this frame's batch (vk_hud_items.cpp). A drop is a quad
    // of the block atlas, so it belongs in the one UI draw rather than a second pipeline.
    void draw_drops(const ItemDrops& drops, VkExtent2D extent, const float view_projection[16],
                    const VoxelEngine::ChunkMap* world);
    // The health and breath rows on the bar, laid out by `ui/vitals_bar.hpp`; 0 half-hearts
    // gets the death screen instead: a dim sheet and one line.
    void draw_vitals(int32_t half_hearts, int32_t air_ticks, int32_t max_air);
    // The crafting table's 3x3 screen: its cells filled from the first recipe that needs a grid
    // wider than the inventory's, and matched back through the game's own matcher (a printed line
    // is the proof a headless run has). False when the book has no such recipe.
    bool open_table();
    // The wand's build menu (`wand_menu.cpp`): `vk_hud_wand.cpp` draws it, its input file takes the pointer.
    void toggle_wand_menu();
    void close_wand_menu();
    [[nodiscard]] bool wand_menu_open() const { return wand_.open; }
    void draw_wand_menu(VkExtent2D extent);
    void wand_pointer(Window* window, float px, float py, double wheel_notches);
    [[nodiscard]] bool table_open() const { return table_open_; }
    void draw_table(VkExtent2D extent, const VoxelEngine::Inventory& inventory);

    void draw(VkCommandBuffer cmd, VkDescriptorSet block_set);

    // `--skin-preview`: the skin's head, front face, at the window's top-left.
    void set_skin_face(std::array<std::array<uint8_t, 4>, 64> face) {
        skin_.face = face;
        skin_.on = true;
    }
    [[nodiscard]] bool skin_preview_on() const { return skin_.on; }

    // The digits 1..9 pick a hotbar slot on the press edge, and `held_block` follows it. The
    // gameplay keys go through the action map; the digits, Escape and the menu's stay fixed.
    void handle_keys(Window* window, VoxelEngine::Inventory& inventory, int& held_block);

    // One typed character from the window's text callback. The settings page over the world takes
    // it as its search's needle; the chat box takes every other one, which is the only other
    // screen that types.
    void on_text(uint32_t codepoint);

    // The action map: the frame loop polls it once a frame and hands it to everything that
    // reads input, and the menu draws its binding names out of it. The HUD owns it because the
    // HUD is the object that already reads keys every frame and owns the screens.
    [[nodiscard]] ActionMap& input() { return input_; }
    [[nodiscard]] const ActionMap& input() const { return input_; }
    // Startup: point the menu at the map, read `user://v1_controls.cfg`, then apply the
    // command line's `--bind` lines as one set (which is what makes a swap legal).
    void startup_controls(const std::vector<std::string>& overrides,
                          const std::vector<std::string>& held_keys);
    // fly_toggle on its press edge: the frame loop asks once a frame and flips the mode that
    // decides whether the body or the free camera drives. False while a binding row is armed,
    // so the key a player presses to rebind does not also switch the camera.
    [[nodiscard]] bool take_fly_toggle() const;

    // A bar V1 can show before there is any mining to fill it: a few blocks in the
    // first slots and one in the pack, so the icons, the counts and the selection all
    // have something to put on screen.
    static void seed(VoxelEngine::Inventory& inventory);

    [[nodiscard]] bool inventory_open() const { return open_; }
    // Whether anything that takes the cursor is up: the pack, the crafting table, the chat
    // or the pause menu. One answer for the capture rule, which would otherwise repeat the
    // four flags and get the order wrong in one place.
    [[nodiscard]] bool screen_open() const {
        return open_ || table_open_ || menu_.is_open() || chat_.is_open() ||
               launcher_.active() || dead_ || maker_open() || wand_.open;
    }
    // The Tools page and the three maker screens it opens: they take the pointer and stop the
    // world's own keys, the same way the pause column does.
    [[nodiscard]] bool maker_open() const {
        return tools_screen().is_open() || block_gallery().is_open() ||
               skin_maker().is_open() || liquid_lab_screen().is_open();
    }
    // The title is up: the world's own lines and the hand stay off. The game's title has
    // neither a chat line nor a held block over it.
    [[nodiscard]] bool title_up() const { return launcher_.active(); }
    // The title screen. It lives here because the HUD already owns the one UI batch, the
    // pointer and the screens; the driver decides what its actions mean.
    // The F12 pose adjuster's own state is the viewmodel's (`vk_viewmodel_pose.cpp`); the HUD
    // only reads its keys, because the keys arrive with the rest of the HUD's input, and draws
    // its one line. The frame loop hands the pointer in once a frame.
    void set_viewmodel(class Viewmodel* viewmodel) { viewmodel_ = viewmodel; }
    void handle_pose_keys(Window* window);
    void draw_pose_tune(VkExtent2D extent);

    [[nodiscard]] Launcher& launcher() { return launcher_; }
    [[nodiscard]] ChatBox& chat() { return chat_; }
    [[nodiscard]] Menu& menu() { return menu_; }
    // Open the screens a run asked for on its command line: a shot cannot press a key, and
    // these four are the ones with a flag behind them.
    // `maker` opens one of the Tools page's screens on the first frame: 1 the block maker, 2 the
    // skin maker, 3 the liquid lab, 4 the page itself. A shot cannot press the pause column.
    void startup_screens(bool inventory, bool chat, bool menu, bool table, int32_t columns,
                         bool pause = false, int32_t maker = 0);

    // GUI scale choice from General > GUI Scale (0..3 -> 1x..4x, -1 = window auto).
    void set_gui_scale_choice(int32_t choice);
    [[nodiscard]] int32_t gui_scale_choice() const { return gui_scale_choice_; }
    void set_fps_counter_interval(double seconds) { fps_.interval = seconds; }
    [[nodiscard]] double fps_counter_interval() const { return fps_.interval; }

    // Death screen / Respawn button handshake: when `dead` is true, the cursor is unlocked
    // and clicking Respawn (or pressing Enter) sets the respawn request consumed once.
    void set_dead(bool dead) { dead_ = dead; }
    [[nodiscard]] bool is_dead() const { return dead_; }
    [[nodiscard]] bool take_respawn_requested();
    // One dropped stack, as the frame loop needs it: which block, how many, and the slot
    // they left. The HUD clears the slot; the driver spawns the pile, because it owns the
    // drops' world body. Both are one-shot: read once a frame, cleared by the read.
    using DropRequest = hud_detail::HudDropRequest;
    [[nodiscard]] DropRequest take_drop_request();
    [[nodiscard]] bool take_third_person_toggle();
    // The shift gestures without a mouse, so a run can prove them from a flag: one shift-click
    // on the first filled slot, then a drag across the three slots after it. Both go through
    // the same `shift_move` the input path calls.
    void shift_demo(VoxelEngine::Inventory& inventory, int& held_block);

    // The hurt overlay (`vk_hud_hurt.cpp`): the red edge a hit raises and the low-health
    // beat. The driver hands in the hurt window's amount, 0..1, once a frame; the health the
    // beat reads is the last `draw_vitals` call's, so the two never disagree.
    void set_hurt(float amount);
    [[nodiscard]] float hurt_amount() const { return hurt_amount_; }

    // The icon a dropped stack leaves behind: the slot's own art, thrown out of the HUD by
    // `ui/icon_throw.hpp`'s rule. `block_id` is the block the slot held.
    void throw_icon(int32_t block_id, float cx, float cy, float size, double side);

    // The compass (`ui/compass_math.hpp`, drawn in `vk_hud_overlay.cpp`): the camera's yaw
    // this frame. The ten-a-second poll and the four-menu gate are the rule's own.
    void set_compass_yaw(float radians) { compass_yaw_ = radians; }
    [[nodiscard]] const char* compass_letter() const { return compass_letter_; }
    // The tooltip's text for this frame: the hovered row's, or empty. The box and its place
    // beside the pointer are `ui/tooltip_box.hpp`'s. A plain string is one white row.
    void set_tooltip(std::string text) {
        tooltip_ = {TooltipLine{std::move(text), {255, 255, 255, 255}}};
    }

    // The F3 screen's numbers, as the driver reads them. The panel's labels and order are
    // `ui/debug_screen.hpp`'s; this is only what a run has to put in them.
    using DebugReadings = hud_detail::HudDebugReadings;
    // F3 toggles it; the driver only says whether it is up and hands over this frame's numbers.
    void set_debug_screen(bool open) { debug_open_ = open; }
    [[nodiscard]] bool debug_open() const { return debug_open_; }
    void set_debug_readings(const DebugReadings& readings) { debug_ = readings; }
    // The F3 screen's mob page and the P page: the crowd's numbers and the engine's report. Both
    // are drawn as their own columns beside the three the screen already has.
    void set_debug_mobs(const farlands::ui::debug_mobs::Readings& readings) {
        debug_mobs_ = readings;
        debug_mobs_on_ = true;
    }
    // The report's readings, fed every frame; the page is the P key's own toggle
    // (`handle_debug_key`, `debug_screen.cpp:81-90`). Feeding must not turn it on.
    void set_debug_report(const farlands::ui::debug_report::Readings& readings) {
        debug_report_ = readings;
    }
    [[nodiscard]] bool debug_report_page() const { return debug_report_on_; }
    // The F3+B / F3+H overlays (`chunk_borders.cpp`, `hitbox_overlay.cpp`): launch flags seed
    // the state, the combos toggle it at runtime, and the draw reads the getters.
    void set_debug_marks(bool borders, bool hitboxes) {
        debug_marks_.borders = borders;
        debug_marks_.hitboxes = hitboxes;
    }
    [[nodiscard]] bool debug_marks_borders() const { return debug_marks_.borders; }
    [[nodiscard]] bool debug_marks_hitboxes() const { return debug_marks_.hitboxes; }
    // The FPS counter's own window: frames and seconds since the last reading. Called once a
    // frame by the driver, before `frame`, so the label and the debug screen agree.
    void frame_tick(double dt);
    [[nodiscard]] int32_t fps() const { return fps_.value; }
    // F3's press edge, read here because the HUD already reads the keyboard every frame. The
    // key is not an action in the game either (`debug_screen.cpp` reads KEY_F3 directly).
    void handle_debug_key(Window* window);
    // The window the HUD reads: its keys, its cursor and its clock. Called before the
    // startup screens, so a screen opened on the command line is stamped with the same
    // clock as one opened by a key.
    void attach_window(Window* window);
    // A box with a few lines and a half-typed command in it, so a shot can show the log,
    // the four colours and the input line: a shot cannot press T.
    void chat_demo();
    void set_inventory_open(bool open) { open_ = open; }

    [[nodiscard]] uint32_t quad_count() const { return ui_.quad_count(); }
    [[nodiscard]] bool font_ready() const { return ui_.font_ready(); }

private:
    friend class ScenePasses;
    // The count's corner box, named as the members always called it (`hud_detail::HudCountAt`).
    using CountAt = hud_detail::HudCountAt;
    UiRenderer ui_;
    // The bar's scale, chosen so the strip is a readable size on a 720p-per-100%
    // window and grows with the screen: 3x at 648 px tall.
    void draw_inventory(VkExtent2D extent, const VoxelEngine::Inventory& inventory);
    void draw_chat(VkExtent2D extent);
    // `chat_draw.cpp::_gui_input`: a left press on a span `draw_chat` recorded. Copies are
    // tried before spots, each newest first, as the game orders its two lists.
    void chat_pointer(float px, float py);
    // Where the inventory panel lands in the frame, in framebuffer pixels and the
    // atlas units-to-pixels scale. The drawing and the cursor hit test share it.
    void panel_geometry(float& x, float& y, float& scale) const;
    // Where a stack's count is pinned: the box corner it sits inside, and its text size in
    // pixels (`hud_detail::HudCountAt`).
    // One slot's icon and count, in a box the caller has already placed. With no `count_at`
    // the count takes the box's own corner and half its side.
    void draw_slot_contents(const VoxelEngine::InventorySlot& item, float x, float y,
                            float side, float icon_scale, const CountAt* count_at = nullptr,
                            float pop = 0.0f);
    // The same for a crafting cell or the stack in the hand.
    void draw_stack(const farlands::ui::craft_cells::Stack& stack, float x, float y, float side,
                    float icon_scale, const CountAt* count_at = nullptr);
    // The hotbar strip's top left, `Hotbar::panel_rect`: everything that sits on the bar reads
    // it from here.
    void hotbar_origin(float& x, float& y) const;
    // The slot diff the game's `Hotbar::needs_redraw_body` runs every frame: an arrival pops
    // the slot's icon, and a restock of the selected slot says its name again.
    void note_hotbar_slots(const VoxelEngine::Inventory& inventory);
    // The hotbar art's top edge as a shatter floor (`vk_hud_shatter.hpp`), applied to a burst
    // the way `Healthbar::hotbar_floor` applies its surface: per-column when the art scanned,
    // the flat line when it did not.
    void apply_hotbar_floor(farlands::ui::shatter::Burst& burst, float strip_x,
                            float strip_y);
    // The held item's name: when it was last announced, and the slot it was announced for
    // (`hud_detail::HudHeldName`).
    void announce_held(const VoxelEngine::Inventory& inventory);
    hud_detail::HudHeldName held_name_{};
    // Takes `whole` or one item out of a slot (0..8 is the bar, the rest the pack).
    void request_drop(VoxelEngine::Inventory& inventory, int32_t slot, bool whole);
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
    // The open screen's pointer, in `vk_hud_inventory_input.cpp`: the hover, the four click
    // gestures, the double-click and the wheel.
    void inventory_pointer(Window* window, VoxelEngine::Inventory& inventory, int& held_block,
                           double wheel_notches);

    // Shift on the screen (`vk_hud_shift.cpp`; the rule is `ui/inventory_quick_move.hpp`):
    // the whole stack goes to the other range. Each returns how many items moved.
    int32_t shift_move(VoxelEngine::Inventory& inventory, int32_t slot, int& held_block);
    // Shift on a crafting cell: its stack goes to the pack and the cell keeps the rest.
    int32_t shift_craft_to_pack(VoxelEngine::Inventory& inventory, int32_t cell);
    // Shift on the output: the grid is taken again and again while it still makes a result.
    int32_t shift_craft_all();
    // A plan's writes, applied to the 36 slots in the screen's order.
    void apply_shift_plan(VoxelEngine::Inventory& inventory,
                          const farlands::ui::quick_move::Plan& plan);

    // The F3 panel and the FPS label: `vk_hud_debug.cpp`.
    void draw_debug_panel(VkExtent2D extent);
    void draw_fps_counter(VkExtent2D extent);
    // The brief-40 overlays (`vk_hud_overlay.cpp`): the compass letter, the tooltip, the
    // shattered hearts and the reticle card on the Gui page.
    void draw_overlays(VkExtent2D extent);
    void draw_compass(VkExtent2D extent);
    void draw_tooltip(VkExtent2D extent);
    void draw_reticle_card(VkExtent2D extent);
    void update_compass(double dt);
    std::vector<TooltipLine> tooltip_lines_of(const VoxelEngine::Inventory& inventory) const;
    float compass_yaw_ = 0.0f;
    double compass_since_ = 0.0;
    const char* compass_letter_ = "N";
    bool compass_on_screen_ = false;
    bool compass_printed_ = false;
    std::vector<TooltipLine> tooltip_;
    // The pointer's framebuffer position, the reticle card's signature: `hud_detail::HudPointer`.
    hud_detail::HudPointer pointer_{};
    // The red edge, from `set_hurt` and the health the bars last showed, and the hearts' own
    // damage shatter: the red a hit takes off a heart leaves as one shard a freed texel
    // (`vk_hud_hurt.cpp`, masks from `vk_hud_shatter.*`).
    void draw_hurt(VkExtent2D extent);
    // One hit's worth of shards, from the heart states `old_health` and `new_health` produce.
    void shatter_hearts(int32_t old_health, int32_t new_health);
    // The shards still in the air, as flat quads of the HUD's own batch.
    void draw_hurt_shards();
    // The thrown icons still in the air (`vk_hud_icon_throw.cpp`).
    void draw_icon_throw();
    // The spent-stack shatter (`vk_hud_spend.cpp`): a slot whose stack just emptied throws
    // the icon it was showing, the game's `spend_icon`/`spend_slot`/`spend_craft_cell`.
    void track_slot_spends(const VoxelEngine::Inventory& inventory);
    void spend_icon_burst(int32_t id, float icon_x, float icon_y, float texel, float land_x,
                          float land_y, float land_w, float land_h, float intensity);
    void spend_slot_icon(int32_t slot, int32_t id);
    void spend_craft_icon(int32_t cell, int32_t id);
    void spend_table_icon(int32_t cell, int32_t id);
    void draw_spend_shards();
    farlands::ui::icon_throw::Thrower icon_throw_;
    // The spin's own line, once a run: the first piece drawn at an angle says which one.
    bool icon_throw_angle_reported_ = false;
    // The spend, damage, slot-pop and hurt-beat state: `hud_detail`'s structs in
    // vk_hud_internal.hpp, carried here so the header stays under the cap.
    hud_detail::HudSpendShatter spend_fx_{};
    hud_detail::HudHurtState hurt_{};
    hud_detail::HudHotbarPop pop_{};

    // The hurt window's amount and the health the beat reads, kept from the calls above.
    float hurt_amount_ = 0.0f;
    int32_t health_for_hurt_ = 20;

    float scale_ = 2.0f;
    int32_t gui_scale_choice_ = -1;
    // The FPS counter's window and value: `hud_detail::HudFpsCounter`.
    hud_detail::HudFpsCounter fps_{};
    bool debug_open_ = false;
    bool debug_key_down_ = false;
    hud_detail::HudDebugMarks debug_marks_{};
    DebugReadings debug_{};
    farlands::ui::debug_mobs::Readings debug_mobs_{};
    farlands::ui::debug_report::Readings debug_report_{};
    bool debug_mobs_on_ = false;
    bool debug_report_on_ = false;
    bool dead_ = false;
    // The one-shot asks and the death row's edges: `hud_detail::HudFrameRequests`.
    hud_detail::HudFrameRequests requests_{};
    farlands::ui::Rect respawn_button_rect() const;
    void handle_death_input(Window* window);
    void draw_death_screen(VkExtent2D extent);
    // The table's grid, the stack its output cell shows, and whether the screen is up. The cells
    // are the layout rule's own count, not a 9 written here.
    bool table_open_ = false;
    hud_detail::HudWandMenu wand_{};  // the build menu's page, file and card grid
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
    // The grid read back through the game's matcher, after any change to a cell: the preview and
    // the take both need the same answer, so it is computed in one place.
    bool refresh_table_result();
    // The table screen's pointer, in `vk_hud_crafting_input.cpp`: the 36 slots the panel's
    // own art carries, the nine cells, the output, the wheel's zone transfers, the
    // double-click gather and the drag across both zones -- the game's `_gui_input`.
    void table_pointer(Window* window, VoxelEngine::Inventory& inventory, int& held_block,
                       float px, float py, double wheel_notches);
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

    bool open_ = false;
    Launcher launcher_;
    // The head's 8x8 texels, and whether the preview is drawn: `hud_detail::HudSkinPreview`.
    hud_detail::HudSkinPreview skin_{};

    // Escape's own tracking: the edge every frame (see `handle_keys`), and the stack the
    // rule lives in. `kEscapeSlot` is the tracker's slot for it; nothing else uses slot 0.
    static constexpr int32_t kEscapeSlot = 0;
    farlands::ui::KeyEdges escape_edges_;
    farlands::ui::ScreenStack screens_;
    // The drag's button, shift, last target and move count: `hud_detail::HudDragState`.
    hud_detail::HudDragState drag_{};
    // The double-click's last left press: the same slot inside 0.35 s gathers instead.
    int32_t last_press_slot_ = -1;
    double last_press_time_ = -1.0e9;
    // Above the 36 slots, so one number names either kind of target.
    static constexpr int32_t kDragCraftBase = 100;
    VkExtent2D extent_{};
    // The recipes the game ships, read from the same data/recipes.json the game reads.
    VoxelEngine::RecipeBook recipes_;
    // The 2x2 grid, row-major, and the stack the cursor carries.
    farlands::ui::craft_cells::Stack craft_[4];
    farlands::ui::craft_cells::Stack hand_;
    const VoxelEngine::CraftingRecipe* preview_ = nullptr;
    float cursor_x_ = 0.0f;
    float cursor_y_ = 0.0f;
    ChatBox chat_;
    Menu menu_;
    // The menu's four arrows, tracked by press edge like the chat's keys, and Enter, which
    // presses a button row (V1's Quit) or arms a binding row; Backspace edits the search.
    // The chat box's six keys, open and slash live in the same struct's first fields.
    hud_detail::HudKeyEdges key_edges_{};

    // The pose adjuster: its pointer, the field the digits select, and the press edges of its
    // nine keys (F12, B, 1..7) so a held key is one step.
    class Viewmodel* viewmodel_ = nullptr;
    int32_t pose_axis_ = 0;
    bool pose_key_prev_[11] = {};

    // The action map, and the rebind capture: kCount means not armed. While armed, the next
    // key or mouse button becomes the binding and every other reader stands still.
    ActionMap input_;
    Action rebind_target_ = Action::kCount;
    std::array<bool, static_cast<size_t>(Key::kKeyCount)> rebind_key_prev_{};
    std::array<bool, 2> rebind_mouse_prev_{};
    void arm_rebind(Action action, Window* window);
    // The menu's pointer, in its own UI pixels: a hover, the left button's two edges, a
    // slider drag and this frame's wheel. It runs only while the menu is up, after the
    // keyboard has had its turn, so the keys' rule is untouched.
    void update_menu_pointer(Window* window, double wheel_notches);
    bool menu_mouse_down_ = false;
    void update_rebind(Window* window);
    void try_bind(const Binding& binding);
    // The chat's clickable spans and the left button's edge: `hud_detail::HudChatLinks`.
    hud_detail::HudChatLinks chat_links_{};
    Window* window_ = nullptr;
    // This frame's time on the window's clock, taken once in `handle_keys`: the chat's
    // hold and its caret blink read it, and neither needs a second read of the clock.
    double now_ = 0.0;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_HPP
