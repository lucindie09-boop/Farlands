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
    [[nodiscard]] bool table_open() const { return table_open_; }
    void draw_table(VkExtent2D extent);

    void draw(VkCommandBuffer cmd, VkDescriptorSet block_set);

    // `--skin-preview`: the skin's head, front face, at the window's top-left.
    void set_skin_face(std::array<std::array<uint8_t, 4>, 64> face) {
        skin_face_ = face;
        skin_face_on_ = true;
    }
    [[nodiscard]] bool skin_preview_on() const { return skin_face_on_; }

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
               launcher_.active() || dead_ || maker_open();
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
    void set_fps_counter_interval(double seconds) { fps_counter_interval_ = seconds; }
    [[nodiscard]] double fps_counter_interval() const { return fps_counter_interval_; }

    // Death screen / Respawn button handshake: when `dead` is true, the cursor is unlocked
    // and clicking Respawn (or pressing Enter) sets the respawn request consumed once.
    void set_dead(bool dead) { dead_ = dead; }
    [[nodiscard]] bool is_dead() const { return dead_; }
    [[nodiscard]] bool take_respawn_requested();
    // One dropped stack, as the frame loop needs it: which block, how many, and the slot
    // they left. The HUD clears the slot; the driver spawns the pile, because it owns the
    // drops' world body.
    struct DropRequest {
        bool any = false;
        int32_t block_id = 0;
        int32_t slot = 0;
        int32_t count = 0;
    };
    // Both are one-shot: read once a frame, cleared by the read, like the respawn request.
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
    // beside the pointer are `ui/tooltip_box.hpp`'s.
    void set_tooltip(std::string text) { tooltip_ = std::move(text); }

    // The F3 screen's numbers, as the driver reads them. The panel's labels and order are
    // `ui/debug_screen.hpp`'s; this is only what a run has to put in them.
    struct DebugReadings {
        int32_t fps = 0;
        double frame_ms = 0.0;
        double gpu_ms = 0.0;
        int32_t chunks = 0;
        int32_t surfaces = 0;
        int32_t draws = 0;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        int64_t seed = 0;
        int32_t render_distance = 0;
        int32_t workers = 0;
        std::string biome;
        std::string time;
        std::string version;
    };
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
    void set_debug_report(const farlands::ui::debug_report::Readings& readings) {
        debug_report_ = readings;
        debug_report_on_ = true;
    }
    [[nodiscard]] bool debug_report_page() const { return debug_report_on_; }
    // The FPS counter's own window: frames and seconds since the last reading. Called once a
    // frame by the driver, before `frame`, so the label and the debug screen agree.
    void frame_tick(double dt);
    [[nodiscard]] int32_t fps() const { return fps_value_; }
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
    UiRenderer ui_;
    // The bar's scale, chosen so the strip is a readable size on a 720p-per-100%
    // window and grows with the screen: 3x at 648 px tall.
    void draw_inventory(VkExtent2D extent, const VoxelEngine::Inventory& inventory);
    void draw_chat(VkExtent2D extent);
    // Where the inventory panel lands in the frame, in framebuffer pixels and the
    // atlas units-to-pixels scale. The drawing and the cursor hit test share it.
    void panel_geometry(float& x, float& y, float& scale) const;
    // Where a stack's count is pinned: the box corner it sits inside, and its text size in
    // pixels. The game's sizes it from the box, half its side.
    struct CountAt {
        float right = 0.0f;
        float bottom = 0.0f;
        float size = 0.0f;
    };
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
    // The held item's name: when it was last announced, and the slot it was announced for.
    void announce_held(const VoxelEngine::Inventory& inventory);
    int32_t name_slot_ = -1;
    int32_t name_block_ = 0;
    double name_at_ = -1.0e9;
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
    // A notch over a slot: `out` pushes one item to the other range, else pulls one in
    // (`handle_scroll_transfer`). Over a grid cell it moves one item to or from the hand.
    void wheel_move(VoxelEngine::Inventory& inventory, int32_t slot, bool out);
    void wheel_craft(int32_t cell, bool out);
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
    void draw_shatter();
    void draw_reticle_card(VkExtent2D extent);
    void update_compass(double dt);
    void burst_hearts();
    std::string tooltip_text_of(const VoxelEngine::Inventory& inventory) const;
    float compass_yaw_ = 0.0f;
    double compass_since_ = 0.0;
    const char* compass_letter_ = "N";
    bool compass_on_screen_ = false;
    bool compass_printed_ = false;
    std::string tooltip_;
    float pointer_x_ = 0.0f;
    float pointer_y_ = 0.0f;
    bool pointer_known_ = false;
    farlands::ui::shatter::Burst shatter_{};
    bool shatter_reported_ = false;
    bool hearts_burst_ = false;
    int64_t reticle_signature_ = 0;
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
    farlands::ui::icon_throw::Thrower icon_throw_;
    // The spin's own line, once a run: the first piece drawn at an angle says which one.
    bool icon_throw_angle_reported_ = false;

    // The hurt window's amount and the health the beat reads, kept from the calls above.
    float hurt_amount_ = 0.0f;    int32_t health_for_hurt_ = 20;
    // The health the bars last showed, and the blow that took the last of it (the burst's strength).
    
    // The damage shatter's own state: the burst the shards live in (kept apart from the death
    // row's burst in `vk_hud_overlay.cpp`, so one event's strength never mixes with another's),
    // the masks, decoded once, the health the last draw compared against, and the last draw's
    // clock.
    farlands::ui::shatter::Burst hurt_shatter_{};
    HeartMasks heart_masks_{};
    bool heart_masks_asked_ = false;
    // The hotbar's top edge, decoded once for the floor the bursts land on.
    HotbarFloor hotbar_floor_{};
    bool hotbar_floor_asked_ = false;
    // The slot pop's own state: the fraction of `kPopTimeSeconds` still to run per slot (1 at
    // the arrival, decayed by the frame's own dt like `Hotbar::_process`), the last id and
    // count seen so a frame can tell an arrival from a spend the way
    // `Hotbar::needs_redraw_body` does, and the clock the decay was last stepped on.
    std::array<float, VoxelEngine::Inventory::HOTBAR_SIZE> slot_pop_{};
    std::array<int32_t, VoxelEngine::Inventory::HOTBAR_SIZE> last_slot_ids_{};
    std::array<int32_t, VoxelEngine::Inventory::HOTBAR_SIZE> last_slot_counts_{};
    double pop_clock_ = -1.0e9;
    int32_t health_seen_ = -1;
    double hurt_shards_at_ = -1.0;
    double hurt_seconds_ = 0.0;
    // Whether the last frame drew the edge: the change is what prints one line per edge.
    bool hurt_edge_shown_ = false;

    float scale_ = 2.0f;
    int32_t gui_scale_choice_ = -1;
    double fps_counter_interval_ = 0.25;
    bool debug_open_ = false;
    bool debug_key_down_ = false;
    DebugReadings debug_{};
    farlands::ui::debug_mobs::Readings debug_mobs_{};
    farlands::ui::debug_report::Readings debug_report_{};
    bool debug_mobs_on_ = false;
    bool debug_report_on_ = false;
    int32_t fps_frames_ = 0;
    double fps_seconds_ = 0.0;
    int32_t fps_value_ = 0;
    bool dead_ = false;
    bool respawn_requested_ = false;
    bool third_person_toggle_ = false;
    DropRequest drop_request_{};
    bool death_mouse_down_ = false;
    bool death_enter_down_ = false;
    bool death_hover_ = false;
    farlands::ui::Rect respawn_button_rect() const;
    void handle_death_input(Window* window);
    void draw_death_screen(VkExtent2D extent);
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
    // The grid read back through the game's matcher, after any change to a cell: the preview and
    // the take both need the same answer, so it is computed in one place.
    bool refresh_table_result();
    // One press on the table screen, in the coordinates the screen is drawn in.
    bool table_click(float px, float py, bool right);

    bool open_ = false;
    Launcher launcher_;
    // The head's 8x8 texels, and whether the preview is drawn.
    std::array<std::array<uint8_t, 4>, 64> skin_face_{};
    bool skin_face_on_ = false;

    // Escape's own tracking: the edge every frame (see `handle_keys`), and the stack the
    // rule lives in. `kEscapeSlot` is the tracker's slot for it; nothing else uses slot 0.
    static constexpr int32_t kEscapeSlot = 0;
    farlands::ui::KeyEdges escape_edges_;
    farlands::ui::ScreenStack screens_;
    // The cursor in framebuffer pixels, and the slot it is over (-1 for none).
    double mouse_x_ = -1.0;
    double mouse_y_ = -1.0;
    int32_t hover_slot_ = -1;
    bool select_down_ = false;
    bool right_down_ = false;
    // The drag (`handle_drag_action`): 0 none, 1 left, 2 right, plus the shift the press saw.
    // `drag_last_slot_` is the target of the last move, `drag_moves_` counts them.
    int32_t drag_button_ = 0;
    bool drag_shift_ = false;
    int32_t drag_last_slot_ = -1;
    int32_t drag_moves_ = 0;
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
    // presses a button row (V1's Quit) or arms a binding row.
    bool menu_key_down_[6] = {};
    bool menu_enter_down_ = false;
    // Backspace's press edge on the settings page's search field.
    bool menu_backspace_down_ = false;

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
    // The keys the chat box reads, and whether each was held last frame.
    bool chat_key_down_[6] = {};
    bool chat_open_down_ = false;
    bool slash_down_ = false;
    Window* window_ = nullptr;
    // This frame's time on the window's clock, taken once in `handle_keys`: the chat's
    // hold and its caret blink read it, and neither needs a second read of the clock.
    double now_ = 0.0;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_HPP
