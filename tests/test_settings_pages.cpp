// Brief 41's rules: the settings page's filter, its section rail and the Shaders page read from
// `data/shaders.json`. Plain strings and numbers, no window and no file.

#include "doctest.h"

#include "ui/settings_jumps.hpp"
#include "ui/settings_search.hpp"
#include "ui/shaders_page.hpp"
#include "ui/tools_page.hpp"
#include "ui/v1_settings_table.hpp"

#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace search = farlands::ui::search;
namespace jumps = farlands::ui::jumps;
namespace shaders = farlands::ui::shaders_page;

namespace {

// A page of rows with the labels the search tests need.
constexpr farlands::ui::Row kRows[] = {
    {"fog", "Fog", farlands::ui::RowKind::kToggle},
    {"fog_density", "Fog Density", farlands::ui::RowKind::kSlider, 0.0, 1.0, 0.05},
    {"render_distance", "Render Distance", farlands::ui::RowKind::kSlider, 2.0, 32.0, 1.0},
    {"clouds", "Cloud Layers", farlands::ui::RowKind::kSlider, 0.0, 3.0, 1.0},
};

constexpr size_t kRowCount = sizeof(kRows) / sizeof(kRows[0]);

}  // namespace

TEST_CASE("the needle is trimmed and lowercased, and an empty one matches everything") {
    CHECK(search::lower("Fog Density") == "fog density");
    CHECK(search::lower("abcXYZ") == "abcxyz");
    CHECK(search::trim("  fog \t") == "fog");
    CHECK(search::trim("fog") == "fog");
    CHECK(search::trim("   ") == "");
    CHECK(search::needle_of("  Fog ") == "fog");
    // An empty needle is the page as it was built.
    CHECK(search::matches("fog density", ""));
    CHECK(search::matches("fog density", "fog"));
    CHECK(search::matches("fog density", "density"));
    CHECK(search::matches("fog density", "g de"));
    CHECK_FALSE(search::matches("fog density", "cloud"));
    // The match is on the label, so a key that is not in the label does not hit.
    CHECK_FALSE(search::matches("render distance", "render_distance"));
}

TEST_CASE("a page's filter keeps the row order and counts what it shows") {
    const search::Result all = search::apply(kRows, kRowCount, "");
    CHECK(all.shown == 4);
    CHECK(all.rows == 4);
    CHECK_FALSE(all.nothing_matched());

    const search::Result fog = search::apply(kRows, kRowCount, "FOG");
    CHECK(fog.shown == 2);
    CHECK(fog.visible[0] == 1);
    CHECK(fog.visible[1] == 1);
    CHECK(fog.visible[2] == 0);
    CHECK(fog.visible[3] == 0);

    const search::Result none = search::apply(kRows, kRowCount, "zzz");
    CHECK(none.shown == 0);
    CHECK(none.nothing_matched());

    // An empty page is not a page with no matches: there is nothing to filter.
    const search::Result empty = search::apply(nullptr, 0, "fog");
    CHECK(empty.shown == 0);
    CHECK_FALSE(empty.nothing_matched());
}

TEST_CASE("a section's heading lives while a row under it is shown") {
    const search::Result fog = search::apply(kRows, kRowCount, "fog");
    CHECK(search::section_shown(fog.visible.data(), 0, 2));
    CHECK_FALSE(search::section_shown(fog.visible.data(), 2, 2));
    CHECK_FALSE(search::section_shown(nullptr, 0, 2));
}

TEST_CASE("the rail's sections are the page's, with the row each one starts at") {
    // A page of two sections: three rows, then two.
    constexpr farlands::ui::Section page_sections[2] = {
        {"First", "first", kRows, 3},
        {"Second", "second", kRows + 3, 1},
    };
    farlands::ui::table::Page page;
    page.title = "Test";
    page.sections = page_sections;
    page.section_count = 2;

    jumps::Section sections[4];
    int32_t count = 0;
    CHECK(jumps::sections_of(page, sections, 4, count));
    CHECK(count == 2);
    CHECK(sections[0].title == "First");
    CHECK(sections[0].first_row == 0);
    CHECK(sections[0].row_count == 3);
    CHECK(sections[1].title == "Second");
    CHECK(sections[1].first_row == 3);
    CHECK(sections[1].row_count == 1);

    // A caller's array that cannot hold the page is a refusal, not a silent truncation.
    CHECK_FALSE(jumps::sections_of(page, sections, 1, count));
    // A page with no sections is not a failure.
    farlands::ui::table::Page bare;
    CHECK(jumps::sections_of(bare, sections, 4, count));
    CHECK(count == 0);
}

