// `world/stream_ring.hpp`: the disc of columns a streamed world keeps, and the order it
// offers them in.
//
// The numbers here are worked out from the rule, not recorded from a run: a disc of
// radius r holds every integer point within r of the origin, so it counts 1, 5, 13 and 29
// at r = 0..3 (each ring adds the four axis points of its own distance, and the diagonals
// in between), and the order is squared distance, then dx, then dz.

#include "doctest.h"

#include "world/stream_ring.hpp"

#include <set>
#include <utility>

using VoxelEngine::stream_ring::Column;
using VoxelEngine::stream_ring::build_disc;
using VoxelEngine::stream_ring::in_disc;

TEST_CASE("stream_ring: the disc counts the lattice points inside a radius") {
    std::vector<Column> disc;
    build_disc(0, disc);
    CHECK(disc.size() == 1);
    build_disc(1, disc);
    CHECK(disc.size() == 5);
    build_disc(2, disc);
    CHECK(disc.size() == 13);
    // 1 + 4 (distance 1) + 4 (distance 2, the diagonals) + 4 (distance 4) + 8 (distance 5)
    // + 4 (distance 8) + 4 (distance 9, the axis points of the last ring).
    build_disc(3, disc);
    CHECK(disc.size() == 29);
}

TEST_CASE("stream_ring: a corner outside the radius is not in the disc") {
    CHECK(in_disc(0, 0, 0));
    CHECK(in_disc(1, 0, 1));
    CHECK_FALSE(in_disc(1, 1, 1));   // distance sqrt 2
    CHECK(in_disc(1, 1, 2));
    CHECK_FALSE(in_disc(2, 2, 2));   // distance sqrt 8
    CHECK(in_disc(2, 2, 3));

    std::vector<Column> disc;
    build_disc(2, disc);
    for (const Column& column : disc) {
        CHECK(in_disc(column.dx, column.dz, 2));
    }
}

TEST_CASE("stream_ring: nearest first, and the ring's own order") {
    std::vector<Column> disc;
    build_disc(1, disc);
    CHECK(disc.size() == 5);
    if (disc.size() != 5) return;
    // The centre, then the four neighbours by dx and then dz.
    CHECK(disc[0].dx == 0);
    CHECK(disc[0].dz == 0);
    CHECK(disc[1].dx == -1);
    CHECK(disc[1].dz == 0);
    CHECK(disc[2].dx == 0);
    CHECK(disc[2].dz == -1);
    CHECK(disc[3].dx == 0);
    CHECK(disc[3].dz == 1);
    CHECK(disc[4].dx == 1);
    CHECK(disc[4].dz == 0);

    // Distance never falls as the list advances, and no column appears twice: the order is
    // total, so two runs cannot offer the same disc in two different orders.
    build_disc(6, disc);
    // 13 points on the centre row, then 22, 22, 22, 18, 14 and 2 for |dx| = 1..6.
    CHECK(disc.size() == 113);
    std::set<std::pair<int, int> > seen;
    int32_t previous = -1;
    for (const Column& column : disc) {
        const int32_t distance = column.dx * column.dx + column.dz * column.dz;
        CHECK(distance >= previous);
        previous = distance;
        CHECK(seen.insert(std::make_pair(static_cast<int>(column.dx),
                                         static_cast<int>(column.dz)))
                  .second);
    }
    CHECK(seen.size() == disc.size());
}

TEST_CASE("stream_ring: a negative radius holds nothing") {
    std::vector<Column> disc;
    build_disc(-1, disc);
    CHECK(disc.empty());
}
