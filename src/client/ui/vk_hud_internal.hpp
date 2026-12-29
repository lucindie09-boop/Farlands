#ifndef FARLANDS_VK_HUD_INTERNAL_HPP
#define FARLANDS_VK_HUD_INTERNAL_HPP

// What the HUD's files share: the colours of the text it draws and the atlas numbers the
// inventory panel needs. The hotbar's own geometry stays in vk_hud.cpp, because nothing
// else draws it.
//
// `inline constexpr` rather than a `const` in an anonymous namespace, because three files
// now read these and an internal-linkage copy in each is the thing this tree avoids.

#include "src/client/ui/vk_ui.hpp"
#include "src/client/ui/vk_chat.hpp"
#include "src/client/ui/vk_hud_shatter.hpp"

#include "ui/ui_scale.hpp"

#include "core/inventory.hpp"
#include "ui/inventory_quick_move.hpp"
#include "ui/shatter_motion.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {
struct BlockType;
}

namespace vk1::detail {

// A block's icon as the game renders it (vk_hud_icon.cpp), filling a `size` square at x, y and
// turned `angle` radians about its middle.
void add_iso_icon(UiRenderer& ui, float x, float y, float size, const VoxelEngine::BlockType& type,
                  uint8_t alpha = 255, float angle = 0.0f);

} // namespace vk1::detail

namespace vk1::detail::hud_detail {

// The name's colour, the white of a frame, and a soft black.
inline constexpr UiColour kNameColour{255, 255, 255, 235};
inline constexpr UiColour kFrameColour{255, 255, 255, 220};
inline constexpr UiColour kShadowColour{0, 0, 0, 120};
inline constexpr UiColour kCountColour{255, 255, 255, 255};
// The screens' scrim: 35% black, which both the pack (`inventory_internal.hpp`
// kDimAlpha) and the settings page (`kPanelDimAlpha`) open over the world.
inline constexpr UiColour kDimColour{0, 0, 0, 89};
// The text shadow under a name or a count, `Color(0.09, 0.09, 0.09)`.
inline constexpr UiColour kDropShadowColour{23, 23, 23, 255};

// The inventory panel's own size in its atlas (`assets/textures/gui/inventory.png`).
inline constexpr float kPanelUnitsW = 218.0f;
inline constexpr float kPanelUnitsH = 207.0f;

// The game sizes text in units: a label's `font_size` is its units times the screen's scale, in
// pixels of the em. V1's font atlas is rasterised at 36 px of line height, which is 32.2 px of
// em for munro.ttf, so a draw scale of 1.0 is a 32.2-pixel em. `font_scale(10)` is the draw
// scale of a 10-unit label (the hotbar's name, the compass); multiply it by the screen scale.
inline constexpr float kFontEmPixels = 32.22f;
inline constexpr float font_scale(float units) { return units / kFontEmPixels; }
// The sizes: `hotbar_internal.hpp` kNameFontUnits, `compass_hud.hpp` kFontUnits and
// `fps_counter.cpp` kFontUnits.
inline constexpr float kNameFontUnits = 10.0f;
inline constexpr float kCompassFontUnits = 10.0f;
inline constexpr float kFpsFontUnits = 15.0f;
// The name shows for this long after the selection changes, fading over the last part of it
// (`hotbar_internal.hpp` kNameHold, kNameFade).
inline constexpr double kNameHoldSeconds = 2.5;
inline constexpr double kNameFadeSeconds = 0.5;
// Where the held item's name goes: `HotbarDetail::kNameAboveUnits`, the distance
// from the bar's top edge to the label's baseline.
inline constexpr float kNameAboveUnits = 30.0f;
// The pop a slot's icon plays when something ARRIVES in it (`hotbar_internal.hpp`
// kPopTime, kPopGrow): the icon swells about its centre by `1 + kPopGrow * pop^2` and settles
// back over kPopTime seconds. `slot_pop` is the fraction still to run, 1 at the arrival.
inline constexpr double kPopTimeSeconds = 0.18;
inline constexpr double kPopGrow = 0.22;
// The settings, pause and death screens' buttons and labels (`settings_menu.hpp` kUnitFont), a
// tooltip line (`ui_art.cpp`), the hotbar's stack count (`hotbar_draw.cpp`) and the title's
// own status line (`title_screen_internal.hpp` kFooterUnits).
inline constexpr float kMenuFontUnits = 8.0f;
inline constexpr float kFooterFontUnits = 7.0f;
// The F3 panel's own text size, `debug_screen_internal.hpp` kFontUnits.
inline constexpr float kDebugFontUnits = 8.0f;

// One stack's limit, the number every screen passes to the same click rules.
inline constexpr int32_t kMaxStack = 64;

// Whether a sprite names a real piece of the atlas. A file the atlas could not
// load comes back as a zero-size sprite, which is the one thing a GuiSprite
// cannot say about itself.
[[nodiscard]] inline bool sprite_has_area(const GuiSprite& sprite) {
    return sprite.u1 > sprite.u0 && sprite.v1 > sprite.v0;
}

// A screen slot's id and count: 0..8 is the bar, the rest the pack. Both open screens --
// the pack and the crafting table -- number their 36 slots the same way, so the reads and
// writes live here once (`vk_hud_inventory.cpp` used to keep its own copies).
[[nodiscard]] inline int32_t inv_slot_id(const VoxelEngine::Inventory& inventory,
                                         int32_t slot) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& s =
        slot < hotbar ? inventory.get_hotbar_slot(slot)
                      : inventory.get_inventory_slot(slot - hotbar);
    return s.count > 0 ? static_cast<int32_t>(s.block_id) : 0;
}

