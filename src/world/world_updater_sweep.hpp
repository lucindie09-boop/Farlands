#ifndef FARLANDS_WORLD_UPDATER_SWEEP_HPP
#define FARLANDS_WORLD_UPDATER_SWEEP_HPP

// The generation sweep's list-entry types, split out of world/world_updater.hpp:
// they describe the resumable walk over the per-column candidate list, which is
// a self-contained piece of the scheduler's state. They were nested in
// WorldUpdater; at namespace scope the member declarations and the .cpp
// definitions name them exactly as before.

#include "world/sweep_band.hpp"

#include <cstddef>
#include <cstdint>

namespace VoxelEngine {

// One column of the generation sweep: where it sits relative to the player's
// chunk, and the only slices of it that can pass the band filter.
//
// Replacing a flat vector of (dx, dy, dz) offsets — 65 slices per column,
// 208,585 entries at render distance 32, ~84% of which the filter rejected
// while it walked them — with ~3,200 column entries covering ~18,000
// candidate chunks. The slice range is ABSOLUTE in chunk y (the filter is),
// so only dx/dz go stale as the player moves, which is why the list is
// rebuilt on a horizontal chunk crossing and not on a vertical one.
struct SweepColumn {
    int16_t dx = 0;
    int16_t dz = 0;
    sweep::ChunkBand band;
    // Read on demand by service_sweep_bands, in list order, rather than for
    // the whole disc in the frame the list was built. Reading one column's
    // band costs a rigorous chunk height range over its lattice — measured at
    // ~235 us, so all 3,209 of them is ~755 ms of work that has to be spread
    // over frames or paid as one stall.
    bool band_ready = false;
};

// A resumable position in the sweep list: which column, and how far into that
// column's slice range. `column == sweep_columns.size()` means the list is
// spent.
struct SweepCursor {
    size_t column = 0;
    uint32_t slice = 0;
};

struct SweepCandidate {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
    bool fill_column = false;
    // The column's accepted slice range, so a generation task can build the
    // whole column in one piece and share its column pass (FARLANDS_GEN_BAND).
    int32_t band_lo = 0;
    int32_t band_hi = -1;
};

} // namespace VoxelEngine

#endif // FARLANDS_WORLD_UPDATER_SWEEP_HPP
