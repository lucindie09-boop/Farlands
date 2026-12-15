// The HUD. See vk_hud.hpp for the geometry it borrows and what it does not decide.
//
// This file is the hotbar and the keys that drive the whole HUD; the inventory screen is
// vk_hud_inventory.cpp, the chat box's drawing is vk_hud_chat.cpp, and the colours and
// numbers the three share are vk_hud_internal.hpp.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_actions.hpp"

#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_icon_art.hpp"
#include "tools/vk/vk_overlay_marks.hpp"
#include "tools/vk/vk_skin.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/item_names.hpp"
#include "ui/ui_scale.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace vk1 {
namespace detail {

namespace {

using namespace hud_detail;

// hotbar.png's own numbers, in its texture units: a one-unit border around nine
// 20-unit cells.
constexpr float kCell = 20.0f;
constexpr float kBorder = 1.0f;
constexpr float kStripHeight = 22.0f;
constexpr int32_t kSlots = VoxelEngine::Inventory::HOTBAR_SIZE;
// The strip's width in the same units, 182: what `centered_origin` and `edge_origin` are
// asked for, because the game places the panel by its texture's size.
constexpr float kStripUnitsW = kBorder * 2.0f + kCell * static_cast<float>(kSlots);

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
    // The spent-stack shatter's icon pixels decode the same layer walk once, here at boot
    // rather than in the middle of the first craft.
    icon_art::ensure_loaded();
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

void Hud::startup_screens(bool inventory, bool chat, bool menu, bool table, int32_t columns,
                          bool pause, int32_t maker) {
    // The menu's render distance starts at the run's own, so the screen tells the truth
    // about the frame the player is looking at.
    if (columns > 0) {
        // The game's own General > Render Distance row, by the key the table gives it
        // (`render`/`distance` in settings.cfg): the run's `--chunks` is that row's value.
        menu_.set_number("distance", static_cast<double>(columns));
    }
    set_inventory_open(inventory);
    if (chat) {
        chat_demo();
    }
    if (menu) {
        menu_.open();
    }
    if (pause) {
        menu_.open_pause();
    }
    if (table && open_table()) {
        set_inventory_open(false);
    }
    // The Tools page and the three makers, from the command line: a shot has no pointer to open
    // them with, and the pause column is a click away only for a person.
    switch (maker) {
        case 1: block_gallery().open(); break;
        case 2: skin_maker().open(); break;
        case 3: liquid_lab_screen().open(); break;
        case 4: tools_screen().open(); break;
        default: break;
    }
}

void Hud::frame(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    extent_ = extent;
    // A tooltip belongs to the frame that fills it: the pack's slot or the menu's row. Nothing
    // hovered this frame means no box, so a tooltip cannot stay on screen after its screen, its
    // row or the pointer has gone.
    tooltip_.clear();
    // One rule for every panel (`ui/ui_scale.hpp`), the game's: a whole number of pixels per
    // unit from the General page's GUI Scale choice, whatever the window's size. Worked out
    // first, because the title and the menu are laid out with it.
    scale_ = farlands::ui::ui_scale::screen_scale(gui_scale_choice_);
    // The title's own layout, in the units its hit test takes. Set before it draws, so the
    // first frame is laid out for the window that is actually open.
    launcher_.set_scale(scale_);
    launcher_.set_extent(extent);
    ui_.begin(extent);
    // The reticle's pixels, built before this frame by vk_overlay_marks: over the world, under
    // every screen the rest of this function draws -- the order the game's canvas keeps.
    flush_crosshair_marks(ui_);
    // The hurt edge sits under everything the HUD says: a hit tints the frame, it does not
    // hide the bar.
    if (!screen_open()) {
        draw_hurt(extent);
    }
    announce_held(inventory);
    note_hotbar_slots(inventory);
    track_slot_spends(inventory);

    if (skin_.on) {
        detail::draw_skin_face(ui_, skin_.face, scale_);
    }

    if (table_open_) {
        draw_table(extent, inventory);
    }
    // The log is the world's too: a menu, a death sheet or the title over the frame is the
    // thing being read, and a line of chat under it would be neither. The title is the whole
    // screen, and the game's title has no chat line across its rows.
    if (!dead_ && !title_up()) {
        draw_chat(extent);
    }
    // The title, when it is up, is the whole screen: no hotbar, no name over it. The cover it
    // leaves behind after PLAY draws on its own, so the frame that closes the title still has
    // the page to reveal through.
    if (launcher_.active() || launcher_.cover() > 0.0f) {
        launcher_.draw(ui_);
        if (launcher_.active()) return;
    }
    // A menu or the death sheet replaces the HUD: the bar and the name belong to the frame
    // the player is driving, and one of those screens is what is being read instead.
    if (dead_) {
        return;
    }

    // The Tools page and its makers are the whole screen: the bar, the hearts and the held
    // item's name belong to the frame the player is driving, and a maker's panel reaches down
    // over the bar.
    if (maker_open()) {
        draw_fps_counter(extent);
        draw_overlays(extent);
        return;
    }

    const float strip_width = kStripUnitsW * scale_;
    const float strip_height = kStripHeight * scale_;
    float strip_x = 0.0f;
    float strip_y = 0.0f;
    hotbar_origin(strip_x, strip_y);

    // The bar itself: the game's own atlas, one quad.
    ui_.add_hotbar(strip_x, strip_y, strip_width, strip_height);
    for (int32_t slot = 0; slot < kSlots; ++slot) {
        const float cell_x = strip_x + (kBorder + kCell * static_cast<float>(slot)) * scale_;
        const float cell_y = strip_y + kBorder * scale_;
        const float cell_side = kCell * scale_;
        // The 16-unit fill inside the cell: where the lit slot, the icon and the count sit.
        const float fill_x = cell_x + 2.0f * scale_;
        const float fill_y = cell_y + 2.0f * scale_;
        const float fill_side = 16.0f * scale_;

        // The selected slot is its own art with the fill lit, under the icon.
        const GuiSprite& lit = ui_.art_slot_selected();
        if (slot == inventory.get_selected_slot()) {
            ui_.add_gui(fill_x, fill_y, fill_side, fill_side, lit.u0, lit.v0, lit.u1, lit.v1,
                        UiColour{});
        }
        const CountAt count{fill_x + fill_side, fill_y + fill_side, fill_side * 0.5f};
        draw_slot_contents(inventory.get_hotbar_slot(slot), cell_x, cell_y, cell_side, scale_,
                           &count, pop_.frac[static_cast<size_t>(slot)]);
    }

    // A thrown stack's icon leaves the slot as one piece and falls past the bar.
    draw_icon_throw();

    // The held item's name, centred above the bar for a moment after it changes.
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const VoxelEngine::BlockID selected = inventory.get_selected_block();
    const double remaining = hud_detail::kNameHoldSeconds - (now_ - held_name_.at);
    const double fade = std::clamp(remaining / hud_detail::kNameFadeSeconds, 0.0, 1.0);
    // No name while a screen is open: the panel reaches down to the bar, and the two
    // lines would sit on top of each other.
    if (selected != VoxelEngine::BlockIDs::AIR && !open_ && !menu_.is_open() && fade > 0.0) {
        // An item id is not a block index: its name comes from its own registry.
        std::string name;
        if (VoxelEngine::ItemRegistry::get_instance().is_item(selected)) {
            const char* raw = VoxelEngine::ItemRegistry::get_instance().get_item_name(selected);
            name = VoxelEngine::name_for(static_cast<int32_t>(selected), raw != nullptr ? raw : "", {});
        } else {
            const VoxelEngine::BlockType& type = registry.get_block(selected);
            name = VoxelEngine::name_for(
                static_cast<int32_t>(selected), type.name != nullptr ? type.name : "", {});
        }
        if (!name.empty()) {
            const float text_scale = scale_ * hud_detail::font_scale(hud_detail::kNameFontUnits);
            const float width = static_cast<float>(
                detail::text_width(ui_.font(), name.c_str())) * text_scale;
            const float text_x = std::floor(strip_x + (strip_width - width) * 0.5f);
            // `HotbarDetail::kNameAboveUnits`: the game draws the name's BASELINE 30 units
            // above the bar's top edge, and the two ascents cancel here -- the atlas's
            // ascent at the 10-unit draw size is 9.07 units, the game's font ascent 9.05 --
            // so the line's top lands on the same 30 units.
            const float text_y = strip_y - hud_detail::kNameAboveUnits * scale_;
            const float offset = std::max(1.0f, scale_);
            UiColour shadow = hud_detail::kDropShadowColour;
            UiColour ink{255, 255, 255, 255};
            shadow.a = static_cast<uint8_t>(fade * 255.0);
            ink.a = shadow.a;
            ui_.add_text(text_x + offset, text_y + offset, name, shadow, text_scale);
            ui_.add_text(text_x, text_y, name, ink, text_scale);
        }
    }

    // The debug screen replaces the small counter: one readout at a time, like the game's own.
    if (debug_open_) {
        draw_debug_panel(extent);
    } else {
        draw_fps_counter(extent);
    }
    // The pack's screen draws here, after the bar, the name and the counter it dims: the game's
    // inventory node comes after the HUD's own children, so its scrim, vignette and shadow lie
    // over them. Its tooltip follows with the overlays, over the panel.
    if (open_) {
        draw_inventory(extent, inventory);
        tooltip_ = tooltip_lines_of(inventory);
    }
    // The wand's build menu draws over the world and under the pause column.
    if (wand_.open) draw_wand_menu(extent);
    // The menu comes last, over the bars: the game keeps its FPS counter, chat, hotbar and
    // hearts under the page, and its dim is on top of them, so they show through it.
    if (menu_.is_open()) {
        menu_.begin(extent, scale_);
        menu_.draw(ui_, extent, scale_);
        // The row under the pointer, in the game's own `Label: value` shape.
        const std::string row_tip = menu_.hovered_tooltip();
        if (!row_tip.empty()) {
            tooltip_ = {TooltipLine{std::move(row_tip), {255, 255, 255, 255}}};
        }
    }
    // The brief-40 overlays go over everything the bars say: the compass letter, a hovered
    // slot's or row's tooltip, the shattered hearts, the spend debris and the reticle card
    // on the Gui page.
    draw_spend_shards();
    draw_overlays(extent);
}

void Hud::draw_vitals(int32_t half_hearts, int32_t air_ticks, int32_t max_air) {
    // The beat's own health: the last bars drawn are what the edge reads.
    health_for_hurt_ = half_hearts;
    // The death screen replaces the bars rather than sitting over them: a body at zero
    // health has no hearts to show, and the sheet, the line and the button are the screen.
    if (half_hearts <= 0) {
        draw_death_screen(extent_);
        return;
    }
    // A screen over the world hides the bars with the rest of the HUD, the title included:
    // they belong to the frame the player is driving, and the screen is what is being read.
    // The death sheet is the exception, and it returned above.
    if (screen_open()) {
        return;
    }
    const float strip_width = kStripUnitsW * scale_;
    float strip_x = 0.0f;
    float strip_y = 0.0f;
    hotbar_origin(strip_x, strip_y);
    // The rows sit on one baseline two units above the bar, on the bar's own art grid: a 9-texel
    // sprite on an 8-texel pitch, so neighbours share their outline column.
    const float size = static_cast<float>(farlands::ui::vitals::kSpriteTexels) * scale_;
    const float pitch = static_cast<float>(farlands::ui::vitals::kSpritePitchTexels) * scale_;
    const float row_y =
        strip_y - static_cast<float>(farlands::ui::vitals::kGapAboveHotbar +
                                     farlands::ui::vitals::kSpriteTexels) * scale_;
    for (int32_t index = 0; index < farlands::ui::vitals::kHeartCount; ++index) {
        const int32_t state = static_cast<int32_t>(
            farlands::ui::vitals::heart_state(half_hearts, index));
        ui_.add_heart(strip_x + pitch * static_cast<float>(index), row_y, size, state);
    }
    // The breath row is right-aligned to the bar's far edge, and only while the breath is not
    // full: a player on dry land shows no bubbles at all.
    if (farlands::ui::vitals::air_visible(air_ticks, max_air)) {
        // Left to right from the row's own start (`Airbar::bubble_origin`), so it empties
        // from the right.
        const float row_width =
            pitch * static_cast<float>(farlands::ui::vitals::kBubbleCount - 1) + size;
        for (int32_t index = 0; index < farlands::ui::vitals::kBubbleCount; ++index) {
            const float x = strip_x + strip_width - row_width + pitch * static_cast<float>(index);
            ui_.add_bubble(x, row_y, size,
                           farlands::ui::vitals::bubble_filled(air_ticks, max_air, index));
        }
    }
}

void Hud::hotbar_origin(float& x, float& y) const {
    // Centred on the scale grid, then flush with the bottom edge (`edge_origin` with inset 0).
    // Both are whole units, so the bar and its slots sit on the screen's pixels at any size.
    x = farlands::ui::ui_scale::centered_origin(static_cast<float>(extent_.width), kStripUnitsW,
                                                scale_);
    y = farlands::ui::ui_scale::edge_origin(static_cast<float>(extent_.height), kStripHeight,
                                            0.0f, scale_);
}

void Hud::announce_held(const VoxelEngine::Inventory& inventory) {
    // The game's rule (`Hotbar::needs_redraw_body`): a new selection says its name, and so does
    // something different arriving in the selected slot. The slot the run starts on does not
    // introduce itself.
    const int32_t slot = inventory.get_selected_slot();
    const auto block = static_cast<int32_t>(inventory.get_selected_block());
    if (held_name_.slot >= 0 && (slot != held_name_.slot || block != held_name_.block)) {
        held_name_.at = now_;
    }
    held_name_.slot = slot;
    held_name_.block = block;
}

void Hud::note_hotbar_slots(const VoxelEngine::Inventory& inventory) {
    // `Hotbar::_process`'s own decay: the pop is a fraction that counts down over
    // kPopTimeSeconds, stepped by the frame's dt on the window's clock.
    const bool first = pop_.clock < -1e8;
    const double dt = first ? 0.0 : now_ - pop_.clock;
    pop_.clock = now_;
    for (float& pop : pop_.frac) {
        if (pop > 0.0f) {
            pop = static_cast<float>(
                std::max(0.0, static_cast<double>(pop) - dt / hud_detail::kPopTimeSeconds));
        }
    }
    // `Hotbar::needs_redraw_body`'s diff: more of a stack than there was is an ARRIVAL, which
    // pops the icon; the selected slot's restock says its name again. The first look at the
    // bar is a seed, not an arrival -- a loaded inventory does not introduce itself.
    const int32_t selected = inventory.get_selected_slot();
    for (int32_t i = 0; i < VoxelEngine::Inventory::HOTBAR_SIZE; ++i) {
        const VoxelEngine::InventorySlot& slot = inventory.get_hotbar_slot(i);
        const int32_t id = static_cast<int32_t>(slot.block_id);
        const int32_t count = slot.count;
        if (id == pop_.ids[static_cast<size_t>(i)] &&
            count == pop_.counts[static_cast<size_t>(i)]) {
            continue;
        }
        if (!first) {
            if (count > pop_.counts[static_cast<size_t>(i)] &&
                pop_.counts[static_cast<size_t>(i)] >= 0) {
                pop_.frac[static_cast<size_t>(i)] = 1.0f;
            }
            if (i == selected && pop_.counts[static_cast<size_t>(i)] >= 0 && count > 0 &&
                (id != pop_.ids[static_cast<size_t>(i)] ||
                 pop_.counts[static_cast<size_t>(i)] <= 0)) {
                held_name_.at = now_;
            }
        }
        pop_.ids[static_cast<size_t>(i)] = id;
        pop_.counts[static_cast<size_t>(i)] = count;
    }
}

void Hud::apply_hotbar_floor(farlands::ui::shatter::Burst& burst, float strip_x,
                             float strip_y) {
    if (!hurt_.floor_asked) {
        hurt_.floor_asked = true;
        (void)load_hotbar_floor(hurt_.floor);
    }
    if (hurt_.floor.columns > 0) {
        // The game's `UIShatterSurface::from_top_edge`: the art's own top edge per column,
        // placed where the bar was drawn. The hotbar's texel is one `scale_` of GUI space.
        burst.floor_columns = hurt_.floor.columns;
        for (int32_t c = 0; c < hurt_.floor.columns; ++c) {
            burst.floor_top[c] = hurt_.floor.top[c];
        }
        burst.floor_origin_x = strip_x;
        burst.floor_origin_y = strip_y;
        burst.floor_texel = scale_;
    } else {
        burst.floor_y = strip_y;
    }
}

void Hud::draw(VkCommandBuffer cmd, VkDescriptorSet block_set) { ui_.draw(cmd, block_set); }

void Hud::set_gui_scale_choice(int32_t choice) {
    gui_scale_choice_ = choice < 0 ? -1 : std::min(choice, 3);
    // The choice is an index into the page's four rows (1x..4x). With none stored, the game's
    // own default stands: `UIScale::kDefault` is 2x, whatever the window's size.
    std::printf("[v1] settings: gui scale %s\n",
                gui_scale_choice_ < 0
                    ? "2x (default)"
                    : (std::to_string(gui_scale_choice_ + 1) + "x").c_str());
    std::fflush(stdout);
}

namespace {

// The window's text callback, with the HUD as its data: V1 opens one window and one HUD, so
// there is one of these and no global.
void hud_text(void* user, uint32_t codepoint) {
    if (user != nullptr) {
        static_cast<Hud*>(user)->on_text(codepoint);
    }
}

} // namespace

void Hud::on_text(uint32_t codepoint) {
    // A settings page over the world takes the characters as its search's needle; the chat box
    // takes every other one, which is the only other screen that types.
    if (menu_.is_open() && !menu_.is_pause()) {
        menu_.type_char(codepoint);
        return;
    }
    chat_.on_char(codepoint);
}

void Hud::attach_window(Window* window) {
    if (window == nullptr || window_ == window) {
        return;
    }
    window_ = window;
    chat_.attach(window);
    // `chat_.attach` installs the chat's own callback; the settings search types into the same
    // stream, so the HUD takes it and forwards to whichever screen is up.
    window->set_text_callback(hud_text, this);
}

void Hud::update_menu_pointer(Window* window, double wheel_notches) {
    uint32_t win_w = 0;
    uint32_t win_h = 0;
    window->window_size(win_w, win_h);
    if (win_w == 0 || win_h == 0 || extent_.width == 0 || extent_.height == 0) {
        return;
    }
    window->cursor_pos(pointer_.cursor_x, pointer_.cursor_y);
    // Window pixels to framebuffer pixels, the ratio the inventory's own hit test uses. Off the
    // window there is nothing to hover, and the backend keeps its last position, so the pointer
    // is put somewhere no widget contains: no button stays lit once the pointer leaves.
    const float px = window->mouse_inside()
                         ? static_cast<float>(pointer_.cursor_x) * static_cast<float>(extent_.width) /
                               static_cast<float>(win_w)
                         : -1.0f;
    const float py = window->mouse_inside()
                         ? static_cast<float>(pointer_.cursor_y) * static_cast<float>(extent_.height) /
                               static_cast<float>(win_h)
                         : -1.0f;
    // Where the tooltip's box goes: the pointer in the pixels the panel is drawn in.
    pointer_.x = px;
    pointer_.y = py;
    pointer_.known = true;
    // The two edges, from last frame's button state: the menu never sees a held button
    // as a new press.
    const bool down = window->mouse_down(MouseButton::kLeft);
    const bool pressed = down && !menu_mouse_down_;
    const bool released = !down && menu_mouse_down_;
    menu_mouse_down_ = down;
    menu_.pointer(px, py, down, pressed, released);
    menu_.wheel(static_cast<float>(wheel_notches));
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