[[nodiscard]] inline int32_t inv_slot_count(const VoxelEngine::Inventory& inventory,
                                            int32_t slot) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::InventorySlot& s =
        slot < hotbar ? inventory.get_hotbar_slot(slot)
                      : inventory.get_inventory_slot(slot - hotbar);
    return s.count > 0 ? s.count : 0;
}

inline void inv_store(VoxelEngine::Inventory& inventory, int32_t slot, int32_t id,
                      int32_t count) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const VoxelEngine::BlockID block_id = static_cast<VoxelEngine::BlockID>(id);
    if (slot < hotbar) {
        inventory.set_hotbar_slot(slot, block_id, count);
    } else {
        inventory.set_inventory_slot(slot - hotbar, block_id, count);
    }
}

// `quick_transfer_to_zone`: same-block stacks first, then the first empty slot, in the
// target range. Returns how many items the range took.
[[nodiscard]] inline int32_t inv_zone_add(VoxelEngine::Inventory& inventory, int32_t id,
                                          int32_t want, bool to_hotbar) {
    const int32_t hotbar = VoxelEngine::Inventory::HOTBAR_SIZE;
    const int32_t first = to_hotbar ? 0 : hotbar;
    const int32_t last = to_hotbar ? hotbar : hotbar + VoxelEngine::Inventory::INVENTORY_SIZE;
    int32_t moved = 0;
    int32_t left = want;
    for (int32_t slot = first; slot < last && left > 0; ++slot) {
        const int32_t have = inv_slot_count(inventory, slot);
        if (inv_slot_id(inventory, slot) == id && have < kMaxStack) {
            const int32_t add = left < kMaxStack - have ? left : kMaxStack - have;
            inv_store(inventory, slot, id, have + add);
            moved += add;
            left -= add;
        }
    }
    if (left > 0) {
        for (int32_t slot = first; slot < last && left > 0; ++slot) {
            if (inv_slot_id(inventory, slot) == 0) {
                inv_store(inventory, slot, id, left);
                moved += left;
                left = 0;
            }
        }
    }
    return moved;
}

