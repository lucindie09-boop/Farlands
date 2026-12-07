// The two HUD helpers' rules, pinned where an engine cannot be: what a name reads
// as, and where a slot's icon sits.
//
// Both were GDScript (scripts/item_names.gd, scripts/block_icon_art.gd) until the
// native hotbar stopped loading them by path. probes/probe_hud_helpers.gd holds the
// whole answers — the registry's own names, the icons' pixels — recorded from the
// scripts; these are the rules underneath them, which a probe cannot explain when
// they move.
#include "doctest.h"
#include "ui/block_icon_art.hpp"
#include "ui/item_names.hpp"

#include <string>
#include <unordered_map>

using VoxelEngine::icon_box;
using VoxelEngine::name_for;
using VoxelEngine::parse_display_names;
using VoxelEngine::title_case;

namespace {

const std::unordered_map<std::string, std::string> kNoDisplay;

} // namespace

TEST_CASE("item names: a registry name reads as a title, one space between words") {
    CHECK(title_case("oak planks") == "Oak Planks");
    CHECK(title_case("stone") == "Stone");
    CHECK(title_case("") == "");
    // `split(" ", false)`: runs of spaces collapse rather than making empty words.
    CHECK(title_case("a  b") == "A B");
    CHECK(title_case(" leading and trailing ") == "Leading And Trailing");
    // The underscore is the registry's separator; title_case does not own it.
    CHECK(title_case("torch_blue") == "Torch_blue");
    CHECK(title_case("AIR") == "AIR");
}

TEST_CASE("item names: underscores become spaces and the first letter is raised") {
    CHECK(name_for(7, "oak_log", kNoDisplay) == "Oak Log");
    CHECK(name_for(64, "stone_wall_w", kNoDisplay) == "Stone Wall W");
}

TEST_CASE("item names: an id no registry knows is still named") {
    CHECK(name_for(250, "", kNoDisplay) == "Block 250");
    // ChunkManager answers "air" for every item, so an "air" name is no name.
    CHECK(name_for(1024, "air", kNoDisplay) == "Block 1024");
    CHECK(name_for(1024, "AIR", kNoDisplay) == "Block 1024");
}

TEST_CASE("item names: a display override is what the player reads, underscores and all") {
    const std::unordered_map<std::string, std::string> display = {
        {"surface_water", "Surface Water"},
        {"thrown_rod", "Fishing Rod"},
    };
    CHECK(name_for(5, "surface_water", display) == "Surface Water");
    CHECK(name_for(1030, "thrown_rod", display) == "Fishing Rod");
    // Overrides are keyed by registry name: a name with no entry keeps its own.
    CHECK(name_for(6, "water", display) == "Water");
    // The air fallback is looked up too, exactly as the script ordered it.
    CHECK(name_for(250, "", display) == "Block 250");
}

TEST_CASE("item names: the display table comes out of items.json or is empty") {
    const std::string json = R"({"items": [{"name": "a_b", "display": "A B"},
        {"name": "plain"}, {"display": "NAMELESS"}, 7, {"name": 5, "display": "x"}]})";
    const auto display = parse_display_names(json);
    CHECK(display.size() == 1);
    CHECK(display.at("a_b") == "A B");
    // A missing or malformed file leaves every name its own display name.
    CHECK(parse_display_names("").empty());
    CHECK(parse_display_names("{not json").empty());
    CHECK(parse_display_names(R"({"items": 5})").empty());
}

TEST_CASE("icon layout: the art's 16-unit box is centred in the slot at every scale") {
    const auto wide = icon_box(10.0, 20.0, 40.0, 30.0, 2.0);
    CHECK(wide.size == 32.0);
    CHECK(wide.x == 14.0);
    // A slot shorter than the icon puts it up by half the difference, not at the top.
    CHECK(wide.y == 19.0);

    const auto exact = icon_box(0.0, 0.0, 16.0, 16.0, 1.0);
    CHECK(exact.x == 0.0);
    CHECK(exact.y == 0.0);
    CHECK(exact.size == 16.0);

    const auto odd = icon_box(3.5, 7.5, 39.0, 21.0, 1.5);
    CHECK(odd.size == 24.0);
    CHECK(odd.x == 11.0);
    CHECK(odd.y == 6.0);
}
