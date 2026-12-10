#include "doctest.h"

#include "ui/boot_phase.hpp"

#include <string>

using farlands::ui::BootPhase;

TEST_CASE("boot: the five phases come in the game's order and READY ends them") {
    CHECK(farlands::ui::kBootPhaseCount == 5);
    BootPhase phase = BootPhase::kConfig;
    const char* labels[5] = {};
    for (int32_t i = 0; i < farlands::ui::kBootPhaseCount; ++i) {
        // The count a person reads is one-based: the third phase says "3 of 5".
        CHECK(farlands::ui::boot_phase_index(phase) == i + 1);
        CHECK_FALSE(farlands::ui::boot_phase_ready(phase));
        labels[i] = farlands::ui::boot_phase_label(phase);
        CHECK(labels[i] != nullptr);
        CHECK(labels[i][0] != '\0');
        phase = farlands::ui::boot_phase_next(phase);
    }
    CHECK(phase == BootPhase::kReady);
    CHECK(farlands::ui::boot_phase_ready(phase));
    CHECK(farlands::ui::boot_phase_index(phase) == farlands::ui::kBootPhaseCount);
    // READY is where the sequence stops: another step is another READY.
    CHECK(farlands::ui::boot_phase_next(phase) == BootPhase::kReady);
    // Every phase has its own word, so the title's line changes as the world comes up.
    for (int32_t i = 0; i < 5; ++i) {
        for (int32_t j = i + 1; j < 5; ++j) {
            CHECK(std::string(labels[i]) != std::string(labels[j]));
        }
    }
}
