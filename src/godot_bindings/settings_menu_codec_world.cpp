// The two world codes: Advanced Rendering's FAR payload (sky, light, the LOD
// ladder, the cloud layers) and Render's FR payload (atmosphere and quality).
// Both are append-only in the ways the script documented -- a code written before
// a field existed still imports, because the reader asks `data.size()` before
// stepping to it -- and FR keeps its version 1 layout, whose LOD bytes have since
// moved to FAR, so an old code still lands where it always did.

#include "godot_bindings/settings_menu.hpp"

#include "godot_bindings/chunk_manager.hpp"
#include "godot_bindings/godrays_overlay.hpp"

#include <godot_cpp/classes/viewport.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {

constexpr int32_t kCodeVersion = 1;

VoxelEngine::ChunkManager* world_of(Node* node) {
    return Object::cast_to<VoxelEngine::ChunkManager>(node);
}

GodRaysOverlay* godrays_of(Node* node) {
    return Object::cast_to<GodRaysOverlay>(node);
}

}  // namespace

// --- Advanced rendering: the sky, the light and the far field ----------------

String SettingsMenu::export_lighting_code() {
    VoxelEngine::ChunkManager* const world = world_of(chunk_manager());
    if (world == nullptr) {
        return String();
    }

    PackedByteArray data;
    data.push_back(kCodeVersion);
    // One flags byte, so the next switch costs no format change. Bit 1 is the
    // retired sky tint: it stays a byte wide so old codes still line up.
    int32_t flags = 0;
    flags |= (world->get_smooth_lighting() ? 1 : 0) << 0;
    data.push_back(flags & 0xFF);
    // The two bytes where the day's length used to be: written and read for
    // nothing now, kept so a code from before that change still lines up.
    data.push_back(0);
    data.push_back(0);
    data.append_array(pack_color32(world->get_day_sky_color()));
    data.append_array(pack_color32(world->get_night_sky_color()));
    data.append_array(pack_color32(world->get_ao_color()));
    data.append_array(pack_float16(world->get_ao_strength(), 0.0, 2.0, 100.0));
    data.append_array(pack_color32(world->get_darkness_color()));
    data.append_array(pack_float16(world->get_contrast(), 0.0, 2.0, 100.0));
    data.append_array(pack_float16(world->get_saturation(), 0.0, 2.0, 100.0));
    // Appended in version 1: a code without these colours still imports and
    // leaves each one at its current value.
    data.append_array(pack_color32(world->get_day_horizon_color()));
    data.append_array(pack_color32(world->get_night_horizon_color()));
    data.append_array(pack_color32(world->get_day_zenith_color()));
    data.append_array(pack_color32(world->get_night_zenith_color()));
    data.append_array(pack_color32(cloud_day_color()));
    data.append_array(pack_color32(cloud_night_color()));
    data.push_back(std::clamp(cloud_layers_value(), 0, 3));
    data.append_array(pack_float16(cloud_spacing_value(), 16.0, 512.0, 16.0));
    // The LOD ladder and the far field moved onto this area, so the rows and the
    // code they travel in name the same things: a code from before the move ends
    // at the cloud spacing and is shorter, and its import leaves these alone.
    data.push_back(std::clamp(world->get_lod_distance(), 0, 64));
    data.push_back(std::clamp(world->get_far_lod_distance(), 0, 64));
    data.append_array(pack_float16(world->get_lod_detail_level(), 0.125, 1.0, 1000.0));
    data.append_array(pack_float16(world->get_far_lod_detail_level(), 0.125, 1.0, 1000.0));
    data.push_back(std::clamp(world->get_lod_grid_spacing(), 8, 128));
    data.push_back(std::clamp(world->get_lod_grid_outer_rings(), 0, 100));
    data.push_back(world->get_lod_grid_enabled() ? 1 : 0);

    return format_cs_code(String("FAR"), base32_encode(data));
}

