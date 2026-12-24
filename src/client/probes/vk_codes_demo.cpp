// `--export-codes`: the crosshair's (`FC-`) and the block outline's (`FO-`) share codes, each
// exported from the menu's own tables and imported back, printed with no window and no world.
// This used to be `run_codes_demo` in `src/client/ui/vk_menu_codes.cpp`; as a probe it lives in
// the probes binary, so the game carries no demo code.

#include "src/client/probes/probes.hpp"

#include "src/client/ui/vk_menu.hpp"
#include "src/client/ui/vk_menu_codes.hpp"

#include <cstddef>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

// `vk_menu_codes.cpp`'s payload sizes, kept there for the codec's own export and import; the
// demo prints them, so it carries the same two numbers.
constexpr size_t kCrosshairBytes = 26;  // version + flags + 8 words + 2 colours
constexpr size_t kOutlineBytes = 30;    // version + flags + 10 words + 2 colours

} // namespace

void run_codes_demo() {
    // The menu's tables and no window: the rows are the page's own values, so a code written
    // and read back here is the one the page would write.
    Menu menu;
    const std::string crosshair = menu.export_share_code(false);
    const std::string outline = menu.export_share_code(true);
    std::printf("[v1] codes: crosshair %s (%d bytes)\n", crosshair.c_str(),
                static_cast<int>(kCrosshairBytes));
    std::printf("[v1] codes: outline %s (%d bytes)\n", outline.c_str(),
                static_cast<int>(kOutlineBytes));
    // Move both areas off their defaults, then import the codes back: every row a code
    // carries has to come back to the value it was written with.
    const double length = menu.value_of("cross_length");
    const double thickness = menu.value_of("outline_thickness");
    menu.set_number("cross_length", 25.0);
    menu.set_number("outline_thickness", 0.5);
    const bool crosshair_ok = menu.import_share_code(crosshair);
    const bool outline_ok = menu.import_share_code(outline);
    const bool crosshair_back = menu.value_of("cross_length") == length;
    const bool outline_back = menu.value_of("outline_thickness") == thickness;
    std::printf("[v1] codes: imported %s and %s, cross length back at %.0f %s, outline "
                "thickness back at %.2f %s\n",
                crosshair_ok ? "crosshair" : "NOT crosshair",
                outline_ok ? "outline" : "NOT outline", length,
                crosshair_back ? "yes" : "NO", thickness, outline_back ? "yes" : "NO");
    const bool matches = crosshair_ok && outline_ok && crosshair_back && outline_back;
    std::printf("[v1] codes: round trip -- %s\n", matches ? "matches" : "DOES NOT MATCH");
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
