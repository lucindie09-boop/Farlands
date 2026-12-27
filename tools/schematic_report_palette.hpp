#ifndef FARLANDS_TOOLS_SCHEMATIC_REPORT_PALETTE_HPP
#define FARLANDS_TOOLS_SCHEMATIC_REPORT_PALETTE_HPP

// The palette table and coverage summary of the schematic report. See
// schematic_report_palette.cpp; declared here so schematic_report.cpp can
// call it without seeing the pass's internals.

#include "schematic/mc_palette.hpp"
#include "schematic/schematic_reader.hpp"

#include <cstddef>

// Prints the `palette ...` state table (most-used first, `top` rows, 0 = all)
// and the `coverage ...` summary with its gap rows. `have_table` is false when
// no translation table loaded: states are still listed, but nothing resolves.
void print_palette_report(const VoxelEngine::schematic::SchematicData& data,
                          const VoxelEngine::schematic::McPalette& palette,
                          bool have_table, size_t top);

#endif // FARLANDS_TOOLS_SCHEMATIC_REPORT_PALETTE_HPP
