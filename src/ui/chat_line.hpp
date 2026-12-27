#pragma once

// The chat box's *line logic* without the engine: where the word under the caret
// starts, which candidates complete it, what the command head is, and the history a
// Tab or an Up walks.
//
// It is here rather than in the client's chat box because it is the part of the
// chat that needs no window: the client's `Chat`
// (src/client/ui/vk_chat*.cpp) keeps the input
// box, the ghost label, the fonts and the message log, and asks this header for
// every decision. The behaviour is lifted from that file line for line, including
// the two details that are easy to "improve" wrongly:
//
//   * the word under the caret starts AFTER the last space before the caret, so a
//     caret inside a word completes from the word's own beginning (not from the
//     caret), which is what makes Tab mid-word replace the whole word;
//   * history is a cursor into the past, not a stack: -1 means "not browsing", each
//     step goes one line further back, and stepping forward past the newest line
//     gives the empty string rather than the oldest line.
//
// Header-only and inline on purpose: the test binary links a fixed source list, so a
// new .cpp would not be compiled by it, and this logic is worth doctests.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace farlands::chat {

using String = std::string;
using StringView = std::string_view;

// The client's history bound: the chat box keeps one of these and walks it.
inline constexpr int32_t kHistorySize = 64;

// ---------------------------------------------------------------------------
// Words
// ---------------------------------------------------------------------------

[[nodiscard]] inline bool is_space(char c) { return c == ' ' || c == '\t'; }

// `strip_edges()` as the game applies it before anything else happens.
[[nodiscard]] inline String trim(StringView text) {
    std::size_t start = 0;
    std::size_t end = text.size();
    while (start < end && is_space(text[start])) ++start;
    while (end > start && is_space(text[end - 1])) --end;
    return String(text.substr(start, end - start));
}

// The split the game uses: on spaces, empty parts dropped (String::split(" ", false)).
// A tab counts as a separator here because a pasted command can carry one and the
// game's own split would keep it inside the word.
[[nodiscard]] inline std::vector<String> split_words(StringView line) {
    std::vector<String> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && is_space(line[i])) ++i;
        const std::size_t start = i;
        while (i < line.size() && !is_space(line[i])) ++i;
        if (i > start) out.emplace_back(line.substr(start, i - start));
    }
    return out;
}

// The same split, but a double-quoted run is ONE word with the quotes removed, so
// `/paste "my big build"` names one file. An unclosed quote takes the rest of the
// line: the alternative is dropping an argument the player clearly typed, and a
// message about a file that does not exist is the better failure.
[[nodiscard]] inline std::vector<String> split_words_quoted(StringView line) {
    std::vector<String> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && is_space(line[i])) ++i;
        if (i >= line.size()) break;
        String word;
        if (line[i] == '"') {
            ++i;
            while (i < line.size() && line[i] != '"') word.push_back(line[i++]);
            if (i < line.size()) ++i;  // the closing quote
            out.push_back(word);       // may be empty: "" is a word the player typed
            continue;
        }
        const std::size_t start = i;
        while (i < line.size() && !is_space(line[i])) ++i;
        out.emplace_back(line.substr(start, i - start));
    }
    return out;
}

[[nodiscard]] inline String join_words(const std::vector<String>& words) {
    String out;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (i != 0) out.push_back(' ');
        out += words[i];
    }
    return out;
}

// ---------------------------------------------------------------------------
// The word under the caret
// ---------------------------------------------------------------------------

struct WordSpan {
    int32_t start = 0;
    int32_t length = 0;
};

// The caret is a byte index into `text`; the span is the word it sits in or at the
// end of. A caret at the start, or right after a space, is an empty word -- which is
// an argument position, and the game shows a hint there instead of completing.
[[nodiscard]] inline WordSpan word_span(StringView text, int32_t caret) {
    const int32_t size = static_cast<int32_t>(text.size());
    const int32_t at = std::clamp(caret, 0, size);
    int32_t start = 0;
    for (int32_t i = at; i > 0; --i) {
        if (text[static_cast<std::size_t>(i - 1)] == ' ') {
            start = i;
            break;
        }
    }
    return WordSpan{start, at - start};
}

