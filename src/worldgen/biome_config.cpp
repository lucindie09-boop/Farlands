#include "worldgen/biome_config.hpp"

#include "core/json_file.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace VoxelEngine {

namespace {

using schematic::JsonValue;

// Resolve a block name from block_definitions.json. Unresolvable names (or
// air, which is never a valid terrain material) fall back to `fallback`.
BlockID resolve_block(const char* name, BlockID fallback) {
    const BlockRegistry& reg = BlockRegistry::get_instance();
    BlockID id = reg.get_block_id_by_name(name);
    return (id == BlockIDs::AIR) ? fallback : id;
}

// ASCII case-insensitive compare (no locale / platform dependencies).
bool iequals(const char* a, const char* b) {
    while (*a != '\0' && *b != '\0') {
        char ca = *a;
        char cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb + ('a' - 'A'));
        if (ca != cb) return false;
        ++a;
        ++b;
    }
    return *a == *b;
}

// A member that has to be an object. A non-object is treated as absent, which is
// what the engine's Dictionary conversion gave us: an empty dictionary applies
// no overrides, so the net effect is the same as skipping.
const JsonValue* object_member(const JsonValue& parent, const char* key) {
    const JsonValue* member = parent.member(std::string(key));
    return (member != nullptr && member->is_object()) ? member : nullptr;
}

// The engine's Variant coerced a quoted number into a double, so a hand-edited
// file with "0.5" instead of 0.5 loaded; keep that tolerance rather than
// silently ignoring a field someone quoted. Anything that is not a number or a
// whole numeric string is still a miss, and leaves the default in place.
bool as_number(const JsonValue* value, float& out) {
    if (value == nullptr) {
        return false;
    }
    if (value->is_number()) {
        out = static_cast<float>(value->as_number());
        return true;
    }
    if (!value->is_string()) {
        return false;
    }
    const char* text = value->as_string().c_str();
    char* end = nullptr;
    const double parsed = std::strtod(text, &end);
    if (end == text || *end != '\0') {
        return false;
    }
    out = static_cast<float>(parsed);
    return true;
}

bool as_text(const JsonValue* value, std::string& out) {
    if (value == nullptr || !value->is_string()) {
        return false;
    }
    out = value->as_string();
    return true;
}

} // namespace

const char* biome_name(BiomeType b) {
    switch (b) {
        case BiomeType::Ocean:     return "ocean";
        case BiomeType::Hills:     return "hills";
        case BiomeType::Plains:    return "plains";
        case BiomeType::Mountains: return "mountains";
        case BiomeType::Desert:    return "desert";
        case BiomeType::SnowyPlains: return "snowy_plains";
        case BiomeType::Taiga:     return "taiga";
        case BiomeType::AridPeaks: return "arid_peaks";
        case BiomeType::SnowyPeaks: return "snowy_peaks";
        default:                return "unknown";
    }
}

bool biome_from_name(const char* name, BiomeType& out) {
    if (name == nullptr) return false;
    for (int i = 0; i < static_cast<int>(BiomeType::Count); ++i) {
        const BiomeType b = static_cast<BiomeType>(i);
        if (iequals(name, biome_name(b))) {
            out = b;
            return true;
        }
    }
    return false;
}

BiomeConfig::BiomeConfig() {
    reset_defaults();
}

