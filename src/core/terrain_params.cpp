#include "core/terrain_params.hpp"

#include "schematic/minimal_json.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

namespace VoxelEngine {
namespace {

// One row per key the file may carry. A missing key keeps the value that was
// already there, which is the loader's documented contract, and a key of the
// wrong type is ignored rather than turned into a zero.
struct FloatField {
    const char* name;
    float TerrainParams::*member;
};

} // namespace

bool TerrainParams::load_from_text(const char* text, std::size_t length) noexcept {
#ifndef FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION
    if (text == nullptr) return false;

    schematic::JsonValue root;
    std::string error;
    if (!schematic::parse_json(text, length, root, &error) || !root.is_object()) return false;

    const FloatField floats[] = {
        {"height_base_y", &TerrainParams::height_base_y},
        {"macro_warp_amp_x1", &TerrainParams::macro_warp_amp_x1},
        {"macro_warp_amp_z1", &TerrainParams::macro_warp_amp_z1},
        {"macro_warp_amp_x2", &TerrainParams::macro_warp_amp_x2},
        {"macro_warp_amp_z2", &TerrainParams::macro_warp_amp_z2},
        {"shape_warp_amp_x", &TerrainParams::shape_warp_amp_x},
        {"shape_warp_amp_z", &TerrainParams::shape_warp_amp_z},
        {"mid_lattice_spacing", &TerrainParams::mid_lattice_spacing},
        {"mid_frequency", &TerrainParams::mid_frequency},
        {"mid_amplitude", &TerrainParams::mid_amplitude},
        {"small_lattice_spacing", &TerrainParams::small_lattice_spacing},
        {"small_frequency", &TerrainParams::small_frequency},
        {"small_amplitude", &TerrainParams::small_amplitude},
        {"shape_strength_min", &TerrainParams::shape_strength_min},
        {"shape_strength_max", &TerrainParams::shape_strength_max},
        {"weirdness_scale", &TerrainParams::weirdness_scale},
        {"weirdness_low", &TerrainParams::weirdness_low},
        {"weirdness_high", &TerrainParams::weirdness_high},
        {"snow_line_above_sea", &TerrainParams::snow_line_above_sea},
        {"snow_line_var", &TerrainParams::snow_line_var},
        {"beach_top_max", &TerrainParams::beach_top_max},
        {"climate_temp_base_scale", &TerrainParams::climate_temp_base_scale},
        {"climate_humidity_base_scale", &TerrainParams::climate_humidity_base_scale},
        {"climate_warp_amp_x1", &TerrainParams::climate_warp_amp_x1},
        {"climate_warp_amp_z1", &TerrainParams::climate_warp_amp_z1},
        {"climate_warp_amp_x2", &TerrainParams::climate_warp_amp_x2},
        {"climate_warp_amp_z2", &TerrainParams::climate_warp_amp_z2},
    };
    for (const FloatField& field : floats) {
        const schematic::JsonValue* value = root.member(field.name);
        if (value != nullptr && value->is_number()) {
            this->*field.member = static_cast<float>(value->as_number());
        }
    }

    // The one integer knob: a string or a bool here is not a radius, so it is left
    // alone rather than truncated.
    if (const schematic::JsonValue* blend = root.member("climate_blend_radius_nodes");
        blend != nullptr && blend->is_number()) {
        climate_blend_radius_nodes = static_cast<int32_t>(blend->as_integer());
    }

    return true;
#else
    (void)text;
    (void)length;
    return false;
#endif
}

namespace {

inline void fp_mix(uint64_t& h, uint64_t v) noexcept {
    for (int i = 0; i < 8; ++i) {
        h ^= static_cast<uint8_t>(v & 0xFFu);
        h *= 1099511628211ULL;
        v >>= 8;
    }
}

inline void fp_float(uint64_t& h, float f) noexcept {
    uint32_t bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    fp_mix(h, bits);
}

} // namespace

uint64_t TerrainParams::fingerprint() const noexcept {
    uint64_t h = 1469598103934665603ULL;
    fp_mix(h, static_cast<uint32_t>(seed));
    fp_float(h, sea_level);
    fp_mix(h, static_cast<uint32_t>(bedrock_height));
    fp_mix(h, static_cast<uint32_t>(subsurface_cover_depth));
    fp_float(h, snow_line_above_sea);
    fp_float(h, snow_line_var);
    fp_float(h, beach_top_max);
    fp_float(h, climate_temp_scale);
    fp_float(h, climate_humidity_scale);
    fp_float(h, climate_temp_base_scale);
    fp_float(h, climate_humidity_base_scale);
    fp_float(h, climate_warp_amp_x1);
    fp_float(h, climate_warp_amp_z1);
    fp_float(h, climate_warp_amp_x2);
    fp_float(h, climate_warp_amp_z2);
    fp_mix(h, static_cast<uint32_t>(climate_blend_radius_nodes));
    fp_float(h, height_base_y);
    fp_float(h, macro_warp_amp_x1);
    fp_float(h, macro_warp_amp_z1);
    fp_float(h, macro_warp_amp_x2);
    fp_float(h, macro_warp_amp_z2);
    fp_float(h, shape_warp_amp_x);
    fp_float(h, shape_warp_amp_z);
    fp_float(h, mid_lattice_spacing);
    fp_float(h, mid_frequency);
    fp_float(h, mid_amplitude);
    fp_float(h, small_lattice_spacing);
    fp_float(h, small_frequency);
    fp_float(h, small_amplitude);
    fp_float(h, shape_strength_min);
    fp_float(h, shape_strength_max);
    fp_float(h, weirdness_scale);
    fp_float(h, weirdness_low);
    fp_float(h, weirdness_high);
    fp_float(h, biome_size);
    fp_mix(h, squish_enabled ? 1u : 0u);
    fp_mix(h, static_cast<uint32_t>(squish_slice));
    fp_mix(h, static_cast<uint32_t>(squish_span));
    fp_float(h, squish_softness);
    return h;
}

} // namespace VoxelEngine