// `shift_craft_input_to_inventory`'s plan, shared by the 2x2 and the 3x3: a craft cell's
// stack fills the hotbar zone first and then the pack (`quick_transfer_to_zone` twice).
// `moved` is the items the zones took; the caller writes the cell's remainder itself.
[[nodiscard]] inline farlands::ui::quick_move::Plan craft_stack_plan(
    const VoxelEngine::Inventory& inventory, int32_t id, int32_t count) {
    namespace quick_move = farlands::ui::quick_move;
    const auto read = [&inventory](int32_t slot) {
        return quick_move::Stack{inv_slot_id(inventory, slot), inv_slot_count(inventory, slot)};
    };
    quick_move::Plan plan;
    int32_t moved = quick_move::fill(id, count, quick_move::Range::kHotbar, kMaxStack, read,
                                     plan);
    if (moved < count) {
        moved += quick_move::fill(id, count - moved, quick_move::Range::kPack, kMaxStack, read,
                                  plan);
    }
    plan.moved = moved;
    return plan;
}

// The inventory panel's top-left in framebuffer pixels and its atlas scale: 218 x 207 units of
// the panel's own atlas at the screen's scale, centred by `centered_origin` so every slot lands
// on a whole pixel. Draw, hit test and the spend debris's landing boxes
// all read it, which is why it is a free function and not a screen's private.
inline void inventory_panel_geometry(VkExtent2D extent, float gui_scale, float& x, float& y,
                                     float& scale) {
    scale = gui_scale;
    x = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent.width), kPanelUnitsW,
                                                scale);
    y = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent.height), kPanelUnitsH,
                                                scale);
}

// The chat's own four voices, the node's `chat_detail::color_*` values as bytes, and the
// box its input line sits in (black at 55%).
inline constexpr UiColour kChatSystemColour{255, 217, 102, 255};
inline constexpr UiColour kChatPlayerColour{255, 255, 255, 255};
inline constexpr UiColour kChatErrorColour{255, 115, 115, 255};
inline constexpr UiColour kChatSuccessColour{153, 242, 153, 255};
inline constexpr UiColour kChatBoxColour{0, 0, 0, 140};
// The Ctrl+A selection's wash behind the input line's tail.
inline constexpr UiColour kChatSelectionColour{110, 160, 240, 100};

// -----------------------------------------------------------------------------
// The HUD's own state, grouped so vk_hud.hpp stays under the file cap. Each struct is one
// feature's bookkeeping; the names inside are the short forms the cpp files read through the
// Hud member that carries them.
// -----------------------------------------------------------------------------

// One tooltip row with its colour. Tooltips are BBCode -- `[color=#447fff]`
// and friends, `inventory_input.cpp`'s kTooltip* constants -- and every tag they
// use colours a whole line, so a row per line is all the markup V1 needs.
struct TooltipLine {
    std::string text;
    UiColour colour{255, 255, 255, 255};
};

// The F3 screen's numbers, as the driver reads them. The panel's labels and order are
// `ui/debug_screen.hpp`'s; this is only what a run has to put in them.
// The F3 screen's readings (`src/ui/debug_screen.hpp` pins the rows these fill). A negative
// number is one the run does not have and prints as a dash.
struct HudDebugReadings {
    int32_t fps = 0;
    double frame_ms = 0.0;
    // The frame's measured GPU time (timestamp queries), its CPU-side wall
    // time (the loop's own clock, pace sleep excluded) and the share of that
    // wall the host spent blocked on the GPU or the present; negative until
    // measured. cpu_time + gpu_wait + the pace sleep is the frame.
    double gpu_ms = 0.0;
    double cpu_time_ms = -1.0;
    double gpu_wait_ms = -1.0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    int32_t render_distance = 0;
    // Bodies plus dropped piles: the `Entities` row (`goblin` + `dropped_item`).
    int32_t entities = -1;
    std::string biome;
    std::string time;
    std::string version;
    // The body's speed in blocks per second (negative until two samples exist).
    double speed_bps = -1.0;
    // This process's own CPU and GPU share, its working set and the machine's RAM; VRAM is the
    // device's used figure against its memory budget.
    double cpu_percent = -1.0;
    double gpu_percent = -1.0;
    double vram_used_mb = -1.0;
    double vram_total_mb = -1.0;
    double mem_mb = -1.0;
    double mem_total_mb = -1.0;
    // The machine's facts for SPECS: CPU name and core count, GPU adapter and vendor, RAM
    // capacity in MB and the modules' own description (SMBIOS).
    std::string cpu_name;
    int32_t cpu_cores = 0;
    std::string gpu_name;
    std::string gpu_vendor;
    double ram_total_mb = -1.0;
    std::string ram_spec;
};

