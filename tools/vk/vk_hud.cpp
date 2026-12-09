// The HUD. See vk_hud.hpp for the geometry it borrows and what it does not decide.
//
// This file is the hotbar and the keys that drive the whole HUD; the inventory screen is
// vk_hud_inventory.cpp, the chat box's drawing is vk_hud_chat.cpp, and the colours and
// numbers the three share are vk_hud_internal.hpp.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_actions.hpp"

#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_hud_internal.hpp"

#include "core/block_types.hpp"
#include "ui/inventory_layout.hpp"
#include "ui/item_names.hpp"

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

void Hud::startup_screens(bool inventory, bool chat, bool menu, bool table, int32_t columns) {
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
    if (table && open_table()) {
        set_inventory_open(false);
    }
}

void Hud::frame(VkExtent2D extent, const VoxelEngine::Inventory& inventory) {
    extent_ = extent;
    // The title's own layout, in the units its hit test takes. Set before it draws, so the
    // first frame is laid out for the window that is actually open.
    launcher_.set_extent(extent);
    ui_.begin(extent);

    // Bigger windows get a bigger bar: the strip is 3x on a 648-pixel-tall window and
    // grows with the screen, which is what a player expects of a HUD. The screens are
    // drawn before the bar, so the scale is worked out first.
    scale_ = static_cast<float>(extent.height) / 216.0f;
    if (scale_ < 2.0f) scale_ = 2.0f;

    if (open_) {
        draw_inventory(extent, inventory);
    }
    if (table_open_) {
        draw_table(extent);
    }
    if (menu_.is_open()) {
        menu_.begin(extent);
        menu_.draw(ui_, extent, scale_);
    }
    draw_chat(extent);
    // The title, when it is up, is the whole screen: no hotbar, no name over it.
    if (launcher_.active()) {
        launcher_.draw(ui_);
        return;
    }

    const float strip_width = (kBorder * 2.0f + kCell * static_cast<float>(kSlots)) * scale_;
    const float strip_height = kStripHeight * scale_;
    const float strip_x = (static_cast<float>(extent.width) - strip_width) * 0.5f;
    const float strip_y = static_cast<float>(extent.height) - strip_height
                        - 8.0f * scale_;

    // The bar itself: the game's own atlas, one quad.
    ui_.add_hotbar(strip_x, strip_y, strip_width, strip_height);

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
    // No name while a screen is open: the panel reaches down to the bar, and the two
    // lines would sit on top of each other.
    if (selected != VoxelEngine::BlockIDs::AIR && !open_ && !menu_.is_open()) {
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

void Hud::draw_vitals(int32_t half_hearts, int32_t air_ticks, int32_t max_air) {
    const float strip_width = (kBorder * 2.0f + kCell * static_cast<float>(kSlots)) * scale_;
    const float strip_height = kStripHeight * scale_;
    const float strip_x = (static_cast<float>(extent_.width) - strip_width) * 0.5f;
    const float strip_y =
        static_cast<float>(extent_.height) - strip_height - 8.0f * scale_;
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
        for (int32_t index = 0; index < farlands::ui::vitals::kBubbleCount; ++index) {
            const float x = strip_x + strip_width - size - pitch * static_cast<float>(index);
            ui_.add_bubble(x, row_y, size,
                           farlands::ui::vitals::bubble_filled(air_ticks, max_air, index));
        }
    }
    if (half_hearts > 0) return;
    // The death screen: the frame goes dim and one line says so, both in the HUD's own batch.
    const float width = static_cast<float>(extent_.width);
    const float height = static_cast<float>(extent_.height);
    ui_.add_rect(0.0f, 0.0f, width, height, UiColour{90, 0, 0, 150});
    const float text_scale = scale_ * 2.0f;
    const std::string title = "You died";
    const float text_width =
        static_cast<float>(detail::text_width(ui_.font(), title.c_str())) * text_scale;
    const float text_x = (width - text_width) * 0.5f;
    const float text_y = (height - static_cast<float>(kStripHeight) * text_scale) * 0.5f;
    ui_.add_text(text_x, text_y, title, UiColour{}, text_scale);
}

void Hud::draw(VkCommandBuffer cmd, VkDescriptorSet block_set) { ui_.draw(cmd, block_set); }

void Hud::attach_window(Window* window) {
    if (window == nullptr || window_ == window) {
        return;
    }
    window_ = window;
    chat_.attach(window);
}

void Hud::handle_keys(Window* window, VoxelEngine::Inventory& inventory, int& held_block) {
    if (window == nullptr) {
        return;
    }
    attach_window(window);
    now_ = window->now();

    // Escape's press edge, read EVERY frame and before anything can return: a tracker that
    // a return skips does not measure an edge, it measures how long the key was held by the
    // time it next runs. That is the Escape bug (ui/screen_stack.hpp), and the chat's early
    // return below is exactly where it happened. The title is the other early return: a key
    // held while the title closes is measured here, so it cannot read as a new press after.
    const bool escape_down = window->key_down(Key::kEscape);
    const bool escape_press = escape_edges_.pressed(kEscapeSlot, escape_down);

    // The title owns the input while it is up, UNLESS the settings screen it opened is up:
    // that screen has its own keys, which is the one settings screen the doc asks for.
    if (launcher_.active() && !menu_.is_open()) {
        launcher_.drive(*window);
        return;
    }
    // The wheel is drained every frame, even while no screen takes it, so a notch scrolled
    // in the world is not saved up and spent the next time the menu opens.
    const double wheel_notches = window->take_wheel();

    // A binding row that is armed takes the next key or button, whatever it is: Escape cancels,
    // and nothing else reads the keyboard until it is answered.
    if (rebind_target_ != Action::kCount) {
        update_rebind(window);
        return;
    }

    // Which screen the key closes is `ui/screen_stack.hpp`'s rule, not a chain of flags
    // here: the stack is kept level with the four screens, Escape closes the top one, and
    // only an empty stack opens the pause menu. One press, one screen.
    {
        namespace ui = farlands::ui;
        screens_.sync(ui::Screen::kMenu, menu_.is_open());
        screens_.sync(ui::Screen::kInventory, open_);
        screens_.sync(ui::Screen::kTable, table_open_);
        screens_.sync(ui::Screen::kChat, chat_.is_open());
        if (escape_press) {
            if (!screens_.escape()) {
                menu_.open();
            } else {
                // Whatever the stack closed, the screen's own flag follows it.
                if (!screens_.contains(ui::Screen::kMenu)) menu_.close();
                open_ = screens_.contains(ui::Screen::kInventory);
                table_open_ = screens_.contains(ui::Screen::kTable);
                if (!screens_.contains(ui::Screen::kChat) && chat_.is_open()) chat_.close();
            }
        }
    }

    // toggle_chat opens the chat, and a slash opens it with the slash already typed -- the
    // action is the game's, the slash is V1's convenience.
    const bool chat_open_down = input_.pressed(Action::kToggleChat);
    const bool slash_down = window->key_down(Key::kSlash);
    if (!chat_.is_open()) {
        if ((chat_open_down && !chat_open_down_) || (slash_down && !slash_down_)) {
            chat_.open();
            if (slash_down && !slash_down_) {
                chat_.on_char('/');
            }
        }
    }
    chat_open_down_ = chat_open_down;
    slash_down_ = slash_down;

    // While the box is open it takes the keys, and nothing else acts on them: typing a
    // digit must not pick a hotbar slot.
    if (chat_.is_open()) {
        static constexpr Key kChatKeys[6] = {Key::kEscape, Key::kEnter, Key::kBackspace,
                                            Key::kTab, Key::kUp, Key::kDown};
        for (int i = 0; i < 6; ++i) {
            const bool down = window->key_down(kChatKeys[i]);
            if (down && !chat_key_down_[i]) {
                chat_.on_key(kChatKeys[i], true);
            }
            chat_key_down_[i] = down;
        }
        if (chat_.take_submit()) {
            chat_.submit(inventory);
        }
        return;
    }
    // The hotbar's digits are actions as well (hotbar_1..9), so a slot is as bindable as a step:
    // the game reads KEY_1..KEY_9 in code and has no action for them, which is why these nine are
    // V1's own rather than the game's.
    for (int32_t slot = 0; slot < kSlots; ++slot) {
        if (input_.pressed(hotbar_action(slot))) {
            inventory.select_slot(slot);
            held_block = static_cast<int>(inventory.get_selected_block());
        }
    }

    // The menu's four arrows and its two page keys. They act on the press edge like
    // everything else, and they do nothing while the menu is closed.
    if (menu_.is_open()) {
        static constexpr Key kMenuKeys[6] = {Key::kUp,          Key::kDown,
                                            Key::kLeft,        Key::kRight,
                                            Key::kLeftBracket, Key::kRightBracket};
        for (int i = 0; i < 4; ++i) {
            const bool down = window->key_down(kMenuKeys[i]);
            if (down && !menu_key_down_[i]) {
                const bool vertical = i < 2;
                const int32_t direction = (i == 0 || i == 2 || i == 4) ? -1 : 1;
                if (i >= 4) {
                    // `[` and `]`: a page back or forward.
                    menu_.next_page(direction);
                } else if (vertical) {
                    menu_.move_selection(direction);
                } else {
                    menu_.adjust(direction);
                }
            }
            menu_key_down_[i] = down;
        }
    }

    // Enter presses the selected row when it is a button -- V1's Quit. On the press edge and
    // only with the menu up, so the key the chat box uses for a line is not stolen there.
    // Enter presses the selected row when it is a button (V1's Quit, Reset All) and arms the
    // capture when it is a binding -- the row says which by its key, not by its kind, because
    // both are buttons to look at.
    const bool menu_enter_down = window->key_down(Key::kEnter);
    if (menu_.is_open() && menu_enter_down && !menu_enter_down_) {
        const Action target = action_from_row_key(menu_.row_key(menu_.selected()));
        if (target != Action::kCount) {
            arm_rebind(target, window);
        } else {
            menu_.activate();
        }
    }
    menu_enter_down_ = menu_enter_down;

    // E opens the screen and closes it again, on the press edge; Escape closes the top screen,
    // and with everything closed it opens the menu -- which is the game's own Escape, one
    // screen at a time.
    // toggle_inventory: the game's action, so a rebound key opens the pack.
    if (input_.pressed(Action::kToggleInventory)) {
        open_ = !open_;
        if (open_) {
            menu_.close();
        }
    }
    if (menu_.is_open()) {
        hover_slot_ = -1;
        update_menu_pointer(window, wheel_notches);
        return;
    }
    if (!open_) {
        hover_slot_ = -1;
        return;
    }

    // With the screen open the cursor picks: hovering marks a slot, and a click on a
    // bar slot selects it, so the editor then places that block.
    uint32_t win_w = 0;
    uint32_t win_h = 0;
    window->window_size(win_w, win_h);
    window->cursor_pos(mouse_x_, mouse_y_);
    if (win_w == 0 || win_h == 0) {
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
    const bool select = window->mouse_down(MouseButton::kLeft);
    const bool right = window->mouse_down(MouseButton::kRight);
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

void Hud::update_menu_pointer(Window* window, double wheel_notches) {
    uint32_t win_w = 0;
    uint32_t win_h = 0;
    window->window_size(win_w, win_h);
    if (win_w == 0 || win_h == 0 || extent_.width == 0 || extent_.height == 0) {
        return;
    }
    window->cursor_pos(mouse_x_, mouse_y_);
    // Window pixels to framebuffer pixels, the ratio the inventory's own hit test uses.
    const float px = static_cast<float>(mouse_x_) * static_cast<float>(extent_.width)
                   / static_cast<float>(win_w);
    const float py = static_cast<float>(mouse_y_) * static_cast<float>(extent_.height)
                   / static_cast<float>(win_h);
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
