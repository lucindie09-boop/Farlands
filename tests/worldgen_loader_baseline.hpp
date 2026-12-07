#ifndef FARLANDS_TESTS_WORLDGEN_LOADER_BASELINE_HPP
#define FARLANDS_TESTS_WORLDGEN_LOADER_BASELINE_HPP

// The loader-level BEFORE baseline for the worldgen config refactor. The
// definition lives in worldgen_loader_baseline.cpp and is compiled out until the
// loaders stop needing the gdextension interface table; enabling it is this
// include plus a single TEST_CASE in an existing test file:
//
//     #include "worldgen_loader_baseline.hpp"
//     TEST_CASE("worldgen loaders: config digests and rejections") {
//         CHECK(run_worldgen_loader_baseline(stdout));
//     }
//
// Returns false only when the harness could not run at all; a rejected load is
// an observation it prints, not a failure.

#include <cstdio>

bool run_worldgen_loader_baseline(std::FILE* out);

#endif  // FARLANDS_TESTS_WORLDGEN_LOADER_BASELINE_HPP