// One dropped stack, as the frame loop needs it: which block, how many, and the slot
// they left. The HUD clears the slot; the driver spawns the pile, because it owns the
// drops' world body.
struct HudDropRequest {
    bool any = false;
    int32_t block_id = 0;
    int32_t slot = 0;
    int32_t count = 0;
};

// Where a stack's count is pinned: the box corner it sits inside, and its text size in
// pixels, half the box's side.
struct HudCountAt {
    float right = 0.0f;
    float bottom = 0.0f;
    float size = 0.0f;
};

// The chat's clickable spans, recorded as `draw_chat` draws them: the message block's
// rect in framebuffer pixels plus the link the line carries, and the left button's edge.
struct HudChatLinkRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    ChatLink link;
};
struct HudChatLinks {
    std::vector<HudChatLinkRect> rects;
    bool left_down = false;
};

// The slot pop's own state: the fraction of `kPopTimeSeconds` still to run per slot (1 at
// the arrival, decayed by the frame's own dt like `Hotbar::_process`), the last id and
// count seen so a frame can tell an arrival from a spend the way
// `Hotbar::needs_redraw_body` does, and the clock the decay was last stepped on.
struct HudHotbarPop {
    std::array<float, VoxelEngine::Inventory::HOTBAR_SIZE> frac{};
    std::array<int32_t, VoxelEngine::Inventory::HOTBAR_SIZE> ids{};
    std::array<int32_t, VoxelEngine::Inventory::HOTBAR_SIZE> counts{};
    double clock = -1.0e9;
    // `Hotbar::on_item_swapped`'s pair: the slot a swap is about to change and the id it
    // takes, so the next poll takes the change quietly -- no pop, no name (`state_swap_slot_`).
    int32_t quiet_slot = -1;
    int32_t quiet_block = -1;
};

// The spent-stack shatter's own state (`vk_hud_spend.cpp`): the burst every debris shard
// lives in (each carrying its own landing box), the 36 slots' last-seen id and count for
// the empty-transition diff, the hotbar slots a throw just emptied (suppressed, as
// `thrown_out_` is in the game), and the clock the shards were last stepped on.
struct HudSpendShatter {
    farlands::ui::shatter::Burst shards{};
    std::array<int32_t, VoxelEngine::Inventory::HOTBAR_SIZE +
                          VoxelEngine::Inventory::INVENTORY_SIZE>
        seen_ids{};
    std::array<int32_t, VoxelEngine::Inventory::HOTBAR_SIZE +
                          VoxelEngine::Inventory::INVENTORY_SIZE>
        seen_counts{};
    bool seen_valid = false;
    std::array<bool, VoxelEngine::Inventory::HOTBAR_SIZE> thrown{};
    double at = -1.0;
};

// The damage shatter's own state: the burst the shards live in, the masks decoded once,
// the hotbar's floor the bursts land on, the health the last draw compared against, and
// the clocks and flags the hurt window's edge and beat read.
struct HudHurtState {
    farlands::ui::shatter::Burst shatter{};
    HeartMasks masks{};
    bool masks_asked = false;
    HotbarFloor floor{};
    bool floor_asked = false;
    int32_t health_seen = -1;
    double shards_at = -1.0;
    double seconds = 0.0;
    bool edge_shown = false;
};

// The debug keys' own edges and the overlays they toggle: P toggles the report page while
// F3 is up, and B/H with F3 held toggle the chunk lattice and the hitboxes. Each edge is
// tracked every frame, like `debug_key_down_`, so a key held across a screen change cannot
// read as a new press.
struct HudDebugMarks {
    bool p_down = false;
    bool b_down = false;
    bool h_down = false;
    bool borders = false;
    bool hitboxes = false;
};

// The drag (`handle_drag_action`): 0 none, 1 left, 2 right, plus the shift the press saw.
// `last_slot` is the target of the last move, `moves` counts them.
struct HudDragState {
    int32_t button = 0;
    bool shift = false;
    int32_t last_slot = -1;
    int32_t moves = 0;
};

