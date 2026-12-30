// The desert dune field (desert plan step 3): a wind-aligned wave train
// evaluated per land node inside sample_land_raw, on top of the calmed
// relief from step 2. The wave is asymmetric — a gentle rise into the wind
// over 3/4 of the wavelength, a steep fall behind — with noise-bent crests
// and a field mask that leaves some stretches as flat sand. The result is
// unmasked: sample_land_raw scales it by the desert value so dunes shrink
// out before the sand does. Kept out of chunk_generator_sampling.cpp,
// which sits at the file-size cap.

#include "worldgen/chunk_generator.hpp"

#include <cmath>

namespace VoxelEngine {

// Unmasked dune height in [0, kDuneHeight] at an already-warped land point
// (sx, sz), matching the domain the relief lattices read.
float ChunkGenerator::dune_height(float sx, float sz) const {
    // Distance along the wind, bent by noise so crests curve.
    const float bend = terrain_noise.noise_2d(sx * kDuneBendFreq,
                                              sz * kDuneBendFreq) *
                       kDuneBendAmp;
    const float along = sx * kDuneWindX + sz * kDuneWindZ + bend;
    const float t = along / kDuneSpacing - std::floor(along / kDuneSpacing);
    // Gentle rise over 3/4 of the wave, steep fall over the last 1/4.
    const float wave = t < 0.75f ? smoothstep(0.0f, 0.75f, t)
                                 : 1.0f - smoothstep(0.75f, 1.0f, t);
    // Dune fields in some places, flat sand in others.
    const float field = smoothstep(
        -0.1f, 0.3f,
        terrain_noise.noise_2d((sx + kDuneFieldOffset) * kDuneFieldFreq,
                               (sz - kDuneFieldOffset) * kDuneFieldFreq));
    return kDuneHeight * wave * field;
}

} // namespace VoxelEngine