bool SettingsMenu::import_lighting_code(const String& code) {
    VoxelEngine::ChunkManager* const world = world_of(chunk_manager());
    if (world == nullptr) {
        return false;
    }
    const PackedByteArray data = decode_section_code(code, String("FAR"), 25);
    if (data.is_empty()) {
        return false;
    }

    const int32_t flags = static_cast<int32_t>(data.get(1));
    int64_t index = 2;
    // The retired day-length bytes: stepped over, never applied.
    index += 2;
    world->set_day_sky_color(unpack_color32(data, static_cast<int32_t>(index)));
    index += 4;
    world->set_night_sky_color(unpack_color32(data, static_cast<int32_t>(index)));
    index += 4;
    world->set_ao_color(unpack_color32(data, static_cast<int32_t>(index)));
    index += 4;
    world->set_ao_strength(unpack_float16(data, static_cast<int32_t>(index), 0.0, 2.0, 100.0));
    index += 2;
    world->set_darkness_color(unpack_color32(data, static_cast<int32_t>(index)));
    index += 4;
    world->set_contrast(unpack_float16(data, static_cast<int32_t>(index), 0.0, 2.0, 100.0));
    index += 2;
    world->set_saturation(unpack_float16(data, static_cast<int32_t>(index), 0.0, 2.0, 100.0));
    index += 2;
    // Each field is read only if the code carries it, so a shorter code leaves
    // the rest of the sky at what the world already had.
    if (data.size() >= 30) {
        world->set_day_horizon_color(unpack_color32(data, static_cast<int32_t>(index)));
        index += 4;
    }
    if (data.size() >= 34) {
        world->set_night_horizon_color(unpack_color32(data, static_cast<int32_t>(index)));
        index += 4;
    }
    if (data.size() >= 38) {
        world->set_day_zenith_color(unpack_color32(data, static_cast<int32_t>(index)));
        index += 4;
    }
    if (data.size() >= 42) {
        world->set_night_zenith_color(unpack_color32(data, static_cast<int32_t>(index)));
        index += 4;
    }
    if (data.size() >= 46) {
        set_cloud_day_color(unpack_color32(data, static_cast<int32_t>(index)));
        index += 4;
    }
    if (data.size() >= 50) {
        set_cloud_night_color(unpack_color32(data, static_cast<int32_t>(index)));
        index += 4;
    }
    if (data.size() >= 51) {
        set_cloud_layers(static_cast<int32_t>(data.get(index)));
        index += 1;
    }
    if (data.size() >= 53) {
        set_cloud_layer_spacing(unpack_float16(data, static_cast<int32_t>(index), 16.0, 512.0, 16.0));
        index += 2;
    }
    // The LOD block, nine bytes past the cloud spacing. `index` says where this
    // code ended, so an older one leaves these alone instead of zeroing them. The
    // mode is switched last, so it never meets a spacing the code has not set.
    if (data.size() >= index + 9) {
        world->set_lod_distance(std::clamp(static_cast<int32_t>(data.get(index)), 0, 64));
        index += 1;
        world->set_far_lod_distance(std::clamp(static_cast<int32_t>(data.get(index)), 0, 64));
        index += 1;
        world->set_lod_detail_level(
            static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.125, 1.0, 1000.0)));
        index += 2;
        world->set_far_lod_detail_level(
            static_cast<float>(unpack_float16(data, static_cast<int32_t>(index), 0.125, 1.0, 1000.0)));
        index += 2;
        world->set_lod_grid_spacing(std::clamp(static_cast<int32_t>(data.get(index)), 8, 128));
        index += 1;
        world->set_lod_grid_outer_rings(std::clamp(static_cast<int32_t>(data.get(index)), 0, 100));
        index += 1;
        world->set_lod_grid_enabled(data.get(index) != 0);
    }
    world->set_smooth_lighting((flags & (1 << 0)) != 0);
    schedule_save();
    return true;
}

// --- Render: the atmosphere and quality switches ----------------------------

