// The palette pass of the schematic report: every palette state resolved
// against the translation table, printed most-used first, then the
// placed/substituted/skipped/unknown tallies and the gap rows a paste cannot
// place exactly. schematic_report.cpp stays the CLI and the file/bbox
// report; this file is the palette and coverage half, in its own translation
// unit so the CLI file keeps its headroom.

#include "schematic_report_palette.hpp"

#include "schematic_report_format.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace VoxelEngine::schematic;

namespace {

// A state as one short column: "53:2" for a numbered file, and the name without
// its namespace (keeping the properties, which is what distinguishes the states)
// for a named one. Long names are cut, because a table wants to line up.
std::string short_state(const BlockState& state, size_t width) {
    std::string text;
    if (state.is_legacy()) {
        text = std::to_string(state.id) + ":" + std::to_string(state.data);
    } else {
        text = state.name;
        const size_t colon = text.find(':');
        if (colon != std::string::npos) text = text.substr(colon + 1);
        if (!state.properties.empty()) {
            text.push_back('[');
            for (size_t i = 0; i < state.properties.size(); ++i) {
                if (i != 0) text.push_back(',');
                text += state.properties[i].first;
                text.push_back('=');
                text += state.properties[i].second;
            }
            text.push_back(']');
        }
    }
    if (text.size() > width) {
        if (width <= 3) return text.substr(0, width);
        return text.substr(0, width - 3) + "...";
    }
    return text;
}

} // namespace

