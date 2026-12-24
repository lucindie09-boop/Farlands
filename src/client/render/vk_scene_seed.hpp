#ifndef FARLANDS_VK_SCENE_SEED_HPP
#define FARLANDS_VK_SCENE_SEED_HPP

// -----------------------------------------------------------------------------
// The screens a run starts with, out of `vk_scene.cpp` to keep that file under the line cap.
//
// The order is the whole point: the menu is seeded from the saved file BEFORE the `--chunks`
// row is set, and the controls are read after the screens exist, so a saved render distance
// or LOD tier reads as itself and a command-line row still wins the display.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace farlands::ui::table_file {
struct Store;
} // namespace farlands::ui::table_file

namespace vk1 {
namespace detail {

class Hud;
struct Options;

// Seeds the menu from the run's settings file, shows the screens the run asked for, puts the
// streamed ring's own distance on the row when nothing else names one, applies `--set` edits
// and then the bindings.
void seed_startup_screens(Hud& hud, const farlands::ui::table_file::Store& table,
                          const Options& options, int32_t stream_rd);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_SCENE_SEED_HPP
