#ifndef FARLANDS_VK_HUD_HPP
#define FARLANDS_VK_HUD_HPP

// -----------------------------------------------------------------------------
// The HUD: the hotbar, its items, the selection and the selected item's name --
// and the routing. The screens that open over the bar are their own classes now:
// `HudScreens` (`vk_hud_screens.hpp`) owns the pack, the craft grids and the
// table; `HudChatPanel` (`vk_hud_chat_panel.hpp`) draws the log and its links;
// `HudEffects` (`vk_hud_effects.hpp`) owns the overlays, the hurt and spend
// debris, the debug screen, the FPS counter and the death sheet. `Hud` keeps
// the renderer, the hotbar and the vitals, takes the input and sets the draw
// order in `frame`.
//
// The geometry: `assets/textures/gui/hotbar.png` is nine 20-unit cells with a
// one-unit border (182 = 2 + 9 * 20), and an icon is `ui/block_icon_art.hpp`'s `icon_box` drawn
// as the shared three-face render (vk_hud_icon.cpp). The slots come from `core/inventory.hpp`,
// and the name over the bar is `ui/item_names.hpp`'s: nothing here decides either.
// -----------------------------------------------------------------------------

#include "src/client/makers/vk_block_maker.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_hud_screens.hpp"
#include "src/client/ui/vk_hud_chat_panel.hpp"
#include "src/client/ui/vk_hud_effects.hpp"
#include "src/client/makers/vk_liquid_screen.hpp"
#include "src/client/makers/vk_skin_maker.hpp"
#include "src/client/ui/vk_tools_screen.hpp"
#include "src/client/ui/vk_chat.hpp"
#include "src/client/ui/vk_launcher.hpp"
#include "src/client/ui/vk_menu.hpp"
#include "src/client/base/vk_actions.hpp"
#include "src/client/ui/vk_ui.hpp"

#include "ui/screen_stack.hpp"
#include "ui/vitals_bar.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {
class BlockEditor;
class ChunkMap;
}

namespace VoxelEngine {
class ItemDrops;
struct MobBody;
class MobSim;
class MobTarget;
class MobSpawner;
struct ItemDrop;
} // namespace VoxelEngine

namespace vk1 {

class Context;
class Window;

namespace detail {
using VoxelEngine::ItemDrops;
using VoxelEngine::MobBody;
using VoxelEngine::MobSim;
using VoxelEngine::MobTarget;
using VoxelEngine::MobSpawner;
using VoxelEngine::ItemDrop;


// The tooltip row and the grouped state structs live in vk_hud_internal.hpp at the cap.
using hud_detail::TooltipLine;

// `v1_probes`' `--ui-rules-demo`: the compass, tooltip, curtain, shatter, reticle and
// title-wind rules printed with no window (`src/client/probes/vk_ui_rules_demo.cpp`).
int run_ui_rules_demo();

class ScenePasses;


class Hud {
public:
    Hud();
    bool create(Context& context, VkDescriptorSetLayout block_layout, const char* shader_dir);
    void destroy();

    // Opens the frame's quad batch and publishes the extent and GUI scale the rows are laid
    // out with; called once before `draw_vitals` and `frame`, which share the batch.
    void begin_frame(VkExtent2D extent);
    // Builds the frame's quads in the HUD's own order: the hurt edge under the bar, the
    // chat, the title, the hotbar and the held name, the screens that dim it, the menu,
    // and the overlays last.
    void frame(VkExtent2D extent, const VoxelEngine::Inventory& inventory);
    // The item drops' billboards, in this frame's batch (vk_hud_items.cpp). A drop is a quad
    // of the block atlas, so it belongs in the one UI draw rather than a second pipeline.
    void draw_drops(const ItemDrops& drops, VkExtent2D extent, const float view_projection[16],
                    const VoxelEngine::ChunkMap* world);
    // The health and breath rows on the bar, laid out by `ui/vitals_bar.hpp`; 0 half-hearts
    // gets the death screen instead: a dim sheet and one line.
    void draw_vitals(VkExtent2D extent, int32_t half_hearts, int32_t air_ticks,
                     int32_t max_air);

    void draw(VkCommandBuffer cmd, VkDescriptorSet block_set);

    // `--skin-preview`: the skin's head, front face, at the window's top-left.
    void set_skin_face(std::array<std::array<uint8_t, 4>, 64> face) {
        skin_.face = face;
        skin_.on = true;
    }
    [[nodiscard]] bool skin_preview_on() const { return skin_.on; }