[[nodiscard]] inline StringView prefix_before(StringView text, WordSpan span) {
    const std::size_t start = static_cast<std::size_t>(std::max(span.start, 0));
    return text.substr(0, std::min(start, text.size()));
}

[[nodiscard]] inline StringView word_at(StringView text, WordSpan span) {
    const std::size_t start = static_cast<std::size_t>(std::max(span.start, 0));
    const std::size_t length = static_cast<std::size_t>(std::max(span.length, 0));
    return text.substr(start, length);
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

[[nodiscard]] inline bool is_command(StringView line) {
    const String trimmed = trim(line);
    return !trimmed.empty() && trimmed.front() == '/';
}

[[nodiscard]] inline String to_lower(StringView text) {
    String out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>((c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c);
    });
    return out;
}

// The first word of a prefix, lowercased -- how the game decides which command's
// arguments it is looking at (`/give`, `/time`, ...). Empty for an empty prefix.
[[nodiscard]] inline String command_head(StringView prefix) {
    const std::vector<String> words = split_words(prefix);
    return words.empty() ? String() : to_lower(words.front());
}

// ---------------------------------------------------------------------------
// Completion
// ---------------------------------------------------------------------------

// The game's filter: case-sensitive `begins_with`, in the pool's own order, because
// the command list is written in the order the help text uses. An empty word matches
// everything (that is what a first Tab on an empty line shows).
[[nodiscard]] inline std::vector<String> candidates(StringView word,
                                                   const std::vector<String>& pool) {
    std::vector<String> out;
    for (const String& candidate : pool) {
        if (candidate.size() >= word.size() &&
            candidate.compare(0, word.size(), word.data(), word.size()) == 0) {
            out.push_back(candidate);
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// History
// ---------------------------------------------------------------------------

// A bounded list with a cursor into the past. Capacity is the game's 64; adding a
// line drops the oldest, and the cursor resets so the next Up starts at the newest.
class History {
public:
    explicit History(int32_t capacity = kHistorySize)
        : capacity_(static_cast<std::size_t>(capacity > 0 ? capacity : 1)) {}

    // The game pushes the TRIMMED text it submitted; trimming here as well means a
    // caller cannot store a line with the newline it was typed with.
    void add(StringView line) {
        String text = trim(line);
        if (text.empty()) return;
        lines_.push_back(std::move(text));
        while (lines_.size() > capacity_) lines_.erase(lines_.begin());
        cursor_ = -1;
    }

    void reset_cursor() { cursor_ = -1; }

    [[nodiscard]] bool empty() const { return lines_.empty(); }
    [[nodiscard]] std::size_t size() const { return lines_.size(); }
    [[nodiscard]] int32_t cursor() const { return cursor_; }
    [[nodiscard]] const std::vector<String>& lines() const { return lines_; }

    // One step further into the past. False at the oldest line, which stays put
    // rather than wrapping -- the game clamps there too.
    [[nodiscard]] bool back(String& out) {
        if (lines_.empty()) return false;
        cursor_ = std::min(cursor_ + 1, static_cast<int32_t>(lines_.size()) - 1);
        out = lines_[lines_.size() - 1 - static_cast<std::size_t>(cursor_)];
        return true;
    }

    // One step toward the present. Stepping past the newest line clears the input
    // (`out` becomes empty) rather than showing the oldest: that is what makes Up Up
    // Down Down return the player to a blank line.
    [[nodiscard]] bool forward(String& out) {
        if (cursor_ < 0) return false;
        --cursor_;
        if (cursor_ < 0) {
            out.clear();
            return true;
        }
        out = lines_[lines_.size() - 1 - static_cast<std::size_t>(cursor_)];
        return true;
    }

private:
    std::vector<String> lines_;
    std::size_t capacity_;
    int32_t cursor_ = -1;
};

} // namespace farlands::chat