TEST_CASE("the lit section is the last one whose first row has passed the top") {
    const jumps::Section sections[3] = {{"A", 0, 3}, {"B", 3, 4}, {"C", 7, 2}};
    CHECK(jumps::active(sections, 3, 0) == 0);
    CHECK(jumps::active(sections, 3, 2) == 0);
    CHECK(jumps::active(sections, 3, 3) == 1);
    CHECK(jumps::active(sections, 3, 6) == 1);
    CHECK(jumps::active(sections, 3, 7) == 2);
    CHECK(jumps::active(sections, 3, 99) == 2);
    CHECK(jumps::active(nullptr, 0, 0) == -1);
}

TEST_CASE("a jump puts the section at the top, less the plate's halo") {
    const jumps::Section section{"B", 3, 4};
    // Three rows at 17 units, less a 4-unit halo.
    CHECK(jumps::jump_offset(section, 17.0f, 4.0f) == doctest::Approx(47.0f));
    // A target inside the halo is the page's top.
    CHECK(jumps::jump_offset(jumps::Section{"A", 0, 3}, 17.0f, 4.0f) == 0.0f);
    CHECK(jumps::jump_offset(jumps::Section{"A", 0, 3}, 17.0f, 0.0f) == 0.0f);
    // The rail is drawn only for a page longer than its pane.
    CHECK(jumps::shown(20, 8));
    CHECK_FALSE(jumps::shown(8, 8));
    CHECK_FALSE(jumps::shown(20, 0));
}

TEST_CASE("the shaders file becomes one switch a shader and one row a parameter") {
    const std::string text = R"({
      "kinds": [ { "kind": "world", "name": "World Shaders" },
                 { "kind": "filter", "name": "Colour Filters" } ],
      "shaders": [
        { "id": "anime", "name": "Hand Drawn", "kind": "world", "enabled": false,
          "params": [
            { "key": "anime_flatten", "label": "Flat Colour", "type": "float",
              "default": 0.8, "min": 0.0, "max": 1.0, "step": 0.05 },
            { "key": "anime_radius", "label": "Colour Window", "type": "float",
              "default": 2.0, "min": 1.0, "max": 3.0, "step": 1.0, "suffix": " px" }
          ] },
        { "id": "bend", "name": "World Bend", "kind": "world", "enable_key": "world_bend_on",
          "params": [ { "key": "world_bend", "label": "Bend", "type": "float",
                        "default": 0.7, "min": 0.0, "max": 1.0, "step": 0.01 } ] },
        { "id": "sepia", "name": "Sepia", "kind": "filter", "enabled": true,
          "params": [ { "key": "sepia_strength", "label": "Strength", "type": "float",
                        "default": 1.0, "min": 0.0, "max": 1.0, "step": 0.05 } ] }
      ]
    })";
    shaders::Document document;
    std::string error;
    CHECK(shaders::parse(text, document, &error));
    CHECK(error.empty());
    CHECK(document.kinds.size() == 2);
    CHECK(document.entries.size() == 3);
    CHECK(document.entries[0].switch_key() == "shader_anime_on");
    CHECK(document.entries[1].switch_key() == "world_bend_on");
    CHECK(document.entries[2].enabled);

    shaders::Page page;
    shaders::build(document, page);
    // One row a shader: its parameters live on its own page, not on the list.
    CHECK(page.rows.size() == 3);
    CHECK(page.sections.size() == 2);
    CHECK(page.sections[0].title == "World Shaders");
    CHECK(page.sections[0].row_count == 2);
    CHECK(page.sections[1].title == "Colour Filters");
    CHECK(page.sections[1].row_count == 1);
    // The row is the shader's name, keyed by its own switch, and it names the shader it opens.
    CHECK(page.rows[0].label == "Hand Drawn");
    CHECK(page.rows[0].key == "shader_anime_on");
    CHECK(page.rows[0].kind == farlands::ui::RowKind::kToggle);
    CHECK(page.rows[1].key == "world_bend_on");
    CHECK(page.rows[2].key == "shader_sepia_on");
    CHECK(page.shader_of_row.size() == 3);
    CHECK(page.shader_of_row[0] == 0);
    CHECK(page.shader_of_row[1] == 1);
    CHECK(page.shader_of_row[2] == 2);

    // A shader's own page: its parameters in the file's order, with the file's ranges, and no
    // switch of its own -- that would be the same switch twice, one page apart.
    shaders::Page detail;
    shaders::build_detail(document.entries[0], detail);
    CHECK(detail.rows.size() == 2);
    CHECK(detail.sections.size() == 1);
    CHECK(detail.sections[0].title.empty());
    CHECK(detail.sections[0].row_count == 2);
    CHECK(detail.rows[0].key == "anime_flatten");
    CHECK(detail.rows[0].label == "Flat Colour");
    CHECK(detail.rows[0].kind == farlands::ui::RowKind::kSlider);
    CHECK(detail.rows[0].min_value == 0.0);
    CHECK(detail.rows[0].max_value == 1.0);
    CHECK(detail.rows[0].step == doctest::Approx(0.05));
    CHECK(detail.rows[0].default_number == doctest::Approx(0.8));
    CHECK(detail.rows[1].key == "anime_radius");
    CHECK(detail.rows[1].max_value == 3.0);
}

