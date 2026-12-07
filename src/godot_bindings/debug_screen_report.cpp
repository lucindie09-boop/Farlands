#include "godot_bindings/debug_screen.hpp"

#include "godot_bindings/debug_format.hpp"

#include <godot_cpp/classes/time.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace screen = debug_screen;

// One report, timed. Whether the hitch the old 2 s print caused was the build or the print is the
// question this page exists to answer.
String DebugScreen::call_report() {
    if (chunk_manager_ == nullptr || !chunk_manager_->has_method("get_performance_report")) {
        return String();
    }
    const int64_t began = Time::get_singleton()->get_ticks_usec();
    const String text = chunk_manager_->call("get_performance_report");
    const double spent = static_cast<double>(Time::get_singleton()->get_ticks_usec() - began) / 1000.0;
    report_build_ms_ = spent;
    report_build_max_ms_ = std::max(report_build_max_ms_, spent);
    return text;
}

void DebugScreen::refresh_report() {
    if (report_columns_.empty()) {
        return;
    }
    String text = call_report();
    // The engine's report ends with a newline; an empty trailing line is a row the page would
    // have to pay for, and it is what decides the font size between one whole pixel and the next.
    text = text.rstrip(String("\n"));
    if (text.is_empty()) {
        report_text_ = String("engine not available");
    } else {
        const String mobs = mob_block();
        // Concatenated rather than formatted: the engine's report is kilobytes, and `debug_fmt`'s
        // buffer is sized for one row. Only the header goes through the formatter.
        report_text_ = debug_fmt("Report build: %.2f ms (max %.2f)\n", report_build_ms_,
                                 report_build_max_ms_) +
                       text + String("\n") + mobs;
    }
    layout_report();
}

// The script side of the report: the crowd's own frame, its bodies, its torch gather, its sleep
// policy and the physics tick they all run in. Every row prints every interval, with a `-` where
// its counters have nothing yet, so the page keeps its shape.
String DebugScreen::mob_block() {
    const String asleep = asleep_line();
    const String physics = goblin_line();
    const String split = goblin_split_line();
    const PackedStringArray rows{crowd_line_, process_line_, lights_line_, sleep_line_,
                                 physics_line_, asleep, physics, split};
    return String("--- Mobs ---\n") + debug_join(rows) + String("\n");
}

// Lay the whole report out on the screen: the widest split that fits, at the largest whole pixel
// size it fits at. The report is ~105 fixed-width lines against a screen that holds ~45, so that
// is two columns at every GUI scale (one only if two do not fit at any size).
void DebugScreen::layout_report() {
    if (report_columns_.empty() || report_parts_.empty()) {
        return;
    }
    const double scale = ui_scale();
    const double margin = screen::kMarginUnits * scale;
    const double gap = screen::kSectionGapUnits * scale;
    const Vector2 usable = get_size() - Vector2(2.0 * margin, 2.0 * margin);
    // Fixed slots: each column starts at its own x and may be one slot wide. A column sized by
    // its own longest line and anchored to the right edge slid left and right as the numbers
    // changed width.
    const double slot = (usable.x - gap * static_cast<double>(screen::kReportColumnsMax - 1)) /
                        static_cast<double>(screen::kReportColumnsMax);
    for (size_t i = 0; i < report_columns_.size(); ++i) {
        VBoxContainer* const column = report_columns_[i];
        column->set_anchor(SIDE_LEFT, 0.0);
        column->set_anchor(SIDE_RIGHT, 0.0);
        column->set_h_grow_direction(Control::GROW_DIRECTION_END);
        column->set_visible(false);
        column->set_offset(SIDE_TOP, margin);
        column->set_offset(SIDE_BOTTOM, margin);
        column->set_offset(SIDE_LEFT, margin + (slot + gap) * static_cast<double>(i));
        column->set_offset(SIDE_RIGHT, column->get_offset(SIDE_LEFT) + slot);
        // 0, not the section gap: a section's heading sits directly on its first row.
        column->add_theme_constant_override("separation", 0);
    }
    for (size_t i = 0; i < report_parts_.size(); ++i) {
        hide_report_parts(static_cast<int32_t>(i));
    }
    if (report_text_.is_empty()) {
        return;
    }
    const int32_t screen_font = static_cast<int32_t>(std::llround(screen::kFontUnits * scale));
    // Only the numbers in the report change between refreshes, so the pairing that fitted last
    // time is applied and measured once; the search below runs again only when that pairing no
    // longer fits (a section appeared, the screen or the GUI scale changed).
    const bool known = report_font_size_ > 0 && report_fit_columns_ > 0 &&
                       report_fit_size_ == get_size();
    if (known) {
        fill_report(report_font_size_, report_fit_columns_);
        if (report_fits(usable, report_fit_columns_, gap)) {
            return;
        }
    }
    // A miss means the text grew (a counter gained a digit): start at the pairing that fitted last
    // time instead of at the screen's largest font, so the search costs one or two fills rather
    // than a dozen. Widest first, THEN the largest font: one column only ever fits at a size
    // nobody wants to read, so two are used whenever they fit at any size.
    bool fitted = false;
    for (int32_t count = screen::kReportColumnsMax; count > 0; --count) {
        int32_t top = screen_font;
        if (known && report_fit_columns_ == count) {
            top = report_font_size_;
        }
        // Down to 5: a report with a section open is taller, and a floor at 6 turned that
        // transient into "nothing fits", which clears the cache and re-runs the whole search.
        for (int32_t candidate = top; candidate > 4; --candidate) {
            fill_report(candidate, count);
            if (report_fits(usable, count, gap)) {
                fitted = true;
                report_font_size_ = candidate;
                report_fit_columns_ = count;
                report_fit_size_ = get_size();
                break;
            }
        }
        if (fitted) {
            break;
        }
    }
    if (!fitted) {
        // Nothing fits a small screen at a readable size: draw the smallest page and let it clip.
        // Left uncached: that pairing does not fit, so there is no fast path to take.
        report_font_size_ = 0;
        report_fit_columns_ = 0;
        report_fit_size_ = Vector2();
        fill_report(std::max(screen_font - 8, 6), screen::kReportColumnsMax);
    }
}