    // The inventory screen's player view: the body skin's image, set per frame, never owned.
    void set_inventory_preview(const farlands::skin::Image* image) { preview_skin_ = image; }

    // The digits 1..9 pick a hotbar slot on the press edge, and `held_block` follows it. The
    // gameplay keys go through the action map; the digits, Escape and the menu's stay fixed.
    void handle_keys(Window* window, VoxelEngine::Inventory& inventory, int& held_block);

    // One typed character from the window's text callback: the settings page's search takes
    // it as its needle; the chat box takes every other one, the only other screen that types.
    void on_text(uint32_t codepoint);

    // The action map the frame loop polls once a frame; the menu draws its binding names.
    [[nodiscard]] ActionMap& input() { return input_; }
    [[nodiscard]] const ActionMap& input() const { return input_; }
    // Startup: point the menu at the map, read `user://v1_controls.cfg`, apply `--bind` as one set.
    void startup_controls(const std::vector<std::string>& overrides,
                          const std::vector<std::string>& held_keys);
    // fly_toggle's press edge flips body-or-camera; false while a binding row is armed.
    [[nodiscard]] bool take_fly_toggle() const;

    // A bar with a few blocks seeded, so icons, counts and selection have something on screen.
    static void seed(VoxelEngine::Inventory& inventory);

    [[nodiscard]] bool inventory_open() const { return screens_.inventory_open(); }
    // Whether anything that takes the cursor is up -- one answer, so capture cannot misorder.
    [[nodiscard]] bool screen_open() const {
        return screens_.inventory_open() || screens_.table_open() ||
               screens_.campfire_open() || menu_.is_open() ||
               chat_.is_open() || launcher_.active() || fx_.is_dead() || maker_open() ||
               wand_.open;
    }
    // A text field owns the keyboard: the chat box, the menu's search row or
    // the launcher's friends field. While one is up the frame loop suppresses
    // action press edges, so typing a letter bound to an action (F = fly)
    // types the letter instead of firing it.
    [[nodiscard]] bool text_input_active() const {
        return chat_.is_open() ||
               (menu_.is_open() && menu_.search_focused()) ||
               launcher_.text_focused();
    }
    // The Tools page and its makers take the pointer and stop the world's keys, like pause.
    [[nodiscard]] bool maker_open() const {
        return tools_screen().is_open() || block_maker().is_open() ||
               skin_maker().is_open() || liquid_lab_screen().is_open();
    }
    // The title is up: no chat line or held block over it.
    [[nodiscard]] bool title_up() const { return launcher_.active(); }
    // The title screen lives here: the HUD owns the batch, pointer and screens; the driver
    // decides what its actions mean. The F12 pose adjuster's state is the viewmodel's.
    void set_viewmodel(class Viewmodel* viewmodel) { viewmodel_ = viewmodel; }
    void handle_pose_keys(Window* window);
    void draw_pose_tune(VkExtent2D extent);

    // The wand's build menu: `vk_hud_wand.cpp` draws it, its input file takes the pointer.
    void toggle_wand_menu();
    void close_wand_menu();
    [[nodiscard]] bool wand_menu_open() const { return wand_.open; }
    void draw_wand_menu(VkExtent2D extent);
    void wand_pointer(Window* window, float px, float py, double wheel_notches);
    // F3's press edge (`HudEffects::handle_debug_key`); the driver calls it once a frame.
    void handle_debug_key(Window* window) { fx_.handle_debug_key(window); }

    [[nodiscard]] Launcher& launcher() { return launcher_; }
    [[nodiscard]] ChatBox& chat() { return chat_; }
    [[nodiscard]] Menu& menu() { return menu_; }
    // Open the screens a run asked for on its command line: a shot cannot press a key, and
    // these four are the ones with a flag behind them. `maker` opens one Tools screen on the
    // first frame: 1 block maker, 2 skin maker, 3 liquid lab, 4 the page itself.
    void startup_screens(bool inventory, bool chat, bool menu, bool table, int32_t columns,
                         bool pause = false, int32_t maker = 0);
    // The crafting table's 3x3 screen (`HudScreens::open_table`).
    bool open_table() { return screens_.open_table(); }
    // The campfire's screen at a world position (`HudScreens::open_campfire`),
    // and the per-frame tick that burns every fire and writes the lit block
    // swap. The world loop calls both; the HUD owns the fires' contents.
    void open_campfire(int32_t x, int32_t y, int32_t z) {
        screens_.open_campfire(x, y, z);
    }
    void tick_campfires(float dt, VoxelEngine::BlockEditor& editor) {
        screens_.tick_campfires(dt, editor);
    }