// The press edges the chat box and the menu read: the chat's eleven keys plus open and
// slash, the menu's four arrows plus Enter and Backspace. Each tracks its edge every frame.
struct HudKeyEdges {
    // Eleven: the chat's editing set plus the clipboard letters (vk_hud_keys.cpp).
    std::array<bool, 11> chat{};
    bool chat_open = false;
    bool slash = false;
    std::array<bool, 6> menu{};
    bool menu_enter = false;
    bool menu_backspace = false;
    // The makers' and the lab's fields: Backspace edits, Enter submits the lab's seed.
    bool maker_backspace = false;
    bool maker_enter = false;
};

// The FPS counter's own window: frames and seconds since the last reading, the interval the
// menu sets, and the value the label and the debug screen share.
struct HudFpsCounter {
    double interval = 0.25;
    int32_t frames = 0;
    double seconds = 0.0;
    int32_t value = 0;
};

// The held item's name: when it was last announced, and the slot it was announced for.
struct HudHeldName {
    int32_t slot = -1;
    int32_t block = 0;
    double at = -1.0e9;
};

// The head's 8x8 texels, and whether the preview is drawn (`--skin-preview`).
struct HudSkinPreview {
    std::array<std::array<uint8_t, 4>, 64> face{};
    bool on = false;
};

// The frame loop's one-shot asks and the death screen's own edges: a respawn, a third-person
// toggle and a drop are each read once and cleared; the death row's mouse and Enter edges and
// hover are the button's own input.
struct HudFrameRequests {
    bool respawn = false;
    bool third_person = false;
    HudDropRequest drop{};
    bool death_mouse_down = false;
    bool death_enter_down = false;
    bool death_hover = false;
};

// The pointer's framebuffer position and whether it is known this frame, the window-cursor
// position the UI reads it through, the hovered slot and the two buttons' held state, and
// the reticle card's last signature. The hurt bookkeeping stays in `HudHurtState`.
struct HudPointer {
    float x = 0.0f;
    float y = 0.0f;
    bool known = false;
    int64_t reticle_signature = 0;
    double cursor_x = -1.0;
    double cursor_y = -1.0;
    int32_t hover_slot = -1;
    bool select_down = false;
    bool right_down = false;
};

// The wand menu's hit boxes for the frame being drawn: the two tabs, the close button and
// the cards of whichever page is up. Recorded by `draw_wand_menu`, read by `wand_pointer`,
// the same hand-off the chat's link rects use.
struct HudWandCard {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    int32_t kind = 0;   // 0 tools tab, 1 schematics tab, 2 close, 3 function card, 4 file card
    int32_t index = 0;  // the function's or file's place in its list
};

// The wand menu's card label for a `paste_files` path: the file's own name without its
// folder or extension, the rule of `SchematicFiles::display_name` on V1's path form.
inline std::string wand_file_label(const std::string& path) {
    std::string base = path.substr(path.find_last_of('/') == std::string::npos
                                       ? 0
                                       : path.find_last_of('/') + 1);
    const size_t dot = base.rfind('.');
    return dot == std::string::npos || dot == 0 ? base : base.substr(0, dot);
}

// The wand's build menu (`wand_menu.cpp`'s two pages): which page is up, the build file the
// tools page's card chose, and the card grid's scroll. `open` is the screen flag the stack
// and `screen_open` read; the file itself lives in `WandTool`, which the choose writes.
struct HudWandMenu {
    bool open = false;
    std::string page = "tools";
    std::string file;
    std::string file_label;
    int32_t planned = 0;
    // The schematics page's listing and whether it is fresh: `paste_files` is a directory
    // read, so the draw fills it once per page entry and the pointer reads the same list.
    std::vector<std::string> files;
    bool files_listed = false;
    std::vector<HudWandCard> cards;
    int32_t hover = -1;
    bool left_down = false;
    float scroll = 0.0f;
};

} // namespace vk1::detail::hud_detail

#endif // FARLANDS_VK_HUD_INTERNAL_HPP
