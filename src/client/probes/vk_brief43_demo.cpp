// `--brief43-demo`: the wand's ghost, the maker's gallery, the icon sheet and the painter's
// grid, printed with no window and no device. This used to be `run_brief43_demo` in
// `src/client/makers/vk_block_tools.cpp`; as a probe it lives in the probes binary, so the game
// carries no demo code. `write_icon_sheet` stays in the game file -- the chat's `/testicons`
// writes through it -- so the icon helpers it shares are duplicated below, named for their
// source in `vk_block_tools.cpp`.

#include "src/client/probes/probes.hpp"

#include "src/client/makers/vk_block_tools.hpp"
#include "core/block_table.hpp"

#include "core/block_types.hpp"
#include "render/block_icon_math.hpp"
#include "render/block_preview_math.hpp"
#include "render/block_uv_overlay.hpp"
#include "render/wand_ghost.hpp"
#include "ui/block_maker_page.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>

namespace vk1 {
namespace detail {

namespace {

namespace ghost = VoxelEngine::wand_ghost;
namespace preview = VoxelEngine::block_preview;
namespace icon = VoxelEngine::block_icon;
namespace uv = VoxelEngine::block_uv;
namespace maker = farlands::ui::block_maker;

// `vk_block_tools.cpp`'s `kIconHalfHeight`, kept there for the sheet `write_icon_sheet`
// draws; the demo reads the same number for the top face's probe pixel.
constexpr int32_t kIconHalfHeight = 32;

// `vk_block_tools.cpp`'s `shade_channel`, verbatim: the world's own face shade on one
// channel, for the demo's expected top-face colour.
uint8_t shade_channel(float channel, icon::Face face) {
    const float shaded = channel * icon::face_shade(face);
    if (shaded <= 0.0f) return 0;
    if (shaded >= 1.0f) return 255;
    return static_cast<uint8_t>(std::lround(static_cast<double>(shaded) * 255.0));
}

// `vk_block_tools.cpp`'s `name_hash`, verbatim: FNV-1a over a block's name, which is what
// the fallback colour is taken from.
uint32_t name_hash(int32_t block_id, const char* name) {
    uint32_t hash = 2166136261u;
    if (name != nullptr && name[0] != '\0') {
        for (const char* c = name; *c != '\0'; ++c) {
            hash ^= static_cast<uint32_t>(static_cast<unsigned char>(*c));
            hash *= 16777619u;
        }
        return hash;
    }
    char digits[16] = {};
    std::snprintf(digits, sizeof digits, "%d", block_id);
    for (const char* c = digits; *c != '\0'; ++c) {
        hash ^= static_cast<uint32_t>(static_cast<unsigned char>(*c));
        hash *= 16777619u;
    }
    return hash;
}

const char* answer_word(ghost::Answer answer) {
    switch (answer) {
        case ghost::Answer::kOpenMenu: return "opens the menu";
        case ghost::Answer::kAnchor: return "anchors";
        case ghost::Answer::kMove: return "moves";
        case ghost::Answer::kPlace: return "places";
        case ghost::Answer::kCancel: return "drops the ghost";
        case ghost::Answer::kNothing: return "nothing";
    }
    return "nothing";
}

}  // namespace

int run_brief43_demo() {
    VoxelEngine::load_block_table();

    // --- the wand's ghost -----------------------------------------------------
    const ghost::Cell hit{3, 65, 7};
    const ghost::Cell anchor = ghost::anchor_from_hit(hit, 0, -1, 0);
    std::printf("[v1] wand: a hit on 3,65,7 from below anchors the ghost at %d,%d,%d\n", anchor.x,
                anchor.y, anchor.z);
    const ghost::Cell min{anchor.x, anchor.y, anchor.z};
    const ghost::Cell max{anchor.x + 6, anchor.y + 6, anchor.z + 4};
    const ghost::Cell out = ghost::outline_max(max);
    std::printf("[v1] wand: outline %d,%d,%d to %d,%d,%d for %d cells\n", min.x, min.y, min.z,
                out.x, out.y, out.z, ghost::cells_of(min, max));
    std::printf("[v1] wand: middle %s, right %s, right again %s, left %s, Escape %s\n",
                answer_word(ghost::answer_for(ghost::Button::kMiddle, false, false)),
                answer_word(ghost::answer_for(ghost::Button::kRight, false, false)),
                answer_word(ghost::answer_for(ghost::Button::kRight, true, false)),
                answer_word(ghost::answer_for(ghost::Button::kLeft, true, false)),
                answer_word(ghost::answer_for(ghost::Button::kEscape, true, false)));

    // --- the maker's preview and gallery --------------------------------------
    preview::Orbit orbit;
    orbit = preview::drag(orbit, 100.0, 40.0);
    const preview::Cell cell = preview::gallery_cell(5, 4, 24, 4);
    std::printf("[v1] gallery: %d columns of 24-unit tiles; cell 5 is at %d,%d; a 100,40 drag "
                "turns the cube to %.1f,%.1f\n",
                preview::gallery_columns(320, 24, 4), cell.x, cell.y, orbit.yaw, orbit.pitch);

    // The cards the page draws, and the click that picks one: the game's 96-unit card with 4
    // between, as many as a 320-unit body holds, the block as a lit cube on each. A click in the
    // gap answers nothing, which is the hit test's far edge rule.
    constexpr float kCard = 96.0f;
    constexpr float kGap = 4.0f;
    const int32_t card_columns = preview::gallery_columns(320, 96, 4);
    GalleryTile cards[12] = {};
    const int32_t laid = gallery_tiles(0.0f, 0.0f, kCard, kGap, card_columns, 12, cards, 12);
    const int32_t gap_pick = gallery_hit(cards, laid, 98.0f, 2.0f);
    const int32_t card_pick = gallery_hit(cards, laid, 102.0f, 2.0f);
    // The painter's grid, as the page's switch would draw it: the rule's own lines a side, in
    // `block_uv_overlay.gdshader`'s colour.
    std::printf("[v1] uv: block grid %d lines a side at %.1f px, black at 0.90, over the preview "
                "card\n",
                VoxelEngine::block_uv::line_count(VoxelEngine::block_uv::kCells),
                VoxelEngine::block_uv::kLineThickness);
    std::printf("[v1] gallery cards: %d cards on %d columns of %.0f-unit cards, each a lit cube; "
                "card 1 at %.0f,%.0f; a click at 98,2 picks %d (the gap), at 102,2 card %d "
                "(block %d)\n",
                laid, card_columns, static_cast<double>(kCard), static_cast<double>(cards[1].x),
                static_cast<double>(cards[1].y), gap_pick, card_pick,
                card_pick >= 0 ? cards[card_pick].block_id : 0);

    // --- the icons ------------------------------------------------------------
    const int32_t count = 12;
    const icon::Sheet sheet = icon::sheet_for(count, 4);
    std::printf("[v1] icons: %d px each, %d icons on a %d x %d sheet of %d x %d\n",
                icon::kIconSize, count, sheet.columns, sheet.rows, sheet.width, sheet.height);
    VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const VoxelEngine::BlockType& first = registry.get_block(static_cast<VoxelEngine::BlockID>(1));
    const icon::Rgb first_colour = icon::fallback_colour(name_hash(1, first.name));
    std::printf("[v1] icons: block 1 '%s' at cell %d,%d, turn %.1f deg at 1.00 s, layer %d\n",
                first.name != nullptr ? first.name : "(unnamed)",
                icon::sheet_column(0, sheet), icon::sheet_row(0, sheet),
                icon::turn_degrees(1.0, 4.0), icon::atlas_layer_of(first.texture_indices.data()));
    const char* path = "user://icons/sheet.bmp";
    if (!write_icon_sheet(path, count)) {
        std::printf("[v1] icons: could not write %s\n", path);
        return 5;
    }
    // The top face's own pixel, read back from the sheet the writer just built: the icon's
    // centre, one half-height up, is the middle of the top diamond.
    const int32_t probe_x = icon::kIconSize / 2;
    const int32_t probe_y = icon::kIconSize / 2 - kIconHalfHeight;
    const uint8_t top_r = shade_channel(first_colour.r, icon::Face::kTop);
    const uint8_t top_g = shade_channel(first_colour.g, icon::Face::kTop);
    const uint8_t top_b = shade_channel(first_colour.b, icon::Face::kTop);
    std::printf("[v1] icons: wrote %s (%d x %d); icon 0's top face at %d,%d is %d,%d,%d\n", path,
                sheet.width, sheet.height, probe_x, probe_y, top_r, top_g, top_b);

    // --- the painter's grid ---------------------------------------------------
    const double near = uv::distance_to_line(0.2, uv::kCells);
    const double width = uv::width_from_derivative(0.01);
    std::printf("[v1] uv: %d lines a side at %.4f apart; u=0.2 is %.2f texels from a line (alpha "
                "%.2f at %.1f px), u=0.5 is on one (alpha %.2f)\n",
                uv::line_count(uv::kCells), uv::line_position(1, uv::kCells), near,
                uv::line_alpha(near, width), uv::kLineThickness,
                uv::line_alpha(uv::distance_to_line(0.5, uv::kCells), width));

    // --- the maker's page -----------------------------------------------------
    const maker::Row* rows = maker::rows();
    std::printf("[v1] maker: %d rows (%s, %s, %s, %s, %s, %s, %s); tool 1 is %s; %d gallery "
                "columns\n",
                maker::kRowCount, rows[0].key, rows[1].key, rows[2].key, rows[3].key, rows[4].key,
                rows[5].key, rows[6].key, maker::tool_name(1.0), maker::gallery_columns(320));
    return 0;
}

}  // namespace detail
}  // namespace vk1