void BiomeConfig::reset_defaults() {
    underwater_surface = BlockIDs::SAND;
    temp_cold_max      = 0.43f;
    temp_hot_min       = 0.57f;
    hum_dry_max        = 0.43f;
    hum_humid_min      = 0.57f;

    surfaces[static_cast<size_t>(BiomeType::Ocean)] =
        {BlockIDs::SAND, BlockIDs::SAND, BlockIDs::SAND, BlockIDs::SAND};
    surfaces[static_cast<size_t>(BiomeType::Hills)] =
        {BlockIDs::GRASS, BlockIDs::DIRT, BlockIDs::MUD, BlockIDs::DIRT};
    surfaces[static_cast<size_t>(BiomeType::Plains)] =
        {BlockIDs::GRASS, BlockIDs::DIRT, BlockIDs::MUD, BlockIDs::DIRT};
    surfaces[static_cast<size_t>(BiomeType::Mountains)] =
        {BlockIDs::GRASS, BlockIDs::DIRT, BlockIDs::MUD, BlockIDs::DIRT};
    surfaces[static_cast<size_t>(BiomeType::Desert)] =
        {BlockIDs::SAND, BlockIDs::SAND, BlockIDs::SAND, BlockIDs::SAND};
    surfaces[static_cast<size_t>(BiomeType::SnowyPlains)] =
        {BlockIDs::SNOW, BlockIDs::DIRT, BlockIDs::SNOW, BlockIDs::DIRT};
    surfaces[static_cast<size_t>(BiomeType::Taiga)] =
        {BlockIDs::SNOW, BlockIDs::DIRT, BlockIDs::SNOW, BlockIDs::DIRT};
    surfaces[static_cast<size_t>(BiomeType::AridPeaks)] =
        {BlockIDs::SAND, BlockIDs::SAND, BlockIDs::SAND, BlockIDs::SAND};
    surfaces[static_cast<size_t>(BiomeType::SnowyPeaks)] =
        {BlockIDs::SNOW, BlockIDs::DIRT, BlockIDs::SNOW, BlockIDs::DIRT};

    for (auto& v : vegetation) {
        v = BiomeVegetation{};
    }
    vegetation[static_cast<size_t>(BiomeType::Hills)].tree_density  = 1.0f;
    vegetation[static_cast<size_t>(BiomeType::Hills)].tree_variants = {1.0f, 0.0f};
    vegetation[static_cast<size_t>(BiomeType::Mountains)].tree_density  = 1.0f;
    vegetation[static_cast<size_t>(BiomeType::Mountains)].tree_variants = {1.0f, 0.0f};
    vegetation[static_cast<size_t>(BiomeType::SnowyPlains)].tree_density  = 0.2f;
    vegetation[static_cast<size_t>(BiomeType::SnowyPlains)].tree_variants = {0.0f, 1.0f};
    vegetation[static_cast<size_t>(BiomeType::Taiga)].tree_density  = 1.0f;
    vegetation[static_cast<size_t>(BiomeType::Taiga)].tree_variants = {0.0f, 1.0f};
    vegetation[static_cast<size_t>(BiomeType::SnowyPeaks)].tree_density  = 0.2f;
    vegetation[static_cast<size_t>(BiomeType::SnowyPeaks)].tree_variants = {0.0f, 1.0f};

    for (auto& a : amplification) {
        a = BiomeAmplification{};  // weirdness_size 1.0 = neutral
    }
    for (auto& c : preferred_continentalness) {
        c = 0.5f;  // 0.5 = neutral continentalness in the [0,1] sampler range
    }
    for (auto& t : preferred_temperature) {
        t = 0.5f;  // 0.5 = neutral climate in the [0,1] sampler range
    }
    for (auto& h : preferred_humidity) {
        h = 0.5f;
    }
}

bool BiomeConfig::load(const std::string& json_path, BiomeConfig& out) {
    out.reset_defaults();
    std::string text;
    if (!json_detail::read_text_file(json_path, text)) {
        return false;
    }
    return load_from_text(text.data(), text.size(), out);
}

