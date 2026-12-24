// The screens a run starts with. See `vk_scene_seed.hpp`.

#include "src/client/render/vk_scene_seed.hpp"

#include "src/client/ui/vk_hud.hpp"
#include "src/client/ui/vk_menu.hpp"
#include "src/client/platform/vk_options.hpp"
#include "src/client/render/vk_scene_session.hpp"

#include "ui/settings_table.hpp"

namespace vk1::detail {

void seed_startup_screens(Hud& hud, const farlands::ui::table_file::Store& table,
                          const Options& options, int32_t stream_rd) {
    // The screen opens on the values the run is using, not on the table's defaults: a saved
    // render distance or LOD tier then reads as itself. Seeded BEFORE the `--chunks` row is
    // set, so the flag wins the display the way it wins the world.
    hud.menu().seed_from_store(table);
    hud.startup_screens(options.inventory, options.chat, options.menu, options.table,
                        options.columns, options.pause, options.maker_screen);
    // A streamed run with no `--chunks` and no saved distance shows the ring it is really
    // drawing, which is the row the LOD ladder has to be judged against. Display only: the
    // run's own number is not applied back over itself.
    const farlands::ui::table_file::Entry* saved_distance = table.find("render/distance");
    if (options.stream && options.columns == 0 &&
        (saved_distance == nullptr || !saved_distance->stored)) {
        hud.menu().set_number("distance", static_cast<double>(stream_rd), false);
    }
    apply_setup_edits(hud, options);
    // The bindings: the saved file, then the command line's own lines.
    hud.startup_controls(options.binds, options.press);
}

} // namespace vk1::detail