String SettingsMenu::export_render_code() {
    VoxelEngine::ChunkManager* const world = world_of(chunk_manager());
    if (world == nullptr) {
        return String();
    }
    GodRaysOverlay* const godrays = godrays_of(godrays_node());

    PackedByteArray data;
    // Version 2 is this payload without the LOD bytes, which moved to FAR.
    data.push_back(2);
    int32_t flags = 0;
    flags |= ((godrays != nullptr ? godrays->is_visible() : default_godrays_) ? 1 : 0) << 0;
    flags |= (world->get_mipmaps_enabled() ? 1 : 0) << 1;
    flags |= (world->get_textures_enabled() ? 1 : 0) << 2;
    flags |= (world->get_compression_enabled() ? 1 : 0) << 3;
    // Bits 4-7: God Ray Quality in 25% steps, stored as index+1 so zero (an old
    // code, or 100%'s absence) means the default.
    const int32_t quality = godrays != nullptr ? godrays->get_quality() : default_godrays_quality_;
    flags |= ((std::clamp(static_cast<int32_t>(std::round(static_cast<double>(quality) / 25.0)) - 1, 0,
                          7) +
               1)
              << 4);
    data.push_back(flags & 0xFF);
    data.push_back(std::clamp(world->get_fog_mode(), 0, 3));
    data.push_back(std::clamp(static_cast<int32_t>(get_viewport()->get_msaa_3d()), 0, 3));
    // Mipmap bias is the one signed value: shifted into range before packing.
    data.append_array(pack_float16(world->get_mipmap_bias() + 4.0, 0.0, 8.0, 100.0));

    return format_cs_code(String("FR"), base32_encode(data));
}

bool SettingsMenu::import_render_code(const String& code) {
    VoxelEngine::ChunkManager* const world = world_of(chunk_manager());
    if (world == nullptr) {
        return false;
    }
    // Version 2 is this payload without the LOD bytes; version 1 is the one that
    // had them in the middle, read at exactly the offsets it always was.
    const PackedByteArray data = decode_section_code(code, String("FR"), 5, 2);
    if (data.is_empty() || (data.get(0) == 1 && data.size() < 12)) {
        return false;
    }

    const int32_t flags = static_cast<int32_t>(data.get(1));
    world->set_fog_mode(std::clamp(static_cast<int32_t>(data.get(2)), 0, 3));
    if (data.get(0) >= 2) {
        world->set_mipmap_bias(unpack_float16(data, 4, 0.0, 8.0, 100.0) - 4.0);
    } else {
        // A code written before the LOD rows moved: its numbers are here, so they
        // are applied here rather than dropped.
        world->set_lod_distance(std::clamp(static_cast<int32_t>(data.get(4)), 0, 64));
        world->set_far_lod_distance(std::clamp(static_cast<int32_t>(data.get(5)), 0, 64));
        world->set_lod_detail_level(
            static_cast<float>(unpack_float16(data, 6, 0.125, 1.0, 1000.0)));
        world->set_far_lod_detail_level(
            static_cast<float>(unpack_float16(data, 8, 0.125, 1.0, 1000.0)));
        world->set_mipmap_bias(unpack_float16(data, 10, 0.0, 8.0, 100.0) - 4.0);
    }
    GodRaysOverlay* const godrays = godrays_of(godrays_node());
    if (godrays != nullptr) {
        godrays->set_visible((flags & (1 << 0)) != 0);
        const int32_t quality_bits = (flags >> 4) & 0x0F;
        godrays->set_quality(quality_bits == 0 ? default_godrays_quality_ : quality_bits * 25);
    }
    world->set_mipmaps_enabled((flags & (1 << 1)) != 0);
    world->set_textures_enabled((flags & (1 << 2)) != 0);
    world->set_compression_enabled((flags & (1 << 3)) != 0);
    get_viewport()->set_msaa_3d(
        static_cast<Viewport::MSAA>(std::clamp(static_cast<int32_t>(data.get(3)), 0, 3)));
    schedule_save();
    return true;
}
