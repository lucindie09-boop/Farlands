#ifndef FARLANDS_UI_CHANGELOG_HPP
#define FARLANDS_UI_CHANGELOG_HPP

// -----------------------------------------------------------------------------
// `data/changelog.json`, as the title's update-log card needs it.
//
// The game reads this file into the patch card's body: a version and one line per
// entry, newest first (`title_screen.cpp`, `log_entries_`). V1 draws the same card, so
// it parses the same file through the engine-free JSON reader instead of Godot's.
//
// The reader is strict about the shape and generous about the content: a missing
// version or an entry that is not a string is a malformed file (false), while the entry
// count is capped rather than refused, because a long changelog is normal and the card
// only has room for a few lines.
// -----------------------------------------------------------------------------

#include <cstddef>
#include <string>
#include <vector>

namespace farlands {
namespace ui {

// The most lines the card ever draws; the gate's own card holds five, the cap leaves
// room for two more before a taller card is needed.
inline constexpr size_t kMaxChangelogEntries = 8;

struct Changelog {
    std::string version;
    std::vector<std::string> entries;
    [[nodiscard]] bool empty() const { return entries.empty(); }
};

// Parses a document. False when it is not an object, when `version` is not a string or
// when `entries` is not an array of strings; the entries are copied in file order and
// capped at `kMaxChangelogEntries`.
[[nodiscard]] bool parse_changelog(const std::string& text, Changelog& out);

// Reads and parses the file at `path`. A missing file is false with `out` cleared, which
// is what the card draws as no entries.
[[nodiscard]] bool load_changelog(const std::string& path, Changelog& out);

} // namespace ui
} // namespace farlands

#endif // FARLANDS_UI_CHANGELOG_HPP