// Draw the report at one font size over `columns` columns, each starting on the section marker
// nearest its even share. A section's title is drawn as a heading (dimmer than its rows, its own
// dashes stripped) rather than as another row of text. Nothing is measured here: `report_fits`
// measures what this drew, so the choice is made on the real text.
void DebugScreen::fill_report(int32_t font_size, int32_t columns) {
    const PackedStringArray lines = report_text_.split("\n");
    const std::vector<int32_t> starts = report_column_starts(lines, columns);
    const int32_t outline =
        std::max(1, static_cast<int32_t>(std::llround(screen::kOutlineUnits * ui_scale())));
    const bool restyled = font_size != report_applied_font_;
    for (size_t i = 0; i < report_columns_.size(); ++i) {
        const int32_t index = static_cast<int32_t>(i);
        bool used = index < columns;
        int32_t from = 0;
        int32_t to = static_cast<int32_t>(lines.size());
        if (used && index > 0) {
            from = (index - 1) < static_cast<int32_t>(starts.size())
                       ? starts[static_cast<size_t>(index - 1)]
                       : static_cast<int32_t>(lines.size());
        }
        if (used && index < static_cast<int32_t>(starts.size())) {
            to = starts[static_cast<size_t>(index)];
        }
        used = used && from < to;
        if (!used) {
            hide_report_parts(index);
            report_columns_[i]->set_visible(false);
            continue;
        }
        report_columns_[i]->set_visible(true);
        int32_t part = 0;
        const std::vector<screen::ReportRun> runs = report_runs(lines, from, to);
        for (const screen::ReportRun& run : runs) {
            if (!run.title.is_empty()) {
                part = report_part(index, part, run.title, true, font_size, outline, restyled);
            }
            if (run.rows.empty()) {
                continue;
            }
            // The right-hand column is the mirror of the left: its rows are turned round so each
            // counter's name ends at the right wall and its numbers run out to the left of it.
            String body;
            for (size_t r = 0; r < run.rows.size(); ++r) {
                if (r > 0) {
                    body += String("\n");
                }
                body += index == 0 ? run.rows[r] : mirror_report_line(run.rows[r]);
            }
            part = report_part(index, part, body, false, font_size, outline, restyled);
        }
        hide_report_parts(index, part);
    }
    report_applied_font_ = font_size;
}

// A column's lines in runs: each `--- Title ---` opens one and the rows under it belong to it. A
// column can open with rows before its first title, and those are a run with no title.
std::vector<screen::ReportRun> DebugScreen::report_runs(const PackedStringArray& lines,
                                                        int32_t from, int32_t to) {
    std::vector<screen::ReportRun> runs;
    screen::ReportRun current;
    for (int32_t at = from; at < to; ++at) {
        if (is_report_section(lines[at])) {
            if (!current.title.is_empty() || !current.rows.empty()) {
                runs.push_back(current);
            }
            current = screen::ReportRun();
            current.title = report_section_title(lines[at]);
        } else {
            current.rows.push_back(lines[at]);
        }
    }
    if (!current.title.is_empty() || !current.rows.empty()) {
        runs.push_back(current);
    }
    return runs;
}

// `--- Render ---` as `Render`. The F3 headings carry no decoration; the colour is what says this
// line is a heading.
String DebugScreen::report_section_title(const String& line) {
    String title = line.strip_edges();
    for (const char* marker_text : {"===", "---"}) {
        const String marker(marker_text);
        if (title.begins_with(marker)) {
            title = title.substr(marker.length()).strip_edges();
        }
        if (title.ends_with(marker)) {
            title = title.substr(0, title.length() - marker.length()).strip_edges();
        }
    }
    return title;
}