void print_palette_report(const SchematicData& data, const McPalette& palette,
                          bool have_table, size_t top) {
    const size_t cells = data.cell_count();
    // Palette, most-used first: the order a translation table wants to be written
    // in, and the order a "what did this file need" review reads in. Every state
    // is resolved, not just the ones the dump prints, so the coverage summary is
    // the whole file. The counts come from one pass over the cells, not one pass
    // per state, which is the difference between instant and quadratic on a build
    // with a million cells.
    struct Resolved {
        size_t slot = 0;
        size_t count = 0;
        bool air = false;
        PaletteTarget target;
    };
    const std::vector<size_t> counts = data.counts();
    std::vector<Resolved> resolved;
    resolved.reserve(data.palette.size());
    for (size_t slot = 0; slot < data.palette.size(); ++slot) {
        Resolved entry;
        entry.slot = slot;
        entry.count = slot < counts.size() ? counts[slot] : 0;
        entry.air = data.palette[slot].is_air();
        entry.target = entry.air ? PaletteTarget{}
                                 : (have_table ? palette.resolve(data.palette[slot])
                                               : unknown_target(data.palette[slot]));
        resolved.push_back(std::move(entry));
    }

    size_t mapped_cells = 0, substituted_cells = 0, skipped_cells = 0, unknown_cells = 0,
           fluid_cells = 0, fluid_without_still_cells = 0;
    size_t mapped_states = 0, substituted_states = 0, skipped_states = 0, unknown_states = 0;
    std::vector<FailedPastRow> not_placed;
    for (const Resolved& entry : resolved) {
        if (entry.air || !have_table) continue;
        const BlockState& state = data.palette[entry.slot];
        FailedPastRow row;
        row.state = short_state(state, 46);
        row.count = entry.count;
        row.detail = entry.target.note;
        if (!entry.target.source.empty()) {
            row.detail = (row.detail.empty() ? std::string() : row.detail + "  ") +
                         "[" + entry.target.source + "]";
        }
        if (entry.target.unknown()) {
            unknown_cells += entry.count;
            ++unknown_states;
            row.detail = "no row for this state";
            not_placed.push_back(row);
        } else if (entry.target.skipped()) {
            skipped_cells += entry.count;
            ++skipped_states;
            not_placed.push_back(row);
        } else if (entry.target.substitute) {
            substituted_cells += entry.count;
            ++substituted_states;
            if (row.detail.empty()) row.detail = "stand-in for " + entry.target.block_name;
            not_placed.push_back(row);
        } else {
            mapped_cells += entry.count;
            ++mapped_states;
        }
        if (entry.target.fluid) {
            fluid_cells += entry.count;
            // A liquid with no still form is the one kind of cell a paste without
            // `fluids` leaves out entirely, so it is the one worth calling out.
            if (entry.target.still_name.empty()) fluid_without_still_cells += entry.count;
        }
    }

    std::sort(resolved.begin(), resolved.end(), [](const Resolved& a, const Resolved& b) {
        if (a.count != b.count) return a.count > b.count;
        return a.slot < b.slot;
    });

    bool any_marker = !not_placed.empty();
    std::printf("\npalette     %-46s %-8s %6s  becomes\n", "state", "count", "share");
    const size_t shown = (top == 0 || top > resolved.size()) ? resolved.size() : top;
    for (size_t i = 0; i < shown; ++i) {
        const Resolved& entry = resolved[i];
        const BlockState& state = data.palette[entry.slot];
        const double share =
            cells > 0 ? 100.0 * static_cast<double>(entry.count) / static_cast<double>(cells) : 0.0;
        std::printf("            %-46s %-8zu %5.2f%%", short_state(state, 46).c_str(), entry.count,
                    share);

        if (entry.air) {
            std::printf("   (air)\n");
        } else if (!have_table) {
            std::printf("\n");
        } else if (!entry.target.mapped()) {
            // Skipped and unknown both paste as nothing.
            std::printf("   -    %s\n", entry.target.skipped() ? "skipped" : "unknown state");
        } else {
            std::printf("   %s%s%s", entry.target.block_name.c_str(),
                        entry.target.substitute ? "*" : "",
                        entry.target.fluid ? "  (liquid)" : "");
            // Both forms are worth printing: which one lands is the paste's
            // `fluids` word, and a missing still form is why a liquid cell would
            // be left out at all.
            if (entry.target.fluid) {
                std::printf("  -> %s",
                            entry.target.still_name.empty() ? "(no still form: left out)"
                                                            : (entry.target.still_name + " when still")
                                                                .c_str());
            }
            std::printf("\n");
        }
    }
    if (shown < resolved.size()) {
        std::printf("            ... %zu more states, use --all\n", resolved.size() - shown);
    }

    if (any_marker) {
        std::printf("            * = stand-in: the shape or role is right, the block is not\n");
    }

    if (have_table) {
        // Air is listed in the palette dump but is not a placement decision, so
        // the state tallies leave it out.
        // (Fluid and stand-in cells are counted the same way the plan counts
        // them, so the two agree by construction.)
        size_t states_total = 0;
        for (const BlockState& state : data.palette) {
            if (!state.is_air()) ++states_total;
        }
        const size_t placed = data.non_air_cells;
        const double placed_pct =
            placed > 0 ? 100.0 * static_cast<double>(mapped_cells) / static_cast<double>(placed) : 0.0;
        std::printf("\ncoverage    %zu of %zu non-air cells placed (%.1f%%): %zu substituted (%.1f%%),"
                    " %zu skipped, %zu unknown\n",
                    mapped_cells, placed, placed_pct, substituted_cells,
                    placed > 0 ? 100.0 * static_cast<double>(substituted_cells) /
                                     static_cast<double>(placed)
                               : 0.0,
                    skipped_cells, unknown_cells);
        std::printf("            states (air excluded): %zu mapped, %zu substituted, %zu skipped,"
                    " %zu unknown, of %zu\n",
                    mapped_states, substituted_states, skipped_states, unknown_states, states_total);
        if (fluid_cells > 0) {
            std::printf("            %zu cells are liquid: they land STILL (a lake that does not run)"
                        " unless the paste is given fluids\n",
                        fluid_cells);
        }
        if (fluid_without_still_cells > 0) {
            std::printf("            %zu of those have no still form in the table and would be left out"
                        " altogether\n",
                        fluid_without_still_cells);
        }

        print_gap_rows(not_placed);
    }
}
