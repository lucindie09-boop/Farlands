// The game's `settings.cfg`: sections, the order of the rows, and the one-time import.

#include "doctest.h"

#include "ui/settings_cfg.hpp"
#include "ui/settings_table.hpp"
#include "ui/v1_settings_table.hpp"

#include <string>

using farlands::ui::cfg_file::Load;
using farlands::ui::table_file::Store;

namespace {

// One real row's address and text, so the test moves a row the table actually has.
const farlands::ui::Row* find_row(const char* key) {
    for (size_t page = 0; page < farlands::ui::table::kPageCount; ++page) {
        const auto& current = farlands::ui::table::kPages[page];
        for (size_t i = 0; i < farlands::ui::table::page_row_count(current); ++i) {
            const farlands::ui::Row* row = farlands::ui::table::page_row(current, i);
            if (row != nullptr && row->key == key) return row;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("settings.cfg groups its rows under the sections their addresses name") {
    const Store defaults = farlands::ui::table_file::default_store();
    Store store = defaults;
    store.set("render/distance", "16");
    store.set("gui/scale", "3");
    const std::string text = farlands::ui::cfg_file::format_file(store);
    CHECK(text.find("[render]\n") != std::string::npos);
    CHECK(text.find("[gui]\n") != std::string::npos);
    CHECK(text.find("distance=16\n") != std::string::npos);
    CHECK(text.find("scale=3\n") != std::string::npos);
    // A default is not a value someone chose, so it is not in the file.
    CHECK(text.find("smooth_lighting") == std::string::npos);
}

TEST_CASE("settings.cfg reads back what it wrote") {
    const Store defaults = farlands::ui::table_file::default_store();
    Store store = defaults;
    store.set("render/distance", "16");
    store.set("lighting/cloud_layers", "1");
    const std::string text = farlands::ui::cfg_file::format_file(store);
    const Load loaded = farlands::ui::cfg_file::parse_file(text, defaults);
    CHECK(loaded.set_rows == 2);
    CHECK(loaded.messages.empty());
    const auto* distance = loaded.store.find("render/distance");
    CHECK(distance != nullptr);
    CHECK(distance->text == "16");
}

TEST_CASE("settings.cfg refuses an unknown key and a value its row cannot hold") {
    const Store defaults = farlands::ui::table_file::default_store();
    const Load loaded = farlands::ui::cfg_file::parse_file(
        "[render]\ndistance=16\nnot_a_row=3\n[gui]\nscale=lots\n", defaults);
    CHECK(loaded.set_rows == 1);
    CHECK(loaded.messages.size() == 2);
    CHECK(loaded.messages[0].find("not_a_row") != std::string::npos);
    CHECK(loaded.messages[1].find("scale") != std::string::npos);
}

TEST_CASE("a line before any section is left out, not guessed at") {
    const Store defaults = farlands::ui::table_file::default_store();
    const Load loaded =
        farlands::ui::cfg_file::parse_file("distance=16\n[render]\ndistance=12\n", defaults);
    CHECK(loaded.set_rows == 1);
    CHECK(loaded.messages.size() == 1);
    const auto* distance = loaded.store.find("render/distance");
    CHECK(distance != nullptr);
    CHECK(distance->text == "12");
}

TEST_CASE("the old file's rows import into the new file's addresses") {
    // `v1_settings.cfg` carried `section/key=value` lines; `table_file::parse_file` reads
    // them, which is what the import step calls.
    const Store defaults = farlands::ui::table_file::default_store();
    const auto old = farlands::ui::table_file::parse_file(
        "# Farlands V1 settings, game rows.\nrender/distance=20\n", defaults);
    CHECK(old.set_rows == 1);
    const std::string text = farlands::ui::cfg_file::format_file(old.store);
    CHECK(text.find("[render]\ndistance=20\n") != std::string::npos);
}

TEST_CASE("the row the test moves is one the table actually holds") {
    CHECK(find_row("distance") != nullptr);
    CHECK(find_row("scale") != nullptr);
}