    // GUI scale choice from General > GUI Scale (0..3 -> 1x..4x, -1 = window auto).
    void set_gui_scale_choice(int32_t choice);
    [[nodiscard]] int32_t gui_scale_choice() const { return gui_scale_choice_; }
    void set_fps_counter_interval(double seconds) { fx_.set_fps_counter_interval(seconds); }
    [[nodiscard]] double fps_counter_interval() const { return fx_.fps_counter_interval(); }

    // Death screen / Respawn button handshake (`HudEffects`): when `dead` is true, the cursor
    // is unlocked and clicking Respawn (or pressing Enter) sets the respawn request once.
    void set_dead(bool dead) { fx_.set_dead(dead); }
    [[nodiscard]] bool is_dead() const { return fx_.is_dead(); }
    [[nodiscard]] bool take_respawn_requested() { return fx_.take_respawn_requested(); }
    // One dropped stack, as the frame loop needs it: which block, how many, and the slot
    // they left. The HUD clears the slot; the driver spawns the pile, because it owns the
    // drops' world body. Both are one-shot: read once a frame, cleared by the read.
    using DropRequest = hud_detail::HudDropRequest;
    [[nodiscard]] DropRequest take_drop_request();
    [[nodiscard]] bool take_third_person_toggle();
    // The hurt overlay: the driver hands in the hurt window's amount, 0..1, once a frame.
    void set_hurt(float amount) { fx_.set_hurt(amount); }
    [[nodiscard]] float hurt_amount() const { return fx_.hurt_amount(); }

    // The icon a dropped stack leaves behind (`HudEffects::throw_icon`).
    void throw_icon(int32_t block_id, float cx, float cy, float size) {
        fx_.throw_icon(block_id, cx, cy, size);
    }

    // The compass: the camera's yaw this frame (`HudEffects`).
    void set_compass_yaw(float radians) { fx_.set_compass_yaw(radians); }
    [[nodiscard]] const char* compass_letter() const { return fx_.compass_letter(); }
    // The tooltip's text for this frame: the hovered row's, or empty. The box and its place
    // beside the pointer are `ui/tooltip_box.hpp`'s. A plain string is one white row.
    void set_tooltip(const std::string& text) { fx_.set_tooltip(text); }

    // The F3 screen's numbers, as the driver reads them (`HudEffects`).
    using DebugReadings = hud_detail::HudDebugReadings;
    void set_debug_screen(bool open) { fx_.set_debug_screen(open); }
    [[nodiscard]] bool debug_open() const { return fx_.debug_open(); }
    void set_debug_readings(const DebugReadings& readings) { fx_.set_debug_readings(readings); }
    void set_debug_mobs(const farlands::ui::debug_mobs::Readings& readings) {
        fx_.set_debug_mobs(readings);
    }
    void set_debug_report(const farlands::ui::debug_report::Readings& readings) {
        fx_.set_debug_report(readings);
    }
    [[nodiscard]] bool debug_report_page() const { return fx_.debug_report_page(); }
    void set_debug_marks(bool borders, bool hitboxes) {
        fx_.set_debug_marks(borders, hitboxes);
    }
    [[nodiscard]] bool debug_marks_borders() const { return fx_.debug_marks_borders(); }
    [[nodiscard]] bool debug_marks_hitboxes() const { return fx_.debug_marks_hitboxes(); }
    // The FPS counter's window: frames and seconds since the last reading, once a frame.
    void frame_tick(double dt) { fx_.frame_tick(dt); }
    [[nodiscard]] int32_t fps() const { return fx_.fps(); }

    // The window the HUD reads: its keys, cursor and clock, stamped on startup screens too.
    void attach_window(Window* window);
    void set_inventory_open(bool open) { screens_.set_inventory_open(open); }
    // A slot's swap is coming, so the next poll takes the id
    // change quietly -- no pop, no name (`pop_.quiet_slot`, `vk_hud_inventory.cpp`).
    void note_slot_swap(int32_t slot, int32_t block) {
        pop_.quiet_slot = slot;
        pop_.quiet_block = block;
    }
    // `v1_probes`' `--shift-demo` drives the screens' shift rule through the same surface a
    // pointer uses (`HudScreens::shift_move`).
    int32_t shift_move(VoxelEngine::Inventory& inventory, int32_t slot, int& held_block) {
        return screens_.shift_move(inventory, slot, held_block);
    }

