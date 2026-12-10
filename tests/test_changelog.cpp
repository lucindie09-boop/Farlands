#include "doctest.h"

#include "ui/changelog.hpp"

using farlands::ui::Changelog;

TEST_CASE("changelog: the version and the entries keep the file's order") {
    const std::string text =
        "{\n"
        "  \"version\": \"0.1\",\n"
        "  \"entries\": [\n"
        "    \"Falling-block cover between the title and the world\",\n"
        "    \"Greedy-meshed chunks with three LOD tiers\",\n"
        "    \"Coloured block light, and a sky under roofs\"\n"
        "  ]\n"
        "}\n";
    Changelog log;
    CHECK(farlands::ui::parse_changelog(text, log));
    CHECK(log.version == "0.1");
    CHECK(log.entries.size() == 3);
    CHECK(log.entries[0] == "Falling-block cover between the title and the world");
    CHECK(log.entries[1] == "Greedy-meshed chunks with three LOD tiers");
    CHECK(log.entries[2] == "Coloured block light, and a sky under roofs");
    CHECK_FALSE(log.empty());
}

TEST_CASE("changelog: a long file is capped, not refused") {
    std::string text = "{\"version\": \"1.0\", \"entries\": [";
    for (int32_t i = 0; i < 12; ++i) {
        if (i > 0) text += ", ";
        text += "\"line " + std::to_string(i) + "\"";
    }
    text += "]}";
    Changelog log;
    CHECK(farlands::ui::parse_changelog(text, log));
    CHECK(log.entries.size() == farlands::ui::kMaxChangelogEntries);
    CHECK(log.entries[0] == "line 0");
    CHECK(log.entries.back() == "line 7");
}

TEST_CASE("changelog: a malformed file is false and leaves nothing to draw") {
    Changelog log;
    // An array root is the block table's shape, not this file's.
    CHECK_FALSE(farlands::ui::parse_changelog("[]", log));
    CHECK(log.empty());
    // A missing version, a missing list, and an entry that is not a string.
    CHECK_FALSE(farlands::ui::parse_changelog("{\"entries\": []}", log));
    CHECK_FALSE(farlands::ui::parse_changelog("{\"version\": \"1\"}", log));
    CHECK_FALSE(farlands::ui::parse_changelog("{\"version\": \"1\", \"entries\": [1]}", log));
    CHECK_FALSE(farlands::ui::parse_changelog("not json", log));
    // An empty list is valid: the card shows its heading and no body.
    CHECK(farlands::ui::parse_changelog("{\"version\": \"1\", \"entries\": []}", log));
    CHECK(log.version == "1");
    CHECK(log.empty());
}