bool BiomeConfig::load_from_text(const char* text, size_t length, BiomeConfig& out) {
    out.reset_defaults();

    JsonValue root;
    if (!json_detail::parse_object(text, length, root)) {
        return false;
    }

    std::string value_text;
    if (as_text(root.member("underwater_surface"), value_text)) {
        out.underwater_surface = resolve_block(value_text.c_str(), out.underwater_surface);
    }

    // Climate-grid thresholds splitting the sampled temperature/humidity
    // distributions into cold/neutral/hot and dry/neutral/humid bands.
    if (const JsonValue* climate = object_member(root, "climate")) {
        float value = 0.0f;
        if (as_number(climate->member("temp_cold_max"), value)) out.temp_cold_max = value;
        if (as_number(climate->member("temp_hot_min"), value)) out.temp_hot_min = value;
        if (as_number(climate->member("hum_dry_max"), value)) out.hum_dry_max = value;
        if (as_number(climate->member("hum_humid_min"), value)) out.hum_humid_min = value;
    }

    const JsonValue* biomes = object_member(root, "biomes");
    if (biomes == nullptr) {
        return true;
    }
    // Keyed by biome name (see biome_name) -- the name IS the identity, so there
    // is no index to keep in sync with the BiomeType enum. Members are read in
    // document order, as the engine's Dictionary keys were.
    for (const auto& entry : biomes->members()) {
        const std::string& name = entry.first;
        BiomeType biome;
        if (!biome_from_name(name.c_str(), biome)) {
            std::fprintf(stderr, "WARNING: biomes.json: skipping unknown biome name \"%s\"\n",
                         name.c_str());
            continue;
        }
        if (!entry.second.is_object()) {
            continue;
        }
        const JsonValue& b = entry.second;
        const size_t ix = static_cast<size_t>(biome);

        if (as_text(b.member("surface"), value_text)) {
            out.surfaces[ix].surface = resolve_block(value_text.c_str(), out.surfaces[ix].surface);
        }
        if (as_text(b.member("subsurface"), value_text)) {
            out.surfaces[ix].subsurface =
                resolve_block(value_text.c_str(), out.surfaces[ix].subsurface);
        }
        if (as_text(b.member("near_water_surface"), value_text)) {
            out.surfaces[ix].near_water_surface =
                resolve_block(value_text.c_str(), out.surfaces[ix].near_water_surface);
        }
        if (as_text(b.member("near_water_subsurface"), value_text)) {
            out.surfaces[ix].near_water_subsurface =
                resolve_block(value_text.c_str(), out.surfaces[ix].near_water_subsurface);
        }

        float value = 0.0f;
        if (as_number(b.member("weirdness_size_amplification"), value)) {
            float size = value;
            // Clamped to [0, 2]: the density margin the chunk scheduler pads by
            // scales with the widest band in the config, so an unbounded value
            // would inflate every height range.
            if (!(size >= 0.0f)) size = 0.0f;  // also catches NaN
            if (size > 2.0f) {
                std::fprintf(stderr,
                             "WARNING: biomes.json: weirdness_size_amplification above 2.0 is "
                             "clamped (biome \"%s\")\n",
                             name.c_str());
                size = 2.0f;
            }
            out.amplification[ix].weirdness_size = size;
        }

        if (as_number(b.member("preferred_continentalness"), value)) {
            out.preferred_continentalness[ix] = value;
        }
        if (as_number(b.member("preferred_temperature"), value)) {
            out.preferred_temperature[ix] = value;
        }
        if (as_number(b.member("preferred_humidity"), value)) {
            out.preferred_humidity[ix] = value;
        }

        if (as_number(b.member("tree_density"), value)) {
            out.vegetation[ix].tree_density = value;
        }
        if (const JsonValue* tv = object_member(b, "tree_variants")) {
            // Fixed-size contract: exactly 2 weights, order-fixed (index 0 =
            // oak, index 1 = spruce). Extra keys (e.g. "birch") are ignored;
            // warn so they are not silently dead config.
            const char* keys[2] = {"oak", "spruce"};
            for (int v = 0; v < 2; ++v) {
                float weight = 0.0f;
                if (as_number(tv->member(keys[v]), weight)) {
                    out.vegetation[ix].tree_variants[static_cast<size_t>(v)] = weight;
                }
            }
            if (tv->members().size() > 2) {
                std::fprintf(stderr,
                             "WARNING: biomes.json tree_variants has more than 2 entries; extras "
                             "are ignored (exactly 2: oak, spruce)\n");
            }
        }
    }
    return true;
}

} // namespace VoxelEngine