    [[nodiscard]] uint32_t quad_count() const { return ui_.quad_count(); }
    [[nodiscard]] bool font_ready() const { return ui_.font_ready(); }

private:
    // The three screen/effect classes borrow the HUD's batch, scale, extent, clock and
    // pointer, so they are friends: the state they own moved, the frame context did not.
    friend class HudScreens;
    friend class HudChatPanel;
    friend class HudEffects;
    // The count's corner box, named as the members always called it (`hud_detail::HudCountAt`).
    using CountAt = hud_detail::HudCountAt;
    UiRenderer ui_;
    HudScreens screens_;
    HudChatPanel chat_panel_;
    HudEffects fx_;

    // The hotbar strip's top left: everything that sits on the bar reads it from here.
    void hotbar_origin(float& x, float& y) const;
    // One slot's icon and count, in a box the caller has already placed. With no `count_at`
    // the count takes the box's own corner and half its side.
    void draw_slot_contents(const VoxelEngine::InventorySlot& item, float x, float y,
                            float side, float icon_scale, const CountAt* count_at = nullptr,
                            float pop = 0.0f);
    // The same for a crafting cell or the stack in the hand.
    void draw_stack(const farlands::ui::craft_cells::Stack& stack, float x, float y, float side,
                    float icon_scale, const CountAt* count_at = nullptr);
    // The slot diff run every frame: an arrival pops
    // the slot's icon, and a restock of the selected slot says its name again.
    void note_hotbar_slots(const VoxelEngine::Inventory& inventory);
    // The held item's name: when it was last announced, and the slot it was announced for
    // (`hud_detail::HudHeldName`).
    void announce_held(const VoxelEngine::Inventory& inventory);
    hud_detail::HudHeldName held_name_{};
    // Takes `whole` or one item out of a slot (0..8 is the bar, the rest the pack).
    void request_drop(VoxelEngine::Inventory& inventory, int32_t slot, bool whole);

    float scale_ = 2.0f;
    int32_t gui_scale_choice_ = -1;
    // The slot pop's own state: `hud_detail::HudHotbarPop` -- the hotbar's, so it stays here.
    hud_detail::HudHotbarPop pop_{};
    // `--skin-preview`'s face and flag: `hud_detail::HudSkinPreview`.
    hud_detail::HudSkinPreview skin_{};
    VkExtent2D extent_{};
    const farlands::skin::Image* preview_skin_ = nullptr;  // the inventory's player view
    Launcher launcher_;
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
    // The wand's build menu state (`hud_detail::HudWandMenu`); the public methods are above.
    hud_detail::HudWandMenu wand_{};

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

    // `handle_keys`' blocks (`vk_hud_keys.cpp`), called in the order the checks always ran:
    // a true from the three that can end the frame is the inline `return` they replaced.
    bool handle_dead_and_title(Window* window);
    void handle_curtain_skip(Window* window, bool any_press);
    void handle_escape_stack(bool escape_press);
    bool handle_maker_input(Window* window, double wheel_notches);
    bool handle_chat_keys(Window* window, VoxelEngine::Inventory& inventory);
    void handle_world_keys(Window* window, VoxelEngine::Inventory& inventory, int& held_block,
                           double wheel_notches);
    void handle_menu_keys(Window* window);
    void handle_menu_buttons(Window* window);
    void handle_inventory_toggle();
    void handle_pointer(Window* window, VoxelEngine::Inventory& inventory, int& held_block,
                        double wheel_notches);

    // Escape's own tracking: the edge every frame (see `handle_keys`), and the stack the
    // rule lives in. `kEscapeSlot` is the tracker's slot for it; nothing else uses slot 0.
    static constexpr int32_t kEscapeSlot = 0;
    farlands::ui::KeyEdges escape_edges_;
    farlands::ui::ScreenStack screen_stack_;
    // The one-shot asks the frame loop reads: a third-person toggle and a drop, each read
    // once and cleared. The death screen's edges and the respawn flag live with it.
    hud_detail::HudFrameRequests requests_{};
    Window* window_ = nullptr;
    // This frame's time on the window's clock, taken once in `handle_keys`: the chat's
    // hold and its caret blink read it, and neither needs a second read of the clock.
    double now_ = 0.0;
    // The pointer's framebuffer position and button edges every screen reads: `hud_detail::HudPointer`.
    hud_detail::HudPointer pointer_{};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_HUD_HPP
