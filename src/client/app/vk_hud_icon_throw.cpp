// The thrown icons: the piece a dropped stack leaves behind, drawn from the HUD's own batch.
//
// The rule is `ui/icon_throw.hpp`'s -- the game's arc, drag, spin and fade with no engine type
// in it. This file is the drawing: the slot's own icon at the piece's middle, turned by the
// piece's angle, which is the rule's `spin` integrated over its age. A block is the three-face
// render (`add_iso_icon`); an item is the flat sprite the slot itself drew (`add_icon_quad`'s
// rotated corners on the item's own layer), because an item id is no block type to project.

#include "src/client/app/vk_hud.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/base/vk_item_art.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"

#include <cmath>
#include <cstdio>
#include <random>

namespace vk1 {
namespace detail {

void HudEffects::throw_icon(int32_t block_id, float cx, float cy, float size) {
    // The game's rolls are real draws (`UtilityFunctions::randf_range`): the side the piece
    // leaves by and the rule's own three. A fixed seed keeps a run repeatable while the
    // sequence still differs every throw -- the slot-derived roll this replaced threw the
    // same piece from the same slot forever.
    static std::mt19937 rng{0x51C0FFEEu};
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    std::uniform_real_distribution<double> side(-1.0, 1.0);
    // The rule's constants are written for a 16-pixel icon, so the caller's scale is the icon's
    // own size over 16: the arc is as strong as the art is big.
    const double icon_scale = static_cast<double>(size) / 16.0;
    icon_throw_.launch(static_cast<double>(cx), static_cast<double>(cy),
                       static_cast<double>(size), side(rng),
                       static_cast<double>(hud_->extent_.height),
                       icon_scale, unit(rng), unit(rng), unit(rng), block_id);
}

void HudEffects::draw_icon_throw() {
    for (const farlands::ui::icon_throw::Piece& piece : icon_throw_.pieces()) {
        const double alpha = farlands::ui::icon_throw::Thrower::alpha(piece);
        const auto fade = static_cast<uint8_t>(alpha * 255.0);
        if (VoxelEngine::ItemRegistry::get_instance().is_item(
                static_cast<VoxelEngine::BlockID>(piece.tag))) {
            // The item's PNG, whole and turned: the same layer `draw_slot_contents` puts on
            // the cell, on the piece's own square rotated about its middle.
            const int32_t layer = item_art::layer_for_item_id(piece.tag);
            const double half = piece.size * 0.5;
            const double turn_cos = std::cos(piece.angle);
            const double turn_sin = std::sin(piece.angle);
            const double base[4][2] = {{-half, -half}, {half, -half},
                                       {half, half},   {-half, half}};
            float corners[4][2];
            for (int i = 0; i < 4; ++i) {
                corners[i][0] = static_cast<float>(piece.cx + base[i][0] * turn_cos -
                                                   base[i][1] * turn_sin);
                corners[i][1] = static_cast<float>(piece.cy + base[i][0] * turn_sin +
                                                   base[i][1] * turn_cos);
            }
            hud_->ui_.add_icon_quad(corners, static_cast<uint8_t>(layer > 0 ? layer : 0),
                              UiColour{255, 255, 255, fade});
        } else {
            const VoxelEngine::BlockType& type =
                VoxelEngine::BlockRegistry::get_instance().get_block(
                    static_cast<VoxelEngine::BlockID>(piece.tag));
            add_iso_icon(hud_->ui_, static_cast<float>(piece.cx - piece.size * 0.5),
                         static_cast<float>(piece.cy - piece.size * 0.5),
                         static_cast<float>(piece.size), type, fade,
                         static_cast<float>(piece.angle));
        }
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
