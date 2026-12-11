// The debug pages' shapes and the tick bracket: the row order a reader sees, the one-line format,
// and the average and worst a bracket reports. No window, no crowd, no clock.

#include "doctest.h"

#include "engine/tick_bracket.hpp"
#include "ui/debug_mobs_page.hpp"
#include "ui/debug_report_page.hpp"

#include <cmath>
#include <cstring>

TEST_CASE("the mob page's rows are the crowd's own order") {
    namespace page = farlands::ui::debug_mobs;
    CHECK(page::kRowCount == 6);
    CHECK(std::strcmp(page::row_label(0), "Bodies") == 0);
    CHECK(std::strcmp(page::row_label(2), "Asleep") == 0);
    CHECK(std::strcmp(page::row_label(5), "Nearest") == 0);
    CHECK(std::strcmp(page::row_label(6), "") == 0);
    CHECK(std::strcmp(page::row_label(-1), "") == 0);
}

TEST_CASE("the mob page prints its readings and a dash for a missing one") {
    namespace page = farlands::ui::debug_mobs;
    page::Readings readings;
    readings.bodies = 8;
    readings.awake = 3;
    readings.asleep = 5;
    readings.torches = 2;
    readings.routes = 1;
    CHECK(page::row_value(0, readings) == "8");
    CHECK(page::row_value(2, readings) == "5");
    CHECK(page::row_value(3, readings) == "2");
    CHECK(page::row_value(4, readings) == "1");
    // No body in reach: the row is empty, which the panel prints as a dash.
    CHECK(page::row_value(5, readings).empty());
    readings.has_nearest = true;
    readings.nearest = 12.34f;
    CHECK(page::row_value(5, readings) == "12.3 blocks");
}

TEST_CASE("the report page's rows are the engine's own order") {
    namespace page = farlands::ui::debug_report;
    CHECK(page::kRowCount == 8);
    CHECK(std::strcmp(page::row_label(0), "Frame") == 0);
    CHECK(std::strcmp(page::row_label(4), "Chunks") == 0);
    CHECK(std::strcmp(page::row_label(7), "Locks") == 0);
    CHECK(std::strcmp(page::row_label(8), "") == 0);
}

TEST_CASE("the report page prints milliseconds and counts") {
    namespace page = farlands::ui::debug_report;
    page::Readings readings;
    readings.frame_ms = 16.666;
    readings.gpu_ms = 4.2;
    readings.draws = 35;
    readings.surfaces = 35;
    readings.chunks = 9;
    readings.fill_ms = 120.4;
    readings.mesh_ms = 8.0;
    readings.locks = 41;
    CHECK(page::row_value(0, readings) == "16.67 ms");
    CHECK(page::row_value(1, readings) == "4.20 ms");
    CHECK(page::row_value(2, readings) == "35");
    CHECK(page::row_value(5, readings) == "120 ms");
    CHECK(page::row_value(7, readings) == "41");
}

TEST_CASE("the tick bracket averages, keeps its worst and reports on cadence") {
    namespace bracket = VoxelEngine::tick_bracket;
    bracket::Bracket b;
    CHECK(b.average_ms() == 0.0);
    CHECK_FALSE(b.due());
    b.add(1.0);
    b.add(3.0);
    CHECK(b.ticks == 2);
    CHECK(std::abs(b.average_ms() - 2.0) < 1e-9);
    CHECK(b.worst_ms == 3.0);
    // A clock that went backwards is not a tick.
    b.add(-1.0);
    CHECK(b.ticks == 2);
    CHECK(std::abs(b.average_ms() - 2.0) < 1e-9);
    for (int32_t i = 0; i < bracket::kReportEvery; ++i) b.add(0.5);
    CHECK(b.due());
    b.reset();
    CHECK(b.ticks == 0);
    CHECK(b.worst_ms == 0.0);
    CHECK_FALSE(b.due());
}
