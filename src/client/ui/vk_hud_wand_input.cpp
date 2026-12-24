// The wand menu's pointer: the click that picks a tab, closes the panel or chooses a card,
// and the wheel that scrolls the card grid. Split from `vk_hud_wand.cpp`, which owns the
// draw; the hit boxes are the ones the draw recorded this frame, the same hand-off the
// chat's links and the table's slots use.
//
// The rules are `wand_menu.cpp`'s: a tools card that needs a file turns to the schematics
// page, a schematic card chooses its file and turns back, and the build line's number is
// the plan's own cell count, read once at the choose.

#include "src/client/ui/vk_hud.hpp"

#include "src/client/makers/vk_block_tools.hpp"
#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/player/vk_paste.hpp"

#include "schematic/paste_plan.hpp"
#include "schematic/schematic_reader.hpp"

#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {

using namespace hud_detail;

namespace {

// The card kinds `draw_wand_menu` records: the tabs, the close button, and the two pages'
// cards. Named here so the dispatch reads as the draw's own list.
constexpr int32_t kKindToolsTab = 0;
constexpr int32_t kKindSchematicsTab = 1;
constexpr int32_t kKindClose = 2;
constexpr int32_t kKindFunction = 3;
constexpr int32_t kKindFile = 4;

// The choose, the game's `on_schematic_card_pressed`: the file is read and planned once --
// the plan's cell count is the build line's number -- and handed to the wand the item's own
// presses drive. False with the reason printed, which is the game's `hint_flash` as a line.
bool choose_wand_file(const std::string& path, int32_t& planned) {
    std::string error;
    if (!ensure_paste_palette(error)) {
        std::printf("[v1] wand: %s\n", error.c_str());
        std::fflush(stdout);
        return false;
    }
    VoxelEngine::schematic::SchematicData file;
    VoxelEngine::schematic::PastePlan plan;
    if (!plan_paste_file(path, 0, 0, 0, VoxelEngine::schematic::PasteOptions{}, file, plan,
                         error)) {
        std::printf("[v1] wand: could not read %s: %s\n", path.c_str(), error.c_str());
        std::fflush(stdout);
        return false;
    }
    wand_tool().set_file(path);
    planned = static_cast<int32_t>(plan.size());
    std::printf("[v1] wand: build file %s, %d cells planned\n", path.c_str(), planned);
    std::fflush(stdout);
    return true;
}

} // namespace

void Hud::wand_pointer(Window* window, float px, float py, double wheel_notches) {
    (void)window;
    (void)px;
    (void)py;
    // The wheel scrolls the card grid, up toward the top: one row a notch, the tile plus its
    // gap, clamped by the draw to what the page actually holds.
    if (wheel_notches != 0.0) {
        // The draw's own tile and gap at the current scale: 72 and 12 units.
        const float row = (72.0f + 12.0f) * scale_;
        wand_.scroll -= static_cast<float>(wheel_notches) * row;
    }
    const bool down = window != nullptr && window->mouse_down(MouseButton::kLeft);
    const bool edge = down && !wand_.left_down;
    wand_.left_down = down;
    if (!edge || wand_.hover < 0) return;
    const HudWandCard& card = wand_.cards[static_cast<size_t>(wand_.hover)];
    switch (card.kind) {
        case kKindToolsTab:
            wand_.page = "tools";
            break;
        case kKindSchematicsTab:
            wand_.page = "schematics";
            break;
        case kKindClose:
            close_wand_menu();
            break;
        case kKindFunction:
            // The paste needs a build file, so picking it turns to the tab where one is
            // chosen -- the game's `on_tool_card_pressed`.
            wand_.page = "schematics";
            break;
        case kKindFile:
            if (card.index >= 0 &&
                card.index < static_cast<int32_t>(wand_.files.size())) {
                const std::string& path = wand_.files[static_cast<size_t>(card.index)];
                if (choose_wand_file(path, wand_.planned)) {
                    wand_.file = path;
                    wand_.file_label = wand_file_label(path);
                    // A chosen file stales the ghost the way the game's `choose_file`
                    // cancels its preview: the plan on screen was for the old build.
                    wand_tool().cancel();
                    wand_.page = "tools";
                }
            }
            break;
        default:
            break;
    }
}

} // namespace detail
} // namespace vk1
