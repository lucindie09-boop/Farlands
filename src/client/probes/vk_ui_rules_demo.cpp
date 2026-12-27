// `--ui-rules-demo`: the compass's letters and poll, the tooltip's box, the curtain's
// lattice, a burst of shards, the reticle card and the title's wind -- printed with no
// window and no GPU. The rules are `ui/compass_math.hpp`, `tooltip_box.hpp`,
// `curtain_math.hpp`, `shatter_motion.hpp`, `title_wind.hpp` and
// `render/crosshair_preview.hpp`; this file only feeds them.

#include "src/client/app/vk_hud.hpp"

#include "render/crosshair_preview.hpp"
#include "ui/compass_math.hpp"
#include "ui/curtain_math.hpp"
#include "ui/shatter_motion.hpp"
#include "ui/title_wind.hpp"
#include "ui/tooltip_box.hpp"

#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

int run_ui_rules_demo() {
    // The compass: every letter at its own bearing, which is the one number the readout turns.
    for (int32_t i = 0; i < farlands::ui::compass::kDirectionCount; ++i) {
        const double bearing = static_cast<double>(i) * 45.0;
        std::printf("[v1] compass: %-2s at %5.1f degrees\n",
                    farlands::ui::compass::letter_for_bearing(bearing), bearing);
    }
    std::printf("[v1] compass: poll every %.2f s, hidden by chat %d, pack %d, settings %d, table %d\n",
                farlands::ui::compass::kPollInterval,
                farlands::ui::compass::menus_block(true, false, false, false),
                farlands::ui::compass::menus_block(false, true, false, false),
                farlands::ui::compass::menus_block(false, false, true, false),
                farlands::ui::compass::menus_block(false, false, false, true));

    // The tooltip: one line and two, beside a pointer and in the corner.
    {
        const farlands::ui::tooltip::Box one = farlands::ui::tooltip::size_of(1, 40.0, 2.0);
        const farlands::ui::tooltip::Box placed =
            farlands::ui::tooltip::place(one, 100.0, 200.0, 800.0, 600.0, 2.0);
        const farlands::ui::tooltip::Box corner =
            farlands::ui::tooltip::place(one, 790.0, 5.0, 800.0, 600.0, 2.0);
        std::printf("[v1] tooltip: one line %.0fx%.0f at %.0f,%.0f; at the corner %.0f,%.0f; "
                    "two lines %.0f tall, alpha %.2f\n",
                    one.w, one.h, placed.x, placed.y, corner.x, corner.y,
                    farlands::ui::tooltip::size_of(2, 40.0, 2.0).h,
                    farlands::ui::tooltip::kAlpha);
    }

    // The curtain: the lattice for the default window, and how long the top row waits.
    {
        double jitter[12 * 96]{};
        farlands::ui::curtain::Cell cells[12 * 96]{};
        const int32_t count =
            farlands::ui::curtain::build_lattice(cells, 12 * 96, 1152.0f, 648.0f, jitter);
        std::printf("[v1] curtain: %d x %d lattice, %d squares of %.0f px, top row waits %.3f s, "
                    "bottom row %.3f s\n",
                    farlands::ui::curtain::kColumns,
                    farlands::ui::curtain::row_count(1152.0f, 648.0f), count,
                    farlands::ui::curtain::cell_side(1152.0f),
                    static_cast<double>(cells[0].delay),
                    static_cast<double>(cells[count - 1].delay));
    }

    // A burst: one square per texel of an 8x8 icon, thrown and dropped for a second.
    {
        uint8_t mask[8 * 8]{};
        farlands::ui::shatter::fill_mask(mask, 64);
        const uint8_t ink[4] = {200, 40, 40, 255};
        farlands::ui::shatter::Burst burst;
        burst.seed = 0x5EED1234u;
        farlands::ui::shatter::burst_mask(burst, mask, 8, 8, 100.0f, 100.0f, 2.0f, ink,
                                          nullptr, 0.0f, 1.0f);
        const float first_y = burst.shards[0].vy;
        int32_t frames = 0;
        while (farlands::ui::shatter::advance(burst, 1.0 / 60.0) && frames < 600) ++frames;
        std::printf("[v1] shatter: 64 texels -> 64 shards, first lift %.1f, in the air for %d "
                    "frames of 1/60 s\n",
                    static_cast<double>(first_y), frames);
    }

    // The reticle card: its spans and its signature, at the HUD's own scale.
    {
        VoxelEngine::crosshair_preview::Settings settings;
        const int32_t side = 64 * 3;
        const VoxelEngine::CrosshairShape shape =
            VoxelEngine::crosshair_preview::shape_in(0, 0, side, settings);
        std::printf("[v1] reticle: %d spans, %d px arms, %d px gap, signature %lld\n",
                    shape.span_count, shape.thickness, settings.gap,
                    static_cast<long long>(
                        VoxelEngine::crosshair_preview::signature(settings, side)));
    }

    // The plate: its grid, its first lift, carried right for a tenth of a second.
    {
        farlands::ui::title_wind::Wind wind;
        farlands::ui::title_wind::build(wind, 1152.0f, 648.0f);
        wind.scale = 3.0f;
        farlands::ui::title_wind::advance(wind, 0.1);
        const farlands::ui::title_wind::Lift lift =
            wind.lift_count > 0 ? wind.lifts[0] : farlands::ui::title_wind::Lift{};
        std::printf("[v1] title: scrim %d x %d squares at %.0f px, %d lift, from %.0f,%.0f at "
                    "%.0f px/s\n",
                    wind.grid_w, wind.grid_h, static_cast<double>(wind.cell), wind.lift_count,
                    static_cast<double>(lift.x), static_cast<double>(lift.y),
                    static_cast<double>(lift.vx));
    }
    std::fflush(stdout);
    return 0;
}

} // namespace detail
} // namespace vk1
