// Liquid art in V1. See vk_liquid.hpp.

#include "tools/vk/vk_liquid.hpp"

#include "core/bucket_fill.hpp"
#include "core/inventory.hpp"
#include "core/item_registry.hpp"
#include "core/platform.hpp"
#include "render/liquid_animation.hpp"
#include "render/liquid_texture.hpp"
#include "tools/vk/vk_blocks.hpp"
#include "tools/vk/vk_edit.hpp"
#include "tools/vk/vk_platform.hpp"
#include "tools/vk/vk_scene.hpp"
#include "world/block_editor.hpp"

#include <cstdio>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// FNV-1a over the strip's pixels: two runs of the same preset must hash alike, and a
// different preset must not. Hex rather than decimal because a digest is not a count.
std::uint64_t digest_of(const std::vector<std::uint8_t>& bytes) {
    std::uint64_t hash = 1469598103934665603ull;
    for (const std::uint8_t byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}

// The strip file: version 1, then the facts a reader needs to play it back, then RGBA.
std::vector<std::uint8_t> strip_file(const VoxelEngine::liquid::Strip& strip, int32_t hold,
                                     int32_t frame_time) {
    std::vector<std::uint8_t> out;
    const auto put32 = [&out](std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) {
            out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFu));
        }
    };
    for (const char c : std::string("FARLLIQ1")) out.push_back(static_cast<std::uint8_t>(c));
    put32(1);
    put32(static_cast<std::uint32_t>(strip.width));
    put32(static_cast<std::uint32_t>(strip.frames));
    put32(strip.looped ? 1u : 0u);
    put32(static_cast<std::uint32_t>(hold));
    put32(static_cast<std::uint32_t>(frame_time));
    out.insert(out.end(), strip.pixels.begin(), strip.pixels.end());
    return out;
}

} // namespace

int run_liquid_demo(const char* style_name, const std::string& user_dir) {
    VoxelEngine::liquid::Style style;
    if (style_name == nullptr || !VoxelEngine::liquid::style_from_name(style_name, style)) {
        std::fprintf(stderr,
                     "vulkan_v1: --liquid-demo wants water, lava or acid (got '%s')\n",
                     style_name != nullptr ? style_name : "");
        return 4;
    }
    install(user_dir);
    const VoxelEngine::liquid::Settings settings = VoxelEngine::liquid::style_settings(style, 16);
    const VoxelEngine::liquid::Strip strip = VoxelEngine::liquid::generate(settings);
    std::printf("[v1] liquid %s: %dx%d, %d frames, %s, hold %d ticks, seed %08x\n",
                VoxelEngine::liquid::style_name(style), strip.width, strip.frame_size,
                strip.frames, strip.looped ? "looped" : "not looped", settings.frame_time,
                settings.seed);
    std::printf("[v1] liquid %s: strip %zu bytes, digest %016llx\n",
                VoxelEngine::liquid::style_name(style), strip.pixels.size(),
                static_cast<unsigned long long>(digest_of(strip.pixels)));

    // Two cycles through the animator: the frame sequence is the playback rule, and the
    // seam is where a player that steps to index 0 would hold an image twice.
    VoxelEngine::liquid::Animator animator;
    animator.set_strip(&strip);
    animator.set_hold_ticks(settings.frame_time);
    std::string sequence = "0";
    int32_t changes = 0;
    const int32_t ticks = animator.hold_ticks() * strip.frames * 2;
    for (int32_t tick = 1; tick < ticks; ++tick) {
        if (animator.tick()) {
            ++changes;
            sequence += "," + std::to_string(animator.frame());
        }
    }
    std::printf("[v1] liquid %s: frames over %d ticks: %s (%d changes)\n",
                VoxelEngine::liquid::style_name(style), ticks, sequence.c_str(), changes);

    farlands::active_platform().create_directories("user://liquids");
    const std::vector<std::uint8_t> bytes =
        strip_file(strip, animator.hold_ticks(), settings.frame_time);
    const std::string path =
        std::string("user://liquids/") + VoxelEngine::liquid::style_name(style) + ".rgba";
    if (!farlands::active_platform().write_bytes(path, bytes.data(), bytes.size())) {
        std::fprintf(stderr, "vulkan_v1: cannot write %s\n", path.c_str());
        return 5;
    }
    std::printf("[v1] liquid %s: saved %s (%zu bytes)\n",
                VoxelEngine::liquid::style_name(style), path.c_str(), bytes.size());
    return 0;
}

bool run_fill_demo(VoxelEngine::BlockEditor& editor, const Camera& camera,
                   VoxelEngine::Inventory& inventory) {
    load_block_table();
    const AimResult aim = aim_at_blocks(editor, camera, kReach);
    if (!aim.hit) {
        std::printf("[v1] fill demo: no block under the crosshair\n");
        return false;
    }
    const VoxelEngine::BlockRegistry& registry = VoxelEngine::BlockRegistry::get_instance();
    const VoxelEngine::BlockID water = registry.get_block_id_by_name("water");
    const int32_t x = static_cast<int32_t>(aim.place_position.x);
    const int32_t y = static_cast<int32_t>(aim.place_position.y);
    const int32_t z = static_cast<int32_t>(aim.place_position.z);
    editor.place_block(x, y, z, water);
    std::printf("[v1] fill demo: poured water at %d,%d,%d\n", x, y, z);
    // The fill itself: the aimed cell is now a source, so the same call a right click
    // with the empty bucket makes empties it and names the bucket.
    AimResult at = aim;
    at.position = farlands::Vec3{static_cast<float>(x), static_cast<float>(y),
                                 static_cast<float>(z)};
    at.block_id = static_cast<int>(water);
    const FillOutcome fill = fill_bucket(editor, at);
    if (!fill.ok) {
        std::printf("[v1] fill demo: the poured cell is not a fillable source\n");
        return false;
    }
    const VoxelEngine::BlockID item =
        VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(fill.item);
    if (item != VoxelEngine::BlockIDs::AIR) {
        inventory.set_hotbar_slot(inventory.get_selected_slot(), item, 1);
    }
    std::printf("[v1] fill demo: emptied %s at %d,%d,%d, %s in hand\n", fill.liquid_name,
                fill.x, fill.y, fill.z, fill.item);
    return true;
}

} // namespace detail
} // namespace vk1
