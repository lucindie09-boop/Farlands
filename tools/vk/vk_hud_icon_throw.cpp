// The thrown icons: the piece a dropped stack leaves behind, drawn from the HUD's own batch.
//
// The rule is `ui/icon_throw.hpp`'s -- the game's arc, drag, spin and fade with no engine type
// in it. This file is the drawing: a block icon at the piece's middle, turned by the piece's
// own angle, which is the rule's `spin` integrated over its age. The four corners are computed
// here and the batch draws them (`add_icon_quad`), so the turn costs no pipeline of its own.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_ui.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

void Hud::throw_icon(int32_t layer, float cx, float cy, float size, double side) {
    // The three rolls are the slot's own, not a generator's: a run that drops from the same
    // slot twice throws the same piece twice, and two runs of it agree.
    const double roll = static_cast<double>((layer * 37) % 100) / 100.0;
    // The rule's constants are written for a 16-pixel icon, so the caller's scale is the icon's
    // own size over 16: the arc is as strong as the art is big.
    const double icon_scale = static_cast<double>(size) / 16.0;
    icon_throw_.launch(static_cast<double>(cx), static_cast<double>(cy),
                       static_cast<double>(size), side,
                       static_cast<double>(extent_.height), icon_scale, roll, 1.0 - roll, roll,
                       layer);
}

void Hud::draw_icon_throw() {
    for (const farlands::ui::icon_throw::Piece& piece : icon_throw_.pieces()) {
        const double alpha = farlands::ui::icon_throw::Thrower::alpha(piece);
        const auto fade = static_cast<uint8_t>(alpha * 255.0);
        // The piece's square, turned about its middle by the angle the rule has advanced. At an
        // angle of 0 this is the upright quad the icon had before.
        const double half = piece.size * 0.5;
        const double c = std::cos(piece.angle);
        const double s = std::sin(piece.angle);
        const auto corner = [&piece, c, s](double dx, double dy, float out[2]) {
            out[0] = static_cast<float>(piece.cx + dx * c - dy * s);
            out[1] = static_cast<float>(piece.cy + dx * s + dy * c);
        };
        float corners[4][2] = {};
        corner(-half, -half, corners[0]);  // top left
        corner(half, -half, corners[1]);   // top right
        corner(half, half, corners[2]);    // bottom right
        corner(-half, half, corners[3]);   // bottom left
        ui_.add_icon_quad(corners, static_cast<uint8_t>(piece.tag),
                          UiColour{255, 255, 255, fade});
        // One line for the run, not one a frame: the first piece drawn at a real angle, with that
        // angle and the piece's size, so a run says whether the turn reached the batch. A run
        // with `--clock` pinned never advances the rule's clock, so it prints nothing here.
        if (!icon_throw_angle_reported_ && std::fabs(piece.angle) > 0.02) {
            icon_throw_angle_reported_ = true;
            std::printf("[v1] icon throw: piece at %.2f rad, %.1f px\n", piece.angle,
                        piece.size);
            std::fflush(stdout);
        }
    }
}

} // namespace detail
} // namespace vk1
