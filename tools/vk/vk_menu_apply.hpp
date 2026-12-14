#ifndef FARLANDS_VK_MENU_APPLY_HPP
#define FARLANDS_VK_MENU_APPLY_HPP

// The join between the settings screen and the things its rows describe.
//
// The menu draws and edits values; it owns no knob (see vk_menu.hpp). This is the one
// place a row's key is matched to the object that honours it, so the wiring is a table in
// one file instead of a switch spread through the frame loop:
//
//   frustum_culling  -> VulkanRenderDevice::set_culling_enabled
//   noisy_blocks     -> Environment::set_block_noise     (0 is off, the game's own rule)
//   render_distance  -> StreamedWorld::set_render_distance and the fog's own radius
//   far_field        -> StreamedWorld::set_far_field     (built on first use)
//   look_sensitivity -> the frame loop's own float         (V1's row, not the game's)
//   quit             -> Window::request_close             (V1's button: Escape's old job)
//   <action>         -> ActionMap::bind                   (armed by the HUD, not here)
//   reset_all        -> ActionMap::reset_to_defaults      and a save
//
// A row with no entry prints one line saying so rather than pretending: a setting the
// player can move and nothing can see is worse than one that is missing.

#include "tools/vk/vk_menu.hpp"

#include "ui/v1_settings_file.hpp"
#include "ui/v1_settings_table.hpp"

#include <cstdint>

namespace vk1 {

class ActionMap;
// The block and emissive arrays: the Render page's Mipmaps, Mipmap Bias and Compression rows
// read and rebuild them, so a row moved mid-run changes the picture on the next frame.
class TextureArray;
class VulkanRenderDevice;
class Window;

namespace detail {

class CloudPass;
class Environment;
class Hud;
class PostChain;
class StreamedWorld;
}

class Overlay;

namespace detail {

// What a change can reach. Null when this run has no such object (a fixed-region run has
// no streamed world), and a row whose target is null says so once.
struct MenuKnobs {
    VulkanRenderDevice* device = nullptr;
    Environment* environment = nullptr;
    StreamedWorld* streamed = nullptr;
    // The mouse's rate of turn. It is a number the loop carries rather than an object because
    // nothing owns it: `look_from_delta` takes it per frame.
    float* look_sensitivity = nullptr;
    // The window, for the one row whose knob is the program leaving: V1's Quit button.
    Window* window = nullptr;
    // The action map, for Reset All: the bindings' own reset, not the game's settings table's.
    ActionMap* actions = nullptr;
    // V1's own settings file (`user://v1_settings.cfg`): the four rows that are this
    // driver's are recorded here, and the frame loop writes the file once after the
    // frame's changes rather than once a row. Null in a run that does not save.
    farlands::ui::launcher::V1Settings* v1_settings = nullptr;
    bool* v1_settings_dirty = nullptr;
    // The game's table as the file holds it: every value the menu moves is written here, and
    // the frame loop saves the file once after the frame's changes. Null in a run that does
    // not save.
    farlands::ui::table_file::Store* table = nullptr;
    // Set once, on the first frame the knobs exist: the rows a previous run saved that V1 can
    // honour are applied then, so a stored render distance is the one the run starts with.
    bool* table_applied = nullptr;
    CloudPass* clouds = nullptr;
    Overlay* overlay = nullptr;
    Hud* hud = nullptr;
    int32_t* fps_cap = nullptr;
    // The post chain, for the Sky page's two god-ray rows.
    PostChain* post = nullptr;
    // The block texture arrays, for the Render page's Mipmaps, Mipmap Bias and Compression rows.
    // Null in a run that never built them.
    TextureArray* textures = nullptr;
};

// Applies every change the menu has recorded since the last call, in order, and prints
// one `[v1] settings:` line for each. Returns how many rows were applied.
int32_t apply_menu_changes(Menu& menu, const MenuKnobs& knobs);

// The same application for one change, which is what the loop above runs per row.
bool apply_menu_change(const Menu::Change& change, const MenuKnobs& knobs);

// `--settings-demo`: three rows set, written to V1's own settings file, read back, and each
// one reported as applied or not from the same hook table the screen uses. Headless, and the
// prediction it checks against is worked out by hand: three rows moved, and all three hooked
// (distance, scale, cloud_layers) now that those pages apply.
void run_settings_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MENU_APPLY_HPP