TEST_CASE("a kind with no shader is not a section, and a bad file is refused") {
    const std::string text = R"({
      "kinds": [ { "kind": "world", "name": "World Shaders" },
                 { "kind": "camera", "name": "Camera Effects" } ],
      "shaders": [ { "id": "anime", "name": "Hand Drawn", "kind": "world", "params": [] } ]
    })";
    shaders::Document document;
    CHECK(shaders::parse(text, document, nullptr));
    shaders::Page page;
    shaders::build(document, page);
    CHECK(page.sections.size() == 1);
    CHECK(page.sections[0].title == "World Shaders");
    CHECK(page.rows.size() == 1);

    shaders::Document bad;
    std::string error;
    CHECK_FALSE(shaders::parse("[]", bad, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(shaders::parse("{\"kinds\": []}", bad, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("the tools page keeps every row and says which ones this build answers") {
    // Six rows, in the game's order plus the skeleton's own spawn: the three makers and the
    // three spawns.
    CHECK(farlands::ui::tools_page::kEntryCount == 6);
    CHECK(std::string(farlands::ui::tools_page::kEntries[0].key) == "tool_skin_maker");
    CHECK(std::string(farlands::ui::tools_page::kEntries[3].key) == "tool_spawn_goblin");
    CHECK(std::string(farlands::ui::tools_page::kEntries[4].key) == "tool_spawn_zombie");
    CHECK(std::string(farlands::ui::tools_page::kEntries[5].key) == "tool_spawn_skeleton");
    // All six answer: the three makers are screens and the spawns print their sentence. A row
    // is refused by name rather than dropped if a build ever loses one.
    CHECK(farlands::ui::tools_page::available_count() == 6);
    CHECK(farlands::ui::tools_page::kEntries[1].available);
    CHECK(std::string(farlands::ui::tools_page::kEntries[1].answer).find("block tools") !=
          std::string::npos);
    // A key names its row, and a key the page does not hold is null.
    CHECK(farlands::ui::tools_page::find("tool_liquid_lab") != nullptr);
    CHECK(farlands::ui::tools_page::find("tool_nothing") == nullptr);
    CHECK(farlands::ui::tools_page::find(nullptr) == nullptr);
}

TEST_CASE("the shaders block round-trips through the settings file's text") {
    // The game's shape, in V1's flat file: a `[shaders]` header and one `key=value` a row.
    const std::vector<shaders::CfgRow> rows{{"anime_flatten", "0.8"}, {"world_bend_on", "0"}};
    const std::string text = std::string("[render]\ndistance=16\n") + shaders::format_cfg(rows);
    std::vector<shaders::CfgRow> read;
    shaders::parse_cfg(text, read);
    CHECK(read.size() == 2);
    CHECK(read[0].key == "anime_flatten");
    CHECK(read[0].text == "0.8");
    CHECK(read[1].key == "world_bend_on");
    // A line outside the block belongs to another section and is not read here.
    std::vector<shaders::CfgRow> none;
    shaders::parse_cfg("[render]\ndistance=16\n", none);
    CHECK(none.empty());
    // And the block is invisible to the table's own parser: its header is not a row, and its keys
    // carry no `/`, so a shader row never lands in the table's store as a half-known key.
    const farlands::ui::table_file::Load loaded =
        farlands::ui::table_file::parse_file(text, farlands::ui::table_file::default_store());
    CHECK(loaded.store.find("shaders/anime_flatten") == nullptr);
    // The header is not a malformed row: a block V1 writes is a file V1 reads without a message.
    CHECK(loaded.messages.empty());
}