// `  process_total: avg=0.343ms max=0.343ms count=1` as
// `avg=0.343ms max=0.343ms count=1  process_total:`. A line with no colon is left as it is.
String DebugScreen::mirror_report_line(const String& line) {
    const int64_t cut = line.find(String(":"));
    if (cut <= 0) {
        return line;
    }
    const String title = line.substr(0, cut + 1).strip_edges();
    const String value = line.substr(cut + 1).strip_edges();
    if (value.is_empty()) {
        return title;
    }
    return value + String("  ") + title;
}

// One piece of a column: a title or the rows under it. Pieces are reused by position, so a refresh
// allocates nothing; a new piece is given the current font and outline as it is made.
int32_t DebugScreen::report_part(int32_t column, int32_t part, const String& text, bool heading,
                                 int32_t font_size, int32_t outline, bool restyled) {
    if (column < 0 || static_cast<size_t>(column) >= report_parts_.size()) {
        return part;
    }
    std::vector<Label*>& parts = report_parts_[static_cast<size_t>(column)];
    if (part >= static_cast<int32_t>(parts.size())) {
        // More pieces than the pool holds: the rest of this column is dropped rather than measured
        // on a label this frame invented.
        return static_cast<int32_t>(parts.size());
    }
    Label* const label = parts[static_cast<size_t>(part)];
    label->set_visible(true);
    const HorizontalAlignment align =
        column == 0 ? HORIZONTAL_ALIGNMENT_LEFT : HORIZONTAL_ALIGNMENT_RIGHT;
    if (label->get_horizontal_alignment() != align) {
        label->set_horizontal_alignment(align);
    }
    if (label->get_text() != text) {
        label->set_text(text);
    }
    const Color color = heading ? screen::heading_color() : screen::row_color();
    if (label->get_theme_color("font_color") != color) {
        label->add_theme_color_override("font_color", color);
    }
    if (restyled) {
        // Re-applying the same override re-shapes the page for nothing, which is the other half of
        // the layout search's cost.
        label->add_theme_font_size_override("font_size", font_size);
        label->add_theme_constant_override("outline_size", outline);
    }
    return part + 1;
}

void DebugScreen::hide_report_parts(int32_t column, int32_t from) {
    if (column < 0 || static_cast<size_t>(column) >= report_parts_.size()) {
        return;
    }
    const std::vector<Label*>& parts = report_parts_[static_cast<size_t>(column)];
    for (int32_t at = from; at < static_cast<int32_t>(parts.size()); ++at) {
        parts[static_cast<size_t>(at)]->set_visible(false);
    }
}

// The line each column after the first starts on: that column's even share of the lines. The
// nearest `--- Section ---` marker within a couple of lines takes it, so a break usually lands
// between sections -- but balance wins over that.
std::vector<int32_t> DebugScreen::report_column_starts(const PackedStringArray& lines,
                                                       int32_t columns) {
    std::vector<int32_t> starts;
    int32_t previous = 0;
    for (int32_t column = 1; column < columns; ++column) {
        const int32_t target = static_cast<int32_t>(std::llround(
            static_cast<double>(lines.size()) * static_cast<double>(column) /
            static_cast<double>(columns)));
        const int32_t low = std::max(target - 2, previous + 1);
        const int32_t high = std::min(target + 2, static_cast<int32_t>(lines.size()) - 1);
        int32_t best = std::clamp(target, previous + 1, static_cast<int32_t>(lines.size()) - 1);
        for (int32_t at = low; at <= high; ++at) {
            if (is_report_section(lines[at])) {
                best = at;
                break;
            }
        }
        starts.push_back(best);
        previous = best;
    }
    return starts;
}

bool DebugScreen::is_report_section(const String& line) {
    return line.begins_with(String("---")) || line.begins_with(String("==="));
}

// Whether what `fill_report` drew fits the screen. Measured rather than estimated, because a
// Label's real line advance is a little taller than its font's height and 40 lines of that
// difference is the pixel a page clips by.
bool DebugScreen::report_fits(const Vector2& usable, int32_t columns, double gap) {
    const double slot =
        (usable.x - gap * static_cast<double>(columns - 1)) / static_cast<double>(columns);
    for (int32_t i = 0; i < columns; ++i) {
        if (static_cast<size_t>(i) >= report_parts_.size()) {
            return false;
        }
        double height = 0.0;
        double column_width = 0.0;
        for (Label* const label : report_parts_[static_cast<size_t>(i)]) {
            if (!label->is_visible()) {
                continue;
            }
            const Vector2 min_size = label->get_minimum_size();
            height += min_size.y;
            column_width = std::max(column_width, static_cast<double>(min_size.x));
        }
        if (height > usable.y || column_width > slot) {
            return false;
        }
    }
    return true;
}
