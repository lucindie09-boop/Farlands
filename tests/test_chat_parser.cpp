#include "ui/chat_line.hpp"

#include "doctest.h"

using namespace farlands::chat;

TEST_CASE("chat line: the word under the caret starts after the last space") {
    const String text = "/give diamond 5";

    // Caret at the very start: an empty word at 0.
    WordSpan at_start = word_span(text, 0);
    CHECK(at_start.start == 0);
    CHECK(at_start.length == 0);

    // Caret inside the first word, not at its end: the span is the WHOLE word, which
    // is what makes Tab replace it rather than insert after the caret.
    WordSpan in_word = word_span(text, 3);
    CHECK(in_word.start == 0);
    CHECK(in_word.length == 3);
    CHECK(word_at(text, in_word) == "/gi");

    // Caret at the end of the line: the last word, whole.
    WordSpan at_end = word_span(text, static_cast<int32_t>(text.size()));
    CHECK(at_end.start == 14);
    CHECK(word_at(text, at_end) == "5");
    CHECK(prefix_before(text, at_end) == "/give diamond ");

    // Right after a space: an empty word (an argument position, where a hint is shown).
    WordSpan after_space = word_span(text, 6);
    CHECK(after_space.length == 0);
    CHECK(prefix_before(text, after_space) == "/give ");

    // A caret past the end is clamped rather than reading out of bounds.
    WordSpan clamped = word_span(text, 999);
    CHECK(clamped.start == 14);
}

TEST_CASE("chat line: splitting matches the node's split on spaces") {
    const std::vector<String> parts = split_words("  /give   diamond  5 ");
    CHECK(parts.size() == 3);
    CHECK(parts[0] == "/give");
    CHECK(parts[1] == "diamond");
    CHECK(parts[2] == "5");

    CHECK(split_words("").empty());
    CHECK(split_words("   ").empty());
    CHECK(join_words(parts) == "/give diamond 5");
}

TEST_CASE("chat line: quotes group an argument, unclosed quotes keep the rest") {
    const std::vector<String> quoted = split_words_quoted("/paste \"my big build\" overwrite");
    CHECK(quoted.size() == 3);
    CHECK(quoted[0] == "/paste");
    CHECK(quoted[1] == "my big build");
    CHECK(quoted[2] == "overwrite");

    // An empty quoted word is a word the player typed, not a dropped one.
    const std::vector<String> empty_quoted = split_words_quoted("/paste \"\"");
    CHECK(empty_quoted.size() == 2);
    CHECK(empty_quoted[1].empty());

    // Unclosed: the rest of the line is the word.
    const std::vector<String> unclosed = split_words_quoted("/paste \"half a name");
    CHECK(unclosed.size() == 2);
    CHECK(unclosed[1] == "half a name");

    // Unquoted lines split exactly as the plain split does.
    CHECK(split_words_quoted("/time set day") == split_words("/time set day"));
}

TEST_CASE("chat line: the command head is the first word, lowercased") {
    CHECK(is_command("/give diamond"));
    CHECK(is_command("  /give diamond"));
    CHECK_FALSE(is_command("hello"));
    CHECK_FALSE(is_command(""));

    CHECK(command_head("/Give diamond") == "/give");
    CHECK(command_head("  /time set Day ") == "/time");
    CHECK(command_head("") == "");
    CHECK(command_head("   ") == "");
}

TEST_CASE("chat line: completion filters by prefix in the pool's order") {
    const std::vector<String> pool{"/fly", "/give", "/genstats", "/time", "/tp"};

    // Two, not three: the pool holds /give and /genstats beginning with "/g", and
    // /genstats is the only other one. An earlier count of three here was the
    // author's hand arithmetic, not the rule.
    const std::vector<String> g = candidates("/g", pool);
    CHECK(g.size() == 2);
    CHECK(g[0] == "/give");
    CHECK(g[1] == "/genstats");

    // An empty word matches the whole pool: a first Tab on a bare slash.
    CHECK(candidates("", pool).size() == pool.size());

    // Case-sensitive, as the node is: a capital G completes nothing.
    CHECK(candidates("/G", pool).empty());

    // A word longer than a candidate cannot match, and must not read past it.
    CHECK(candidates("/giveaway", pool).empty());
}

TEST_CASE("chat line: history is a bounded cursor into the past") {
    History history(3);
    CHECK(history.empty());

    history.add("first");
    history.add("second");
    history.add("third");
    CHECK(history.size() == 3);

    // Up walks backwards from the newest.
    String out;
    CHECK(history.back(out));
    CHECK(out == "third");
    CHECK(history.back(out));
    CHECK(out == "second");
    CHECK(history.back(out));
    CHECK(out == "first");
    // At the oldest it stays put rather than wrapping.
    CHECK(history.back(out));
    CHECK(out == "first");

    // Down walks toward the present, and past the newest clears the input.
    CHECK(history.forward(out));
    CHECK(out == "second");
    CHECK(history.forward(out));
    CHECK(out == "third");
    CHECK(history.forward(out));
    CHECK(out.empty());
    CHECK(history.cursor() == -1);
    // Not browsing: down does nothing at all.
    CHECK_FALSE(history.forward(out));
}

TEST_CASE("chat line: history drops the oldest past its capacity, and trims") {
    History history(2);
    history.add("  one  ");
    history.add("two");
    history.add("three");

    CHECK(history.size() == 2);
    CHECK(history.lines()[0] == "two");
    CHECK(history.lines()[1] == "three");

    // Empty and whitespace-only submissions are not history.
    history.add("   ");
    history.add("");
    CHECK(history.size() == 2);

    // A new line resets the cursor, so the next Up starts at the newest again.
    String out;
    CHECK(history.back(out));
    CHECK(out == "three");
    history.add("four");
    CHECK(history.cursor() == -1);
    CHECK(history.back(out));
    CHECK(out == "four");
}

TEST_CASE("chat line: history on an empty list does nothing") {
    History history;
    String out = "unchanged";
    CHECK_FALSE(history.back(out));
    CHECK_FALSE(history.forward(out));
    CHECK(out == "unchanged");
    CHECK(history.cursor() == -1);
    // A capacity of zero or less is clamped to one rather than crashing.
    History degenerate(0);
    degenerate.add("a");
    degenerate.add("b");
    CHECK(degenerate.size() == 1);
    CHECK(degenerate.lines()[0] == "b");
}
