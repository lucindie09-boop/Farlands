// The thrown icons: the piece a dropped stack leaves behind, drawn from the HUD's own batch.
//
// The rule is `ui/icon_throw.hpp`'s -- the game's arc, drag, spin and fade with no engine type
// in it. This file is the drawing: the slot's own block icon at the piece's middle, turned by
// the piece's angle, which is the rule's `spin` integrated over its age.

#include "tools/vk/vk_hud.hpp"

#include "tools/vk/vk_hud_internal.hpp"

#include "core/block_types.hpp"

#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {

void Hud::throw_icon(int32_t block_id, float cx, float cy, float size, double side) {
    // The three rolls are the slot's own, not a generator's: a run that drops from the same
    // slot twice throws the same piece twice, and two runs of it agree.
    const double roll = static_cast<double>((block_id * 37) % 100) / 100.0;
    // The rule's constants are written for a 16-pixel icon, so the caller's scale is the icon's
    // own size over 16: the arc is as strong as the art is big.
    const double icon_scale = static_cast<double>(size) / 16.0;
    icon_throw_.launch(static_cast<double>(cx), static_cast<double>(cy),
                       static_cast<double>(size), side,
                       static_cast<double>(extent_.height), icon_scale, roll, 1.0 - roll, roll,
                       block_id);
}

void Hud::draw_icon_throw() {
    for (const farlands::ui::icon_throw::Piece& piece : icon_throw_.pieces()) {
        const double alpha = farlands::ui::icon_throw::Thrower::alpha(piece);
        const auto fade = static_cast<uint8_t>(alpha * 255.0);
        const VoxelEngine::BlockType& type = VoxelEngine::BlockRegistry::get_instance().get_block(
            static_cast<VoxelEngine::BlockID>(piece.tag));
        add_iso_icon(ui_, static_cast<float>(piece.cx - piece.size * 0.5),
                     static_cast<float>(piece.cy - piece.size * 0.5),
                     static_cast<float>(piece.size), type, fade,
                     static_cast<float>(piece.angle));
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
